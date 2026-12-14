import time
from g4.cli import CaroCLIDriver
from g4.support import TestCaseResult


def case_t2_f5_01(suite):
    res = TestCaseResult("T2-F5-01", "2", "caro_client rejects invalid/OOB/non-numeric coords without corrupting seq")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T2F501_peer")
    try:
        assert peer.register("t2f501_peer", "Pass123!")[0]
        assert peer.login("t2f501_peer", "Pass123!")[0]
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t2f501_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t2f501_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        cli.send_line("challenge t2f501_peer")
        req = peer.wait_for_challenge_req(timeout=3.0)
        assert req
        peer.respond_challenge(req[0], accept=True)
        gs = peer.wait_for_game_start(timeout=4.0)
        assert gs
        gid = gs[0]
        cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)

        bad_ok = True
        for bad_cmd in ("move 15 0", "move -1 5", "move P1", "move A0", "move foo"):
            p = cli.mark()
            cli.send_line(bad_cmd)
            ok_err, _ = cli.wait_for_regex(r"(invalid|error|out of|range|format|usage)", timeout=2.0, from_pos=p)
            if not ok_err:
                bad_ok = False
        cli.send_line("move 7 7")
        b1 = peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
        cli.send_line("resign")
        peer.wait_for_game_over(gid, timeout=4.0)
        cli.send_line("quit")
        cli.wait_exit(timeout=2.0)
        if bad_ok and b1 == ["MOVE_BROADCAST", str(gid), "1", "7", "7"]:
            res.passed = True
            res.details = "5 invalid CLI coords rejected locally; valid move 7 7 sent seq=1 intact"
        else:
            res.details = f"bad_ok={bad_ok}, b1={b1}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t2_f5_02(suite):
    res = TestCaseResult("T2-F5-02", "2", "caro_client rejects occupied cell and out-of-turn move")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T2F502_peer")
    try:
        assert peer.register("t2f502_peer", "Pass123!")[0]
        assert peer.login("t2f502_peer", "Pass123!")[0]
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t2f502_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t2f502_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        cli.send_line("challenge t2f502_peer")
        req = peer.wait_for_challenge_req(timeout=3.0)
        assert req
        peer.respond_challenge(req[0], accept=True)
        gs = peer.wait_for_game_start(timeout=4.0)
        assert gs
        gid = gs[0]
        cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)
        cli.send_line("move 7 7")
        assert peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
        cli.wait_for_regex(r"waiting\.\.\.", timeout=3.0)

        # Out-of-turn move while O's turn
        p_oot = cli.mark()
        cli.send_line("move 8 8")
        ok_oot, _ = cli.wait_for_regex(r"(not your turn|wait|turn)", timeout=2.5, from_pos=p_oot)

        assert peer.send_move(gid, 2, 7, 8)[0]
        cli.wait_for_regex(r"TURN\s*#3", timeout=3.0)

        # Occupied cell (7,7)
        p_occ = cli.mark()
        cli.send_line("move 7 7")
        ok_occ, _ = cli.wait_for_regex(r"(occupied|taken|invalid|error)", timeout=2.5, from_pos=p_occ)

        # Valid seq=3 still works
        cli.send_line("move 6 7")
        b3 = peer.wait_for_move_broadcast(gid, seq=3, timeout=3.0)
        cli.send_line("resign")
        peer.wait_for_game_over(gid, timeout=4.0)
        cli.send_line("quit")
        cli.wait_exit(timeout=2.0)
        if ok_oot and ok_occ and b3 == ["MOVE_BROADCAST", str(gid), "3", "6", "7"]:
            res.passed = True
            res.details = "Out-of-turn and occupied moves rejected without corrupting expected_seq=3"
        else:
            res.details = f"ok_oot={ok_oot}, ok_occ={ok_occ}, b3={b3}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t2_f5_03(suite):
    res = TestCaseResult("T2-F5-03", "2", "caro_client handles unknown commands & pre-login restricted commands")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    try:
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        p = cli.mark()
        for cmd in ("online", "challenge bob", "rank", "log 1", "foobar"):
            cli.send_line(cmd)
            time.sleep(0.08)
        ok_msg, _ = cli.wait_for_regex(r"(log in|login|unknown)", timeout=2.5, from_pos=p)
        cli.send_line("register t2f503_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t2f503_cli Pass123!")
        ok_log, _ = cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        cli.send_line("quit")
        rc = cli.wait_exit(timeout=2.0)
        if ok_msg and ok_log and rc == 0:
            res.passed = True
            res.details = "Pre-login/unknown commands safely rejected; subsequent login and quit succeeded"
        else:
            res.details = f"ok_msg={ok_msg}, ok_log={ok_log}, rc={rc}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
    suite.record(res, t0)


def case_t2_f5_04(suite):
    res = TestCaseResult("T2-F5-04", "2", "caro_client handles unsolicited CHALLENGE_REQ while idle at prompt")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T2F504_peer")
    try:
        assert peer.register("t2f504_peer", "Pass123!")[0]
        assert peer.login("t2f504_peer", "Pass123!")[0]
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t2f504_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t2f504_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)

        p = cli.mark()
        assert peer.challenge("t2f504_cli")[0]
        ok_push, _ = cli.wait_for_regex(r"(INCOMING CHALLENGE|t2f504_peer)", timeout=3.0, from_pos=p)
        cli.send_line("accept")
        gs = peer.wait_for_game_start(timeout=4.0)
        ok_match, _ = cli.wait_for_regex(r"(MATCH STARTED|Match\s*#)", timeout=4.0, from_pos=p)
        if gs:
            peer.resign(gs[0])
            peer.wait_for_game_over(gs[0], timeout=4.0)
        cli.send_line("quit")
        cli.wait_exit(timeout=2.0)
        if ok_push and gs and ok_match:
            res.passed = True
            res.details = f"poll() surfaced unsolicited CHALLENGE_REQ immediately; accept started gid={gs[0]}"
        else:
            res.details = f"ok_push={ok_push}, gs={gs}, ok_match={ok_match}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t2_f5_05(suite):
    res = TestCaseResult("T2-F5-05", "2", "caro_client handles log <invalid_id> and rank -1 cleanly")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    try:
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t2f505_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t2f505_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)

        p1 = cli.mark()
        cli.send_line("log abc")
        ok1, _ = cli.wait_for_regex(r"(invalid|usage|error|not found|404|102)", timeout=3.0, from_pos=p1)
        p2 = cli.mark()
        cli.send_line("log 999999")
        ok2, _ = cli.wait_for_regex(r"(not found|error|404|failed)", timeout=3.0, from_pos=p2)
        p3 = cli.mark()
        cli.send_line("rank -1")
        ok3, _ = cli.wait_for_regex(r"(invalid|usage|error|102|@lobby|rank)", timeout=3.0, from_pos=p3)
        p4 = cli.mark()
        cli.send_line("online")
        ok4, _ = cli.wait_for_regex(r"t2f505_cli", timeout=3.0, from_pos=p4)
        cli.send_line("quit")
        rc = cli.wait_exit(timeout=2.0)
        if ok1 and ok2 and ok3 and ok4 and rc == 0:
            res.passed = True
            res.details = "Invalid log/rank inputs returned clean errors and preserved lobby state"
        else:
            res.details = f"ok=({ok1},{ok2},{ok3},{ok4}), rc={rc}, tail={cli.get_output()[-400:]}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
    suite.record(res, t0)


def case_t2_f5_06(suite):
    res = TestCaseResult("T2-F5-06", "2", "caro_client clean exit on stdin EOF (0) and server disconnect (1)")
    t0 = time.time()
    cli_eof = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    cli_kill = None
    proc = None
    try:
        # Part (a): stdin EOF -> exit 0
        cli_eof.start()
        cli_eof.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli_eof.close_stdin()
        rc_eof = cli_eof.wait_exit(timeout=3.0)

        # Part (b): isolated server killed -> non-zero exit (1)
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=True, log_suffix="t2f506")
        cli_kill = CaroCLIDriver(suite.client_bin, suite.host, suite.crash_port)
        cli_kill.start()
        cli_kill.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        suite.stop_isolated_server(proc, sigkill=True)
        proc = None
        rc_kill = cli_kill.wait_exit(timeout=3.0)
        ok_lost, _ = cli_kill.wait_for_regex(r"(connection lost|disconnected|closed)", timeout=1.0)
        if rc_eof == 0 and rc_kill is not None and rc_kill != 0 and ok_lost:
            res.passed = True
            res.details = f"stdin EOF exited {rc_eof}; server kill printed connection lost and exited {rc_kill}"
        else:
            res.details = f"rc_eof={rc_eof}, rc_kill={rc_kill}, ok_lost={ok_lost}, out={cli_kill.get_output()}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli_eof.terminate()
        if cli_kill:
            cli_kill.terminate()
        suite.stop_isolated_server(proc)
    suite.record(res, t0)
