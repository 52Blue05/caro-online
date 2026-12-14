import time
from g4.client import G4TestClient
from g4.support import ExternalWriteLock, TestCaseResult


def case_t3_01(suite):
    res = TestCaseResult("T3-01", "3", "Concurrent matches + leaderboard + immediate rematch + ONLINE_LIST")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t3_01", 4)
        a, b, c, d = clients
        g1, x1, o1 = suite.start_match(a, b)
        g2, x2, o2 = suite.start_match(c, d)
        ok_in, _, st_in, _ = a.get_online()
        assert ok_in and st_in.get(a.username) == "IN_GAME" and st_in.get(c.username) == "IN_GAME"

        # Interleave moves; M1 A wins, M2 C draws D
        suite.play_moves(g1, x1, o1, [(7, 0), (0, 0), (7, 1), (0, 1), (7, 2), (0, 2), (7, 3), (0, 3)])
        suite.play_moves(g2, x2, o2, [(5, 5), (5, 6)])
        assert x1.send_move(g1, 9, 7, 4)[0]
        assert x1.wait_for_game_over(g1, timeout=4.0)
        assert o1.wait_for_game_over(g1, timeout=4.0)
        x1.collect_game_log(0, g1, timeout=4.0)
        o1.collect_game_log(0, g1, timeout=4.0)

        x2.offer_draw(g2)
        assert o2.wait_for_msg("OFFER_DRAW", ref_id=g2, timeout=3.0)
        o2.respond_draw(g2, accept=True)
        assert x2.wait_for_game_over(g2, timeout=4.0)
        assert o2.wait_for_game_over(g2, timeout=4.0)
        x2.collect_game_log(0, g2, timeout=4.0)
        o2.collect_game_log(0, g2, timeout=4.0)

        # Check zero cross-match leakage
        m1_leak = [m for m in a.get_received_msgs() + b.get_received_msgs() if f"\t{g2}\t" in m]
        m2_leak = [m for m in c.get_received_msgs() + d.get_received_msgs() if f"\t{g1}\t" in m]
        ok_lob, _, st_lob, _ = a.get_online()
        ok_lb1, _, rows1, _ = a.get_leaderboard(limit=500, offset=0)
        by1 = {r["username"]: r for r in rows1}

        # Immediate rematch: A vs C (C wins), B vs D (B wins)
        g3 = suite.play_quick_win(c, a)
        g4 = suite.play_quick_win(b, d)
        ok_lb2, _, rows2, _ = a.get_leaderboard(limit=500, offset=0)
        by2 = {r["username"]: r for r in rows2}
        if (
            not m1_leak and not m2_leak and ok_lob and ok_lb1 and ok_lb2
            and st_lob.get(a.username) == "LOBBY" and st_lob.get(c.username) == "LOBBY"
            and by1[a.username]["points"] == 3 and by1[c.username]["points"] == 1
            and by2[c.username]["points"] == 4 and by2[a.username]["points"] == 3
            and by2[b.username]["points"] == 3 and by2[d.username]["points"] == 1
        ):
            res.passed = True
            res.details = f"2 concurrent matches + rematch ({g1},{g2}->{g3},{g4}) zero leakage, leaderboard accurate"
        else:
            res.details = f"m1_leak={m1_leak}, m2_leak={m2_leak}, by1={by1.get(a.username)}, by2={by2.get(c.username)}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t3_02(suite):
    res = TestCaseResult("T3-02", "3", "SIGKILL crash recovery + FINISHED survival + GET_LEADERBOARD + GET_GAME_LOG")
    t0 = time.time()
    proc = None
    clients = []
    try:
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=True, log_suffix="t3_02")
        clients = suite.reg_and_login("t3_02", 4, port=suite.crash_port)
        a, b, c, d = clients
        g1 = suite.play_quick_win(a, b)
        a.collect_game_log(0, g1, timeout=4.0)
        b.collect_game_log(0, g1, timeout=4.0)
        g2, pX2, pO2 = suite.start_match(c, d)
        suite.play_moves(g2, pX2, pO2, [(7, 7), (7, 8), (6, 7), (6, 8)])
        # Kill first: closing clients on a live server can settle a forfeit.
        suite.stop_isolated_server(proc, sigkill=True)
        for cl in clients:
            cl.close()
        clients = []
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=False, log_suffix="t3_02")

        q = suite.make_client("T3_02_q", port=suite.crash_port)
        clients = [q]
        assert q.login(a.username, "Pass123!")[0]
        ok_lb, _, rows, _ = q.get_leaderboard(limit=10, offset=0)
        by_name = {r["username"]: r for r in rows}
        ok_g1, s1, m1, _ = q.get_game_log(g1, timeout=4.0)
        ok_g2, s2, m2, _ = q.get_game_log(g2, timeout=4.0)
        if (
            ok_lb and ok_g1 and ok_g2 and s1 and s2
            and by_name[a.username]["points"] == 3 and by_name[b.username]["losses"] == 1
            and by_name[c.username]["points"] == 0 and by_name[d.username]["points"] == 0
            and s1["status"] == "FINISHED" and s1["total_moves"] == 9 and len(m1) == 9
            and s2["status"] == "INTERRUPTED" and s2["reason"] == "SERVER_CRASH" and s2["total_moves"] == 4 and len(m2) == 4
        ):
            res.passed = True
            res.details = f"Post-SIGKILL: g1 FINISHED (9 moves, A=3pts) survived; g2 INTERRUPTED (4 moves, 0pts)"
        else:
            res.details = f"ok=({ok_lb},{ok_g1},{ok_g2}), s1={s1}, s2={s2}, by_name={by_name}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
        suite.stop_isolated_server(proc)
    suite.record(res, t0)


def case_t3_03(suite):
    res = TestCaseResult("T3-03", "3", "SQLITE_BUSY injection during MOVE + board/turn integrity + retry")
    t0 = time.time()
    clients = []
    lock = ExternalWriteLock(suite.db_path)
    try:
        clients = suite.reg_and_login("t3_03", 3)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        observer = clients[2]
        lock.acquire()
        try:
            ok_mv, mv_resp = None, None
            pX.send_raw(f"MOVE\t{gid}\t1\t7\t7")
            time.sleep(0.5)
            # Separate non-DB PING must stay responsive while worker waits on busy_timeout
            pong = observer.ping("busy_move_hb", timeout=1.5)
            mv_resp = pX.wait_for_cmd_or_err("MOVE_ACK", req_id=gid, timeout=10.0)
            bcast_during = pO.wait_for_move_broadcast(gid, seq=1, timeout=0.3)
        finally:
            lock.release()

        db_during = suite.db.get_moves(gid)
        _, code, _ = G4TestClient.parse_err(mv_resp or [])
        # Retry exact same MOVE seq=1 (7,7) after lock release
        ok_retry, retry_resp = pX.send_move(gid, 1, 7, 7, timeout=4.0)
        bcast_retry = pO.wait_for_move_broadcast(gid, seq=1, timeout=4.0)
        db_after = suite.db.get_moves(gid)
        pX.resign(gid)
        assert pX.wait_for_game_over(gid, timeout=4.0)
        assert pO.wait_for_game_over(gid, timeout=4.0)
        if (
            pong == ["PONG", "busy_move_hb"]
            and code == 501 and not bcast_during and len(db_during) == 0
            and ok_retry and bcast_retry and len(db_after) == 1
        ):
            res.passed = True
            res.details = "BUSY move returned ERR 501 without board/turn/seq corruption; PING stayed fast; retry seq=1 succeeded"
        else:
            res.details = f"pong={pong}, mv_resp={mv_resp}, bcast_during={bcast_during}, db_during={len(db_during)}, ok_retry={ok_retry}"
    except Exception as e:
        lock.release()
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t3_04(suite):
    res = TestCaseResult("T3-04", "3", "SQLITE_BUSY injection during CREATE_GAME + invite unlock + retry")
    t0 = time.time()
    clients = []
    lock = ExternalWriteLock(suite.db_path)
    try:
        clients = suite.reg_and_login("t3_04", 3)
        a, b, obs = clients
        assert a.challenge(b.username)[0]
        req = b.wait_for_challenge_req(timeout=3.0)
        assert req
        lock.acquire()
        try:
            b.respond_challenge(req[0], accept=True)
            time.sleep(0.5)
            pong = obs.ping("busy_create_hb", timeout=1.5)
            err_a = None
            err_b = None
            err_deadline = time.time() + 10.0
            while time.time() < err_deadline and err_a is None and err_b is None:
                err_a = a.wait_for_msg("ERR", timeout=0.05)
                err_b = b.wait_for_msg("ERR", timeout=0.05)
            if err_a is not None and err_b is None:
                err_b = b.wait_for_msg("ERR", timeout=0.2)
            elif err_b is not None and err_a is None:
                err_a = a.wait_for_msg("ERR", timeout=0.2)
            gs_a = a.wait_for_game_start(timeout=0.3)
            gs_b = b.wait_for_game_start(timeout=0.3)
        finally:
            lock.release()

        time.sleep(0.2)
        ok_ol, _, states, _ = obs.get_online(timeout=3.0)
        c_a = G4TestClient.parse_err(err_a or [])[1]
        c_b = G4TestClient.parse_err(err_b or [])[1]
        # Retry challenge + accept after lock release
        gid, pX, pO = suite.start_match(a, b)
        pX.resign(gid)
        assert pX.wait_for_game_over(gid, timeout=4.0)
        assert pO.wait_for_game_over(gid, timeout=4.0)
        if (
            pong == ["PONG", "busy_create_hb"]
            and (c_a == 501 or c_b == 501)
            and not gs_a and not gs_b
            and ok_ol and states.get(a.username) == "LOBBY" and states.get(b.username) == "LOBBY"
        ):
            res.passed = True
            res.details = f"BUSY create returned ERR 501, unlocked both to LOBBY, and retry created gid={gid}"
        else:
            res.details = f"pong={pong}, err_a={err_a}, err_b={err_b}, gs=({gs_a},{gs_b}), states={states}"
    except Exception as e:
        lock.release()
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t3_05(suite):
    res = TestCaseResult("T3-05", "3", "SQLITE_BUSY injection during SETTLE_GAME (RESIGN)")
    t0 = time.time()
    clients = []
    lock = ExternalWriteLock(suite.db_path)
    try:
        clients = suite.reg_and_login("t3_05", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
        lock.acquire()
        false_go = None
        err_or_msg = None
        try:
            pX.resign(gid)
            # Ensure NO false GAME_OVER is emitted while DB lock is held (>5.5s)
            deadline = time.time() + 5.6
            while time.time() < deadline:
                false_go = pX.wait_for_game_over(gid, timeout=0.2) or pO.wait_for_game_over(gid, timeout=0.2)
                if false_go:
                    break
                err_or_msg = err_or_msg or pX.wait_for_msg("ERR", timeout=0.1) or pO.wait_for_msg("ERR", timeout=0.1)
            if not err_or_msg:
                err_or_msg = pX.wait_for_msg("ERR", timeout=2.5) or pO.wait_for_msg("ERR", timeout=0.5)
        finally:
            lock.release()

        # After lock release, check whether settlement was rejected (ERR 501) or deferred-retried
        time.sleep(0.4)
        grow = suite.db.get_game(gid)
        if grow and grow[3] == "ONGOING":
            pX.resign(gid)
            go_x = pX.wait_for_game_over(gid, timeout=4.0)
            go_o = pO.wait_for_game_over(gid, timeout=4.0)
            assert go_x and go_o
            grow = suite.db.get_game(gid)
        else:
            go_x = pX.wait_for_game_over(gid, timeout=3.0)
            go_o = pO.wait_for_game_over(gid, timeout=3.0)

        ux = suite.db.get_user(pX.username)
        uo = suite.db.get_user(pO.username)
        if (
            not false_go
            and grow and grow[3] == "FINISHED" and grow[6] == pO.user_id
            and uo and uo[4:] == (3, 1, 0, 0)
            and ux and ux[4:] == (0, 0, 0, 1)
        ):
            res.passed = True
            res.details = f"No pre-commit GAME_OVER while locked (err={err_or_msg}); post-lock DB settled cleanly (+3/+0)"
        else:
            res.details = f"false_go={false_go}, err={err_or_msg}, grow={grow}, ux={ux}, uo={uo}"
    except Exception as e:
        lock.release()
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
