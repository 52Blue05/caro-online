"""Kiểm thử giao diện chuột bằng hai pseudo-terminal (Linux/WSL, không cần thư viện ngoài)."""
import fcntl
import os
import pty
import re
import select
import sqlite3
import struct
import subprocess
import termios
import time
from threading import Thread
from contextlib import ExitStack, closing

from test_clock import local_server


class Terminal:
    def __init__(self, port, cols=80):
        self.fd, self.slave = pty.openpty()
        self.original = termios.tcgetattr(self.slave)
        self.resize(cols)
        env = dict(os.environ, TERM="xterm-256color")
        self.client = subprocess.Popen(["./bin/caro_client", "-p", str(port)],
                                       stdin=self.slave, stdout=self.slave,
                                       stderr=self.slave, env=env)
        self.raw = b""
        self.screen = ""
        self.reader = Thread(target=self.drain, daemon=True)
        self.reader.start()

    def drain(self):
        # Mô phỏng hai cửa sổ đang mở: không để bộ đệm PTY của bên kia đầy.
        while self.client.poll() is None:
            if select.select([self.fd], [], [], .05)[0]:
                self.raw += os.read(self.fd, 65536)

    def resize(self, cols):
        self.cols = cols
        self.left = (cols - (76 if cols >= 78 else 52)) // 2
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, cols, 0, 0))

    def read(self):
        time.sleep(.02)
        # Đọc tọa độ con trỏ ANSI; bỏ mã màu, giữ nguyên vị trí ký tự.
        frame = self.raw.rsplit(b" CARO  /  ONLINE ", 1)[-1]
        rows = [[" "] * self.cols for _ in range(24)]
        plain = re.sub(r"\x1b\[[0-9;]*m", "", frame.decode("utf-8", "replace"))
        for match in re.finditer(r"\x1b\[(\d+);(\d+)H([^\x1b]*)", plain):
            y, x = int(match[1]) - 1, int(match[2]) - 1
            if 0 <= y < 24 and 0 <= x < self.cols:
                text = match[3][:self.cols-x]
                rows[y][x:x+len(text)] = text
        self.screen = "\n".join("".join(line) for line in rows)

    def wait(self, *strings, timeout=3):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.read()
            if all(s in self.screen for s in strings):
                return
        raise AssertionError(f"Missing {strings} on screen:\n{self.screen}")

    def click(self, x, y, split=False):
        pos = f"0;{self.left+x};{y}".encode()
        if split:
            os.write(self.fd, b"\033[<")
            time.sleep(.05)
            os.write(self.fd, pos + b"M")
        else:
            os.write(self.fd, b"\033[<" + pos + b"M")
        os.write(self.fd, b"\033[<" + pos + b"m")

    def sign_in(self, name):
        self.wait("Đăng ký")
        assert b"\033[?1006h" in self.raw
        os.write(self.fd, name.encode() + b"\tPass123!")
        self.wait("********")
        assert b"Pass123!" not in self.raw
        x = 21 if self.cols >= 78 else 9
        self.click(x + 19, 15)
        self.wait("Đã tạo tài khoản")
        self.click(x + 3, 15)
        self.wait("Sảnh đấu", "SẴN SÀNG")

    def close(self):
        self.client.terminate()
        try:
            self.client.wait(timeout=3)
        except subprocess.TimeoutExpired:
            self.client.kill()
            self.client.wait()
            raise
        finally:
            self.reader.join(timeout=1)
        assert self.original == termios.tcgetattr(self.slave), "terminal flags not restored"
        os.close(self.fd)
        os.close(self.slave)


def pair(x, o):
    x.wait("hung", "Mời đấu")
    x.click(10, 7)
    o.wait("Nhận lời", "nam")
    o.click(8, 13)
    x.wait("ĐẾN LƯỢT BẠN", "00:04")
    o.wait("CHỜ ĐỐI THỦ", "00:04")


def main():
    with local_server(4) as (port, db), ExitStack() as stack:
        x = stack.enter_context(closing(Terminal(port)))
        o = stack.enter_context(closing(Terminal(port, 60)))
        x.sign_in("nam")
        o.sign_in("hung")
        pair(x, o)
        x.wait("00:03", "00:04")
        x.click(27, 12, split=True)  # H8
        x.wait("CHỜ ĐỐI THỦ", "1 nước")
        o.wait("ĐẾN LƯỢT BẠN", "1 nước")
        o.click(27, 12)
        o.wait("Ô này đã có quân")
        o.resize(80)
        o.wait("NƯỚC VỪA ĐI")
        o.click(27, 13)              # H9
        x.wait("ĐẾN LƯỢT BẠN", "2 nước")
        with sqlite3.connect(db) as conn:
            assert conn.execute("SELECT stone,row,col FROM moves ORDER BY seq").fetchall() == [
                ("X", 7, 7), ("O", 8, 7)]
        x.wait("BẠN THUA", "hết giờ", "00:00", timeout=6)
        o.wait("BẠN THẮNG", "hết giờ", "00:00")
        for term in (x, o):
            term.click(7, 21)
            term.wait("Sảnh đấu")
        pair(x, o)
        os.write(x.fd, b"\033[C\r")  # Phím phải + Enter
        o.wait("1 nước", "ĐẾN LƯỢT BẠN")
        o.click(6, 21)
        x.wait("Đồng ý hòa")
        x.click(10, 21)
        for term in (x, o):
            term.wait("HÒA", "Hai bên đồng ý")
    print("PASS: login, challenge, mouse H8 + H9, resize, clocks, timeout, replay, keyboard, draw, restore")


if __name__ == "__main__":
    main()
