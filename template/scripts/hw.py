#!/usr/bin/env python3
"""usage: hw.py flash|run|test GDB ELF

flash: 書き込むだけ / run: 書き込み、Ctrl+Cまで動かし続ける / test: 書き込み後、実機の動作を検証する

デバッガを切断すると、E2 Liteがつながっている間マイコンは停止したままになる。
"""
import signal
import sys
import time

from e2lite import Board, Error

failed = 0


def check(name, ok, detail):
    global failed
    failed += not ok
    print(f"{'OK' if ok else 'NG'}: {name}: {detail}")


def test(b):
    def equal(name, expr, want):
        got = b.value(expr)
        check(name, got == want, f"{got:#x}")

    equal("リセット後のPC", "(unsigned int)$pc", b.value("(unsigned int)&reset_handler"))

    b.cmd("tbreak app_init")
    b.run()
    stop = b.wait_stop()
    check("基板の初期化を終えてapp_initに到達", 'func="app_init"' in stop, "app_init")
    equal(".dataの転送", "g_boot_magic", 0x52583635)
    equal("SCKCR", "*(unsigned int *)0x80020", 0x21C21222)
    equal("SCKCR3 (PLL選択)", "*(unsigned short *)0x80026", 0x0400)
    equal("ROMWT", "*(unsigned char *)0x8101C", 2)

    # CMT0割り込みで進むRTOSのティックを、PCの実時間と比べる
    b.run()
    time.sleep(0.5)
    b.halt()
    ms0 = b.value("xTickCount")
    t0 = time.monotonic()
    b.run()
    time.sleep(5)
    b.halt()
    wall = (time.monotonic() - t0) * 1000
    ms = b.value("xTickCount") - ms0
    check("RTOSの1msティック", abs(ms - wall) < 0.05 * wall, f"実時間{wall:.0f}msに対して{ms}ms")
    equal("異常検出 (アサート、スタックあふれ)", "(unsigned int)g_fault_what", 0)

    # ここから下はアプリの内容で変わるため、合否には使わず表示だけする
    print(f"参考: タスク数 (IDLEを含む) = {b.value('uxCurrentNumberOfTasks')}")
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
