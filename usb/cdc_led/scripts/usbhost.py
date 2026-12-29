"""PC側からUSB機器 (cafe:4001) の認識と送受信を確かめる道具。Linux専用、追加のライブラリは不要。"""
import errno
import os
import select
import termios
import time
import tty
from pathlib import Path

VID, PID = "cafe", "4001"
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

    def exchange(self, data, size, timeout=10):
        """送りながらsizeバイト返るまで読み、返ってきたデータと所要時間を返す"""
        sent, got = 0, bytearray()
        start = last = time.monotonic()
        while len(got) < size and time.monotonic() - last < timeout:
            r, w, _ = select.select([self.fd], [self.fd] if sent < len(data) else [], [], 0.5)
            if r:
                got += os.read(self.fd, 4096)
                last = time.monotonic()
            if w:
                sent += os.write(self.fd, data[sent:sent + 4096])
        used = last - start
        return bytes(got) + self.read(0.1), used       # 余分に返ってきた分も含める
