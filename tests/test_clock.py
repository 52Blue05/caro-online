"""Chạy từ thư mục dự án: python3 tests/test_clock.py. Không chạm vào caro.db."""
from contextlib import ExitStack, closing, contextmanager
from pathlib import Path
import socket
import sqlite3
import subprocess
import tempfile
import time

from g5.client import G5TestClient


@contextmanager
def local_server(seconds):
    with tempfile.TemporaryDirectory() as folder:
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        db = Path(folder) / "test.db"
        server = Path("bin/caro_server").resolve()
        with subprocess.Popen([server, "-h", "127.0.0.1", "-p", str(port),
                               "-d", db, "--time", str(seconds)], cwd=folder,
                              stdout=subprocess.DEVNULL) as proc:
            try:
                for _ in range(120):
                    assert proc.poll() is None, "server exited"
                    try:
                        with socket.create_connection(("127.0.0.1", port), .1):
                            break
                    except OSError:
                        time.sleep(.025)
                else:
                    raise RuntimeError("server startup timeout")
                yield port, db
            finally:
                proc.terminate()


def start(x, o):
    assert x.challenge(o.username)[0]
    invitation = o.wait_for_challenge_req()
    assert invitation
    o.respond_challenge(invitation[0], True)
    game_id = x.wait_for_game_start()[0]
    assert o.wait_for_game_start()[0] == game_id
    for client in (x, o):
        assert client.wait_for_msg("CLOCK") == ["CLOCK", str(game_id), "2000", "2000", "X"]
    return game_id


def verify(x, o, db):
    for bot, name in [(x, "nam"), (o, "hung")]:
        bot.connect()
        assert bot.register(name, "Pass123!")[0]
        assert bot.login(name, "Pass123!")[0]

    gid = start(x, o)
    time.sleep(.45)
    # Khóa ghi SQLite lâu hơn một lượt xử lý bình thường. Cả hai bên phải
    # thấy cùng mốc dừng; phần chờ ghi không bị trừ vào bất kỳ quỹ nào.
    with sqlite3.connect(db) as lock:
        lock.execute("BEGIN IMMEDIATE")
        x.send_raw(f"MOVE\t{gid}\t1\t7\t7")
        paused = x.wait_for_msg("CLOCK", predicate=lambda m: m[4] == "-")
        assert paused and paused == o.wait_for_msg("CLOCK")
        assert paused[3] == "2000"
        time.sleep(.4)
    assert x.wait_for_msg("MOVE_ACK")
    assert o.wait_for_move_broadcast(gid, 1)
    after_x = x.wait_for_msg("CLOCK", predicate=lambda m: m[4] == "O")
    assert after_x and after_x[2:4] == paused[2:4], after_x
    assert 0 < int(after_x[2]) <= 1650, after_x
    time.sleep(.3)
    assert o.send_move(gid, 2, 7, 8)[0]
    assert x.wait_for_move_broadcast(gid, 2)
    after_o = x.wait_for_msg("CLOCK", predicate=lambda m: m[4] == "X")
    assert after_o and after_o[2] == after_x[2] and 0 < int(after_o[3]) < 1900, after_o
    # Nước vào ô đã đánh không được đổi lượt hoặc làm mới đồng hồ.
    assert not x.send_move(gid, 3, 7, 7)[0]
    for bot in (x, o):
        assert bot.wait_for_game_over(gid, timeout=3)[2:] == ["WIN", "hung", "TIMEOUT"]
    assert not x.send_move(gid, 3, 8, 8)[0]

    # Chơi lại: cả hai nhận đủ quỹ mới; lần này O để hết giờ.
    gid2 = start(x, o)
    assert x.send_move(gid2, 1, 0, 0)[0]
    for bot in (x, o):
        assert bot.wait_for_game_over(gid2, timeout=4)[2:] == ["WIN", "nam", "TIMEOUT"]
    with sqlite3.connect(db) as conn:
        rows = conn.execute("SELECT status, reason, winner_id FROM games ORDER BY id").fetchall()
        assert rows == [("FINISHED", "TIMEOUT", o.user_id), ("FINISHED", "TIMEOUT", x.user_id)], rows
        assert conn.execute("SELECT COUNT(*) FROM moves").fetchone()[0] == 3
        assert conn.execute("SELECT points,wins,losses FROM users").fetchall() == [(3,1,1)] * 2
    print("PASS: both clocks, SQLite lock pause, rematch, invalid and late moves, TIMEOUT, SQLite scores")


def disconnect_before_timeout():
    """O rời ván khi X đang đi. Quỹ 2 giây phải dừng trong 3 giây chờ ngắt kết nối."""
    with local_server(2) as (port, db), ExitStack() as stack:
        x, o = [stack.enter_context(closing(G5TestClient("127.0.0.1", port))) for _ in range(2)]
        for client, name in [(x, "stay"), (o, "leave")]:
            client.connect()
            assert client.register(name, "Pass123!")[0]
            assert client.login(name, "Pass123!")[0]
        gid = start(x, o)
        o.close()
        paused = x.wait_for_msg("CLOCK", timeout=1)
        assert paused and paused[1] == str(gid) and paused[4] == "-" and int(paused[2]) > 0, paused
        result = x.wait_for_game_over(gid, timeout=5)
        assert result and result[2:] == ["DISCONNECT", "stay", "DISCONNECT"], result
        with sqlite3.connect(db) as conn:
            assert conn.execute("SELECT winner_id, reason FROM games").fetchall() == [(x.user_id, "DISCONNECT")]
            assert conn.execute("SELECT SUM(points) FROM users").fetchone() == (3,)
    print("PASS: 2s clock suspended through 3s disconnect window, survivor wins once")


def concurrent_timeouts():
    """10 bàn: 5 bàn X không đi, 5 bàn X đi một nước rồi O để hết giờ."""
    with local_server(2) as (port, db), ExitStack() as stack:
        clients = []
        for i in range(20):
            bot = stack.enter_context(closing(G5TestClient("127.0.0.1", port)))
            bot.connect()
            name = f"clock{i:02d}"
            assert bot.register(name, "Pass123!")[0]
            assert bot.login(name, "Pass123!")[0]
            clients.append(bot)

        games = [(start(x, o), x, o) for x, o in zip(clients[::2], clients[1::2])]
        expected = {}
        for i, (gid, x, o) in enumerate(games):
            if i % 2:
                assert x.send_move(gid, 1, i, 7)[0]
                assert o.wait_for_move_broadcast(gid, 1)
            expected[gid] = x if i % 2 else o
        with sqlite3.connect(db) as conn:
            assert conn.execute("SELECT COUNT(*) FROM games WHERE status='ONGOING'").fetchone()[0] == 10
            for gid, x, o in games:
                for player in (x, o):
                    result = player.wait_for_msg("GAME_OVER", timeout=4)
                    assert result == ["GAME_OVER", str(gid), "WIN", expected[gid].username, "TIMEOUT"], result
            rows = conn.execute("SELECT id, winner_id FROM games WHERE reason='TIMEOUT'").fetchall()
            assert dict(rows) == {gid: winner.user_id for gid, winner in expected.items()}
            assert conn.execute("SELECT SUM(points),SUM(wins),SUM(losses) FROM users").fetchone() == (30,10,10)
    print("PASS: 20 clients, 10 simultaneous timeouts, 5 X wins, 5 O wins, 30 points")


if __name__ == "__main__":
    with local_server(2) as (port, db):
        x, o = [G5TestClient("127.0.0.1", port) for _ in range(2)]
        try:
            verify(x, o, db)
        finally:
            x.close()
            o.close()
    concurrent_timeouts()
    disconnect_before_timeout()
