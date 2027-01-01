#!/bin/sh
# E2 / E2 Lite / E1 を一般ユーザー (plugdevグループとログイン中のユーザー) で使えるようにする
set -e
cat > /etc/udev/rules.d/70-renesas-emulator.rules <<'RULE'
SUBSYSTEM=="usb", ATTR{idVendor}=="045b", MODE="0660", GROUP="plugdev", TAG+="uaccess"
RULE
udevadm control --reload-rules
udevadm trigger --subsystem-match=usb --attr-match=idVendor=045b
echo "udevルールを設定しました"
