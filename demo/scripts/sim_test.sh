#!/usr/bin/env bash
# GDB内蔵シミュレータでの検証。usage: GDB=... sim_test.sh ELF
set -euo pipefail
cd "$(dirname "$0")/.."
log=build/sim.log
fail() { echo "NG: $* ($log)" >&2; exit 1; }

timeout -k 2 40 "$GDB" -nx -batch -x tests/sim.gdb "$1" >"$log" 2>&1 </dev/null || fail "GDBが異常終了しました"
grep -q '^RSK+ RX65N-2MB demo' "$log" || fail "UARTの起動メッセージがありません"
diff tests/sim.expected <(sed -n 's/^CHECK //p' "$log") || fail "期待値と異なります"
echo "OK: シミュレータ検証 $(wc -l < tests/sim.expected)項目 + UART出力"
