#!/usr/bin/env python3
"""usage: hw.py flash|run|test GDB ELF

flash: 書き込むだけ / run: 書き込み、Ctrl+Cまで動かし続ける / test: 書き込み後、実機の動作を検証する

デバッガを切断すると、E2 Liteがつながっている間マイコンは停止したままになる。
"""
import re
import signal
import sys
import time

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
    b.run()
    time.sleep(0.5)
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
