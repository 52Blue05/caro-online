import struct
import time
from g5.client import G5TestClient
from g5.support import TestCaseResult
from typing import List, Optional


def run_t5h2(suite):
    # T5H2-01: Malformed, oversized, zero-len, fragmented, coalesced frames under load
    res = TestCaseResult(
        "T5H2-01",
        "T5H2",
        "Malformed/oversized/zero-len/fragmented/coalesced frames under concurrent load",
    )
    t0 = time.time()
    bg_clients: List[G5TestClient] = []
    extra: List[G5TestClient] = []
    try:
        bg_clients, bg_thread, bg_errors = suite.run_background_matches("t5h2_bg1", 4)

        # 1. Oversized frame (> 4096)
        c_over = suite.make_client("over")
        extra.append(c_over)
        c_over.send_raw_bytes(struct.pack("!I", 5000) + b"A" * 128)
        time.sleep(0.15)

        # 2. Zero-length frame
        c_zero = suite.make_client("zero")
        extra.append(c_zero)
        c_zero.send_raw_bytes(struct.pack("!I", 0))
        time.sleep(0.1)

        # 3. Malformed command
        c_mal = suite.make_client("mal")
        extra.append(c_mal)
        c_mal.send_raw("NOT_A_REAL_CMD\t123\tfoo")
        err_msg = c_mal.wait_for_msg("ERR", timeout=3.0)
        assert err_msg is not None, "Expected ERR for malformed command"

        # 4. Fragmented valid frame (2 bytes at a time)
        c_frag = suite.make_client("frag")
        extra.append(c_frag)
        frame = G5TestClient.pack_frame("PING\tfrag_ok")
        for i in range(0, len(frame), 2):
            c_frag.send_raw_bytes(frame[i:i + 2])
            time.sleep(0.01)
        pong_f = c_frag.wait_for_msg("PONG", timeout=3.0, predicate=lambda t: len(t) >= 2 and t[1] == "frag_ok")
        assert pong_f is not None, "Fragmented PING failed"

        # 5. Coalesced frames in a single TCP sendall
        c_coal = suite.make_client("coal")
        extra.append(c_coal)
        c_coal.register("t5h2_coal", "Pass123!")
        c_coal.login("t5h2_coal", "Pass123!")
        rid = c_coal.next_req_id()
        coalesced = (
            G5TestClient.pack_frame("PING\tc1")
            + G5TestClient.pack_frame(f"GET_ONLINE\t{rid}")
            + G5TestClient.pack_frame("PING\tc2")
        )
        c_coal.send_raw_bytes(coalesced)
        assert c_coal.wait_for_msg("PONG", timeout=3.0, predicate=lambda t: len(t) >= 2 and t[1] == "c1")
        assert c_coal.wait_for_msg("ONLINE_LIST", ref_id=rid, timeout=3.0)
        assert c_coal.wait_for_msg("PONG", timeout=3.0, predicate=lambda t: len(t) >= 2 and t[1] == "c2")

        bg_thread.join(timeout=15.0)
        assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
        res.passed = True
        res.details = "Oversized/zero/malformed/fragmented/coalesced handled; 4 background matches unaffected"
    except Exception as exc:
        res.details = f"Exception: {exc}"
    finally:
        for cl in extra + bg_clients:
            cl.close()
    suite.record(res, t0)

    # T5H2-02: Slow peer (recv stalled) under concurrent load
    res = TestCaseResult(
        "T5H2-02",
        "T5H2",
        "Slow peer (recv stalled) does not stall active concurrent matches",
    )
    t0 = time.time()
    bg_clients = []
    slow_peer: Optional[G5TestClient] = None
    try:
        # Connect slow peer with small SO_RCVBUF and NO reader thread (stalled recv)
        slow_peer = suite.make_client("slow_peer", start_reader=False, rcvbuf=4096)
        req_id = slow_peer.next_req_id()
        slow_peer.send_raw(f"REGISTER\t{req_id}\tt5h2_slow\tPass123!")
        time.sleep(0.1)
        req_id = slow_peer.next_req_id()
        slow_peer.send_raw(f"LOGIN\t{req_id}\tt5h2_slow\tPass123!")
        time.sleep(0.1)

        bg_clients, bg_thread, bg_errors = suite.run_background_matches("t5h2_bg2", 4)

        # Flood slow_peer's server TX path with GET_ONLINE requests while never calling recv()
        for _ in range(40):
            rid = slow_peer.next_req_id()
            try:
                slow_peer.send_raw(f"GET_ONLINE\t{rid}")
            except OSError:
                break

        bg_thread.join(timeout=15.0)
        assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
        res.passed = True
        res.details = "4 background matches completed cleanly while slow peer recv was stalled"
    except Exception as exc:
        res.details = f"Exception: {exc}"
    finally:
        if slow_peer:
            slow_peer.close(abrupt_rst=True)
        for cl in bg_clients:
            cl.close()
    suite.record(res, t0)

    # T5H2-03: Abrupt disconnects under concurrent load
    res = TestCaseResult(
        "T5H2-03",
        "T5H2",
        "Abrupt TCP RST disconnects during match/challenge settle cleanly under load",
    )
    t0 = time.time()
    bg_clients = []
    victims: List[G5TestClient] = []
    try:
        bg_clients, bg_thread, bg_errors = suite.run_background_matches("t5h2_bg3", 4)
        victims = suite.reg_and_login("t5h2_vic", 2)
        gid, pX, pO = suite.start_match(victims[0], victims[1])
        assert pX.send_move(gid, 1, 7, 7, timeout=4.0)[0]
        assert pO.wait_for_move_broadcast(gid, seq=1, timeout=4.0)

        # Abrupt TCP RST on pX
        pX.close(abrupt_rst=True)
        go = pO.wait_for_game_over(gid, timeout=6.0)
        assert go is not None, "Survivor did not receive GAME_OVER after peer RST"
        g_row = suite.db.get_game(gid)
        assert g_row is not None and g_row[3] == "FINISHED", f"Disconnected game not FINISHED: {g_row}"

        bg_thread.join(timeout=15.0)
        assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
        res.passed = True
        res.details = f"Abrupt RST settled gid={gid} ({go}); 4 background matches unaffected"
    except Exception as exc:
        res.details = f"Exception: {exc}"
    finally:
        for cl in victims + bg_clients:
            cl.close()
    suite.record(res, t0)

    # T5H2-04: Duplicate and expired invites under concurrent load
    res = TestCaseResult(
        "T5H2-04",
        "T5H2",
        "Duplicate & expired invites rejected cleanly while background matches proceed",
    )
    t0 = time.time()
    bg_clients = []
    inv_clients: List[G5TestClient] = []
    try:
        bg_clients, bg_thread, bg_errors = suite.run_background_matches("t5h2_bg4", 4)
        inv_clients = suite.reg_and_login("t5h2_inv", 3)
        cA, cB, cC = inv_clients

        ok_c, _, _ = cA.challenge(cB.username, timeout=4.0)
        assert ok_c
        req = cB.wait_for_challenge_req(timeout=4.0)
        assert req is not None
        invite_id = req[0]

        # Duplicate challenge from A and third-party challenge from C while B is BUSY
        ok_dup, resp_dup, _ = cA.challenge(cB.username, timeout=4.0)
        assert not ok_dup and G5TestClient.parse_err(resp_dup)[1] in (301, 303), f"Unexpected dup resp: {resp_dup}"
        ok_c3, resp_c3, _ = cC.challenge(cB.username, timeout=4.0)
        assert not ok_c3 and G5TestClient.parse_err(resp_c3)[1] == 301, f"Unexpected busy resp: {resp_c3}"

        # Wait for invite expiration, then try to accept
        time.sleep(suite.invite_timeout + 0.6)
        cB.respond_challenge(invite_id, accept=True)
        exp_err = cB.wait_for_msg("ERR", timeout=4.0)
        assert exp_err is not None and G5TestClient.parse_err(exp_err)[1] in (302, 303), f"Expected expired err: {exp_err}"

        # Verify both return to LOBBY and can start a fresh match
        gid, pX, pO = suite.start_match(cA, cB)
        suite.play_win_match(gid, pX, pO, timeout=6.0)

        bg_thread.join(timeout=15.0)
        assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
        res.passed = True
        res.details = "Duplicate (ERR 301) & expired (ERR 302/303) invites handled; post-expiry match & 4 bg matches OK"
    except Exception as exc:
        res.details = f"Exception: {exc}"
    finally:
        for cl in inv_clients + bg_clients:
            cl.close()
    suite.record(res, t0)

    # T5H2-05: Invalid MOVE (wrong game, wrong turn, wrong seq, OOB) under load
    res = TestCaseResult(
        "T5H2-05",
        "T5H2",
        "Invalid MOVE (wrong game/turn/seq/OOB) rejected without corrupting match or bg load",
    )
    t0 = time.time()
    bg_clients = []
    mv_clients: List[G5TestClient] = []
    try:
        bg_clients, bg_thread, bg_errors = suite.run_background_matches("t5h2_bg5", 4)
        mv_clients = suite.reg_and_login("t5h2_mv", 2)
        gid, pX, pO = suite.start_match(mv_clients[0], mv_clients[1])

        # 1. Wrong turn (pO moves first) -> ERR 401
        ok1, r1 = pO.send_move(gid, 1, 7, 7, timeout=4.0)
        assert not ok1 and G5TestClient.parse_err(r1)[1] == 401, f"Expected 401, got {r1}"

        # 2. Wrong seq (seq=99) -> ERR 403
        ok2, r2 = pX.send_move(gid, 99, 7, 7, timeout=4.0)
        assert not ok2 and G5TestClient.parse_err(r2)[1] == 403, f"Expected 403, got {r2}"

        # 3. Wrong game_id (gid + 9999) -> ERR 400/404
        ok3, r3 = pX.send_move(gid + 9999, 1, 7, 7, timeout=4.0)
        assert not ok3 and G5TestClient.parse_err(r3)[1] in (400, 404), f"Expected 400/404, got {r3}"

        # 4. OOB coords (15, 15) -> ERR 102/402
        ok4, r4 = pX.send_move(gid, 1, 15, 15, timeout=4.0)
        assert not ok4 and G5TestClient.parse_err(r4)[1] in (102, 402), f"Expected 102/402, got {r4}"

        # 5. Valid move (seq=1, 7, 7) still succeeds!
        ok5, r5 = pX.send_move(gid, 1, 7, 7, timeout=4.0)
        assert ok5, f"Valid move after invalid attempts failed: {r5}"
        assert pO.wait_for_move_broadcast(gid, seq=1, timeout=4.0) is not None

        # 6. Occupied cell (seq=2, 7, 7) -> ERR 402, then valid (seq=2, 7, 8) succeeds!
        ok6, r6 = pO.send_move(gid, 2, 7, 7, timeout=4.0)
        assert not ok6 and G5TestClient.parse_err(r6)[1] == 402, f"Expected 402, got {r6}"
        ok7, r7 = pO.send_move(gid, 2, 7, 8, timeout=4.0)
        assert ok7, f"Valid move after occupied attempt failed: {r7}"
        assert pX.wait_for_move_broadcast(gid, seq=2, timeout=4.0) is not None

        bg_thread.join(timeout=15.0)
        assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
        res.passed = True
        res.details = "Wrong turn(401), seq(403), game(400/404), OOB(402) rejected; match & 4 bg matches unaffected"
    except Exception as exc:
        res.details = f"Exception: {exc}"
    finally:
        for cl in mv_clients + bg_clients:
            cl.close()
    suite.record(res, t0)
