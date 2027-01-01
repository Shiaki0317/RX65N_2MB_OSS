#!/usr/bin/env bash
# GDB内蔵シミュレータで動かし、LEDとシリアルの動きを記録する。usage: GDB=... OBJDUMP=... sim.sh show|test|accept ELF
set -euo pipefail
cd "$(dirname "$0")/.."
log=build/sim.log
trace=build/sim.trace
fail() { echo "NG: $*" >&2; exit 1; }

# タスク切り替え要求 (SWINTR=0x872E0への書き込み) の番地を集め、ブレークポイントにする
"$OBJDUMP" -d "$2" | awk '/#0x872e0, r10/ { f = 1; next }
    f && /mov\.b.*#1, \[r10\]/ { sub(":", "", $1); printf "break *0x%s\ncommands\n silent\nend\n", $1 } { f = 0 }' >build/sim_yield.gdb
[ "$(grep -c ^break build/sim_yield.gdb)" = "$("$OBJDUMP" -d "$2" | grep -c '#0x872e0')" ] ||
    fail "SWINTRへの書き込み箇所を特定できません"

rc=0
timeout -k 2 20 "$GDB" -nx -batch -x tests/sim.gdb "$2" >"$log" 2>&1 </dev/null || rc=$?
grep -a '^\[ *[0-9]*ms\]' "$log" >"$trace" || true
case $rc in
0) ;;
124 | 137) fail "時間内に終わりません。待ちのないループを持つタスクがないか確認してください" ;;
*) tail -5 "$log" >&2; fail "GDBが異常終了しました ($log)" ;;
esac
grep -q '^SIM_END' "$log" || { grep -a '^FAULT' "$log" >&2 || true; fail "途中で停止しました ($log)"; }

case $1 in
show) cat "$trace" ;;
accept) cp "$trace" tests/sim.expected; echo "tests/sim.expectedを更新しました" ;;
test)
    diff tests/sim.expected "$trace" || fail "期待値と異なります (意図した変更なら make sim-accept)"
    echo "OK: シミュレータの動きは期待値と同じです"
    ;;
esac
