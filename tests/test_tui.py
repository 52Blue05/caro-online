"""Exercise the compiled ncursesw client through xterm PTYs, not mock UI calls."""
import os
import pty
import select
import signal
import socket
import sqlite3
import subprocess
import tempfile
import termios
import time
from contextlib import ExitStack
from pathlib import Path

import pyte
from test_clock import local_server


ROOT = Path(__file__).resolve().parents[1]


def stop(proc):
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(2)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()


class Terminal:
    def __init__(self, stack, port, name):
        self.name = name
        self.fd, slave = pty.openpty()
        stack.callback(os.close, self.fd)
        self.screen = pyte.Screen(82, 27)
        self.stream = pyte.ByteStream(self.screen)
        self.raw = b""
        termios.tcsetwinsize(slave, (27, 82))
        self.initial = termios.tcgetattr(slave)
        try:
            self.proc = subprocess.Popen(
                [ROOT / "bin/caro_client", "--tui", "-p", str(port)],
                stdin=slave, stdout=slave, stderr=slave,
                env=dict(os.environ, TERM="xterm-256color", LANG="C.UTF-8"))
        finally:
            os.close(slave)
        stack.callback(stop, self.proc)
        self.wait("Đăng ký")
        assert b"1006" in self.raw, "SGR mode not enabled"

    def read(self, seconds=0.04):
        end = time.monotonic() + seconds
        while select.select([self.fd], [], [], max(0, end-time.monotonic()))[0]:
            data = os.read(self.fd, 65536)
            self.raw += data
            self.stream.feed(data)
            if time.monotonic() >= end:
                break

    def wait(self, text, timeout=5):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.read()
            for y, row in enumerate(self.screen.display):
                if text in row:
                    return row.index(text), y
        raise AssertionError(f"{self.name} missing {text!r}\n" + "\n".join(self.screen.display))

    def send(self, data):
        os.write(self.fd, data.encode())

    def click(self, x, y, count=1):
        self.send((f"\x1b[<0;{x+1};{y+1}M\x1b[<0;{x+1};{y+1}m") * count)

    def choose(self, text):
        x, y = self.wait(text)
        self.click(x + len(text)//2, y)

    def resize(self, cols, rows):
        termios.tcsetwinsize(self.fd, (rows, cols))
        self.screen.resize(lines=rows, columns=cols)
        self.proc.send_signal(signal.SIGWINCH)

    def square(self, name, count=1):
        x, y = self.wait("A  B  C")
        self.click(x + (ord(name[0])-65)*3, y + int(name[1:]), count)

    def login(self):
        self.send(self.name + "\tPass123!")
        self.wait("********")
        assert b"Pass123!" not in self.raw
        self.choose("Đăng ký")
        self.wait("Đã tạo")
        self.choose("Đăng nhập")
        self.wait("SẢNH")

    def invite(self, other):
        self.choose(other.name)
        other.wait("LỜI MỜI")
        self.wait("ĐÃ GỬI")

    def play(self, other):
        self.invite(other)
        other.choose("Chấp nhận")
        self.wait("Đến lượt bạn")
        other.wait("Chờ đối thủ")

    def close(self):
        self.proc.terminate()
        assert self.proc.wait(3) == 0
        assert termios.tcgetattr(self.fd) == self.initial, "TTY modes not restored"


def exercise(stack, port, db):
    x = Terminal(stack, port, "demox")
    o = Terminal(stack, port, "demoo")
    x.login()
    o.login()
    print("PASS  masked password, mouse registration and login")
    x.invite(o)
    o.choose("Từ chối")
    x.wait("SẢNH")
    o.wait("SẢNH")
    x.invite(o)
    o.wait("SẢNH", 4)
    x.wait("SẢNH")
    o.invite(x)
    x.choose("Từ chối")
    x.wait("SẢNH")
    o.wait("SẢNH")
    print("PASS  declined + expired invite, recipient can immediately invite back")
    x.play(o)
    o.square("H8")
    o.wait("Chưa đến lượt")
    x.resize(40, 16)
    x.wait("resize to")
    x.click(4, 5)
    x.resize(52, 23)
    x.wait("A  B  C")
    gx, gy = x.wait("A  B  C")
    x.click(gx-2, gy+1)
    x.click(gx, gy)
    x.read(0.15)
    assert db.execute("SELECT count(*) FROM moves").fetchone()[0] == 0
    x.square("H8", count=2)
    o.wait("X H8")
    o.square("H8")
    o.wait("Ô này")
    o.send("\x1bOB\r")
    x.wait("O H9")
    x.square("A1")
    o.wait("X A1")
    o.square("O15")
    x.wait("O O15")
    moves = db.execute("SELECT seq,stone,row,col FROM moves ORDER BY seq").fetchall()
    assert moves == [(1, "X", 7, 7), (2, "O", 8, 7), (3, "X", 0, 0), (4, "O", 14, 14)], moves
    print("PASS  mouse, arrow + Enter, resize, margins, wrong turn, occupied cell, double click", moves)
    print("\n".join(x.screen.display))
    x.choose("Xin hòa")
    o.choose("Từ chối")
    x.wait("từ chối hòa")
    o.choose("Xin hòa")
    x.choose("Đồng ý")
    x.wait("Hòa")
    o.wait("Hòa")
    x.choose("Lịch sử")
    x.wait("demoo")
    x.wait("O15")
    x.choose("Về sảnh")
    x.choose("Xếp hạng")
    x.wait("demoo")
    x.choose("Về sảnh")
    x.wait("SẢNH")
    print("PASS  offer, reject, accept draw + history and ranking")
    x.play(o)
    x.choose("Đầu hàng")
    x.choose("Quay lại")
    x.wait("Xin hòa")
    x.choose("Đầu hàng")
    x.choose("Xác nhận")
    o.wait("Bạn thắng")
    x.wait("Bạn thua")
    print("PASS  resign cancel + confirm")
    x.play(o)
    x.close()
    o.close()
    time.sleep(3.3)
    status = db.execute("SELECT status,outcome,reason,winner_id FROM games WHERE id=3").fetchone()
    assert status == ("INTERRUPTED", "ABORTED", "BOTH_DISCONNECTED", None), status
    stats = db.execute("SELECT points,wins,draws,losses FROM users ORDER BY id").fetchall()
    assert stats == [(1,0,1,1), (4,1,1,0)], stats
    print("PASS  restored tty, double disconnect without score change", status, stats)

    a = Terminal(stack, port, "alice")
    b = Terminal(stack, port, "bob")
    a.login()
    b.login()
    a.invite(b)
    a.close()
    b.wait("Người mời đã thoát")
    b.wait("SẢNH")
    c = Terminal(stack, port, "carol")
    c.login()
    b.play(c)
    start = time.monotonic()
    c.close()
    time.sleep(0.2)
    b.square("A1")
    b.wait("Đối thủ mất kết nối")
    assert db.execute("SELECT COUNT(*) FROM moves WHERE game_id=4").fetchone()[0] == 0
    b.wait("Bạn thắng")
    elapsed = time.monotonic() - start
    assert 2.95 <= elapsed < 5.5, elapsed
    assert db.execute("SELECT points FROM users WHERE username='bob'").fetchone()[0] == 3
    print(f"PASS  inviter exit, frozen board, one disconnect settled after {elapsed:.2f}s (+3)")
    d = Terminal(stack, port, "david")
    d.login()
    b.play(d)
    for i, pos in enumerate(("H8", "H9", "I8", "I9", "J8", "J9", "K8", "K9", "L8")):
        player, other = (b, d) if i % 2 == 0 else (d, b)
        player.square(pos)
        if i < 8:
            other.wait(("X " if i % 2 == 0 else "O ") + pos)
    b.wait("Bạn thắng  •  5 quân liên tiếp")
    d.wait("Bạn thua  •  5 quân liên tiếp")
    assert db.execute("SELECT COUNT(*) FROM moves WHERE game_id=5").fetchone()[0] == 9
    print("PASS  five in a row entirely by mouse, winner and loser agree")
    b.close()
    d.close()


def exercise_clock():
    with local_server(3) as (port, db), ExitStack() as stack:
        x, o = Terminal(stack, port, "timex"), Terminal(stack, port, "timeo")
        x.login()
        o.login()
        x.play(o)
        x.wait("00:03")
        o.wait("00:02")
        x.square("H8")
        o.wait("X H8")
        x.wait("Bạn thắng  •  Hết giờ", timeout=6)
        o.wait("Bạn thua  •  Hết giờ")
        with sqlite3.connect(db) as conn:
            assert conn.execute("SELECT reason FROM games").fetchall() == [("TIMEOUT",)]
        print("PASS  ncursesw countdown, turn change, TIMEOUT on both screens")


def main():
    with ExitStack() as stack:
        path = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        proc = subprocess.Popen(
            [ROOT / "bin/caro_server", "-h", "127.0.0.1", "-p", str(port), "-d", "test.db"],
            cwd=path, env=dict(os.environ, CARO_INVITE_TIMEOUT="2"), stdout=subprocess.DEVNULL)
        stack.callback(stop, proc)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", port), 0.2).close()
                break
            except OSError:
                time.sleep(0.05)
        else:
            raise RuntimeError("Server failed to start")
        db = sqlite3.connect(path / "test.db")
        stack.callback(db.close)
        exercise(stack, port, db)
    exercise_clock()


if __name__ == "__main__":
    main()
