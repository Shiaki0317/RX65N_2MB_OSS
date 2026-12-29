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

    b.cmd("tbreak board_uart_puts")
    b.run()
    stop = b.wait_stop()
    check("最初のタスク切り替え後、メッセージ送信タスクに到達", 'func="board_uart_puts"' in stop, "board_uart_puts")
    equal(".dataの転送", "g_boot_magic", 0x52583635)
    equal("SCKCR", "*(unsigned int *)0x80020", 0x21C21222)
    equal("SCKCR3 (PLL選択)", "*(unsigned short *)0x80026", 0x0400)
    equal("ROMWT", "*(unsigned char *)0x8101C", 2)

    # CMT0割り込みで進むRTOSのティックを、PCの実時間と比べる
    b.run()
    time.sleep(0.5)
    b.halt()
    ms0, step0 = b.value("xTickCount"), b.value("g_demo.step")
    t0 = time.monotonic()
    b.run()
    time.sleep(5)
    b.halt()
    wall = (time.monotonic() - t0) * 1000
    ms, steps = b.value("xTickCount") - ms0, b.value("g_demo.step") - step0
    check("RTOSの1msティック", abs(ms - wall) < 0.05 * wall, f"実時間{wall:.0f}msに対して{ms}ms")
    want = ms / b.value("g_demo.period_ms")
    check("LEDパターンの進行", abs(steps - want) <= 1, f"{steps}ステップ")

    # メッセージ送信タスクは削除済みで、残りはdemoとアイドルの2つ
    equal("タスク数", "uxCurrentNumberOfTasks", 2)
    for task in ("demo", "message"):
        # 未使用のスタックには0xa5が残っている
        free = 0
        while free < 256 and b.value(f"s_{task}_stack[{free}]") == 0xA5A5A5A5:
            free += 1
        check(f"スタックの残り ({task})", free >= 64, f"{free * 4} / 1024バイト")

    # LED端子の実レベルを読み戻す (Lowで点灯)
    seen = []
    for _ in range(8):
        b.run()
        time.sleep(0.2)
        b.halt()
        p7, pg = b.value("*(unsigned char *)0x8C047"), b.value("*(unsigned char *)0x8C050")
        pins = (~p7 >> 3 & 1) | (~pg >> 7 & 1) << 1 | (~pg >> 6 & 1) << 2 | (~pg >> 5 & 1) << 3
        seen.append(pins)
    check("LED0-3の端子が順に1つずつ点灯", set(seen) == {1, 2, 4, 8}, " ".join(f"{s:04b}" for s in seen))
    equal("異常検出 (アサート、スタックあふれ)", "(unsigned int)g_fault_what", 0)
    sw = b.value("*(unsigned char *)0x8C040") & 0xA8
    print(f"参考: スイッチ入力 P03/P05/P07 = {sw:#04x} (0xa8なら3つとも未押下)")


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
