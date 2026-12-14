import time
from g4.client import G4TestClient
from g4.support import DBVerifier, TestCaseResult, get_open_fd_count
from typing import List


def case_t4_01(suite):
    res = TestCaseResult("T4-01", "4", "10 authenticated clients / 5 concurrent matches (T4H4 flagship + FD check)")
    t0 = time.time()
    clients: List[G4TestClient] = []
    canaries: List[G4TestClient] = []
    try:
        # Warm-up DB + record baseline FD count + 2 persistent canaries
        warm = suite.make_client("T4_01_warm")
        warm.register("t4_01_warm", "Pass123!")
        warm.close()
        time.sleep(0.5)
        base_fds = get_open_fd_count(suite.server_pid)

        can1 = suite.make_client("T4_01_can1")
        can2 = suite.make_client("T4_01_can2")
        canaries = [can1, can2]
        if base_fds is not None:
            cur_fds = get_open_fd_count(suite.server_pid)
            assert cur_fds == base_fds + 2, f"Expected {base_fds + 2}, got {cur_fds}"

        clients = suite.reg_and_login("t4_01", 10)
        time.sleep(0.15)
        ok_ol, _, st_ol, _ = clients[0].get_online(timeout=3.0)
        assert ok_ol and all(st_ol.get(f"t4_01_{i:02d}") == "LOBBY" for i in range(1, 11))

        # Start 5 concurrent matches
        matches = [suite.start_match(clients[2 * i], clients[2 * i + 1]) for i in range(5)]
        gids = [m[0] for m in matches]
        assert len(set(gids)) == 5, f"Duplicate game IDs: {gids}"

        # Interleave opening moves across all 5 matches
        # M1 (horz win): (7,0)..(7,4) vs (0,0)..(0,3)
        # M2 (diag win): (1,1)..(5,5) vs (0,10)..(0,13)
        # M3 (draw): 4 moves + mutual draw
        # M4 (resign): 2 moves + X resign
        # M5 (disconnect): 3 moves + O abrupt disconnect
        m1_moves = [(7, 0), (0, 0), (7, 1), (0, 1), (7, 2), (0, 2), (7, 3), (0, 3)]
        m2_moves = [(1, 1), (0, 10), (2, 2), (0, 11), (3, 3), (0, 12), (4, 4), (0, 13)]
        m3_moves = [(6, 6), (6, 7), (5, 6), (5, 7)]
        m4_moves = [(8, 8), (8, 9)]
        m5_moves = [(4, 4), (4, 5), (3, 4)]

        for step in range(8):
            for m_idx, m_list in enumerate((m1_moves, m2_moves, m3_moves, m4_moves, m5_moves)):
                if step < len(m_list):
                    gid, pX, pO = matches[m_idx]
                    r, c = m_list[step]
                    seq = step + 1
                    mover = pX if seq % 2 == 1 else pO
                    other = pO if mover is pX else pX
                    assert mover.send_move(gid, seq, r, c, timeout=4.0)[0]
                    assert other.wait_for_move_broadcast(gid, seq=seq, timeout=4.0)

        # Conclude all 5 matches
        g1, x1, o1 = matches[0]
        assert x1.send_move(g1, 9, 7, 4, timeout=4.0)[0]
        g2, x2, o2 = matches[1]
        assert x2.send_move(g2, 9, 5, 5, timeout=4.0)[0]
        g3, x3, o3 = matches[2]
        x3.offer_draw(g3)
        assert o3.wait_for_msg("OFFER_DRAW", ref_id=g3, timeout=3.0)
        o3.respond_draw(g3, accept=True)
        g4, x4, o4 = matches[3]
        x4.resign(g4)
        g5, x5, o5 = matches[4]
        o5.abrupt_close()

        # Verify GAME_OVER + pushed GAME_LOG_* (req_id=0) + optional STATS_UPDATE
        for idx, (gid, pX, pO) in enumerate(matches):
            assert pX.wait_for_game_over(gid, timeout=5.0), f"Missing GAME_OVER X for M{idx+1}"
            ok_lx, sx, mx, _ = pX.collect_game_log(0, gid, timeout=5.0)
            assert ok_lx and sx, f"Missing pushed log X for M{idx+1}"
            su_x = pX.wait_for_stats_update(timeout=0.5)
            if su_x is not None:
                ux_db = suite.db.get_user_by_id(pX.user_id)
                assert ux_db and su_x == (ux_db[0], ux_db[2], ux_db[3], ux_db[4], ux_db[5])
            if idx != 4:
                assert pO.wait_for_game_over(gid, timeout=5.0), f"Missing GAME_OVER O for M{idx+1}"
                ok_lo, so, mo, _ = pO.collect_game_log(0, gid, timeout=5.0)
                assert ok_lo and so and mx == mo, f"Pushed log mismatch O for M{idx+1}"
                su_o = pO.wait_for_stats_update(timeout=0.5)
                if su_o is not None:
                    uo_db = suite.db.get_user_by_id(pO.user_id)
                    assert uo_db and su_o == (uo_db[0], uo_db[2], uo_db[3], uo_db[4], uo_db[5])

        # Cross-match leak check & DB + disk log + GET_GAME_LOG + GET_LEADERBOARD cross-ref
        for i, (gid, pX, pO) in enumerate(matches):
            other_gids = {g for g in gids if g != gid}
            for raw_msg in pX.get_received_msgs() + pO.get_received_msgs():
                toks = raw_msg.strip("\r\n").split("\t")
                if toks[0] in ("GAME_START", "MOVE_ACK", "MOVE_BROADCAST", "GAME_OVER") and len(toks) > 1 and toks[1].isdigit():
                    assert int(toks[1]) not in other_gids, f"Cross-match leak in M{i+1}: {raw_msg}"
            ok_q, sq, mq, _ = x1.get_game_log(gid, timeout=5.0)
            assert ok_q and sq
            db_mvs = suite.db.get_moves(gid)
            _, disk_mvs = suite.parse_disk_game_log(gid)
            wire_mvs = [(m["seq"], m["stone"], m["username"], m["row"], m["col"]) for m in mq]
            db_cmp = [(m[0], m[2], m[5], m[3], m[4]) for m in db_mvs]
            assert wire_mvs == db_cmp == disk_mvs, f"Log mismatch on gid={gid}"

        ok_lb, _, rows, _ = x1.get_leaderboard(limit=500, offset=0, timeout=5.0)
        assert ok_lb
        t4_names = {f"t4_01_{i:02d}" for i in range(1, 11)}
        t4_rows = [r for r in rows if r["username"] in t4_names]
        assert len(t4_rows) == 10
        assert sum(r["points"] for r in t4_rows) == 14
        assert sum(r["wins"] for r in t4_rows) == 4
        assert sum(r["draws"] for r in t4_rows) == 2
        assert sum(r["losses"] for r in t4_rows) == 4

        # Disconnect all 10 match clients -> check baseline+2 + canary PING -> close canaries -> check baseline
        for cl in clients:
            cl.close()
        clients = []
        time.sleep(0.35)
        mid_fds = get_open_fd_count(suite.server_pid)
        assert can1.ping("t4_can1") == ["PONG", "t4_can1"]
        assert can2.ping("t4_can2") == ["PONG", "t4_can2"]
        for ca in canaries:
            ca.close()
        canaries = []
        time.sleep(0.3)
        end_fds = get_open_fd_count(suite.server_pid)
        if base_fds is None or (mid_fds == base_fds + 2 and end_fds == base_fds):
            res.passed = True
            res.details = f"5 concurrent matches (14pts,4W,2D,4L) verified across wire/DB/disk; FDs base={base_fds} mid={mid_fds} end={end_fds}"
        else:
            res.details = f"FD mismatch: base={base_fds}, mid={mid_fds}, end={end_fds}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients + canaries:
            cl.close()
    suite.record(res, t0)


def case_t4_02(suite):
    res = TestCaseResult("T4-02", "4", "Tournament + SIGKILL crash + restart persistence & recovery (T4N3/T4N4)")
    t0 = time.time()
    proc = None
    clients = []
    try:
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=True, log_suffix="t4_02")
        clients = suite.reg_and_login("t4_02", 6, port=suite.crash_port)
        # M1 (win), M2 (win), M3 (draw)
        m1 = suite.play_quick_win(clients[0], clients[1])
        m2 = suite.play_quick_win(clients[2], clients[3])
        m3, x3, o3 = suite.start_match(clients[4], clients[5])
        suite.play_moves(m3, x3, o3, [(7, 7), (7, 8)])
        x3.offer_draw(m3)
        assert o3.wait_for_msg("OFFER_DRAW", ref_id=m3, timeout=3.0)
        o3.respond_draw(m3, accept=True)
        assert x3.wait_for_game_over(m3, timeout=4.0)
        assert o3.wait_for_game_over(m3, timeout=4.0)

        # M4 (5 moves ONGOING), M5 (3 moves ONGOING)
        m4, x4, o4 = suite.start_match(clients[0], clients[2])
        suite.play_moves(m4, x4, o4, [(6, 6), (6, 7), (5, 6), (5, 7), (4, 6)])
        m5, x5, o5 = suite.start_match(clients[1], clients[3])
        suite.play_moves(m5, x5, o5, [(8, 8), (8, 9), (9, 8)])

        cdb = DBVerifier(suite.crash_db)
        pre_lb = cdb.get_leaderboard_all()
        # Kill first: closing clients on a live server can settle a forfeit.
        suite.stop_isolated_server(proc, sigkill=True)
        for cl in clients:
            cl.close()
        clients = []
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=False, log_suffix="t4_02")

        post_lb = cdb.get_leaderboard_all()
        assert pre_lb == post_lb, f"Points changed across crash! pre={pre_lb}, post={post_lb}"
        for gid_fin in (m1, m2, m3):
            assert cdb.get_game(gid_fin)[3] == "FINISHED"
        for gid_int, expected_mvs in ((m4, 5), (m5, 3)):
            gr = cdb.get_game(gid_int)
            assert gr[3] == "INTERRUPTED" and gr[5] == "SERVER_CRASH" and gr[6] is None
            assert len(cdb.get_moves(gid_int)) == expected_mvs

        clients = [suite.make_client("T4_02_1", port=suite.crash_port), suite.make_client("T4_02_2", port=suite.crash_port)]
        assert clients[0].login("t4_02_01", "Pass123!")[0]
        assert clients[1].login("t4_02_02", "Pass123!")[0]
        ok_lb, _, wire_lb, _ = clients[0].get_leaderboard(limit=10, offset=0)
        assert ok_lb and [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in wire_lb] == post_lb
        for gid_chk, exp_st in ((m1, "FINISHED"), (m2, "FINISHED"), (m3, "FINISHED"), (m4, "INTERRUPTED"), (m5, "INTERRUPTED")):
            ok_g, sg, _, _ = clients[0].get_game_log(gid_chk, timeout=4.0)
            assert ok_g and sg["status"] == exp_st

        # New M6 post-restart completes and scores cleanly
        m6 = suite.play_quick_win(clients[0], clients[1])
        assert cdb.get_game(m6)[3] == "FINISHED"
        assert cdb.get_user("t4_02_01")[4] == 6
        res.passed = True
        res.details = f"M1..M3 FINISHED survived, M4/M5->INTERRUPTED (0pts), M6 gid={m6} scored +3 post-restart"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
        suite.stop_isolated_server(proc)
    suite.record(res, t0)


def case_t4_03(suite):
    res = TestCaseResult("T4-03", "4", "Multi-round rematch & tie-break ranking climb")
    t0 = time.time()
    clients = []
    try:
        names = ["t4_03_alpha", "t4_03_beta", "t4_03_gamma", "t4_03_delta", "t4_03_eps", "t4_03_zeta", "t4_03_spar"]
        for i, nm in enumerate(names):
            c = suite.make_client(f"T4_03_{i}")
            assert c.register(nm, "Pass123!")[0]
            assert c.login(nm, "Pass123!")[0]
            clients.append(c)
        alpha, beta, gamma, delta, eps, zeta, spar = clients

        # Engineered standings:
        # gamma: 2W (6 pts), delta: 1W+1D (4 pts), alpha: 1W (3 pts), zeta: 1W (3 pts), beta: 3D (3 pts), eps: 0W 1L (0 pts)
        suite.play_quick_win(gamma, spar)
        suite.play_quick_win(gamma, spar)
        suite.play_quick_win(delta, spar)
        gd, px, po = suite.start_match(delta, spar)
        px.offer_draw(gd)
        assert po.wait_for_msg("OFFER_DRAW", ref_id=gd, timeout=3.0)
        po.respond_draw(gd, accept=True)
        assert px.wait_for_game_over(gd, timeout=4.0)
        assert po.wait_for_game_over(gd, timeout=4.0)

        suite.play_quick_win(alpha, spar)
        suite.play_quick_win(zeta, spar)
        for _ in range(3):
            gb, pxb, pob = suite.start_match(beta, spar)
            pxb.offer_draw(gb)
            assert pob.wait_for_msg("OFFER_DRAW", ref_id=gb, timeout=3.0)
            pob.respond_draw(gb, accept=True)
            assert pxb.wait_for_game_over(gb, timeout=4.0)
            assert pob.wait_for_game_over(gb, timeout=4.0)
        suite.play_quick_win(spar, eps)

        db_all = suite.db.get_leaderboard_all()
        ok_full, _, rows_full, _ = alpha.get_leaderboard(limit=len(db_all) + 10, offset=0)
        assert ok_full
        assert [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in rows_full] == db_all

        # Check relative order among the 6 cohort accounts
        cohort_order = [r["username"] for r in rows_full if r["username"] in names[:-1]]
        expected_order = ["t4_03_gamma", "t4_03_delta", "t4_03_alpha", "t4_03_zeta", "t4_03_beta", "t4_03_eps"]
        assert cohort_order == expected_order, f"Got {cohort_order}, expected {expected_order}"

        # Paginated queries match slices of SQLite ground truth
        for off in (0, 2, 4):
            ok_p, mp, rp, _ = alpha.get_leaderboard(limit=2, offset=off)
            assert ok_p and [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in rp] == db_all[off:off + 2]
        res.passed = True
        res.details = f"Cohort tie-break order {cohort_order} & paginated slices verified against SQLite"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
