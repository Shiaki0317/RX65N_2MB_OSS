#!/usr/bin/env bash
# GDB内蔵シミュレータでの検証。usage: GDB=... OBJDUMP=... sim_test.sh ELF
set -euo pipefail
cd "$(dirname "$0")/.."
log=build/sim.log
fail() { echo "NG: $* ($log)" >&2; exit 1; }

# タスク切り替え要求 (SWINTR=0x872E0への書き込み) の番地を集め、ブレークポイントにする
"$OBJDUMP" -d "$1" | awk '/#0x872e0, r10/ { f = 1; next }
    f && /mov\.b.*#1, \[r10\]/ { sub(":", "", $1); printf "break *0x%s\ncommands\n silent\nend\n", $1 } { f = 0 }' >build/sim_yield.gdb
[ "$(grep -c ^break build/sim_yield.gdb)" = "$("$OBJDUMP" -d "$1" | grep -c '#0x872e0')" ] ||
    fail "SWINTRへの書き込み箇所を特定できません"

timeout -k 2 40 "$GDB" -nx -batch -x tests/sim.gdb "$1" >"$log" 2>&1 </dev/null || fail "GDBが異常終了しました"
grep -q '^RSK+ RX65N-2MB demo' "$log" || fail "UARTの起動メッセージがありません"
diff tests/sim.expected <(sed -n 's/^CHECK //p' "$log") || fail "期待値と異なります"
echo "OK: シミュレータ検証 $(wc -l < tests/sim.expected)項目 + UART出力"
