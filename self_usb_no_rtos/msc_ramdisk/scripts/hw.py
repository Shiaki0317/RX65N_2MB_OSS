#!/usr/bin/env python3
"""usage: hw.py flash|run|test GDB ELF

flash: 書き込むだけ / run: 書き込み、Ctrl+Cまで動かし続ける / test: 書き込み後、実機の動作とPCからのファイルの読み書きを検証する

デバッガを切断すると、E2 Liteがつながっている間マイコンは停止したままになる。
"""
import errno
import os
import re
import signal
import subprocess
import sys
import threading
import time
from pathlib import Path

import usbhost
from e2lite import ROOT, Board, Error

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
            raise Error("PCがUSB機器 (cafe:4016) を認識しません。USB0_2のケーブルとジャンパ (J7=2-3, J16=1-2) を確認してください")
        disk = usbhost.wait(lambda: usbhost.disk_of(dev), 15)
        d = usbhost.info(dev)
        check("PCがUSB機器を認識", d["product"] == "RX65N Self Disk" and d["speed"] == "12",
              f"{d['manufacturer']} / {d['product']} / {d['serial']}, {d['speed']}Mbps")
        if not disk:
            raise Error("PCがディスクとして認識しません")
        size = usbhost.wait(lambda: usbhost.disk_bytes(disk), 5)
        check("PCがディスクとして認識", size == DISK_SIZE, f"/dev/{disk}, {size}バイト")
        text = log.read(1)
        check("動作の記録 (G1CUSB0)", text == b"RX65N self-made USB RAM disk (no RTOS)\r\nUSB: mounted\r\n", repr(text))

        test_files(b, disk)
        text = log.read(0.5)
        check("検証中の切断なし", text == b"" and usbhost.info(dev)["devnum"] == d["devnum"], repr(text))
        big = test_unplug(b, log, disk)
        test_eject(b, log, big)


DISK_ADDR, DISK_SIZE = 0x800000, 384 << 10


def write_file(path, data):
    """PCの中にためず、基板に届くまで待つ"""
    with open(path, "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())


def test_files(b, disk):
    top = usbhost.mount(disk)
    names = sorted(p.name for p in top.iterdir())
    check("最初の中身", names == ["README.TXT"] and (top / "README.TXT").read_bytes().startswith(b"RX65N RAM disk\r\n"),
          f"{top}: {names}")

    # 0、1ブロック (512) の境目、1回の転送 (4096) の境目
    files = {f"f{n}.bin": os.urandom(n) for n in (0, 1, 511, 512, 513, 4095, 4096, 4097, 50000)}
    files["日本語の長い名前のファイル.txt"] = "こんにちは\n".encode()
    for name, data in files.items():
        write_file(top / name, data)
    top = remount(disk)
    bad = [n for n, data in files.items() if (top / n).read_bytes() != data]
    check(f"{len(files)}個のファイルを書き、マウントし直して読む", not bad, f"不一致={bad}")

    os.rename(top / "f513.bin", top / "renamed.bin")
    (top / "folder").mkdir()
    write_file(top / "folder/inside.bin", files["f4097.bin"])
    top = remount(disk)
    check("名前の変更とフォルダ", (top / "renamed.bin").read_bytes() == files["f513.bin"] and not (top / "f513.bin").exists()
          and (top / "folder/inside.bin").read_bytes() == files["f4097.bin"], "正常")

    for name in [*files, "renamed.bin", "folder/inside.bin"]:
        (top / name).unlink(missing_ok=True)
    (top / "folder").rmdir()
    top = remount(disk)
    check("すべて削除", [p.name for p in top.iterdir()] == ["README.TXT"], "README.TXTだけが残る")


def remount(disk):
    usbhost.unmount(disk)
    return usbhost.mount(disk)


def led(b, port, bit):
    b.halt()
    lit = not b.value(f"*(unsigned char *){port:#x}") >> bit & 1
    b.run()
    return lit


def test_unplug(b, log, disk):
    """空きのほぼ全部を使うファイルを書き、USBの切断をはさんで読む"""
    top = usbhost.mount_point(disk)
    v = os.statvfs(top)
    data = os.urandom(v.f_bavail * v.f_frsize)
    t0 = time.monotonic()
    write_file(top / "big.bin", data)
    sec = time.monotonic() - t0
    check("空きを使い切る書き込み", os.statvfs(top).f_bavail == 0, f"{len(data)}バイト、{len(data) / sec / 1000:.0f}kB/s")
    # 書いている最中に端子を読む。終わってから読むと、デバッガの操作の間に消えてしまう
    writer = threading.Thread(target=lambda: [write_file(top / "big.bin", data) for _ in range(3)])
    writer.start()
    time.sleep(0.5)
    lit = [led(b, 0x8C050, 6) for _ in range(3)]
    busy = writer.is_alive()
    writer.join()
    check("LED2 (書き込み中)", busy and all(lit), f"3回読んで{sum(lit)}回点灯")
    time.sleep(0.5)
    check("LED2 (終わった後)", not led(b, 0x8C050, 6), "消灯")
    try:
        write_file(top / "over.bin", b"x")
        full = False
    except OSError as e:
        full = e.errno == errno.ENOSPC
    (top / "over.bin").unlink(missing_ok=True)
    check("いっぱいのときの書き込み", full, "PCが「空きなし」と判断")
    usbhost.unmount(disk)

    log.read(0.2)
    vbus(b, False)
    gone = usbhost.wait(lambda: not usbhost.find(), 5)
    text = log.read(0.5)
    lit = led(b, 0x8C050, 7)
    check("VBUS消失", gone and text == b"USB: unmounted\r\n" and not lit,
          f"PCから{'消えた' if gone else '消えない'}、記録={text!r}、LED1={'点灯' if lit else '消灯'}")
    vbus(b, True)
    top = usbhost.mount(reconnected_disk())
    text = log.read(0.5)
    t0 = time.monotonic()
    got = (top / "big.bin").read_bytes()
    sec = time.monotonic() - t0
    check("再接続後の読み出し", got == data and text == b"USB: mounted\r\n" and led(b, 0x8C050, 7),
          f"{len(got)}バイト、{len(got) / sec / 1000:.0f}kB/s、内容{'一致' if got == data else '不一致'}")
    return data


def press_sw1(b):
    """SW1の端子 (P03) をマイコン自身が0.1秒間Lowにする。スイッチを押すのと同じ電圧になる"""
    for pdr in (0x08, 0):
        b.halt()
        b.cmd("set var *(unsigned char *)0x8C020 = 0")                          # PORT0.PODR
        b.cmd(f"set var *(unsigned char *)0x8C000 = {pdr}")                     # PORT0.PDR
        b.run()
        time.sleep(0.1)


def vbus(b, on):
    """P16をVBUS検出から一時的に切り離し、ケーブルを抜いたときと同じVBUSの消失を起こす"""
    b.halt()
    b.cmd(f"set var *(unsigned char *)0x8C061 = {0x40 if on else 0}")          # PORT1.PMR
    b.run()


def reconnected_disk():
    dev = usbhost.wait(usbhost.find, 10)
    disk = dev and usbhost.wait(lambda: usbhost.disk_of(dev), 15)
    if not disk or not usbhost.wait(lambda: usbhost.disk_bytes(disk), 5):
        raise Error("VBUSを戻しても、PCが再び認識しません")
    return disk


def test_eject(b, log, data):
    disk = usbhost.disk_of(usbhost.find())
    usbhost.unmount(disk)
    usbhost.eject(disk)
    text = log.read(1)
    size = usbhost.wait(lambda: usbhost.disk_bytes(disk) == 0, 5)
    lit = led(b, 0x8C050, 7)
    check("PCで取り出し", text == b"DISK: ejected\r\n" and size and not lit and usbhost.find(),
          f"記録={text!r}、LED1={'点灯' if lit else '消灯'}")

    # 取り出した後にSW1を押すと、USBをつなぎ直さなくても、また使える
    num = usbhost.info(usbhost.find())["devnum"]
    for i in (1, 2):
        t0 = time.monotonic()
        press_sw1(b)
        back = usbhost.wait(lambda: usbhost.disk_bytes(disk) == DISK_SIZE, 10)
        sec = time.monotonic() - t0
        if not back:
            raise Error("SW1を押しても、PCがディスクを認識しません")
        top = usbhost.mount(disk)
        text = log.read(0.5)
        lit = led(b, 0x8C050, 7)
        same = (top / "big.bin").read_bytes() == data and usbhost.info(usbhost.find())["devnum"] == num
        check(f"SW1で入れ直し{i}回目", same and lit and text == b"DISK: loaded\r\n",
              f"{sec:.1f}秒でPCが認識、ファイルあり、記録={text!r}、LED1={'点灯' if lit else '消灯'}")
        if i == 1:
            press_sw1(b)
            text = log.read(1)
            check("使用中にSW1を押す", text == b"" and usbhost.mount_point(disk), "何も起きない")
        usbhost.unmount(disk)
        usbhost.eject(disk)
        text = log.read(1)
        check(f"再び取り出し{i}回目", text == b"DISK: ejected\r\n" and not led(b, 0x8C050, 7), f"記録={text!r}")

    # 取り出した後に挿し直しても、また使える
    vbus(b, False)
    usbhost.wait(lambda: not usbhost.find(), 5)
    vbus(b, True)
    top = usbhost.mount(reconnected_disk())
    lit = led(b, 0x8C050, 7)
    check("取り出した後の再接続", lit and (top / "big.bin").read_bytes() == data, f"ファイルあり、LED1={'点灯' if lit else '消灯'}")
    usbhost.unmount(usbhost.disk_of(usbhost.find()))

    # 基板のRAMを直接読み、PCとは別の経路で中身を確かめる
    b.halt()
    image = ROOT / "build/disk.img"
    b.cmd(f"dump binary memory {image} {DISK_ADDR:#x} {DISK_ADDR + DISK_SIZE:#x}", 60)
    b.run()
    raw = Path(image).read_bytes()
    check("基板のRAMの中身", data in raw, "PCが書いたファイルと一致")
    fsck = subprocess.run(["fsck.vfat", "-n", str(image)], capture_output=True, text=True)
    check("ディスクの構造 (fsck.vfat)", fsck.returncode == 0, fsck.stdout.strip().splitlines()[-1])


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
