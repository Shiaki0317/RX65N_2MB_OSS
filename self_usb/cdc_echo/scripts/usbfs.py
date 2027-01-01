"""Linuxのusbfsで、ドライバを通さずにUSB機器と直接やり取りする道具。追加のライブラリは不要。"""
import ctypes
import fcntl
import os
import struct


def _ioc(direction, number, size):
    return direction << 30 | size << 16 | ord("U") << 8 | number


CONTROL, BULK, IOCTL = _ioc(3, 0, 24), _ioc(3, 2, 24), _ioc(3, 18, 16)
CLAIM, RELEASE, CLEAR_HALT = _ioc(2, 15, 4), _ioc(2, 16, 4), _ioc(2, 21, 4)
RESET, DISCONNECT, CONNECT = _ioc(0, 20, 0), _ioc(0, 22, 0), _ioc(0, 23, 0)


def node_of(dev):
    return "/dev/bus/usb/%03d/%03d" % tuple(int((dev / k).read_text()) for k in ("busnum", "devnum"))


class Device:
    """標準のドライバ (cdc_acm) を外して占有する。終わると元に戻す"""

    def __init__(self, dev, interfaces=(0, 1)):
        self.fd = os.open(node_of(dev), os.O_RDWR)
        self.interfaces = interfaces

    def __enter__(self):
        for i in self.interfaces:
            try:
                self._driver(i, DISCONNECT)
            except OSError:             # もう1つのインターフェースと一緒に、すでに外れている
                pass
        for i in self.interfaces:
            fcntl.ioctl(self.fd, CLAIM, struct.pack("I", i))
        return self

    def __exit__(self, *_):
        try:
            for i in self.interfaces:
                fcntl.ioctl(self.fd, RELEASE, struct.pack("I", i))
            self._driver(self.interfaces[0], CONNECT)
        finally:
            os.close(self.fd)

    def _driver(self, interface, code):
        fcntl.ioctl(self.fd, IOCTL, struct.pack("iiP", interface, code, 0))

    def control(self, kind, request, value, index, length=0, timeout=1000):
        buf = ctypes.create_string_buffer(max(length, 1))
        # bytearrayで渡すと、ioctlの戻り値 (転送した長さ) が返る
        n = fcntl.ioctl(self.fd, CONTROL, bytearray(struct.pack("BBHHHIP", kind, request, value, index, length,
                                                                timeout, ctypes.addressof(buf))))
        return buf.raw[:n]

    def _bulk(self, ep, buf, length, timeout):
        return fcntl.ioctl(self.fd, BULK, bytearray(struct.pack("IIIP", ep, length, timeout, ctypes.addressof(buf))))

    def write(self, ep, data, timeout=1000):
        return self._bulk(ep, ctypes.create_string_buffer(data, max(len(data), 1)), len(data), timeout)

    def read(self, ep, length, timeout=1000):
        buf = ctypes.create_string_buffer(length)
        n = self._bulk(ep, buf, length, timeout)
        return buf.raw[:n]

    def clear_halt(self, ep):
        """PCと機器の両方で、停止を解き、パケットの順番を最初に戻す"""
        fcntl.ioctl(self.fd, CLEAR_HALT, struct.pack("I", ep))

    def reset(self):
        fcntl.ioctl(self.fd, RESET, 0)
