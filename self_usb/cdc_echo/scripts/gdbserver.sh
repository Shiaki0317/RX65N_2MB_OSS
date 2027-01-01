#!/usr/bin/env bash
# E2 Lite <-> RX65N-2MB のGDBサーバーを起動する (GDBポート61234)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
dir=$root/tools/rx-debug

[ -x "$dir/e2-server-gdb" ] || { echo "先に make debugger を実行してください" >&2; exit 1; }
sys=$(grep -lx 82a0 /sys/bus/usb/devices/*/idProduct 2>/dev/null | head -1 || true)
[ -n "$sys" ] || { echo "E2 Lite (045b:82a0) がUSBに見つかりません" >&2; exit 1; }
sys=$(dirname "$sys")
node=$(printf '/dev/bus/usb/%03d/%03d' "$(cat "$sys/busnum")" "$(cat "$sys/devnum")")
[ -w "$node" ] || {
    echo "E2 Lite ($node) に書き込み権限がありません。次を一度だけ実行してください:" >&2
    echo "  sudo $root/scripts/install_udev.sh" >&2
    exit 1
}

# 前回のサーバーが強制終了されるとE2 Liteの排他ロックが残り、接続できなくなる。誰も使っていなければ消す
if ! pgrep -x e2-server-gdb >/dev/null; then
    for lock in /dev/shm/sem.CommuniDLL_USB_SemaphoreE2L*; do
        [ -O "$lock" ] && ! fuser -s "$lock" 2>/dev/null && rm -f -- "$lock"
    done
fi

cd "$dir"
# -w 0: E2 Liteから基板へ給電しない (基板は専用電源で動かす)
# 引数はルネサス公式VS Code拡張のE2 Lite用既定値に、基板固有の値 (24MHz, JTAG) を当てはめたもの
exec ./e2-server-gdb -g E2LITE -t R5F565NE -p 61234 \
    -uConnectionTimeout= 30 -uClockSrcHoco= 0 -uInputClock= 24.0 -uPTimerClock= 120000000 \
    -uAllowClockSourceInternal= 1 -uUseFine= 0 -uJTagClockFreq= 6.00 \
    -w "${EMU_POWER:-0}" -z 0 -uHotPlug= 0 -uRegisterSetting= 0 -uModePin= 0 \
    -uChangeStartupBank= 0 -uStartupBank= 0 -uDebugMode= 0 -uExecuteProgram= 0 \
    -uIdCode= FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -uresetOnReload= 1 -n 0 \
    -uWorkRamAddress= 1000 -uverifyOnWritingMemory= 0 \
    -uProgReWriteIRom= 0 -uProgReWriteDFlash= 0 \
    -uhookWorkRamAddr= 0x3fdd0 -uhookWorkRamSize= 0x230 -uOSRestriction= 0 \
    "-uCore=" "SINGLE_CORE|enabled|1|main" -uSyncMode= async -uFirstGDB= main \
    --english --gdbVersion= 16.2
