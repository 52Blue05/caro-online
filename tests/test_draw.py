"""Kiểm tra quyền trả lời đề nghị hòa trên hai client, dùng DB tạm."""
from contextlib import ExitStack, closing
import sqlite3

from g4.client import G4TestClient
from test_clock import local_server


def play(x, o):
    assert x.challenge(o.username)[0]
    o.respond_challenge(o.wait_for_challenge_req()[0], True)
    gid = x.wait_for_game_start()[0]
    assert o.wait_for_game_start()[0] == gid
    return gid


def reject(client, gid, description):
    msg = client.wait_for_msg("ERR", ref_id=gid, timeout=2)
    assert msg and msg[2] == "102", (description, msg)
    print("PASS:", description)


def check():
    with local_server(30) as (port, db), ExitStack() as stack:
        x, o = [stack.enter_context(closing(G4TestClient("127.0.0.1", port))) for _ in range(2)]
        conn = stack.enter_context(closing(sqlite3.connect(db)))
        for client, user in ((x, "alice"), (o, "bob")):
            client.connect()
            assert client.register(user, "Pass123!")[0]
            assert client.login(user, "Pass123!")[0]

        gid = play(x, o)
        o.respond_draw(gid, True)
        reject(o, gid, "no draw without an offer")
        x.offer_draw(gid)
        assert o.wait_for_msg("OFFER_DRAW", ref_id=gid)
        x.respond_draw(gid, True)
        reject(x, gid, "cannot accept one's own offer")
        o.offer_draw(gid)
        reject(o, gid, "second offer cannot replace first")
        o.send_raw(f"DRAW_RESP\t{gid}\tunknown")
        reject(o, gid, "invalid answer keeps pending offer")
        o.respond_draw(gid, False)
        assert x.wait_for_msg("DRAW_RESP", ref_id=gid)[2] == "0"
        o.respond_draw(gid, True)
        reject(o, gid, "refused offer expires")
        assert conn.execute("SELECT status FROM games").fetchall() == [("ONGOING",)]
        assert conn.execute("SELECT SUM(points) FROM users").fetchone() == (0,)

        assert x.send_move(gid, 1, 7, 7)[0]
        assert o.wait_for_move_broadcast(gid, 1)
        o.offer_draw(gid)
        assert x.wait_for_msg("OFFER_DRAW", ref_id=gid)
        x.respond_draw(gid, True)
        for client in (x, o):
            assert client.wait_for_game_over(gid)[2:] == ["DRAW", "NONE", "MUTUAL_AGREEMENT"]
        assert conn.execute("SELECT points,draws FROM users").fetchall() == [(1, 1)] * 2
        print("PASS: valid draw after a move, one point each")
        gid = play(x, o)
        x.respond_draw(gid, True)
        reject(x, gid, "new game does not inherit the last offer")


if __name__ == "__main__":
    check()
