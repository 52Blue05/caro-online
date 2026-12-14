import re
import time
from g4.cli import CaroCLIDriver
from g4.client import G4TestClient
from g4.support import (
    DBVerifier,
    ExternalWriteLock,
    PROTO_MAX_PAYLOAD_SIZE,
    TestCaseResult,
    build_225_draw_moves,
    get_open_fd_count,
)
from typing import List


def case_t4_04(suite):
    res = TestCaseResult("T4-04", "4", "Transient SQLITE_BUSY contention under 4 active matches & recovery")
    t0 = time.time()
    clients = []
    lock = ExternalWriteLock(suite.db_path)
    try:
        clients = suite.reg_and_login("t4_04", 10)
        # 4 active matches (0..7) + pair (8,9) for pending CREATE_GAME during BUSY
        matches = [suite.start_match(clients[2 * i], clients[2 * i + 1]) for i in range(4)]
        for gid, pX, pO in matches:
            suite.play_moves(gid, pX, pO, [(7, 7), (7, 8)])

        assert clients[8].challenge(clients[9].username)[0]
        req89 = clients[9].wait_for_challenge_req(timeout=3.0)
        assert req89

        lock.acquire()
        try:
            # Concurrent MOVE (M0), RESIGN (M1), MOVE (M2), CREATE_GAME (8v9) under BUSY.
            # Server serializes DB writes on a single worker thread; under 5000ms busy_timeout,
            # 4 failing ops can take ~20s+ regardless of poll() arrival order.
            matches[0][1].send_raw(f"MOVE\t{matches[0][0]}\t3\t6\t7")
            matches[1][1].resign(matches[1][0])
            matches[2][1].send_raw(f"MOVE\t{matches[2][0]}\t3\t6\t7")
            clients[9].respond_challenge(req89[0], accept=True)

            e0 = None
            e2 = None
            e8 = None
            e1_err = None
            false_go1 = None
            deadline = time.time() + 28.0
            while time.time() < deadline and (e0 is None or e2 is None or e8 is None):
                if e0 is None:
                    e0 = matches[0][1].wait_for_cmd_or_err("MOVE_ACK", req_id=matches[0][0], timeout=0.05)
                if e2 is None:
                    e2 = matches[2][1].wait_for_cmd_or_err("MOVE_ACK", req_id=matches[2][0], timeout=0.05)
                if e8 is None:
                    e8 = (
                        clients[8].wait_for_msg("ERR", timeout=0.05)
                        or clients[9].wait_for_msg("ERR", timeout=0.05)
                    )
                if false_go1 is None:
                    false_go1 = (
                        matches[1][1].wait_for_game_over(matches[1][0], timeout=0.05)
                        or matches[1][2].wait_for_game_over(matches[1][0], timeout=0.05)
                    )
                if e1_err is None:
                    e1_err = (
                        matches[1][1].wait_for_msg("ERR", timeout=0.05)
                        or matches[1][2].wait_for_msg("ERR", timeout=0.05)
                    )

            # If M1 RESIGN was queued 4th or uses deferred retry, ensure at least one full
            # busy_timeout window passes (and check no false GAME_OVER) before releasing lock.
            if e1_err is None and false_go1 is None:
                m1_deadline = time.time() + 6.0
                while time.time() < m1_deadline:
                    false_go1 = (
                        matches[1][1].wait_for_game_over(matches[1][0], timeout=0.1)
                        or matches[1][2].wait_for_game_over(matches[1][0], timeout=0.1)
                    )
                    e1_err = (
                        matches[1][1].wait_for_msg("ERR", timeout=0.05)
                        or matches[1][2].wait_for_msg("ERR", timeout=0.05)
                    )
                    if e1_err is not None or false_go1 is not None:
                        break

            assert not false_go1, f"False pre-commit GAME_OVER on M1: {false_go1}"
            assert G4TestClient.parse_err(e0 or [])[1] == 501, f"M0 expected ERR 501, got {e0}"
            assert G4TestClient.parse_err(e2 or [])[1] == 501, f"M2 expected ERR 501, got {e2}"
            assert G4TestClient.parse_err(e8 or [])[1] == 501, f"8v9 expected ERR 501, got {e8}"
        finally:
            lock.release()

        time.sleep(0.3)
        # Recover and finish all 4 matches + retry pair 8v9
        assert matches[0][1].send_move(matches[0][0], 3, 6, 7, timeout=4.0)[0]
        assert matches[0][2].wait_for_move_broadcast(matches[0][0], seq=3, timeout=4.0)
        matches[0][1].resign(matches[0][0])

        if suite.db.get_game(matches[1][0])[3] == "ONGOING":
            matches[1][1].resign(matches[1][0])

        assert matches[2][1].send_move(matches[2][0], 3, 6, 7, timeout=4.0)[0]
        assert matches[2][2].wait_for_move_broadcast(matches[2][0], seq=3, timeout=4.0)
        matches[2][1].resign(matches[2][0])

        matches[3][1].resign(matches[3][0])

        for gid, pX, pO in matches:
            assert pX.wait_for_game_over(gid, timeout=5.0)
            assert pO.wait_for_game_over(gid, timeout=5.0)
            assert suite.db.get_game(gid)[3] == "FINISHED"

        g5 = suite.play_quick_win(clients[8], clients[9])
        assert suite.db.get_game(g5)[3] == "FINISHED"
        res.passed = True
        res.details = "4 active matches + pending CREATE_GAME survived 5s+ SQLITE_BUSY and completed cleanly on retry"
    except Exception as e:
        lock.release()
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t4_05(suite):
    res = TestCaseResult("T4-05", "4", "Full interactive caro_client E2E workflow + rank & log")
    t0 = time.time()
    cli_a = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    cli_b = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    try:
        cli_a.start()
        cli_b.start()
        cli_a.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        cli_b.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
        for drv, u in ((cli_a, "t4_05_a"), (cli_b, "t4_05_b")):
            drv.send_line(f"register {u} Pass123!")
            drv.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            drv.send_line(f"login {u} Pass123!")
            drv.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
        p_on = cli_a.mark()
        cli_a.send_line("online")
        assert cli_a.wait_for_regex(r"t4_05_b", timeout=3.0, from_pos=p_on)[0]

        p_ch = cli_a.mark()
        cli_a.send_line("challenge t4_05_b")
        assert cli_b.wait_for_regex(r"INCOMING CHALLENGE", timeout=3.0)[0]
        cli_b.send_line("accept")
        assert cli_a.wait_for_regex(r"MATCH STARTED", timeout=4.0, from_pos=p_ch)[0]
        assert cli_b.wait_for_regex(r"MATCH STARTED", timeout=4.0)[0]
        m_gid = re.search(r"Match\s*#?(\d+)", cli_a.get_output(p_ch), re.IGNORECASE)
        assert m_gid
        gid = int(m_gid.group(1))

        # Play 9 moves via caro_client (mix numeric + Gomoku coords; A wins at (7,4) == E8)
        x_inputs = ["move 7 0", "move 7 1", "7 2", "7 3", "E8"]
        o_inputs = ["move 0 0", "0 1", "C1", "D1"]
        for i in range(5):
            assert cli_a.wait_for_regex(rf"TURN\s*#{2*i + 1}", timeout=4.0)[0]
            cli_a.send_line(x_inputs[i])
            if i < 4:
                assert cli_b.wait_for_regex(rf"TURN\s*#{2*i + 2}", timeout=4.0)[0]
                cli_b.send_line(o_inputs[i])

        assert cli_a.wait_for_regex(r"(you won|five_in_a_row)", timeout=5.0)[0]
        assert cli_b.wait_for_regex(r"(you lost|five_in_a_row)", timeout=5.0)[0]
        assert cli_a.wait_for_regex(r"@lobby", timeout=4.0)[0]
        assert cli_b.wait_for_regex(r"@lobby", timeout=4.0)[0]

        pa = cli_a.mark()
        cli_a.send_line("rank")
        assert cli_a.wait_for_regex(r"t4_05_a", timeout=4.0, from_pos=pa)[0]
        pl = cli_a.mark()
        cli_a.send_line(f"log {gid}")
        assert cli_a.wait_for_regex(r"(7\s*,\s*4|7\s+4|\(\s*7,\s*4\))", timeout=4.0, from_pos=pl)[0]

        cli_a.send_line("quit")
        cli_b.send_line("quit")
        rc_a = cli_a.wait_exit(timeout=3.0)
        rc_b = cli_b.wait_exit(timeout=3.0)
        db_mvs = suite.db.get_moves(gid)
        ua = suite.db.get_user("t4_05_a")
        ub = suite.db.get_user("t4_05_b")
        if rc_a == 0 and rc_b == 0 and len(db_mvs) == 9 and ua[4:] == (3, 1, 0, 0) and ub[4:] == (0, 0, 0, 1):
            res.passed = True
            res.details = f"2 real caro_client processes completed gid={gid} (numeric+Gomoku), rank, log, and exited 0"
        else:
            res.details = f"rc=({rc_a},{rc_b}), mvs={len(db_mvs)}, ua={ua}, ub={ub}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        cli_a.terminate()
        cli_b.terminate()
    suite.record(res, t0)


def case_t4_06(suite):
    res = TestCaseResult("T4-06", "4", "20-client presence & 10-match concurrency workload + FD baseline")
    t0 = time.time()
    clients: List[G4TestClient] = []
    try:
        warm = suite.make_client("T4_06_warm")
        warm.register("t4_06_warm", "Pass123!")
        warm.close()
        time.sleep(0.25)
        base_fds = get_open_fd_count(suite.server_pid)

        clients = suite.reg_and_login("t4_06", 20)
        time.sleep(0.2)
        ok_ol, cnt_ol, states, _ = clients[0].get_online(timeout=4.0)
        assert ok_ol and cnt_ol >= 20 and all(states.get(f"t4_06_{i:02d}") == "LOBBY" for i in range(1, 21))

        matches = [suite.start_match(clients[2 * i], clients[2 * i + 1]) for i in range(10)]
        assert len({m[0] for m in matches}) == 10

        # 6 moves per match (60 moves total), then mix wins (0..3), draws (4..6), resigns (7..9)
        opening = [(6, 0), (0, 0), (6, 1), (0, 1), (6, 2), (0, 2)]
        for step, (r, c) in enumerate(opening):
            seq = step + 1
            for gid, pX, pO in matches:
                mover = pX if seq % 2 == 1 else pO
                other = pO if mover is pX else pX
                assert mover.send_move(gid, seq, r, c, timeout=5.0)[0]
                assert other.wait_for_move_broadcast(gid, seq=seq, timeout=5.0)

        for idx, (gid, pX, pO) in enumerate(matches):
            if idx < 4:
                suite.play_moves(gid, pX, pO, [(6, 3), (0, 3), (6, 4)], start_seq=7, timeout=5.0)
            elif idx < 7:
                pX.offer_draw(gid)
                assert pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=4.0)
                pO.respond_draw(gid, accept=True)
            else:
                pX.resign(gid)
            assert pX.wait_for_game_over(gid, timeout=6.0)
            assert pO.wait_for_game_over(gid, timeout=6.0)

        ok_lb, _, rows, _ = clients[0].get_leaderboard(limit=500, offset=0, timeout=5.0)
        assert ok_lb
        t46_names = {f"t4_06_{i:02d}" for i in range(1, 21)}
        t46_rows = [r for r in rows if r["username"] in t46_names]
        # 7 wins * 3 + 3 draws * 2 = 27 pts
        assert len(t46_rows) == 20 and sum(r["points"] for r in t46_rows) == 27

        for cl in clients:
            cl.close()
        clients = []
        time.sleep(0.4)
        end_fds = get_open_fd_count(suite.server_pid)
        if base_fds is None or end_fds == base_fds:
            res.passed = True
            res.details = f"20 clients / 10 concurrent matches settled (27pts); FDs returned to baseline={base_fds}"
        else:
            res.details = f"FD leak detected: base={base_fds}, end={end_fds}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t4_07(suite):
    res = TestCaseResult("T4-07", "4", "Long-match (>4096B log) chunked delivery & post-restart cross-ref")
    t0 = time.time()
    proc = None
    clients = []
    try:
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=True, log_suffix="t4_07")
        clients = suite.reg_and_login("t4_07", 2, port=suite.crash_port)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        moves = build_225_draw_moves()[:120]
        suite.play_moves(gid, pX, pO, moves, timeout=5.0)
        pX.resign(gid)
        assert pX.wait_for_game_over(gid, timeout=6.0)
        assert pO.wait_for_game_over(gid, timeout=6.0)

        pX.clear_received_msgs()
        pO.clear_received_msgs()
        ok_px, sx, mx, _ = pX.collect_game_log(0, gid, timeout=10.0)
        ok_po, so, mo, _ = pO.collect_game_log(0, gid, timeout=10.0)
        # Note clear_received_msgs above cleared buffer before collect_game_log only if push wasn't already queued;
        # collect_game_log reads from rx_queue, so check get_game_log explicitly for frame-size measurement too!
        pX.clear_received_msgs()
        ok_q1, sq1, mq1, _ = pX.get_game_log(gid, timeout=10.0)
        sizes_before = pX.get_frame_sizes()
        assert ok_px and ok_po and ok_q1 and sx and so and sq1
        assert len(mx) == len(mo) == len(mq1) == 120
        assert sum(sizes_before) > PROTO_MAX_PAYLOAD_SIZE
        assert all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes_before)

        for cl in clients:
            cl.close()
        clients = []
        suite.stop_isolated_server(proc, sigkill=False)
        proc = suite.start_isolated_server(suite.crash_port, suite.crash_db, clean_db=False, log_suffix="t4_07")

        q = suite.make_client("T4_07_q", port=suite.crash_port)
        clients = [q]
        assert q.login("t4_07_01", "Pass123!")[0]
        ok_q2, sq2, mq2, _ = q.get_game_log(gid, timeout=10.0)
        sizes_after = q.get_frame_sizes()
        cdb = DBVerifier(suite.crash_db)
        db_mvs = cdb.get_moves(gid)
        _, disk_mvs = suite.parse_disk_game_log(gid)
        wire_mvs = [(m["seq"], m["stone"], m["username"], m["row"], m["col"]) for m in mq2]
        db_cmp = [(m[0], m[2], m[5], m[3], m[4]) for m in db_mvs]
        if (
            ok_q2 and sq2 and sq2["total_moves"] == 120
            and wire_mvs == db_cmp == disk_mvs
            and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes_after)
        ):
            res.passed = True
            res.details = f"120-move match ({sum(sizes_before)}B wire) matched 100% pre/post-restart across wire, DB, and disk"
        else:
            res.details = f"ok_q2={ok_q2}, len(wire)={len(wire_mvs)}, len(db)={len(db_cmp)}, len(disk)={len(disk_mvs)}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
        suite.stop_isolated_server(proc)
    suite.record(res, t0)
