#!/bin/sh
# make test-hw-extの準備。自作USB機器 (cafe:4010, cafe:4011) だけを、一般ユーザーが直接操作でき、
# 使わない間は休止するようにする。/runに置くので、PCを再起動すると元に戻る。usage: sudo scripts/install_udev_test.sh [remove]
set -e
rule=/run/udev/rules.d/70-self-usb-test.rules
if [ "$1" = remove ]; then
    rm -f "$rule"
    udevadm control --reload-rules
    echo "設定を消しました"
    exit 0
fi
mkdir -p /run/udev/rules.d
cat > "$rule" <<'RULE'
ACTION!="remove", SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="cafe", ATTR{idProduct}=="4010|4011", MODE="0660", GROUP="plugdev", TAG+="uaccess", ATTR{power/control}="auto", ATTR{power/autosuspend_delay_ms}="1000"
RULE
udevadm control --reload-rules
echo "設定しました (PCを再起動するか、removeを付けて実行すると消えます)"
