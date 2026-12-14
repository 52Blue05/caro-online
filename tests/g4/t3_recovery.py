import threading
import time
from g4.cli import CaroCLIDriver
from g4.client import G4TestClient
from g4.support import TestCaseResult
from typing import List


def case_t3_12(suite):
    res = TestCaseResult("T3-12", "3", "Post-crash re-login of previous accounts + cumulative ranking")
    t0 = time.time()
    proc = None
    clients = []
    try:
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=True, log_suffix="t3_12")
        clients = suite.reg_and_login("t3_12", 2, port=suite.crash_port)
        a, b = clients
        suite.play_quick_win(a, b)
        # Kill first: closing clients on a live server can settle a forfeit.
        suite.stop_isolated_server(proc, sigkill=True)
        for cl in clients:
            cl.close()
        clients = []
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=False, log_suffix="t3_12")

        a2 = suite.make_client("T3_12_a", port=suite.crash_port)
        b2 = suite.make_client("T3_12_b", port=suite.crash_port)
        clients = [a2, b2]
        ok_a, resp_a = a2.login("t3_12_01", "Pass123!")
        ok_b, resp_b = b2.login("t3_12_02", "Pass123!")
        assert ok_a and resp_a[3:7] == ["3", "1", "0", "0"]
        assert ok_b and resp_b[3:7] == ["0", "0", "0", "1"]

        # Rematch: B wins vs A -> both (3, 1, 0, 1), ordered alphabetically t3_12_01 < t3_12_02
        suite.play_quick_win(b2, a2)
        ok_lb, _, rows, _ = a2.get_leaderboard(limit=10, offset=0)
        if (
            ok_lb and len(rows) == 2
            and rows[0]["username"] == "t3_12_01" and rows[1]["username"] == "t3_12_02"
            and (rows[0]["points"], rows[0]["wins"], rows[0]["draws"], rows[0]["losses"]) == (3, 1, 0, 1)
            and (rows[1]["points"], rows[1]["wins"], rows[1]["draws"], rows[1]["losses"]) == (3, 1, 0, 1)
        ):
            res.passed = True
            res.details = "Post-crash re-login restored (3,1,0,0)/(0,0,0,1); rematch reached tied (3,1,0,1) ordered alphabetically"
        else:
            res.details = f"resp_a={resp_a}, resp_b={resp_b}, rows={rows}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
        suite.stop_isolated_server(proc)
    suite.record(res, t0)


def case_t3_13(suite):
    res = TestCaseResult("T3-13", "3", "REGISTER + LOGIN burst + GET_ONLINE during active matches")
    t0 = time.time()
    players = []
    burst = []
    try:
        players = suite.reg_and_login("t3_13_p", 6)
        matches = [
            suite.start_match(players[0], players[1]),
            suite.start_match(players[2], players[3]),
            suite.start_match(players[4], players[5]),
        ]
        # 5 new clients register, login, query GET_ONLINE & GET_LEADERBOARD concurrently with active moves
        burst_errors: List[str] = []

        def burst_worker(idx: int):
            c = suite.make_client(f"T3_13_b{idx}")
            burst.append(c)
            uname = f"t3_13_b_{idx:02d}"
            if not c.register(uname, "Pass123!")[0]:
                burst_errors.append(f"reg {uname}")
                return
            if not c.login(uname, "Pass123!")[0]:
                burst_errors.append(f"login {uname}")
                return
            ok_ol, _, st, _ = c.get_online(timeout=4.0)
            if not ok_ol:
                burst_errors.append(f"online {uname}")
                return
            for p in players:
                if st.get(p.username) != "IN_GAME":
                    burst_errors.append(f"{uname} saw {p.username}={st.get(p.username)}")
                    break
            ok_lb, _, _, _ = c.get_leaderboard(limit=20, offset=0, timeout=4.0)
            if not ok_lb:
                burst_errors.append(f"lb {uname}")

        threads = [threading.Thread(target=burst_worker, args=(i,)) for i in range(1, 6)]
        for th in threads:
            th.start()
        for gid, pX, pO in matches:
            suite.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
        for th in threads:
            th.join(timeout=8.0)
        for gid, pX, pO in matches:
            pX.resign(gid)
            assert pX.wait_for_game_over(gid, timeout=4.0)
            assert pO.wait_for_game_over(gid, timeout=4.0)
        if not burst_errors:
            res.passed = True
            res.details = "3 active matches + 5 concurrent register/login/online/leaderboard bursts completed cleanly"
        else:
            res.details = f"burst_errors={burst_errors}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in players + burst:
            cl.close()
    suite.record(res, t0)


def case_t3_14(suite):
    res = TestCaseResult("T3-14", "3", "Coalesced multi-command packet (MOVE/PING + GET_LEADERBOARD)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t3_14", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        req_lb = pX.next_req_id()
        pkt1 = G4TestClient.pack_frame("PING\tcoal_1") + G4TestClient.pack_frame(f"GET_LEADERBOARD\t{req_lb}\t5\t0")
        pX.send_raw_bytes(pkt1)
        pong = pX.wait_for_msg("PONG", timeout=3.0, predicate=lambda t: len(t) >= 2 and t[1] == "coal_1")
        hdr = pX.wait_for_msg("LEADERBOARD_HDR", ref_id=req_lb, timeout=4.0)
        end = pX.wait_for_msg("LEADERBOARD_END", ref_id=req_lb, timeout=4.0)

        pkt2 = G4TestClient.pack_frame(f"MOVE\t{gid}\t1\t7\t7") + G4TestClient.pack_frame(f"RESIGN\t{gid}")
        pX.send_raw_bytes(pkt2)
        ack = pX.wait_for_msg("MOVE_ACK", ref_id=gid, timeout=4.0)
        bcast = pO.wait_for_move_broadcast(gid, seq=1, timeout=4.0)
        go_x = pX.wait_for_game_over(gid, timeout=4.0)
        go_o = pO.wait_for_game_over(gid, timeout=4.0)
        if pong and hdr and end and ack and bcast and go_x and go_o:
            res.passed = True
            res.details = "Coalesced PING+GET_LEADERBOARD and MOVE+RESIGN frames unpacked and executed in order"
        else:
            res.details = f"pong={pong}, hdr={hdr}, end={end}, ack={ack}, bcast={bcast}, go=({go_x},{go_o})"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t3_15(suite):
    res = TestCaseResult("T3-15", "3", "caro_client invited in lobby + decline + re-invite + win")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T3_15_peer")
    try:
        assert peer.register("t3_15_peer", "Pass123!")[0]
        assert peer.login("t3_15_peer", "Pass123!")[0]
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t3_15_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t3_15_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)

        assert peer.challenge("t3_15_cli")[0]
        cli.wait_for_regex(r"INCOMING CHALLENGE", timeout=3.0)
        cli.send_line("decline")
        err_dec = peer.wait_for_msg("ERR", timeout=3.0)
        _, c_dec, _ = G4TestClient.parse_err(err_dec or [])
        cli.wait_for_regex(r"@lobby", timeout=3.0)

        assert peer.challenge("t3_15_cli")[0]
        cli.wait_for_regex(r"INCOMING CHALLENGE", timeout=3.0)
        cli.send_line("accept")
        gs = peer.wait_for_game_start(timeout=4.0)
        assert gs
        gid = gs[0]
        cli.wait_for_regex(r"MATCH STARTED", timeout=4.0)
        # Peer is X (challenger), caro_client is O; peer resigns so caro_client wins
        peer.resign(gid)
        go = peer.wait_for_game_over(gid, timeout=4.0)
        ok_won, _ = cli.wait_for_regex(r"(you won|resign|game\s*over)", timeout=4.0)
        cli.send_line("quit")
        rc = cli.wait_exit(timeout=2.0)
        if c_dec == 301 and go and ok_won and rc == 0:
            res.passed = True
            res.details = f"Declined invite returned ERR 301, re-invite started gid={gid}, caro_client won"
        else:
            res.details = f"c_dec={c_dec}, err_dec={err_dec}, go={go}, ok_won={ok_won}, rc={rc}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t3_16(suite):
    res = TestCaseResult("T3-16", "3", "Case-insensitive username login + leaderboard + game log consistency")
    t0 = time.time()
    c1 = suite.make_client("T3_16_1")
    c2 = suite.make_client("T3_16_2")
    try:
        ok_r1, r1 = c1.register("t3_16_MixedCase", "Pass123!")
        assert ok_r1
        uid1 = int(r1[2])
        ok_l1, l1 = c1.login("t3_16_mixedcase", "Pass123!")
        assert ok_l1 and int(l1[2]) == uid1
        assert c2.register("t3_16_Opp", "Pass123!")[0]
        assert c2.login("t3_16_opp", "Pass123!")[0]
        # Note c1.username was set locally to lowercase by login(); check canonical stored name in DB/wire
        gid = suite.play_quick_win(c1, c2)
        ok_lb, _, rows, _ = c1.get_leaderboard(limit=500, offset=0)
        ok_gl, summary, moves, _ = c1.get_game_log(gid, timeout=4.0)
        u_db = suite.db.get_user_by_id(uid1)
        canonical = u_db[1] if u_db else ""
        lb_match = [r for r in rows if r["username"].lower() == "t3_16_mixedcase"]
        if (
            canonical == "t3_16_MixedCase"
            and ok_lb and lb_match and lb_match[0]["username"] == canonical and lb_match[0]["points"] == 3
            and ok_gl and summary and summary["player_x"] == canonical and moves and moves[0]["username"] == canonical
        ):
            res.passed = True
            res.details = f"Case-insensitive login matched uid={uid1}; leaderboard & game log used canonical '{canonical}'"
        else:
            res.details = f"canonical={canonical}, lb_match={lb_match}, summary={summary}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record(res, t0)
