import time
from g4.client import G4TestClient
from g4.support import PROTO_MAX_PAYLOAD_SIZE, TestCaseResult, build_225_draw_moves


def case_t2_f4_01(suite):
    res = TestCaseResult("T2-F4-01", "2", "GET_GAME_LOG for non-existent game_id=999999 (ERR 404)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f401", 1)
        ok, _, _, raw = clients[0].get_game_log(999999, timeout=3.0)
        _, code, _ = G4TestClient.parse_err(raw)
        if not ok and code == 404:
            res.passed = True
            res.details = "Non-existent game_id=999999 returned ERR 404"
        else:
            res.details = f"ok={ok}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f4_02(suite):
    res = TestCaseResult("T2-F4-02", "2", "GET_GAME_LOG for game_id=0, negative, or non-numeric")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f402", 1)
        c = clients[0]
        codes = []
        for req_id, bad_gid in ((9201, "0"), (9202, "-5"), (9203, "xyz")):
            c.send_raw(f"GET_GAME_LOG\t{req_id}\t{bad_gid}")
            resp = c.wait_for_msg("ERR", ref_id=req_id, timeout=2.0)
            codes.append(G4TestClient.parse_err(resp or [])[1])
        pong = c.ping("glog_bad_alive", timeout=1.5)
        if codes[0] in (102, 404) and codes[1] in (100, 102) and codes[2] in (100, 102) and pong == ["PONG", "glog_bad_alive"]:
            res.passed = True
            res.details = f"Invalid GET_GAME_LOG params returned {codes} without crash"
        else:
            res.details = f"codes={codes}, pong={pong}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f4_03(suite):
    res = TestCaseResult("T2-F4-03", "2", "0-move quick resign game log across wire, DB, and disk")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f403", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        pX.resign(gid)
        assert pX.wait_for_game_over(gid, timeout=4.0)
        assert pO.wait_for_game_over(gid, timeout=4.0)
        ok_px, sx, mx, _ = pX.collect_game_log(0, gid, timeout=4.0)
        ok_po, so, mo, _ = pO.collect_game_log(0, gid, timeout=4.0)
        ok_q, sq, mq, _ = pX.get_game_log(gid, timeout=4.0)
        db_moves = suite.db.get_moves(gid)
        content, disk_moves = suite.parse_disk_game_log(gid)
        if (
            ok_px and ok_po and ok_q and sx and so and sq
            and sx["total_moves"] == so["total_moves"] == sq["total_moves"] == 0
            and mx == [] and mo == [] and mq == [] and db_moves == [] and disk_moves == []
            and "Total Moves: 0" in content
        ):
            res.passed = True
            res.details = f"0-move resign gid={gid} verified empty move list on push, query, DB, and disk"
        else:
            res.details = f"ok=({ok_px},{ok_po},{ok_q}), sx={sx}, db={len(db_moves)}, disk={len(disk_moves)}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f4_04(suite):
    res = TestCaseResult("T2-F4-04", "2", "225-move full-board draw log (no 5-in-a-row)")
    t0 = time.time()
    clients = []
    try:
        moves = build_225_draw_moves()
        clients = suite.reg_and_login("t2f404", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, moves, timeout=5.0)
        go_x = pX.wait_for_game_over(gid, timeout=6.0)
        go_o = pO.wait_for_game_over(gid, timeout=6.0)
        ok_x, sx, mx, _ = pX.collect_game_log(0, gid, timeout=10.0)
        ok_o, so, mo, _ = pO.collect_game_log(0, gid, timeout=10.0)
        db_moves = suite.db.get_moves(gid)
        grow = suite.db.get_game(gid)
        if (
            go_x == ["GAME_OVER", str(gid), "DRAW", "NONE", "BOARD_FULL"]
            and go_o == go_x and grow and grow[3] == "FINISHED" and grow[4] == "DRAW"
            and ok_x and ok_o and sx and so
            and sx["total_moves"] == 225 and so["total_moves"] == 225
            and [m["seq"] for m in mx] == list(range(1, 226))
            and [m["seq"] for m in mo] == list(range(1, 226))
            and len(db_moves) == 225
        ):
            res.passed = True
            res.details = f"225-move BOARD_FULL draw gid={gid} pushed & persisted all 225 moves in seq 1..225"
        else:
            res.details = f"go_x={go_x}, ok=({ok_x},{ok_o}), db_cnt={len(db_moves)}, sx={sx}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f4_05(suite):
    res = TestCaseResult("T2-F4-05", "2", "Long game log (>4096 serialized payload bytes across >= 100 moves)")
    t0 = time.time()
    clients = []
    try:
        moves = build_225_draw_moves()[:110]
        clients = suite.reg_and_login("t2f405", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, moves, timeout=4.0)
        pX.resign(gid)
        assert pX.wait_for_game_over(gid, timeout=5.0)
        assert pO.wait_for_game_over(gid, timeout=5.0)
        pX.collect_game_log(0, gid, timeout=8.0)
        pX.clear_received_msgs()
        ok_q, sq, mq, _ = pX.get_game_log(gid, timeout=8.0)
        sizes = pX.get_frame_sizes()
        total_wire_bytes = sum(sizes)
        if (
            ok_q and sq and sq["total_moves"] == 110
            and [m["seq"] for m in mq] == list(range(1, 111))
            and total_wire_bytes > PROTO_MAX_PAYLOAD_SIZE
            and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes)
        ):
            res.passed = True
            res.details = f"110-move log streamed {total_wire_bytes}B across frames (all <= 4096B)"
        else:
            res.details = f"ok_q={ok_q}, sq={sq}, total_wire_bytes={total_wire_bytes}, max_frame={max(sizes) if sizes else 0}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f4_06(suite):
    res = TestCaseResult("T2-F4-06", "2", "GET_GAME_LOG for ONGOING and post-crash INTERRUPTED game")
    t0 = time.time()
    proc = None
    clients = []
    try:
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=True, log_suffix="t2f406")
        clients = suite.reg_and_login("t2f406", 2, port=suite.crash_port)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(7, 7), (7, 8), (6, 7)])
        ok_on, s_on, m_on, raw_on = pX.get_game_log(gid, timeout=4.0)
        # Kill first: closing clients on a live server can settle a forfeit.
        suite.stop_isolated_server(proc, sigkill=True)
        for cl in clients:
            cl.close()
        clients = []
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=False, log_suffix="t2f406")
        q = suite.make_client("T2F406_q", port=suite.crash_port)
        clients = [q]
        assert q.login("t2f406_01", "Pass123!")[0]
        ok_int, s_int, m_int, raw_int = q.get_game_log(gid, timeout=4.0)
        if (
            ok_on and s_on and s_on["status"] == "ONGOING" and s_on["total_moves"] == 3 and len(m_on) == 3
            and ok_int and s_int and s_int["status"] == "INTERRUPTED"
            and s_int["reason"] == "SERVER_CRASH" and s_int["total_moves"] == 3 and len(m_int) == 3
        ):
            res.passed = True
            res.details = f"gid={gid} transitioned ONGOING (3 moves) -> INTERRUPTED/SERVER_CRASH (3 moves)"
        else:
            res.details = f"on=({ok_on},{s_on},{raw_on}), int=({ok_int},{s_int},{raw_int})"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
        suite.stop_isolated_server(proc)
    suite.record(res, t0)
