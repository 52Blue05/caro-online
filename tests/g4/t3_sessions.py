import time
from g4.cli import CaroCLIDriver
from g4.client import G4TestClient
from g4.support import ExternalWriteLock, TestCaseResult


def case_t3_06(suite):
    res = TestCaseResult("T3-06", "3", "caro_client interactive match vs protocol peer + rank & log")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T3_06_peer")
    try:
        assert peer.register("t3_06_peer", "Pass123!")[0]
        assert peer.login("t3_06_peer", "Pass123!")[0]
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t3_06_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t3_06_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        cli.send_line("challenge t3_06_peer")
        req = peer.wait_for_challenge_req(timeout=3.0)
        assert req
        peer.respond_challenge(req[0], accept=True)
        gs = peer.wait_for_game_start(timeout=4.0)
        assert gs
        gid = gs[0]

        # 9-move win for caro_client (X): (7,0)..(7,4), peer plays (0,0)..(0,3)
        for idx in range(5):
            cli.wait_for_regex(rf"TURN\s*#{2*idx + 1}", timeout=4.0)
            cli.send_line(f"move 7 {idx}")
            b = peer.wait_for_move_broadcast(gid, seq=2 * idx + 1, timeout=3.0)
            assert b
            if idx < 4:
                assert peer.send_move(gid, 2 * idx + 2, 0, idx)[0]
        go_peer = peer.wait_for_game_over(gid, timeout=5.0)
        ok_win, _ = cli.wait_for_regex(r"(you won|game\s*over|five_in_a_row)", timeout=5.0)
        cli.wait_for_regex(r"@lobby", timeout=4.0)

        p_r = cli.mark()
        cli.send_line("rank")
        ok_r, _ = cli.wait_for_regex(r"t3_06_cli", timeout=4.0, from_pos=p_r)
        p_l = cli.mark()
        cli.send_line(f"log {gid}")
        ok_l, _ = cli.wait_for_regex(r"(7\s*,\s*4|7\s+4|\(\s*7,\s*4\))", timeout=4.0, from_pos=p_l)
        cli.send_line("quit")
        rc = cli.wait_exit(timeout=2.0)

        ux = suite.db.get_user("t3_06_cli")
        db_mvs = suite.db.get_moves(gid)
        if go_peer and ok_win and ok_r and ok_l and rc == 0 and ux and ux[4:] == (3, 1, 0, 0) and len(db_mvs) == 9:
            res.passed = True
            res.details = f"caro_client won 9-move match gid={gid} without manual seq; rank & log matched SQLite"
        else:
            res.details = f"go_peer={go_peer}, ok=({ok_win},{ok_r},{ok_l}), rc={rc}, ux={ux}, mvs={len(db_mvs)}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t3_07(suite):
    res = TestCaseResult("T3-07", "3", "Disconnect during pending_move + forfeit settlement + log push")
    t0 = time.time()
    clients = []
    lock = ExternalWriteLock(suite.db_path)
    try:
        clients = suite.reg_and_login("t3_07", 3)
        u1, u2, u3 = clients
        gid, pX, pO = suite.start_match(u1, u2)
        lock.acquire()
        try:
            pX.send_raw(f"MOVE\t{gid}\t1\t7\t7")
            time.sleep(0.15)
            pX.abrupt_close()
            time.sleep(1.3)
        finally:
            lock.release()
        go_o = pO.wait_for_game_over(gid, timeout=5.0)
        ok_log, s_o, _, _ = pO.collect_game_log(0, gid, timeout=5.0)
        grow = suite.db.get_game(gid)
        uo = suite.db.get_user(pO.username)
        gid_next, nx, no = suite.start_match(pO, u3)
        nx.resign(gid_next)
        assert nx.wait_for_game_over(gid_next, timeout=4.0)
        assert no.wait_for_game_over(gid_next, timeout=4.0)
        if (
            go_o and go_o[2] == "DISCONNECT" and go_o[3] == pO.username
            and ok_log and s_o and grow and grow[3] == "FINISHED"
            and uo and uo[4:] == (3, 1, 0, 0)
        ):
            res.passed = True
            res.details = f"Pending-move disconnect settled DISCONNECT forfeit for {pO.username} (+3pts); survivor played gid={gid_next}"
        else:
            res.details = f"go_o={go_o}, ok_log={ok_log}, grow={grow}, uo={uo}"
    except Exception as e:
        lock.release()
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t3_08(suite):
    res = TestCaseResult("T3-08", "3", "Disconnect during GAME_PENDING_CREATE + peer recovery")
    t0 = time.time()
    clients = []
    lock = ExternalWriteLock(suite.db_path)
    try:
        clients = suite.reg_and_login("t3_08", 3)
        a, b, c = clients
        assert a.challenge(b.username)[0]
        req = b.wait_for_challenge_req(timeout=3.0)
        assert req
        lock.acquire()
        try:
            b.respond_challenge(req[0], accept=True)
            time.sleep(0.15)
            a.abrupt_close()
            time.sleep(1.3)
        finally:
            lock.release()
        time.sleep(0.3)
        b.drain_queue()
        ok_ol, _, states, _ = c.get_online(timeout=3.0)
        gid2, pX2, pO2 = suite.start_match(b, c)
        pX2.resign(gid2)
        assert pX2.wait_for_game_over(gid2, timeout=4.0)
        assert pO2.wait_for_game_over(gid2, timeout=4.0)
        if ok_ol and states.get(b.username) == "LOBBY":
            res.passed = True
            res.details = f"Peer {b.username} recovered to LOBBY after pending-create disconnect and completed gid={gid2}"
        else:
            res.details = f"ok_ol={ok_ol}, states={states}"
    except Exception as e:
        lock.release()
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t3_09(suite):
    res = TestCaseResult("T3-09", "3", "Challenge timeout + ONLINE_LIST + re-challenge")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t3_09", 2)
        a, b = clients
        ok, _, req_id = a.challenge(b.username)
        assert ok and b.wait_for_challenge_req(timeout=3.0)
        err = a.wait_for_msg("ERR", ref_id=req_id, timeout=suite.invite_timeout + 3.0)
        _, code, _ = G4TestClient.parse_err(err or [])
        time.sleep(0.15)
        ok_ol, _, states, _ = a.get_online(timeout=3.0)
        gid = suite.play_quick_win(b, a)
        if code == 302 and ok_ol and states.get(a.username) == "LOBBY" and states.get(b.username) == "LOBBY":
            res.passed = True
            res.details = f"Invite expired with ERR 302, restored LOBBY, and reverse challenge won gid={gid}"
        else:
            res.details = f"err={err}, ok_ol={ok_ol}, states={states}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t3_10(suite):
    res = TestCaseResult("T3-10", "3", "Draw offer declined -> continued play -> 5-in-a-row win + logs")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t3_10", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(7, 0), (0, 0)])
        pX.offer_draw(gid)
        assert pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=3.0)
        pO.respond_draw(gid, accept=False)
        dr = pX.wait_for_msg("DRAW_RESP", ref_id=gid, timeout=3.0)
        assert dr and dr[2] == "0"
        suite.play_moves(gid, pX, pO, [(7, 1), (0, 1), (7, 2), (0, 2), (7, 3), (0, 3), (7, 4)], start_seq=3)
        go_x = pX.wait_for_game_over(gid, timeout=4.0)
        go_o = pO.wait_for_game_over(gid, timeout=4.0)
        ok_log, summary, moves, _ = pX.get_game_log(gid, timeout=5.0)
        _, disk_moves = suite.parse_disk_game_log(gid)
        if (
            go_x == ["GAME_OVER", str(gid), "WIN", pX.username, "FIVE_IN_A_ROW"] and go_o == go_x
            and ok_log and summary and summary["total_moves"] == 9 and len(moves) == 9 and len(disk_moves) == 9
        ):
            res.passed = True
            res.details = f"Declined draw kept gid={gid} active through 9-move win and full wire+disk logs"
        else:
            res.details = f"dr={dr}, go_x={go_x}, summary={summary}, disk={len(disk_moves)}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t3_11(suite):
    res = TestCaseResult("T3-11", "3", "Disconnect forfeit (GAME_OVER DISCONNECT) + scoring + log")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t3_11", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(7, 7), (7, 8), (6, 7), (6, 8)])
        pO.abrupt_close()
        go_x = pX.wait_for_game_over(gid, timeout=5.0)
        ok_log, s_x, m_x, _ = pX.collect_game_log(0, gid, timeout=5.0)
        grow = suite.db.get_game(gid)
        ux = suite.db.get_user(pX.username)
        uo = suite.db.get_user(pO.username)
        if (
            go_x == ["GAME_OVER", str(gid), "DISCONNECT", pX.username, "DISCONNECT"]
            and ok_log and s_x and s_x["total_moves"] == 4 and len(m_x) == 4
            and grow and grow[3] == "FINISHED" and grow[4] == "DISCONNECT" and grow[6] == pX.user_id
            and ux and ux[4:] == (3, 1, 0, 0) and uo and uo[4:] == (0, 0, 0, 1)
        ):
            res.passed = True
            res.details = f"Disconnect forfeit gid={gid} awarded X +3pts and pushed 4-move log"
        else:
            res.details = f"go_x={go_x}, ok_log={ok_log}, grow={grow}, ux={ux}, uo={uo}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
