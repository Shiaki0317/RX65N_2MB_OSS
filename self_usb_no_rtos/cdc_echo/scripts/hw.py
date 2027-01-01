#!/usr/bin/env python3
"""usage: hw.py flash|run|test GDB ELF

flash: 書き込むだけ / run: 書き込み、Ctrl+Cまで動かし続ける / test: 書き込み後、実機の動作とPCとのUSB通信を検証する

デバッガを切断すると、E2 Liteがつながっている間マイコンは停止したままになる。
"""
import os
import re
import signal
import sys
import termios
import time

import usbhost
from e2lite import Board, Error

failed = 0


def check(name, ok, detail):
    global failed
    failed += not ok
    print(f"{'OK' if ok else 'NG'}: {name}: {detail}")


def equal(b, name, expr, want):
    got = b.value(expr)
    check(name, got == want, f"{got:#x}")


def test(b):
    equal(b, "リセット後のPC", "(unsigned int)$pc", b.value("(unsigned int)&reset_handler"))

    b.cmd("tbreak app_init")
    b.run()
    stop = b.wait_stop()
    check("基板の初期化を終えてapp_initに到達", 'func="app_init"' in stop, "app_init")
    equal(b, ".dataの転送", "g_boot_magic", 0x52583635)
    equal(b, "SCKCR", "*(unsigned int *)0x80020", 0x21C21222)
    equal(b, "SCKCR3 (PLL選択)", "*(unsigned short *)0x80026", 0x0400)
    equal(b, "ROMWT", "*(unsigned char *)0x8101C", 2)

    fill_stacks(b)
    test_usb(b)
    test_loop(b)


ISTACK_SIZE, USTACK_SIZE = 0x400, 0x2000     # linker/r5f565ne.ldと同じ値


def stack_bottom(b, top, size):
    return b.value(f"(unsigned int)&{top}") - size


def fill_stacks(b):
    """2つのスタックの、まだ使っていない部分を目印で埋める。使った量を後で調べるため"""
    bottom = stack_bottom(b, "_istack_top", ISTACK_SIZE)
    b.cmd(f"-data-write-memory-bytes {bottom:#x} a5a5a5a5 {ISTACK_SIZE}")
    bottom = stack_bottom(b, "_ustack_top", USTACK_SIZE)
    size = (b.value("(unsigned int)$sp") - bottom - 64) & ~3
    b.cmd(f"-data-write-memory-bytes {bottom:#x} a5a5a5a5 {size}")


def check_stack(b, name, start, size):
    """目印 (0xA5) が残っている量から、使った最大量を求める"""
    out = b.cmd(f"-data-read-memory-bytes {start:#x} {size}")
    raw = bytes.fromhex(re.search(r'contents="(\w+)"', out).group(1))
    free = len(raw) - len(raw.lstrip(b"\xa5"))
    check(f"スタックの余裕 ({name})", free >= size // 5, f"{size}バイト中、最大{size - free}バイト使用")


def test_usb(b):
    """USBの検証中は止めない。止めるとPCが応答なしと判断する"""
    log_dev = usbhost.find(usbhost.LOG_VID, usbhost.LOG_PID)
    log_node = log_dev and usbhost.tty_of(log_dev)
    if not log_node:
        raise Error("G1CUSB0 (045b:8111) のシリアルポートが見つかりません")
    with usbhost.Port(log_node) as log:
        log.read(0.2)
        b.run()
        dev = usbhost.wait(usbhost.find, 10)
        if not dev:
            text = log.read(0.5)
            b.halt()
            syscfg, sts = b.value("*(unsigned short *)0xA0000"), b.value("*(unsigned short *)0xA0040")
            print(f"参考: 記録={text!r} SYSCFG={syscfg:#06x} INTSTS0={sts:#06x} "
                  f"VBUS={'あり' if sts & 0x80 else 'なし'} プルアップ={'あり' if syscfg & 0x10 else 'なし'}")
            raise Error("PCがUSB機器 (cafe:4010) を認識しません。USB0_2のケーブルとジャンパ (J7=2-3, J16=1-2) を確認してください")
        node = usbhost.wait(lambda: usbhost.tty_of(dev), 10)
        d = usbhost.info(dev)
        check("PCがUSB機器を認識", d["product"] == "RX65N Self USB" and d["speed"] == "12",
              f"{d['manufacturer']} / {d['product']} / {d['serial']}, {d['speed']}Mbps")
        check("仮想シリアルポート", node is not None, node)
        if not node:
            raise Error("仮想シリアルポートがありません")
        text = log.read(1)
        check("動作の記録 (G1CUSB0)", text == b"RX65N self-made USB (no RTOS)\r\nUSB: mounted\r\n", repr(text))

        with usbhost.Port(node) as p:
            p.read(0.5)
            # 63/64/65は1パケット (64バイト) の境目、256/257はバッファの境目
            for n in (1, 9, 63, 64, 65, 128, 256, 257, 1000):
                data = os.urandom(n)
                got, _ = p.echo(data)
                check(f"エコー {n}バイト", got == data, f"{len(got)}バイト受信、内容{'一致' if got == data else '不一致'}")
            data = os.urandom(1 << 20)
            got, sec = p.echo(data)
            check("エコー 1MB連続", got == data, f"{len(got)}バイト受信、往復{len(got) / sec / 1000:.0f}kB/s")

            # PCが読まずに送り続けても、読み始めれば全部返る
            data, sent = os.urandom(64 << 10), 0
            end = time.monotonic() + 1
            while sent < len(data) and time.monotonic() < end:
                try:
                    sent += os.write(p.fd, data[sent:])
                except BlockingIOError:
                    time.sleep(0.01)
            got = p.read(1)
            check("PCが1秒間読まずに送った後のエコー", got == data[:sent], f"送信{sent}、受信{len(got)}バイト")

        # ポートを閉じて開き直す
        ok = True
        for i in range(20):
            with usbhost.Port(node) as p:
                data = b"reopen %d" % i
                ok = p.echo(data, 2)[0] == data and ok
        check("ポートの開閉20回", ok, "毎回エコー")
        test_port_control(b, node)
        text = log.read(0.5)
        check("検証中の切断なし", text == b"" and usbhost.info(dev)["devnum"] == d["devnum"], repr(text))
        test_unplug(b, log)


def test_port_control(b, node):
    """PCがポートに行う設定と、閉じたときの後始末"""
    with usbhost.Port(node, termios.B57600) as p:
        time.sleep(0.2)
        b.halt()
        baud, bits, dtr = b.value("s_line.baud"), b.value("(int)s_line.data_bits"), b.value("(int)s_dtr")
        b.run()
        check("通信速度とDTRの受け取り", (baud, bits, dtr) == (57600, 8, 1), f"{baud}bps、{bits}ビット、DTR={dtr}")
        ok = p.echo(b"after halt")[0] == b"after halt"
        check("短い停止の後のエコー", ok, "一致" if ok else "不一致")
    time.sleep(0.2)
    b.halt()
    dtr = b.value("(int)s_dtr")
    b.run()
    check("ポートを閉じるとDTRが0", dtr == 0, f"DTR={dtr}")


def test_unplug(b, log):
    """P16をVBUS検出から一時的に切り離し、ケーブルを抜いたときと同じVBUSの消失を起こす"""
    def vbus(on):
        b.halt()
        b.cmd(f"set var *(unsigned char *)0x8C061 = {0x40 if on else 0}")      # PORT1.PMR
        b.run()

    def led1():
        b.halt()
        lit = not b.value("*(unsigned char *)0x8C050") >> 7 & 1
        b.run()
        return lit

    for i in (1, 2):
        vbus(False)
        gone = usbhost.wait(lambda: not usbhost.find(), 5)
        text = log.read(0.5)
        lit = led1()
        check(f"VBUS消失{i}回目", gone and text == b"USB: unmounted\r\n" and not lit,
              f"PCから{'消えた' if gone else '消えない'}、記録={text!r}、LED1={'点灯' if lit else '消灯'}")
        vbus(True)
        dev = usbhost.wait(usbhost.find, 10)
        node = dev and usbhost.wait(lambda: usbhost.tty_of(dev), 10)
        if not node:
            raise Error("VBUSを戻しても、PCが再び認識しません")
        text = log.read(0.5)
        lit = led1()
        with usbhost.Port(node) as p:
            data = os.urandom(1000)
            ok = p.echo(data)[0] == data
        check(f"再接続{i}回目", ok and text == b"USB: mounted\r\n" and lit,
              f"エコー{'一致' if ok else '不一致'}、記録={text!r}、LED1={'点灯' if lit else '消灯'}")


def test_loop(b):
    b.halt()
    # CMT0割り込みで進む時刻を、PCの実時間と比べる
    ms0 = b.value("s_millis")
    t0 = time.monotonic()
    b.run()
    time.sleep(5)
    b.halt()
    wall = (time.monotonic() - t0) * 1000
    ms = b.value("s_millis") - ms0
    check("1msの時刻", abs(ms - wall) < 0.05 * wall, f"実時間{wall:.0f}msに対して{ms}ms")
    equal(b, "異常停止なし", "(unsigned int)g_fault_what", 0)

    check_stack(b, "割り込み", stack_bottom(b, "_istack_top", ISTACK_SIZE), ISTACK_SIZE)
    check_stack(b, "main", stack_bottom(b, "_ustack_top", USTACK_SIZE), USTACK_SIZE)

    # ここから下はアプリの内容で変わるため、合否には使わず表示だけする
    seen = []
    for _ in range(8):
        b.run()
        time.sleep(0.2)
        b.halt()
        p7, pg = b.value("*(unsigned char *)0x8C047"), b.value("*(unsigned char *)0x8C050")
        lit = (~p7 >> 3 & 1, ~pg >> 7 & 1, ~pg >> 6 & 1, ~pg >> 5 & 1)
        seen.append("".join("*" if x else "-" for x in lit))
    print("参考: LED0-3の端子 (約0.2秒ごと、*が点灯) =", " ".join(seen))


def main():
    mode, gdb, elf = sys.argv[1:]
    with Board(gdb, elf) as b:
        print(b.flash().strip().splitlines()[-1])
        if mode == "test":
            test(b)
        elif mode == "run":
            signal.signal(signal.SIGTERM, signal.default_int_handler)
            b.run()
            print("実行中です。Ctrl+Cで終了します (終了するとマイコンは停止します)", flush=True)
            try:
                while b.gdb.poll() is None and b.server.poll() is None:
                    time.sleep(0.5)
                raise Error("デバッガとの接続が切れました")
            except KeyboardInterrupt:
                # 後始末を中断するとE2 Liteのロックが残るため、以降の信号は無視する
                signal.signal(signal.SIGINT, signal.SIG_IGN)
                signal.signal(signal.SIGTERM, signal.SIG_IGN)
                print()
    if failed:
        sys.exit(f"NG: {failed}項目が不合格")
    print({"test": "OK: 実機検証はすべて合格", "run": "終了しました"}.get(mode, "OK: 書き込み完了"))
    print("マイコンは停止しています。動かすには make run を使うか、E2 Liteの平型ケーブルを基板から抜いて電源を入れ直してください")


if __name__ == "__main__":
    try:
        main()
    except Error as e:
        sys.exit(f"NG: {e}")
