import os
import shutil
import sqlite3
import tempfile
import time
from g4.client import G4TestClient
from g4.support import DBVerifier, ExternalWriteLock, TestCaseResult


def case_t2_f2_01(suite):
    res = TestCaseResult("T2-F2-01", "2", "Duplicate settlement / double RESIGN / post-game MOVE idempotency")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f201", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(7, 7)])
        pX.resign(gid)
        go1 = pX.wait_for_game_over(gid, timeout=4.0)
        go2 = pO.wait_for_game_over(gid, timeout=4.0)
        pX.drain_queue()
        pO.drain_queue()
        pX.resign(gid)
        err_resign = pX.wait_for_msg("ERR", timeout=2.0)
        ok_mv, mv_resp = pO.send_move(gid, 2, 0, 0, timeout=2.0)
        extra_go = pX.wait_for_game_over(gid, timeout=0.4) or pO.wait_for_game_over(gid, timeout=0.4)
        ux = suite.db.get_user(pX.username)
        uo = suite.db.get_user(pO.username)
        _, c_resign, _ = G4TestClient.parse_err(err_resign or [])
        _, c_mv, _ = G4TestClient.parse_err(mv_resp)
        if (
            go1 and go2 and not extra_go and not ok_mv
            and c_resign in (400, 404) and c_mv in (400, 404)
            and uo and uo[4:] == (3, 1, 0, 0)
            and ux and ux[4:] == (0, 0, 0, 1)
        ):
            res.passed = True
            res.details = f"Double RESIGN ({c_resign}) & post-game MOVE ({c_mv}) rejected; scores single-counted"
        else:
            res.details = f"err_resign={err_resign}, mv_resp={mv_resp}, extra_go={extra_go}, ux={ux}, uo={uo}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f2_02(suite):
    res = TestCaseResult("T2-F2-02", "2", "Coalesced double DRAW_RESP accept race idempotency")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f202", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
        pX.offer_draw(gid)
        assert pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=3.0)
        coalesced = G4TestClient.pack_frame(f"DRAW_RESP\t{gid}\t1") + G4TestClient.pack_frame(f"DRAW_RESP\t{gid}\t1")
        pO.send_raw_bytes(coalesced)
        go_x = pX.wait_for_game_over(gid, timeout=4.0)
        go_o = pO.wait_for_game_over(gid, timeout=4.0)
        err_dup = pO.wait_for_msg("ERR", timeout=1.5)
        extra_go = pX.wait_for_game_over(gid, timeout=0.4) or pO.wait_for_game_over(gid, timeout=0.4)
        ux = suite.db.get_user(pX.username)
        uo = suite.db.get_user(pO.username)
        _, c_dup, _ = G4TestClient.parse_err(err_dup or [])
        if (
            go_x and go_x[2] == "DRAW" and go_o == go_x and not extra_go
            and c_dup in (400, 404)
            and ux and ux[4:] == (1, 0, 1, 0)
            and uo and uo[4:] == (1, 0, 1, 0)
        ):
            res.passed = True
            res.details = "Coalesced double DRAW_RESP produced 1 GAME_OVER and +1/+1 draws only"
        else:
            res.details = f"go_x={go_x}, extra_go={extra_go}, err_dup={err_dup}, ux={ux}, uo={uo}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f2_03(suite):
    res = TestCaseResult("T2-F2-03", "2", "Out-of-turn, OOB, occupied-cell, wrong-seq, cross-game moves")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f203", 3)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        bystander = clients[2]
        # O moves first -> ERR 401
        ok1, r1 = pO.send_move(gid, 1, 7, 7)
        # X plays OOB (15,0) -> ERR 402/102
        ok2, r2 = pX.send_move(gid, 1, 15, 0)
        # X plays valid (7,7) seq=1
        ok_v1, _ = pX.send_move(gid, 1, 7, 7)
        assert ok_v1 and pO.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
        # O plays occupied (7,7) seq=2 -> ERR 402
        ok3, r3 = pO.send_move(gid, 2, 7, 7)
        # O plays wrong seq=99 -> ERR 403
        ok4, r4 = pO.send_move(gid, 99, 7, 8)
        # Bystander sends MOVE <gid> -> ERR 400
        ok5, r5 = bystander.send_move(gid, 2, 7, 8)
        db_mid = suite.db.get_moves(gid)
        # Legal seq=2 by O still works
        ok_v2, _ = pO.send_move(gid, 2, 7, 8)
        c_list = [G4TestClient.parse_err(x)[1] for x in (r1, r2, r3, r4, r5)]
        if (
            not any((ok1, ok2, ok3, ok4, ok5))
            and c_list[0] == 401 and c_list[1] in (402, 102) and c_list[2] == 402
            and c_list[3] == 403 and c_list[4] == 400
            and len(db_mid) == 1 and ok_v2
        ):
            res.passed = True
            res.details = f"All 5 invalid moves rejected {c_list}; board/seq stayed intact for legal seq=2"
        else:
            res.details = f"c_list={c_list}, len(db_mid)={len(db_mid)}, ok_v2={ok_v2}"
        pX.resign(gid)
        pX.wait_for_game_over(gid, timeout=4.0)
        pO.wait_for_game_over(gid, timeout=4.0)
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f2_04(suite):
    res = TestCaseResult("T2-F2-04", "2", "Overline (>=6 stones) & all 4 win directions")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t2f204", 2)
        # 1) Vertical, 2) Main diagonal, 3) Anti-diagonal, 4) Horizontal 6-stone overline (bridge 2 + 3 at col 7)
        patterns = [
            ("vertical", [(2, 3), (2, 10), (3, 3), (3, 10), (4, 3), (4, 10), (5, 3), (5, 10), (6, 3)]),
            ("diag_main", [(1, 1), (0, 10), (2, 2), (0, 11), (3, 3), (0, 12), (4, 4), (0, 13), (5, 5)]),
            ("diag_anti", [(8, 2), (0, 10), (7, 3), (0, 11), (6, 4), (0, 12), (5, 5), (0, 13), (4, 6)]),
            ("overline_6", [(7, 5), (0, 0), (7, 6), (0, 1), (7, 8), (0, 2), (7, 9), (0, 3), (7, 10), (1, 4), (7, 7)]),
        ]
        all_ok = True
        for name, mvs in patterns:
            gid, pX, pO = suite.start_match(clients[0], clients[1])
            suite.play_moves(gid, pX, pO, mvs)
            go_x = pX.wait_for_game_over(gid, timeout=4.0)
            go_o = pO.wait_for_game_over(gid, timeout=4.0)
            grow = suite.db.get_game(gid)
            if not (go_x == ["GAME_OVER", str(gid), "WIN", pX.username, "FIVE_IN_A_ROW"] and go_o == go_x and grow and grow[3] == "FINISHED"):
                all_ok = False
                res.details = f"Failed direction {name}: go_x={go_x}, grow={grow}"
                break
        if all_ok:
            ux = suite.db.get_user(clients[0].username)
            uo = suite.db.get_user(clients[1].username)
            if ux and uo and ux[4:] == (12, 4, 0, 0) and uo[4:] == (0, 0, 0, 4):
                res.passed = True
                res.details = "Vertical, main-diag, anti-diag, and 6-stone overline all won (+12 pts / 4W)"
            else:
                res.details = f"Unexpected cumulative stats ux={ux}, uo={uo}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f2_05(suite):
    res = TestCaseResult("T2-F2-05", "2", "Disconnect during GAME_PENDING_CREATE or pending_move")
    t0 = time.time()
    clients = []
    lock = ExternalWriteLock(suite.db_path)
    try:
        clients = suite.reg_and_login("t2f205", 3)
        u1, u2, u3 = clients
        # Part A: Disconnect during GAME_PENDING_CREATE
        assert u1.challenge(u2.username)[0]
        req = u2.wait_for_challenge_req(timeout=3.0)
        assert req
        lock.acquire()
        try:
            u2.respond_challenge(req[0], accept=True)
            time.sleep(0.15)
            u1.abrupt_close()
            time.sleep(1.2)
        finally:
            lock.release()
        # Drain u2 notifications and verify u2 can immediately play u3
        time.sleep(0.3)
        u2.drain_queue()
        gid_new, pX, pO = suite.start_match(u2, u3)
        pX.resign(gid_new)
        assert pX.wait_for_game_over(gid_new, timeout=4.0)
        assert pO.wait_for_game_over(gid_new, timeout=4.0)
        res.passed = True
        res.details = f"Pending-create disconnect handled cleanly; surviving {u2.username} played new gid={gid_new}"
    except Exception as e:
        lock.release()
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f2_06(suite):
    res = TestCaseResult("T2-F2-06", "2", "Disconnect during STATE_GAME_OVER_PENDING_COMMIT")
    t0 = time.time()
    clients = []
    lock = ExternalWriteLock(suite.db_path)
    try:
        clients = suite.reg_and_login("t2f206", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
        lock.acquire()
        try:
            pX.resign(gid)
            time.sleep(0.15)
            pX.abrupt_close()
            time.sleep(1.2)
        finally:
            lock.release()
        go_o = pO.wait_for_game_over(gid, timeout=5.0)
        ok_log, s_o, _, _ = pO.collect_game_log(0, gid, timeout=5.0)
        grow = suite.db.get_game(gid)
        uo = suite.db.get_user(pO.username)
        ok_ol, _, states, _ = pO.get_online(timeout=3.0)
        if (
            go_o and go_o[2] in ("RESIGN", "DISCONNECT") and go_o[3] == pO.username
            and ok_log and s_o and s_o["status"] == "FINISHED"
            and grow and grow[3] == "FINISHED" and grow[6] == pO.user_id
            and uo and uo[4:] == (3, 1, 0, 0)
            and ok_ol and states.get(pO.username) == "LOBBY"
        ):
            res.passed = True
            res.details = f"Survivor {pO.username} received GAME_OVER + pushed log + LOBBY despite quitter disconnect during pending settle"
        else:
            res.details = f"go_o={go_o}, ok_log={ok_log}, grow={grow}, uo={uo}, states={states}"
    except Exception as e:
        lock.release()
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f2_07(suite):
    res = TestCaseResult("T2-F2-07", "2", "Non-BUSY DB error (SQLITE_READONLY via chmod 444) returns ERR 501 without false confirmation")
    t0 = time.time()
    ro_dir = tempfile.mkdtemp(prefix="caro_g4_ro_")
    ro_db = os.path.join(ro_dir, "ro.db")
    proc = None
    clients = []
    try:
        os.chmod(ro_dir, 0o755)
        # Seed phase: create 2 users and 1 completed match, then stop server cleanly
        proc = suite.start_isolated_server(suite.crash_port, ro_db, clean_db=True, log_suffix="t2f207")
        a = suite.make_client("T2F207_a", port=suite.crash_port)
        b = suite.make_client("T2F207_b", port=suite.crash_port)
        clients.extend([a, b])
        assert a.register("t2f207_a", "Pass123!")[0]
        assert a.login("t2f207_a", "Pass123!")[0]
        assert b.register("t2f207_b", "Pass123!")[0]
        assert b.login("t2f207_b", "Pass123!")[0]
        gid_seed = suite.play_quick_win(a, b)
        for cl in clients:
            cl.close()
        clients = []
        suite.stop_isolated_server(proc, sigkill=False)
        proc = None

        # Inject SQLITE_READONLY by setting 0444 on cleanly-closed DB files
        for ext in ("", "-wal", "-shm"):
            p = ro_db + ext
            if os.path.exists(p):
                os.chmod(p, 0o444)

        # Restart isolated server against read-only DB
        proc = suite.start_isolated_server(suite.crash_port, ro_db, clean_db=False, log_suffix="t2f207")
        a = suite.make_client("T2F207_a2", port=suite.crash_port)
        b = suite.make_client("T2F207_b2", port=suite.crash_port)
        clients.extend([a, b])

        ok_la, resp_la = a.login("t2f207_a", "Pass123!")
        ok_lb_login, resp_lb_login = b.login("t2f207_b", "Pass123!")
        assert ok_la and len(resp_la) >= 7 and resp_la[3:7] == ["3", "1", "0", "0"], f"Unexpected a login: {resp_la}"
        assert ok_lb_login and len(resp_lb_login) >= 7 and resp_lb_login[3:7] == ["0", "0", "0", "1"], f"Unexpected b login: {resp_lb_login}"

        ok_lb, _, rows_lb, _ = a.get_leaderboard(limit=10, offset=0, timeout=3.0)
        assert ok_lb and len(rows_lb) == 2, f"Read-only leaderboard failed: ok={ok_lb}, rows={rows_lb}"
        ok_log, s_log, m_log, _ = a.get_game_log(gid_seed, timeout=4.0)
        assert ok_log and s_log and s_log["total_moves"] == 9 and len(m_log) == 9, f"Read-only game log failed: ok={ok_log}, s={s_log}"

        # REGISTER write must fail with ERR 501 and leave user count at 2
        c = suite.make_client("T2F207_c", port=suite.crash_port)
        clients.append(c)
        ok_reg, resp_reg = c.register("t2f207_new", "Pass123!", timeout=4.0)
        assert not ok_reg and G4TestClient.parse_err(resp_reg)[1] == 501, f"Expected ERR 501 on RO register, got ok={ok_reg}, resp={resp_reg}"
        ro_verifier = DBVerifier(ro_db)
        assert ro_verifier.count_users() == 2, f"Unexpected user count: {ro_verifier.count_users()}"

        # CREATE_GAME write must fail with ERR 501, no false GAME_START, LOBBY restored
        a.drain_queue()
        b.drain_queue()
        assert a.challenge(b.username)[0]
        req = b.wait_for_challenge_req(timeout=3.0)
        assert req
        b.respond_challenge(req[0], accept=True)
        err_a = None
        err_b = None
        err_deadline = time.time() + 4.0
        while time.time() < err_deadline and err_a is None and err_b is None:
            err_a = a.wait_for_msg("ERR", timeout=0.05)
            err_b = b.wait_for_msg("ERR", timeout=0.05)
        if err_a is not None and err_b is None:
            err_b = b.wait_for_msg("ERR", timeout=0.2)
        elif err_b is not None and err_a is None:
            err_a = a.wait_for_msg("ERR", timeout=0.2)
        code_a = G4TestClient.parse_err(err_a or [])[1]
        code_b = G4TestClient.parse_err(err_b or [])[1]
        assert code_a == 501 or code_b == 501, f"Expected ERR 501 on RO CREATE_GAME, got a={err_a}, b={err_b}"
        assert a.wait_for_game_start(timeout=0.5) is None, "False GAME_START on challenger under SQLITE_READONLY"
        assert b.wait_for_game_start(timeout=0.5) is None, "False GAME_START on target under SQLITE_READONLY"
        assert a.ping("ro_alive", timeout=2.0) == ["PONG", "ro_alive"]
        ok_ol, _, states, _ = a.get_online(timeout=3.0)
        assert ok_ol and states.get("t2f207_a") == "LOBBY" and states.get("t2f207_b") == "LOBBY", f"Unexpected states: {states}"

        conn_ro = sqlite3.connect(ro_db, timeout=5.0)
        try:
            games_cnt = conn_ro.execute("SELECT COUNT(*) FROM games").fetchone()[0]
        finally:
            conn_ro.close()
        assert games_cnt == 1, f"Expected games_cnt=1, got {games_cnt}"

        res.passed = True
        res.details = f"SQLITE_READONLY (chmod 0444) preserved reads (gid={gid_seed}) & returned ERR 501 on REGISTER/CREATE_GAME without false GAME_START"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
        suite.stop_isolated_server(proc)
        for ext in ("", "-wal", "-shm"):
            p = ro_db + ext
            if os.path.exists(p):
                try:
                    os.chmod(p, 0o644)
                except OSError:
                    pass
        shutil.rmtree(ro_dir, ignore_errors=True)
    suite.record(res, t0)
