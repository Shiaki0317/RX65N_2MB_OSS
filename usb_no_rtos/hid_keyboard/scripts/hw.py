#!/usr/bin/env python3
"""usage: hw.py flash|run|test GDB ELF

flash: 書き込むだけ / run: 書き込み、Ctrl+Cまで動かし続ける / test: 書き込み後、実機の動作とPCとのUSB通信 (文字は入力しない)を検証する

デバッガを切断すると、E2 Liteがつながっている間マイコンは停止したままになる。
"""
import re
import signal
import sys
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
            raise Error("PCがUSB機器 (cafe:4002) を認識しません。USB0_2のケーブルとジャンパ (J7=2-3, J16=1-2) を確認してください")
        kbd = usbhost.wait(lambda: usbhost.keyboard_of(dev), 10)
        d = usbhost.info(dev)
        check("PCがUSB機器を認識", d["product"] == "RX65N Keyboard" and d["speed"] == "12",
              f"{d['manufacturer']} / {d['product']} / {d['serial']}, {d['speed']}Mbps")
        check("PCがキーボードとして登録", kbd is not None, kbd)
        text = log.read(1)
        check("動作の記録 (G1CUSB0)", text == b"RX65N USB keyboard\r\nUSB: mounted\r\n", repr(text))
        test_keys(b, log)
        check("検証中の切断なし", usbhost.info(dev)["devnum"] == d["devnum"], f"機器番号{d['devnum']}")
        test_unplug(b, log)
        test_reconnect(b, log)
        press(b, 0)


DOWN, UP = b"KEY: SW1\r\n", b"KEY: up\r\n"
ENTER = b"KEY: SW3\r\n"
BACKSPACE = b"KEY: SW2\r\n"
SW1, SW2, SW3 = 0x08, 0x20, 0x80        # P03, P05, P07


def poke(b, *writes):
    """一瞬だけ止めて書き込む"""
    b.halt()
    for addr, value in writes:
        b.cmd(f"set var *(unsigned char *){addr:#x} = {value}")
    b.run()


def press(b, pins):
    """スイッチの端子をマイコン自身がLowにして、押した状態を作る。スイッチを押すのと同じ電圧になる"""
    poke(b, (0x8C020, 0), (0x8C000, int(pins)))         # PORT0.PODR, PORT0.PDR


def test_keys(b, log):
    """0x01 (エラーを表すコード) はPCが無視するので、開いているウィンドウに文字は入力されない"""
    b.halt()
    codes = [b.value(f"g_keys[{i}]") for i in range(3)]
    b.cmd("set var g_keys = {1, 1, 1}")
    if [b.value(f"g_keys[{i}]") for i in range(3)] != [1, 1, 1]:
        raise Error("検証用のコードに差し替えられません")
    b.run()
    check("本来のキーの番号 (a、BackSpace、Enter)", codes == [0x04, 0x2A, 0x28], " ".join(f"{c:#04x}" for c in codes))

    press(b, SW1)
    text = log.read(1)
    check("SW1を1秒押す", text == DOWN, f"PCが受け取った内容={text!r}")
    press(b, 0)
    text = log.read(0.5)
    check("SW1を離す", text == UP, f"PCが受け取った内容={text!r}")

    for name, pin, down in (("SW2", SW2, BACKSPACE), ("SW3", SW3, ENTER)):
        press(b, pin)
        text = log.read(0.5)
        press(b, 0)
        text += log.read(0.5)
        check(f"{name}を押して離す", text == down + UP, f"PCが受け取った内容={text!r}")

    for pins in (SW1, SW1 | SW3, SW3, 0):
        press(b, pins)
        time.sleep(0.06)
    text = log.read(0.5)
    check("SW1とSW3を重ねて押す", text == DOWN + b"KEY: SW1+SW3\r\n" + ENTER + UP, f"PCが受け取った内容={text!r}")

    press(b, SW1 | SW2 | SW3)
    text = log.read(0.3)
    press(b, 0)
    text += log.read(0.3)
    check("3つ同時に押す", text == b"KEY: SW1+SW2+SW3\r\n" + UP, f"PCが受け取った内容={text!r}")

    press(b, SW2)
    text = log.read(2.5)
    press(b, 0)
    text += log.read(0.3)
    check("2.5秒押し続けても再接続しない", text == BACKSPACE + UP, f"記録={text!r}")

    for _ in range(20):
        press(b, SW1)
        time.sleep(0.06)
        press(b, 0)
        time.sleep(0.06)
    text = log.read(0.5)
    check("SW1を20回押す", text == (DOWN + UP) * 20, f"押した{text.count(DOWN)}回、離した{text.count(UP)}回、順序{'正常' if text == (DOWN + UP) * 20 else '異常'}")


def test_unplug(b, log):
    """P16をVBUS検出から一時的に切り離し、ケーブルを抜いたときと同じVBUSの消失を、SW1を押したまま起こす"""
    press(b, SW1)
    log.read(0.5)
    poke(b, (0x8C061, 0))               # PORT1.PMR
    gone = usbhost.wait(lambda: not usbhost.find(), 5)
    text = log.read(0.5)
    check("押したままVBUS消失", gone and text == b"USB: unmounted\r\n", f"PCから{'消えた' if gone else '消えない'}、記録={text!r}")
    text = log.read(2.5)
    check("ケーブルなしで押し続けても再接続しない", text == b"", f"記録={text!r}")
    poke(b, (0x8C061, 0x40))
    dev = usbhost.wait(usbhost.find, 10)
    kbd = dev and usbhost.wait(lambda: usbhost.keyboard_of(dev), 10)
    text = log.read(1)
    check("押したまま再接続", kbd and text == b"USB: mounted\r\n" + DOWN, f"記録={text!r}")
    press(b, 0)
    text = log.read(0.5)
    check("再接続後に離す", text == UP, f"PCが受け取った内容={text!r}")


def test_reconnect(b, log):
    """USBの故障をデバッガで作り、自動でつなぎ直すことを確かめる"""
    faults = (
        # SYSCFG.DPRPU (プルアップ)。PCに認識されていない間は、スイッチが押されるまで何もしない
        ("PCから見えない", "*(unsigned short *)0xA0000 &= ~0x10", True),
        # TU_EDPT_STATE_BUSY | CLAIMED。送信中のまま終わらない
        ("PCが受け取りに来ない", "_usbd_dev.ep_status[1][1] |= 5", False),
    )
    for name, fault, tap in faults:
        num = usbhost.info(usbhost.find())["devnum"]
        b.halt()
        b.cmd(f"set var {fault}")
        b.run()
        text = b""
        if tap:
            text = log.read(2.5)
            check(f"{name}: スイッチを押すまで何もしない", b"reconnect" not in text, f"記録={text!r}")
        t0 = time.monotonic()
        if tap:
            press(b, SW1)
            time.sleep(0.06)
            press(b, 0)
        while b"USB: mounted" not in text and time.monotonic() - t0 < 8:
            text += log.read(0.1)
        dt = time.monotonic() - t0
        text += log.read(0.5)
        dev = usbhost.find()
        kbd = dev and usbhost.wait(lambda: usbhost.keyboard_of(dev), 5)
        check(f"{name}: PCが再び認識", kbd and usbhost.info(dev)["devnum"] != num and text.count(b"reconnect") == 1
              and text.endswith(b"USB: mounted\r\n"), f"{dt:.1f}秒、記録={text!r}")
        press(b, SW1)
        text = log.read(0.3)
        press(b, 0)
        text += log.read(0.3)
        check(f"{name}: 再接続後のSW1", text == DOWN + UP, f"PCが受け取った内容={text!r}")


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
