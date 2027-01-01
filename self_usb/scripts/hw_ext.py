#!/usr/bin/env python3
"""usage: hw_ext.py GDB ELF

PCの休止と復帰、エンドポイントの停止 (STALL) を実機で検証する。先にsudo scripts/install_udev_test.shが必要
"""
import errno
import os
import sys
import time

import hw
import usbfs
import usbhost
from e2lite import Board, Error
from hw import check

EP_OUT, EP_IN = 0x02, 0x82


def snapshot(b):
    b.halt()
    got = {k: b.value(f"(int){k}") for k in ("s_suspended", "s_configuration", "s_attached")}
    got["dvsq"] = b.value("*(unsigned short *)0xA0040") >> 4 & 7
    b.run()
    return got


def power(dev):
    return (dev / "power/runtime_status").read_text().strip()


def test_suspend(b, dev, log):
    """ポートを閉じておくと、PCがこの機器だけを休止させる。開くと復帰させる。
    Linuxは、一度開いたポートの機器を、リモートウェイクアップに対応していなければ休止させない。
    ドライバを付け直すとこの制限が消えるので、毎回付け直す
    """
    devnum = usbhost.info(dev)["devnum"]
    for i in range(1, 6):
        with usbfs.Device(dev):
            pass
        node = usbhost.wait(lambda: usbhost.tty_of(dev), 10)
        slept = usbhost.wait(lambda: power(dev) == "suspended", 10)
        s = snapshot(b)
        check(f"休止{i}回目", slept and s["s_suspended"] == 1 and s["s_configuration"] == 1 and s["dvsq"] == 7,
              f"PC側={power(dev)}、基板側={s}")
        with usbhost.Port(node) as p:
            data = os.urandom(1000)
            ok = p.echo(data, 3)[0] == data
            s = snapshot(b)
            check(f"復帰{i}回目", ok and s["s_suspended"] == 0 and s["dvsq"] == 3,
                  f"エコー{'一致' if ok else '不一致'}、基板側={s}")
    text = log.read(0.5)
    check("休止と復帰で切断されない", usbhost.info(dev)["devnum"] == devnum and text == b"", repr(text))


def error_of(func, *args):
    try:
        func(*args)
        return "成功"
    except OSError as e:
        return errno.errorcode[e.errno]


def echo(d, size):
    data, got = os.urandom(size), b""
    d.write(EP_OUT, data)
    while len(got) < size:
        part = d.read(EP_IN, 512)
        got += part
    return got == data


def drain(d):
    """残っている長さ0のパケットなどを読み捨てる"""
    try:
        while True:
            d.read(EP_IN, 512, 100)
    except OSError as e:
        if e.errno != errno.ETIMEDOUT:
            raise


def test_stall(b, dev):
    halted = lambda ep: d.control(0x82, 0, 0, ep, 2)[0]
    halt = lambda ep: d.control(0x02, 3, 0, ep)
    with usbfs.Device(dev) as d:
        check("ドライバなしでのエコー", all(echo(d, n) for n in (1, 64, 200)), "1、64、200バイト")
        # パケットの順番 (DATA0/1) が偶数と奇数の両方から始まるよう、間に1パケットずつ挟む
        for i in range(1, 5):
            drain(d)
            halt(EP_IN)
            state, err = halted(EP_IN), error_of(d.read, EP_IN, 64)
            d.write(EP_OUT, b"sent while halted")
            time.sleep(0.05)
            d.clear_halt(EP_IN)
            try:
                got = d.read(EP_IN, 64)
            except OSError as e:
                got = errno.errorcode[e.errno]
            ok = halted(EP_IN) == 0 and echo(d, 10)
            check(f"INの停止と解除{i}回目", state == 1 and err == "EPIPE" and got == b"sent while halted" and ok,
                  f"停止中の読み出し={err}、停止中に送った分={got!r}、解除後のエコー{'一致' if ok else '不一致'}")

            drain(d)
            halt(EP_OUT)
            state, err = halted(EP_OUT), error_of(d.write, EP_OUT, b"refused")
            d.clear_halt(EP_OUT)
            ok = halted(EP_OUT) == 0 and echo(d, 10)
            check(f"OUTの停止と解除{i}回目", state == 1 and err == "EPIPE" and ok,
                  f"停止中の書き込み={err}、解除後のエコー{'一致' if ok else '不一致'}")
        ok = True
        for i in range(20):
            d.clear_halt(EP_IN)
            d.clear_halt(EP_OUT)
            ok = echo(d, 1 + i * 13) and ok
        check("止まっていないときの解除20回", ok, "毎回エコー")

        errs = [error_of(d.control, 0x80, 6, 0x0600, 0, 10), error_of(d.control, 0x40, 1, 0, 0),
                error_of(d.control, 0x21, 0x23, 0, 0)]
        ok = len(d.control(0x80, 6, 0x0100, 0, 18)) == 18
        check("対応していない要求", errs == ["EPIPE"] * 3 and ok, f"{errs}、次の要求には{'答えた' if ok else '答えない'}")
        d.control(0x21, 0x20, 0, 0, 7)          # 0だけの設定。下で、ドライバが設定し直す
        check("要求に続くデータの受け取り", d.control(0xA1, 0x21, 0, 0, 7) == bytes(7), "SET/GET_LINE_CODING")
    node = usbhost.wait(lambda: usbhost.tty_of(dev), 10)
    if not node:
        raise Error("ドライバを戻した後、仮想シリアルポートが現れません")
    with usbhost.Port(node) as p:
        data = os.urandom(1000)
        check("ドライバを戻した後のエコー", p.echo(data, 3)[0] == data, str(node))


def test_reset(dev):
    """PCからのバスリセット。認識をやり直しても、通信を続けられる"""
    fd = os.open(usbfs.node_of(dev), os.O_RDWR)
    try:
        usbfs.fcntl.ioctl(fd, usbfs.RESET, 0)
    finally:
        os.close(fd)
    node = usbhost.wait(lambda: usbhost.tty_of(dev), 10)
    with usbhost.Port(node) as p:
        data = os.urandom(1000)
        check("バスリセット後のエコー", p.echo(data, 3)[0] == data, str(node))


def main():
    gdb, elf = sys.argv[1:]
    with Board(gdb, elf) as b:
        print(b.flash().strip().splitlines()[-1])
        b.run()
        dev = usbhost.wait(usbhost.find, 10)
        if not dev or not usbhost.wait(lambda: usbhost.tty_of(dev), 10):
            raise Error("PCがUSB機器を認識しません。先にmake test-hwを試してください")
        time.sleep(1)
        if not os.access(usbfs.node_of(dev), os.W_OK) or (dev / "power/control").read_text().strip() != "auto":
            raise Error("権限がありません。先にsudo scripts/install_udev_test.shを実行してください")
        with usbhost.Port(usbhost.tty_of(usbhost.find(usbhost.LOG_VID, usbhost.LOG_PID))) as log:
            log.read(0.5)
            test_suspend(b, dev, log)
        test_stall(b, dev)
        test_reset(dev)
        b.halt()
        hw.equal(b, "異常停止なし", "(unsigned int)g_fault_what", 0)
    if hw.failed:
        sys.exit(f"NG: {hw.failed}項目が不合格")
    print("OK: 休止と停止の実機検証はすべて合格")


if __name__ == "__main__":
    try:
        main()
    except (Error, OSError) as e:
        sys.exit(f"NG: {e}")
