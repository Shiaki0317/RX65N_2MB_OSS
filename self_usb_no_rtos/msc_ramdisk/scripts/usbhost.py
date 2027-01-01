"""PC側からUSB機器 (cafe:4016) の認識とファイルの読み書きを確かめる道具。Linux専用、追加のライブラリは不要。"""
import errno
import os
import re
import select
import subprocess
import termios
import time
import tty
from pathlib import Path

VID, PID = "cafe", "4016"
LOG_VID, LOG_PID = "045b", "8111"      # G1CUSB0 (動作記録用のシリアル)


def _read(path):
    try:
        return path.read_text().strip()
    except OSError:
        return ""


def find(vid=VID, pid=PID):
    """USB機器のsysfsフォルダ。なければNone"""
    for d in Path("/sys/bus/usb/devices").iterdir():
        if _read(d / "idVendor") == vid and _read(d / "idProduct") == pid:
            return d
    return None


def info(dev):
    return {k: _read(dev / k) for k in ("manufacturer", "product", "serial", "speed", "devnum")}


def tty_of(dev):
    for t in dev.glob("*/tty/tty*"):
        node = Path("/dev") / t.name
        if os.access(node, os.R_OK | os.W_OK):
            return node
    return None


def wait(func, timeout):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        got = func()
        if got:
            return got
        time.sleep(0.05)
    return None


def disk_of(dev):
    """dev自身のディスクの名前 (sdcなど)。他のディスクを誤って返さないよう、USB機器のsysfsフォルダの中だけを探す"""
    for d in dev.glob("*:*/host*/target*/*/block/sd*"):
        if (Path("/dev") / d.name).exists():
            return d.name
    return None


def disk_bytes(name):
    return int(_read(Path("/sys/block") / name / "size") or 0) * 512


def mount_point(name):
    for line in Path("/proc/self/mounts").read_text().splitlines():
        node, where = line.split()[:2]
        if node == f"/dev/{name}":
            return Path(re.sub(r"\\(\d{3})", lambda m: chr(int(m[1], 8)), where))
    return None


def _udisks(*args):
    return subprocess.run(["udisksctl", *args, "--no-user-interaction"], capture_output=True, text=True, timeout=30)


def mount(name):
    """マウントして場所を返す。デスクトップの自動マウントが先に行うことがあるため、少し待ってから自分で行う"""
    where = wait(lambda: mount_point(name), 3)
    if not where:
        r = _udisks("mount", "-b", f"/dev/{name}")
        where = wait(lambda: mount_point(name), 2)
        if not where:
            raise OSError(f"マウントできません: {r.stderr.strip()}")
    return where


def unmount(name):
    """書き残しをすべて書いてから外す。PCが覚えている内容もここで捨てられる"""
    for _ in range(20):
        r = _udisks("unmount", "-b", f"/dev/{name}")
        if not mount_point(name):
            return
        time.sleep(0.5)                 # ファイルマネージャーが開いている間は失敗する
    raise OSError(f"マウントを解除できません: {r.stderr.strip()}")


def eject(name):
    """デスクトップの「取り出し」と同じ操作"""
    subprocess.run(["gdbus", "call", "--system", "--dest", "org.freedesktop.UDisks2", "--object-path",
                    drive_path(name), "--method", "org.freedesktop.UDisks2.Drive.Eject", "{}"],
                   check=True, capture_output=True, timeout=30)


def drive_path(name):
    out = subprocess.run(["gdbus", "call", "--system", "--dest", "org.freedesktop.UDisks2", "--object-path",
                          f"/org/freedesktop/UDisks2/block_devices/{name}", "--method",
                          "org.freedesktop.DBus.Properties.Get", "org.freedesktop.UDisks2.Block", "Drive"],
                         check=True, capture_output=True, text=True, timeout=30).stdout
    return re.search(r"'(/org/[^']+)'", out)[1]


class Port:
    """rawモードで開いたシリアルポート"""

    def __init__(self, node, baud=termios.B115200):
        end = time.monotonic() + 20
        while True:
            try:
                self.fd = os.open(node, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
                break
            except OSError as e:        # 接続直後はModemManagerが使っていることがある
                if e.errno != errno.EBUSY or time.monotonic() > end:
                    raise
                time.sleep(0.5)
        tty.setraw(self.fd)
        a = termios.tcgetattr(self.fd)
        a[4] = a[5] = baud
        termios.tcsetattr(self.fd, termios.TCSANOW, a)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        os.close(self.fd)

    def read(self, quiet):
        """quiet秒間なにも届かなくなるまで読む"""
        out = b""
        while select.select([self.fd], [], [], quiet)[0]:
            out += os.read(self.fd, 4096)
        return out
