import re
import time
from g4.cli import CaroCLIDriver
from g4.support import TestCaseResult


def case_t1_f5_01(suite):
    res = TestCaseResult("T1-F5-01", "1", "Interactive caro_client register + login + online list")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    try:
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        p = cli.mark()
        cli.send_line("register t1f501_u Pass123!")
        ok_reg, _ = cli.wait_for_regex(r"(registr|registered|success|ok|t1f501_u)", timeout=3.0, from_pos=p)
        p = cli.mark()
        cli.send_line("login t1f501_u Pass123!")
        ok_log, _ = cli.wait_for_regex(r"(login successful|logged in|@lobby)", timeout=3.0, from_pos=p)
        p = cli.mark()
        cli.send_line("online")
        ok_onl, _ = cli.wait_for_regex(r"t1f501_u", timeout=3.0, from_pos=p)
        cli.send_line("quit")
        rc = cli.wait_exit(timeout=3.0)
        if ok_reg and ok_log and ok_onl and rc == 0:
            res.passed = True
            res.details = "caro_client registered, logged in, listed t1f501_u online, and exited 0"
        else:
            res.details = f"ok_reg={ok_reg}, ok_log={ok_log}, ok_onl={ok_onl}, rc={rc}, out={cli.get_output()[-400:]}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
    suite.record(res, t0)


def case_t1_f5_02(suite):
    res = TestCaseResult("T1-F5-02", "1", "Interactive caro_client challenge + accept without invite_id")
    t0 = time.time()
    cli_a = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    cli_b = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    try:
        cli_a.start()
        cli_b.start()
        cli_a.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli_b.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        for drv, u in ((cli_a, "t1f502_a"), (cli_b, "t1f502_b")):
            drv.send_line(f"register {u} Pass123!")
            drv.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            drv.send_line(f"login {u} Pass123!")
            drv.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        p_b = cli_b.mark()
        cli_a.send_line("challenge t1f502_b")
        ok_inv, _ = cli_b.wait_for_regex(r"CHALLENGE.*t1f502_a", timeout=3.0, from_pos=p_b)
        p_a = cli_a.mark()
        p_b2 = cli_b.mark()
        cli_b.send_line("accept")
        ok_sa, ma = cli_a.wait_for_regex(r"(?:MATCH STARTED|Match\s*#)(\d+)?", timeout=4.0, from_pos=p_a)
        ok_sb, mb = cli_b.wait_for_regex(r"(?:MATCH STARTED|Match\s*#)(\d+)?", timeout=4.0, from_pos=p_b2)
        # Extract match id from buffer
        m_a = re.search(r"Match\s*#?(\d+)", cli_a.get_output(p_a), re.IGNORECASE)
        m_b = re.search(r"Match\s*#?(\d+)", cli_b.get_output(p_b2), re.IGNORECASE)
        cli_a.send_line("resign")
        cli_a.wait_for_regex(r"(game over|you lost|resign|@lobby)", timeout=4.0)
        cli_a.send_line("quit")
        cli_b.send_line("quit")
        cli_a.wait_exit(timeout=2.0)
        cli_b.wait_exit(timeout=2.0)
        if ok_inv and ok_sa and ok_sb and m_a and m_b and m_a.group(1) == m_b.group(1):
            res.passed = True
            res.details = f"Both caro_client instances started Match #{m_a.group(1)} and rendered board"
        else:
            res.details = f"inv={ok_inv}, sa={ok_sa}, sb={ok_sb}, m_a={m_a}, m_b={m_b}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli_a.terminate()
        cli_b.terminate()
    suite.record(res, t0)


def case_t1_f5_03(suite):
    res = TestCaseResult("T1-F5-03", "1", "Interactive caro_client move entry without manual seq (numeric & Gomoku)")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T1F503_peer")
    try:
        peer.register("t1f503_peer", "Pass123!")
        peer.login("t1f503_peer", "Pass123!")
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t1f503_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t1f503_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        cli.send_line("challenge t1f503_peer")
        req = peer.wait_for_challenge_req(timeout=3.0)
        assert req
        peer.respond_challenge(req[0], accept=True)
        gs = peer.wait_for_game_start(timeout=4.0)
        assert gs
        gid = gs[0]
        cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)

        p = cli.mark()
        cli.send_line("move 7 7")
        b1 = peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
        assert b1 == ["MOVE_BROADCAST", str(gid), "1", "7", "7"]
        ok_brd1, _ = cli.wait_for_regex(r"\[X\]", timeout=3.0, from_pos=p)
        assert peer.send_move(gid, 2, 7, 8)[0]
        cli.wait_for_regex(r"TURN\s*#3", timeout=3.0)
        p2 = cli.mark()
        # Gomoku coordinate H9 -> row=8, col=7
        cli.send_line("H9")
        b3 = peer.wait_for_move_broadcast(gid, seq=3, timeout=3.0)
        assert b3 == ["MOVE_BROADCAST", str(gid), "3", "8", "7"]
        ok_brd2, _ = cli.wait_for_regex(r"\[O\]", timeout=3.0, from_pos=p2)
        cli.send_line("resign")
        peer.wait_for_game_over(gid, timeout=4.0)
        cli.send_line("quit")
        cli.wait_exit(timeout=2.0)
        if ok_brd1 and ok_brd2:
            res.passed = True
            res.details = "caro_client auto-tracked seq=1 (7,7) and seq=3 (H9 -> 8,7) with no manual seq"
        else:
            res.details = f"ok_brd1={ok_brd1}, ok_brd2={ok_brd2}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t1_f5_04(suite):
    res = TestCaseResult("T1-F5-04", "1", "Interactive caro_client resign + end-of-game log & stats display")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T1F504_peer")
    try:
        peer.register("t1f504_peer", "Pass123!")
        peer.login("t1f504_peer", "Pass123!")
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t1f504_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t1f504_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        cli.send_line("challenge t1f504_peer")
        req = peer.wait_for_challenge_req(timeout=3.0)
        assert req
        peer.respond_challenge(req[0], accept=True)
        gs = peer.wait_for_game_start(timeout=4.0)
        assert gs
        gid = gs[0]
        cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)
        cli.send_line("move 7 7")
        peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
        p = cli.mark()
        cli.send_line("resign")
        go = peer.wait_for_game_over(gid, timeout=4.0)
        ok_go, _ = cli.wait_for_regex(r"(you lost|game\s*over|resign)", timeout=4.0, from_pos=p)
        ok_log, _ = cli.wait_for_regex(r"(game log|match log|\(7,\s*7\)|7,\s*7|t1f504_cli)", timeout=4.0, from_pos=p)
        ok_lob, _ = cli.wait_for_regex(r"@lobby", timeout=4.0, from_pos=p)
        cli.send_line("quit")
        rc = cli.wait_exit(timeout=2.0)
        if go and ok_go and ok_log and ok_lob and rc == 0:
            res.passed = True
            res.details = f"caro_client displayed resignation, end-of-game log for gid={gid}, and returned to @lobby"
        else:
            res.details = f"go={go}, ok_go={ok_go}, ok_log={ok_log}, ok_lob={ok_lob}, out={cli.get_output(p)[-500:]}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t1_f5_05(suite):
    res = TestCaseResult("T1-F5-05", "1", "Interactive caro_client rank & game log menu commands")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T1F505_peer")
    try:
        peer.register("t1f505_peer", "Pass123!")
        peer.login("t1f505_peer", "Pass123!")
        cli.start()
        cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli.send_line("register t1f505_cli Pass123!")
        cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
        cli.send_line("login t1f505_cli Pass123!")
        cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        cli.send_line("challenge t1f505_peer")
        req = peer.wait_for_challenge_req(timeout=3.0)
        assert req
        peer.respond_challenge(req[0], accept=True)
        gs = peer.wait_for_game_start(timeout=4.0)
        assert gs
        gid = gs[0]
        cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)
        cli.send_line("move 6 6")
        peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
        cli.send_line("resign")
        peer.wait_for_game_over(gid, timeout=4.0)
        cli.wait_for_regex(r"@lobby", timeout=4.0)

        p_rank = cli.mark()
        cli.send_line("rank 100")
        # Wait for the complete ranking row; the name alone can occur in ONLINE_LIST.
        row = r"#\d+\s*\|\s*t1f505_peer\s*\|\s*3\s*\|\s*1\s*\|\s*0\s*\|\s*0\s*\n"
        ok_rank, _ = cli.wait_for_regex(row, timeout=4.0, from_pos=p_rank)
        rank_out = cli.get_output(p_rank)
        peer_line_ok = any(("t1f505_peer" in ln and "3" in ln and "1" in ln) for ln in rank_out.splitlines())

        p_log = cli.mark()
        cli.send_line(f"log {gid}")
        ok_log_hdr, _ = cli.wait_for_regex(rf"(#?{gid}|t1f505_cli)", timeout=4.0, from_pos=p_log)
        ok_log_mv, _ = cli.wait_for_regex(r"(6\s*,\s*6|6\s+6|\(\s*6,\s*6\))", timeout=4.0, from_pos=p_log)
        cli.send_line("quit")
        rc = cli.wait_exit(timeout=2.0)
        if ok_rank and peer_line_ok and ok_log_hdr and ok_log_mv and rc == 0:
            res.passed = True
            res.details = f"caro_client rank and log {gid} commands rendered leaderboard & move history cleanly"
        else:
            res.details = f"ok_rank={ok_rank}, peer_line_ok={peer_line_ok}, ok_log_hdr={ok_log_hdr}, ok_log_mv={ok_log_mv}, out={cli.get_output(p_rank)[-600:]}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t1_f5_06(suite):
    res = TestCaseResult("T1-F5-06", "1", "Interactive caro_client help (rank/log, no manual seq) & board redraw")
    t0 = time.time()
    cli = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    peer = suite.make_client("T1F506_peer")
    try:
        assert peer.register("t1f506_peer", "Pass123!")[0]
        assert peer.login("t1f506_peer", "Pass123!")[0]
        cli.start()
        assert cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)[0]
        cli.send_line("register t1f506_cli Pass123!")
        assert cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)[0]
        cli.send_line("login t1f506_cli Pass123!")
        assert cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)[0]

        # Lobby help: rank, log, and no manual <seq>/[seq]
        p_hl = cli.mark()
        cli.send_line("help")
        assert cli.wait_for_regex(r"quit\s*/\s*exit", timeout=3.0, from_pos=p_hl)[0]
        assert cli.wait_for_regex(r"@lobby", timeout=3.0, from_pos=p_hl)[0]
        help_lobby = cli.get_output(p_hl)
        ok_hl_rank = bool(re.search(r"\brank\b", help_lobby, re.IGNORECASE))
        ok_hl_log = bool(re.search(r"\blog\b", help_lobby, re.IGNORECASE))
        ok_hl_noseq = not re.search(r"<seq>|\[seq\]", help_lobby, re.IGNORECASE)

        # Challenge, accept & play 2 opening moves
        cli.send_line("challenge t1f506_peer")
        req = peer.wait_for_challenge_req(timeout=3.0)
        assert req
        peer.respond_challenge(req[0], accept=True)
        gs = peer.wait_for_game_start(timeout=4.0)
        assert gs
        gid = gs[0]
        assert cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)[0]
        cli.send_line("move 7 7")
        b1 = peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
        assert b1 == ["MOVE_BROADCAST", str(gid), "1", "7", "7"]
        assert peer.send_move(gid, 2, 7, 8)[0]
        assert cli.wait_for_regex(r"TURN\s*#3", timeout=3.0)[0]

        # In-game help: 2-coord move, no manual <seq>, board/draw/accept_draw/decline_draw/resign
        p_hg = cli.mark()
        cli.send_line("help")
        assert cli.wait_for_regex(r"quit\s*/\s*exit", timeout=3.0, from_pos=p_hg)[0]
        assert cli.wait_for_regex(r"TURN\s*#3", timeout=3.0, from_pos=p_hg)[0]
        help_game = cli.get_output(p_hg)
        ok_hg_move = bool(re.search(r"move\s+(?:<row>\s+<col>|<x>\s+<y>)", help_game, re.IGNORECASE))
        ok_hg_noseq = not re.search(r"<seq>|\[seq\]", help_game, re.IGNORECASE)
        ok_hg_cmds = all(
            re.search(rf"\b{kw}\b", help_game, re.IGNORECASE)
            for kw in ("board", "draw", "accept_draw", "decline_draw", "resign")
        )

        # board redraw during active match
        p_brd = cli.mark()
        cli.send_line("board")
        assert cli.wait_for_regex(r"YOUR TURN", timeout=3.0, from_pos=p_brd)[0]
        assert cli.wait_for_regex(r"TURN\s*#3", timeout=3.0, from_pos=p_brd)[0]
        brd_out = cli.get_output(p_brd)
        ok_brd_hdr = bool(re.search(rf"MATCH\s*#{gid}\b", brd_out, re.IGNORECASE))
        ok_brd_cols = bool(re.search(r"00\s+01\s+02.*13\s+14", brd_out))
        ok_brd_rows = all(re.search(rf"^{r:02d}\s*\|", brd_out, re.MULTILINE) for r in range(15))
        ok_brd_stones = bool(re.search(r"^07\s*\|.*X.*\[O\]", brd_out, re.MULTILINE))

        cli.send_line("resign")
        assert peer.wait_for_game_over(gid, timeout=4.0)
        assert cli.wait_for_regex(r"@lobby", timeout=4.0)[0]
        cli.send_line("quit")
        rc = cli.wait_exit(timeout=2.0)

        if (
            ok_hl_rank and ok_hl_log and ok_hl_noseq
            and ok_hg_move and ok_hg_noseq and ok_hg_cmds
            and ok_brd_hdr and ok_brd_cols and ok_brd_rows and ok_brd_stones
            and rc == 0
        ):
            res.passed = True
            res.details = f"caro_client lobby/in-game help (rank/log, no manual seq) & 15x15 board redraw verified for gid={gid}"
        else:
            res.details = (
                f"lobby=({ok_hl_rank},{ok_hl_log},{ok_hl_noseq}) "
                f"game=({ok_hg_move},{ok_hg_noseq},{ok_hg_cmds}) "
                f"board=({ok_brd_hdr},{ok_brd_cols},{ok_brd_rows},{ok_brd_stones}) rc={rc}"
            )
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli.terminate()
        peer.close()
    suite.record(res, t0)


def case_t1_f5_07(suite):
    res = TestCaseResult("T1-F5-07", "1", "Interactive caro_client draw offer, decline_draw & accept_draw flow")
    t0 = time.time()
    cli_a = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    cli_b = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    try:
        cli_a.start()
        cli_b.start()
        assert cli_a.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)[0]
        assert cli_b.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)[0]
        for drv, u in ((cli_a, "t1f507_a"), (cli_b, "t1f507_b")):
            drv.send_line(f"register {u} Pass123!")
            assert drv.wait_for_regex(r"(registr|success|ok)", timeout=3.0)[0]
            drv.send_line(f"login {u} Pass123!")
            assert drv.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)[0]

        p_ch = cli_a.mark()
        p_b0 = cli_b.mark()
        cli_a.send_line("challenge t1f507_b")
        assert cli_b.wait_for_regex(r"INCOMING CHALLENGE", timeout=3.0, from_pos=p_b0)[0]
        cli_b.send_line("accept")
        assert cli_a.wait_for_regex(r"MATCH STARTED", timeout=4.0, from_pos=p_ch)[0]
        assert cli_b.wait_for_regex(r"MATCH STARTED", timeout=4.0, from_pos=p_b0)[0]
        m_gid = re.search(r"Match\s*#?(\d+)", cli_a.get_output(p_ch), re.IGNORECASE)
        assert m_gid, f"Could not extract Match ID from: {cli_a.get_output(p_ch)[-300:]}"
        gid = int(m_gid.group(1))

        assert cli_a.wait_for_regex(r"TURN\s*#1", timeout=4.0, from_pos=p_ch)[0]
        cli_a.send_line("move 7 7")
        assert cli_b.wait_for_regex(r"TURN\s*#2", timeout=4.0, from_pos=p_b0)[0]
        cli_b.send_line("move 7 8")
        assert cli_a.wait_for_regex(r"TURN\s*#3", timeout=4.0)[0]

        # Offer + Decline (draw -> decline_draw)
        p_a1 = cli_a.mark()
        p_b1 = cli_b.mark()
        cli_a.send_line("draw")
        assert cli_a.wait_for_regex(r"draw offer sent", timeout=3.0, from_pos=p_a1)[0]
        assert cli_b.wait_for_regex(r"DRAW OFFER", timeout=4.0, from_pos=p_b1)[0]
        p_a2 = cli_a.mark()
        p_b2 = cli_b.mark()
        cli_b.send_line("decline_draw")
        assert cli_b.wait_for_regex(r"declined draw offer|continuing match", timeout=3.0, from_pos=p_b2)[0]
        assert cli_a.wait_for_regex(r"declined your draw offer|match continues", timeout=4.0, from_pos=p_a2)[0]

        # Continued play post-decline
        cli_a.send_line("move 6 7")
        assert cli_b.wait_for_regex(r"TURN\s*#4", timeout=4.0, from_pos=p_b2)[0]
        cli_b.send_line("move 6 8")
        assert cli_a.wait_for_regex(r"TURN\s*#5", timeout=4.0, from_pos=p_a2)[0]

        # Second offer + Accept (offer_draw -> accept_draw)
        p_a3 = cli_a.mark()
        p_b3 = cli_b.mark()
        cli_a.send_line("offer_draw")
        assert cli_b.wait_for_regex(r"DRAW OFFER", timeout=4.0, from_pos=p_b3)[0]
        cli_b.send_line("accept_draw")
        assert cli_a.wait_for_regex(r"(match draw|ended in a draw)", timeout=5.0, from_pos=p_a3)[0]
        assert cli_a.wait_for_regex(r"@lobby", timeout=5.0, from_pos=p_a3)[0]
        assert cli_b.wait_for_regex(r"(match draw|ended in a draw)", timeout=5.0, from_pos=p_b3)[0]
        assert cli_b.wait_for_regex(r"@lobby", timeout=5.0, from_pos=p_b3)[0]

        grow = suite.db.get_game(gid)
        mvs = suite.db.get_moves(gid)
        ua = suite.db.get_user("t1f507_a")
        ub = suite.db.get_user("t1f507_b")
        cli_a.send_line("quit")
        cli_b.send_line("quit")
        rc_a = cli_a.wait_exit(timeout=2.0)
        rc_b = cli_b.wait_exit(timeout=2.0)
        if (
            grow and grow[3] == "FINISHED" and grow[4] == "DRAW"
            and grow[5] == "MUTUAL_AGREEMENT" and grow[6] is None
            and len(mvs) == 4
            and ua and ua[4:] == (1, 0, 1, 0)
            and ub and ub[4:] == (1, 0, 1, 0)
            and rc_a == 0 and rc_b == 0
        ):
            res.passed = True
            res.details = f"Interactive draw->decline_draw->play->offer_draw->accept_draw settled gid={gid} as DRAW (+1/+1)"
        else:
            res.details = f"grow={grow}, moves={len(mvs)}, ua={ua}, ub={ub}, rc=({rc_a},{rc_b})"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli_a.terminate()
        cli_b.terminate()
    suite.record(res, t0)
