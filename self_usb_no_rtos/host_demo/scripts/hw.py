#!/usr/bin/env python3
"""usage: hw.py flash|run|test GDB ELF

flash: 書き込むだけ / run: 書き込み、Ctrl+Cまで動かし続ける / test: 書き込み後、USB0_1につないだ機器の認識を検証する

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
    """USBの検証中は長く止めない。結果は、G1CUSB0に出る表示で判断する"""
    log_dev = usbhost.find()
    log_node = log_dev and usbhost.tty_of(log_dev)
    if not log_node:
        raise Error("G1CUSB0 (045b:8111) のシリアルポートが見つかりません")
    with usbhost.Port(log_node) as log:
        log.read(0.2)
        b.run()
        text = wait_text(log, b"POWER: ", 3) + log.read(0.2)
        if b"J16 is not" in text:
            power = pins(b)
            check("ジャンパの誤りを検出し、5Vを出さない", not power["pdr"], f"記録={text!r}")
            raise Error("J16がデバイス用の位置です。電源を切り、USB0_2を外してから、J7=1-2、J16=2-3に変えてください")
        check("起動の表示", text.startswith(b"RX65N self-made USB host (no RTOS)\r\nPOWER: on\r\n"), repr(text[:40]))
        test_power(b, log, text)


def pins(b):
    """P16 (5Vの出力) とP14 (過電流の知らせ)"""
    b.halt()
    pdr, podr, pidr = (b.value(f"*(unsigned char *){a:#x}") for a in (0x8C001, 0x8C021, 0x8C041))
    b.run()
    return {"pdr": pdr >> 6 & 1, "on": pdr >> 6 & podr >> 6 & pidr >> 6 & 1, "over": not pidr >> 4 & 1}


def wait_text(log, want, timeout):
    text, end = b"", time.monotonic() + timeout
    while want not in text and time.monotonic() < end:
        text += log.read(0.05)
    return text


def wait_device(log, text=b""):
    """機器の認識が終わるまでの表示を返す。USBメモリなら一覧の終わりまで"""
    end = time.monotonic() + 15
    if b"ready" not in text:
        text += wait_text(log, b"ready\r\n", 12)
    # ハブには2台つなげる。認識した直後に一度外れて、つながり直すこともある。応答しない機器を待つ時間 (1秒) より長く待つ
    quiet = 1.8 if b"(hub)" in text else 0.2
    text += log.read(quiet)
    while time.monotonic() < end and text.rfind(b"MEMORY: ready") > max(map(text.rfind, MEMORY_END)):
        text += log.read(quiet)
    return text


BUS_STOPPED = b"USB: bus stopped, restarting\r\n"
MEMORY_END = (b"MEMORY: end", b"MEMORY: read error", b"MEMORY: not", b"MEMORY: block")


def test_power(b, log, text):
    state = pins(b)
    check("USB0_1の5V", state["on"] and not state["over"], f"P16={'High' if state['on'] else 'Low'}、過電流{'あり' if state['over'] else 'なし'}")
    b.halt()
    syscfg = b.value("*(unsigned short *)0xA0000")
    b.run()
    check("USB回路がホストとして動作", syscfg & 0x471 == 0x461, f"SYSCFG={syscfg:#06x}")

    text = wait_device(log, text)
    print("参考: 表示された内容")
    for line in text.decode(errors="replace").splitlines():
        print("   ", line)
    if b"ready" not in text:
        b.halt()
        sts, dvst = b.value("*(unsigned short *)0xA0004"), b.value("*(unsigned short *)0xA0008")
        print(f"参考: SYSSTS0={sts:#06x} DVSTCTR0={dvst:#06x} 線の状態={sts & 3} (0は何もつながっていない)")
        raise Error("機器を認識しません。USB0_1にキーボードかUSBメモリを挿し、ジャンパ (J7=1-2, J16=2-3) を確認してください")
    names = {b"KEYBOARD: ready": "キーボード", b"MEMORY: ready": "USBメモリ"}
    check("機器を認識", True, "、".join(v for k, v in names.items() if k in text))
    if b"(hub)" in text:
        print(f"参考: ハブを経由。認識した後に外れた回数={text.count(b'USB: removed')}")
    first = result_of(text)
    if b"MEMORY: ready" in text:
        check("ファイルの一覧", b"MEMORY: end of list" in text, "最後まで表示" if b"MEMORY: end of list" in text else "、".join(t for t in first if t.startswith("MEMORY: ")))

    # SW1で5Vを入れ直すと、機器を挿し直したのと同じになる
    good = 0
    for _ in range(5):
        press_sw1(b)
        text = wait_text(log, b"POWER: on", 3)
        text = wait_device(log, text[text.find(b"POWER: on"):])
        good += result_of(text) == first
    check("5Vの入れ直し5回", good == 5, f"毎回同じ結果になった回数={good}")

    # 通信の異常でUSB回路がバスを止めたときと同じく、UACTを0にする
    good = 0
    for _ in range(5):
        log.read(0.3)
        b.halt()
        b.cmd("set var *(unsigned short *)0xA0008 = *(unsigned short *)0xA0008 & ~0x10")
        b.run()
        text = wait_text(log, BUS_STOPPED, 2)
        ok = BUS_STOPPED in text
        text = wait_device(log)
        good += ok and result_of(text) == first
    check("バスが止まったら5Vを入れ直して復帰", good == 5, f"5回のうち復帰した回数={good}")

    # 電源スイッチICの知らせ (P14) をマイコン自身がLowにして、過電流と同じ状態を作る。実際の電流は流れない
    log.read(0.3)
    poke(b, 0x8C021, 0x40, 0x8C001, 0x50)   # P14を出力のLowにする。P16は出力のHighのまま
    text = wait_text(log, b"press SW1\r\n", 2) + log.read(0.5)
    b.halt()
    podr = b.value("*(unsigned char *)0x8C021")
    led3 = not b.value("*(unsigned char *)0x8C050") >> 5 & 1
    b.run()
    check("過電流で5Vを止める", b"POWER: overcurrent" in text and not podr & 0x40 and led3, f"記録={text!r}、LED3={'点灯' if led3 else '消灯'}")
    poke(b, 0x8C001, 0x40)
    press_sw1(b)
    text = wait_text(log, b"POWER: on", 3)
    text = wait_device(log, text[text.find(b"POWER: on"):])
    same = result_of(text) == first
    check("SW1で復帰", same, "再び認識" if same else f"記録={text!r}")


def result_of(text):
    """使えるようになった機器の表示。2台あると順番が変わることがあるので、並べ替えて比べる。途中で外れて戻った分は区別しない"""
    lines = [t for t in text.decode(errors="replace").splitlines() if not t.startswith(("POWER", "RX65N"))]
    lost = [t for t in lines if t.startswith("USB: removed ") and
            max(i for i, x in enumerate(lines) if x == t) >
            max((i for i, x in enumerate(lines) if x == t.replace("removed", "found")), default=-1)]
    return sorted({t for t in lines if not t.startswith("USB: removed")} | set(lost))


def poke(b, *pairs):
    b.halt()
    for addr, value in zip(pairs[::2], pairs[1::2]):
        b.cmd(f"set var *(unsigned char *){addr:#x} = {value}")
    b.run()


def press_sw1(b):
    """SW1の端子 (P03) をマイコン自身が0.1秒間Lowにする。スイッチを押すのと同じ電圧になる"""
    for pdr in (0x08, 0):
        poke(b, 0x8C020, 0, 0x8C000, pdr)           # PORT0.PODR, PORT0.PDR
        time.sleep(0.1)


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
