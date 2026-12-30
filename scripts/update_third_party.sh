#!/usr/bin/env bash
# FreeRTOSとTinyUSBの版を調べ、入れ替える。使い方は demo/doc/01_環境構築手順.md の7章
set -euo pipefail
export LC_ALL=C   # ファイル名の並びをPCの設定に左右されないようにする

ROOT=$(cd "$(dirname "$0")/.." && pwd)
FREERTOS_URL=https://github.com/FreeRTOS/FreeRTOS-Kernel.git
TINYUSB_URL=https://github.com/hathach/tinyusb.git
TINYUSB_DIR=usb/third_party/tinyusb
FREERTOS_PORT=portable/GCC/RX600v2

usage() {
    cat >&2 <<'USAGE'
使い方:
  scripts/update_third_party.sh show              今の版と、公開されている最新の版を表示
  scripts/update_third_party.sh freertos latest   全プロジェクトのFreeRTOSを最新の正式版に入れ替え
  scripts/update_third_party.sh tinyusb latest    TinyUSBを最新版に入れ替え
                                                  (正式版が今の版より古い間は、開発版の先頭を使う)
  scripts/update_third_party.sh check             全プロジェクトを作り直し、シミュレータで検証
latestの代わりに、版 (タグ、または40桁のコミット番号) も指定できる
USAGE
    exit 2
}

die() { printf 'エラー: %s\n' "$*" >&2; exit 1; }

# カーネルを持つフォルダ (rtos, template, usb/*) の一覧
kernel_dirs() {
    (cd "$ROOT" && ls -d ./*/third_party/FreeRTOS-Kernel ./usb/*/third_party/FreeRTOS-Kernel | sed 's|^\./||')
}

# 検証するフォルダの一覧。usb_no_rtosはカーネルを持たないが、TinyUSBを共有している
project_dirs() {
    kernel_dirs | sed 's|/third_party/FreeRTOS-Kernel$||'
    (cd "$ROOT" && ls -d usb_no_rtos/*/Makefile | sed 's|/Makefile$||')
}

latest_tag() {  # $1: URL  $2: タグの形
    git ls-remote --tags --refs "$1" | sed 's|.*refs/tags/||' | grep -E "$2" | sort -V | tail -n 1
}

# 入れ替える場所に未コミットの変更があれば中止する (上書きで失わないため)
require_clean() {
    [[ -z $(git -C "$ROOT" status --porcelain -- "$@") ]] || die "未コミットの変更があります。先にコミットするか取り消してください: $*"
}

fetch() {  # $1: URL  $2: 版  結果はWORK/srcに入る
    [[ -n ${WORK:-} ]] || WORK=$(mktemp -d)
    trap 'rm -rf "$WORK"' EXIT
    rm -rf "$WORK/src"
    git init -q "$WORK/src"
    git -C "$WORK/src" fetch -q --depth 1 "$1" "$2" || die "$2 を取得できません。版の名前とネットワークを確認してください"
    git -C "$WORK/src" checkout -q FETCH_HEAD
    COMMIT=$(git -C "$WORK/src" rev-parse HEAD)
}

show() {
    local dir
    echo "FreeRTOS"
    while read -r dir; do
        printf '  %-45s %s\n' "$dir" "$(sed -n 's/^#define tskKERNEL_VERSION_NUMBER *"\(.*\)"/\1/p' "$ROOT/$dir/include/task.h")"
    done < <(kernel_dirs)
    printf '  公開されている最新の正式版: %s\n' "$(latest_tag "$FREERTOS_URL" '^V[0-9]+\.[0-9]+\.[0-9]+$')"
    echo "TinyUSB"
    sed 's/^/  /' "$ROOT/$TINYUSB_DIR/VERSION"
    printf '  公開されている最新の正式版: %s\n' "$(latest_tag "$TINYUSB_URL" '^v?[0-9]+\.[0-9]+\.[0-9]+$')"
    printf '  開発版の先頭: %s\n' "$(git ls-remote "$TINYUSB_URL" HEAD | cut -f1)"
}

update_freertos() {
    local dirs dir new ref=$1
    mapfile -t dirs < <(kernel_dirs)
    require_clean "${dirs[@]}"
    if [[ $ref == latest ]]; then
        ref=$(latest_tag "$FREERTOS_URL" '^V[0-9]+\.[0-9]+\.[0-9]+$') || die "最新版を調べられません。ネットワークを確認してください"
    fi
    fetch "$FREERTOS_URL" "$ref"
    # 使うものだけを取り出す: カーネル本体 (croutine.cは除く)、ヘッダー、RXv2用ポート
    new=$WORK/new
    mkdir -p "$new/$FREERTOS_PORT" "$new/include"
    cp "$WORK/src/LICENSE.md" "$WORK"/src/*.c "$new/"
    rm -f "$new/croutine.c"
    cp "$WORK"/src/include/*.h "$WORK/src/include/stdint.readme" "$new/include/"
    cp "$WORK/src/$FREERTOS_PORT"/* "$new/$FREERTOS_PORT/"
    for dir in "${dirs[@]}"; do
        rm -rf "${ROOT:?}/$dir"
        cp -R "$new" "$ROOT/$dir"
        echo "入れ替え: $dir"
    done
    echo "FreeRTOS $ref (コミット $COMMIT)"
}

update_tinyusb() {
    local new current='' date ref=$1
    if [[ -e $ROOT/$TINYUSB_DIR ]]; then
        require_clean "$TINYUSB_DIR"
        current=$(sed -n 's/^date: //p' "$ROOT/$TINYUSB_DIR/VERSION")
    fi
    if [[ $ref == latest ]]; then
        ref=$(latest_tag "$TINYUSB_URL" '^v?[0-9]+\.[0-9]+\.[0-9]+$') || die "最新版を調べられません。ネットワークを確認してください"
        fetch "$TINYUSB_URL" "$ref"
        date=$(git -C "$WORK/src" log -1 --format=%cs)
        if [[ $date < $current ]]; then
            echo "最新の正式版 $ref ($date) は、今の版 ($current) より古いため、開発版の先頭を使います"
            fetch "$TINYUSB_URL" HEAD
            ref=$COMMIT
        fi
    else
        fetch "$TINYUSB_URL" "$ref"
    fi
    date=$(git -C "$WORK/src" log -1 --format=%cs)
    [[ ! $date < $current ]] || echo "注意: 指定した版 ($date) は、今の版 ($current) より古いものです" >&2
    new=$WORK/new
    mkdir -p "$new"
    cp -R "$WORK/src/src" "$WORK/src/LICENSE" "$new/"
    {
        echo "version: $ref"
        echo "commit: $COMMIT"
        echo "date: $date"
        echo "source: $TINYUSB_URL"
    } > "$new/VERSION"
    mkdir -p "$(dirname "$ROOT/$TINYUSB_DIR")"
    rm -rf "${ROOT:?}/$TINYUSB_DIR"
    cp -R "$new" "$ROOT/$TINYUSB_DIR"
    echo "入れ替え: $TINYUSB_DIR (コミット $COMMIT)"
}

# 1つのプロジェクトを作り直して検証する。実機は使わない
check_one() {  # $1: プロジェクト  $2: 記録ファイル
    if { make -C "$ROOT/$1" clean && make -C "$ROOT/$1" all && make -C "$ROOT/$1" test-sim; } >"$2" 2>&1; then
        echo "合格: $1 (警告 $(grep -c 'warning:' "$2" || true)件)"
    else
        echo "失敗: $1 (記録: $2)"
        return 1
    fi
}

check() {
    local logs project pid pids=() failed=0
    logs=$(mktemp -d)
    while read -r project; do
        check_one "$project" "$logs/${project//\//_}.log" &
        pids+=($!)
    done < <(project_dirs)
    for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
    [[ $failed -eq 0 ]] || die "検証に失敗したプロジェクトがあります"
    rm -rf "$logs"
    echo "すべて合格。USBの動作はシミュレータでは分からないため、実機でmake test-hwを行ってください"
}

case "${1:-}" in
    show)     [[ $# -eq 1 ]] || usage; show ;;
    check)    [[ $# -eq 1 ]] || usage; check ;;
    freertos) [[ $# -eq 2 ]] || usage; update_freertos "$2" ;;
    tinyusb)  [[ $# -eq 2 ]] || usage; update_tinyusb "$2" ;;
    *)        usage ;;
esac
