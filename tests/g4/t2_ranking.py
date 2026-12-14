import time
from g4.client import G4TestClient
from g4.support import DBVerifier, PROTO_MAX_PAYLOAD_SIZE, TestCaseResult
from typing import List


def case_t2_f3_01(suite):
    res = TestCaseResult("T2-F3-01", "2", "Empty leaderboard (total=0) on fresh isolated DB")
    t0 = time.time()
    proc = None
    c = None
    try:
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=True, log_suffix="t2f301")
        c = suite.make_client("T2F301", port=suite.crash_port)
        ok, meta, rows, raw = c.get_leaderboard(limit=10, offset=0, timeout=3.0)
        if ok and meta == {"total": 0, "offset": 0, "count": 0} and rows == []:
            res.passed = True
            res.details = "Empty fresh DB returned LEADERBOARD_HDR(total=0,offset=0,count=0) + LEADERBOARD_END(0)"
        else:
            _, code, _ = G4TestClient.parse_err(raw)
            if not ok and code == 200:
                # If auth-gated, check single 0-game user after registering
                assert c.register("t2f301_u", "Pass123!")[0]
                assert c.login("t2f301_u", "Pass123!")[0]
                ok2, meta2, rows2, _ = c.get_leaderboard(limit=10, offset=0, timeout=3.0)
                if ok2 and meta2["total"] == 1 and len(rows2) == 1 and rows2[0]["points"] == 0:
                    res.passed = True
                    res.details = "Auth-gated GET_LEADERBOARD returned ERR 200 for guest and 0-pt user after login"
                else:
                    res.details = f"Auth-gated fallback failed: ok2={ok2}, meta2={meta2}, rows2={rows2}"
            else:
                res.details = f"ok={ok}, meta={meta}, rows={rows}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        if c:
            c.close()
        suite.stop_isolated_server(proc)
    suite.record(res, t0)


def case_t2_f3_02(suite):
    res = TestCaseResult("T2-F3-02", "2", "Leaderboard pagination with offset >= total")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f302", 2)
        total = suite.db.count_users()
        ok1, m1, r1, raw1 = clients[0].get_leaderboard(limit=10, offset=total)
        ok2, m2, r2, raw2 = clients[0].get_leaderboard(limit=10, offset=total + 100)
        if (
            ok1 and ok2
            and m1["total"] == total and m1["offset"] == total and m1["count"] == 0 and r1 == []
            and m2["total"] == total and m2["offset"] == total + 100 and m2["count"] == 0 and r2 == []
        ):
            res.passed = True
            res.details = f"offset={total} and offset={total+100} cleanly returned count=0 and 0 rows"
        else:
            res.details = f"m1={m1} raw1={raw1}, m2={m2} raw2={raw2}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f3_03(suite):
    res = TestCaseResult("T2-F3-03", "2", "Leaderboard boundary limit=0 and huge limit=999999")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f303", 1)
        c = clients[0]
        c.clear_received_msgs()
        ok0, m0, r0, raw0 = c.get_leaderboard(limit=0, offset=0)
        _, code0, _ = G4TestClient.parse_err(raw0)
        lim0_ok = (ok0 and m0["count"] == 0 and r0 == []) or (not ok0 and code0 == 102)

        db_rows = suite.db.get_leaderboard_all()
        ok_big, m_big, r_big, raw_big = c.get_leaderboard(limit=999999, offset=0, timeout=6.0)
        sizes = c.get_frame_sizes()
        wire_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in r_big]
        if (
            lim0_ok and ok_big and m_big["total"] == len(db_rows)
            and wire_tuples == db_rows[:len(wire_tuples)]
            and len(wire_tuples) == len(db_rows)
            and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes)
        ):
            res.passed = True
            res.details = f"limit=0 handled safely; limit=999999 streamed all {len(r_big)} rows within 4096B frames"
        else:
            res.details = f"lim0_ok={lim0_ok} raw0={raw0}; ok_big={ok_big} m_big={m_big} got={len(r_big)}/{len(db_rows)} raw_big={raw_big}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f3_04(suite):
    res = TestCaseResult("T2-F3-04", "2", "Leaderboard invalid/negative/missing parameters (ERR 102)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f304", 1)
        c = clients[0]
        errs = []
        for payload in ("GET_LEADERBOARD\t9101\t-1\t0", "GET_LEADERBOARD\t9102\t10\tabc", "GET_LEADERBOARD\t9103\tabc"):
            req_id = int(payload.split("\t")[1])
            c.send_raw(payload)
            resp = c.wait_for_msg("ERR", ref_id=req_id, timeout=2.0)
            errs.append(G4TestClient.parse_err(resp or [])[1])
        pong = c.ping("lb_err_alive", timeout=1.5)
        if all(code in (100, 102) for code in errs) and pong == ["PONG", "lb_err_alive"]:
            res.passed = True
            res.details = f"Invalid GET_LEADERBOARD params returned {errs} and kept socket alive"
        else:
            res.details = f"errs={errs}, pong={pong}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f3_05(suite):
    res = TestCaseResult("T2-F3-05", "2", "Leaderboard includes 0-point users and excludes INTERRUPTED points")
    t0 = time.time()
    proc = None
    clients = []
    try:
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=True, log_suffix="t2f305")
        clients = suite.reg_and_login("t2f305", 3, port=suite.crash_port)
        # clients[0] stays 0-game user; clients[1] & [2] start game and play 2 moves -> SIGKILL
        gid, pX, pO = suite.start_match(clients[1], clients[2])
        suite.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
        # Kill first: closing clients on a live server can settle a forfeit.
        suite.stop_isolated_server(proc, sigkill=True)
        for cl in clients:
            cl.close()
        clients = []
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=False, log_suffix="t2f305")

        q = suite.make_client("T2F305_q", port=suite.crash_port)
        clients = [q]
        assert q.login("t2f305_01", "Pass123!")[0]
        ok, meta, rows, raw = q.get_leaderboard(limit=10, offset=0)
        by_name = {r["username"]: r for r in rows}
        cdb = DBVerifier(suite.crash_db)
        grow = cdb.get_game(gid)
        if (
            ok and meta["total"] == 3 and grow and grow[3] == "INTERRUPTED"
            and all(
                by_name.get(f"t2f305_{i:02d}")
                and (by_name[f"t2f305_{i:02d}"]["points"], by_name[f"t2f305_{i:02d}"]["wins"],
                     by_name[f"t2f305_{i:02d}"]["draws"], by_name[f"t2f305_{i:02d}"]["losses"]) == (0, 0, 0, 0)
                for i in (1, 2, 3)
            )
        ):
            res.passed = True
            res.details = "0-game user and INTERRUPTED-game players all have (0,0,0,0) in leaderboard"
        else:
            res.details = f"ok={ok}, meta={meta}, rows={rows}, grow={grow}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
        suite.stop_isolated_server(proc)
    suite.record(res, t0)


def case_t2_f3_06(suite):
    res = TestCaseResult("T2-F3-06", "2", "Leaderboard paging across >= 35 users (multi-frame stream > 4096B)")
    t0 = time.time()
    clients: List[G4TestClient] = []
    try:
        # Register 35 accounts (closing throwaway register sockets in batches to stay well below MAX_CLIENTS)
        for i in range(1, 36):
            c = suite.make_client(f"T2F306_{i}")
            assert c.register(f"t2f306_lb_{i:02d}", "Pass123!")[0]
            c.close()
        qc = suite.make_client("T2F306_q")
        clients = [qc]
        assert qc.login("t2f306_lb_01", "Pass123!")[0]
        db_rows = suite.db.get_leaderboard_all()
        qc.clear_received_msgs()
        ok, meta, rows, raw = qc.get_leaderboard(limit=max(50, len(db_rows) + 10), offset=0, timeout=8.0)
        sizes = qc.get_frame_sizes()
        by_name = {r["username"]: r for r in rows}
        missing = [f"t2f306_lb_{i:02d}" for i in range(1, 36) if f"t2f306_lb_{i:02d}" not in by_name]
        ranks_seq = [r["rank"] for r in rows]
        if (
            ok and len(rows) >= 35 and meta["total"] == len(db_rows)
            and not missing and ranks_seq == list(range(1, len(rows) + 1))
            and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes)
        ):
            res.passed = True
            res.details = f"Streamed {len(rows)} rows (>35) in sequential ranks; all frames <= 4096B"
        else:
            res.details = f"ok={ok}, len={len(rows)}, missing={missing[:5]}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
