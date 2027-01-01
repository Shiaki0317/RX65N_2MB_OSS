#!/usr/bin/env bash
# インストール済みのe2 studioパッケージから、E2 Lite用GDBサーバーをtools/rx-debugへ展開する
set -euo pipefail
cd "$(dirname "$0")/.."
plugins=${E2STUDIO_PLUGINS:-$HOME/.local/share/renesas/e2_studio/eclipse/plugins}
dest=$PWD/tools/rx-debug
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT

for name in debug debug.ffw.linux.x86_64 gdbserver.linux.x86_64; do
    jar=$(find "$plugins" -maxdepth 1 -name "com.renesas.ide.supportfiles.rx.${name}_[0-9]*.jar" | sort -V | tail -1)
    [ -n "$jar" ] || { echo "見つかりません: supportfiles.rx.$name ($plugins)" >&2; exit 1; }
    echo "展開: $(basename "$jar")"
    unzip -q -o "$jar" '*.tar.xz' -d "$tmp/$name"
    mkdir -p "$dest"
    tar xf "$tmp/$name"/*.tar.xz -C "$dest"
done
chmod +x "$dest/e2-server-gdb"
echo "完了: $dest"
