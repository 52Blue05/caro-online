import time
from g4.support import TestCaseResult


def case_t1_f2_01(suite):
    res = TestCaseResult("T1-F2-01", "1", "Challenge, accept & persistent ONGOING game creation + disk log")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f201", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        grow = suite.db.get_game(gid)
        content, _ = suite.parse_disk_game_log(gid)
        if (
            grow and grow[3] == "ONGOING"
            and grow[1] == pX.user_id and grow[2] == pO.user_id
            and f"Match ID   : {gid}" in content
            and pX.username in content and pO.username in content
        ):
            res.passed = True
            res.details = f"gid={gid} ONGOING in DB and logs/game_{gid}.log initialized"
        else:
            res.details = f"grow={grow}, log_len={len(content)}"
        pX.resign(gid)
        pX.wait_for_game_over(gid, timeout=4.0)
        pO.wait_for_game_over(gid, timeout=4.0)
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f2_02(suite):
    res = TestCaseResult("T1-F2-02", "1", "Sequential move execution (MOVE_ACK + MOVE_BROADCAST + DB moves)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f202", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        moves = [(7, 7), (7, 8), (6, 7)]
        suite.play_moves(gid, pX, pO, moves)
        db_moves = suite.db.get_moves(gid)
        expected = [
            (1, pX.user_id, "X", 7, 7, pX.username),
            (2, pO.user_id, "O", 7, 8, pO.username),
            (3, pX.user_id, "X", 6, 7, pX.username),
        ]
        if db_moves == expected:
            res.passed = True
            res.details = f"3 moves verified across MOVE_ACK, MOVE_BROADCAST, and DB moves for gid={gid}"
        else:
            res.details = f"DB moves mismatch: got={db_moves}, expected={expected}"
        pX.resign(gid)
        pX.wait_for_game_over(gid, timeout=4.0)
        pO.wait_for_game_over(gid, timeout=4.0)
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f2_03(suite):
    res = TestCaseResult("T1-F2-03", "1", "5-in-a-row win settlement (WIN +3 / LOSS +0)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f203", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        moves = [(7, 0), (0, 0), (7, 1), (0, 1), (7, 2), (0, 2), (7, 3), (0, 3), (7, 4)]
        suite.play_moves(gid, pX, pO, moves)
        go_x = pX.wait_for_game_over(gid, timeout=5.0)
        go_o = pO.wait_for_game_over(gid, timeout=5.0)
        grow = suite.db.get_game(gid)
        ux = suite.db.get_user(pX.username)
        uo = suite.db.get_user(pO.username)
        if (
            go_x == ["GAME_OVER", str(gid), "WIN", pX.username, "FIVE_IN_A_ROW"]
            and go_o == go_x
            and grow and grow[3] == "FINISHED" and grow[4] == "WIN"
            and grow[5] == "FIVE_IN_A_ROW" and grow[6] == pX.user_id and grow[8] is not None
            and ux and ux[4:] == (3, 1, 0, 0)
            and uo and uo[4:] == (0, 0, 0, 1)
        ):
            res.passed = True
            res.details = f"gid={gid} WIN FIVE_IN_A_ROW settled: X=(3,1,0,0), O=(0,0,0,1)"
        else:
            res.details = f"go_x={go_x}, go_o={go_o}, grow={grow}, ux={ux}, uo={uo}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f2_04(suite):
    res = TestCaseResult("T1-F2-04", "1", "Mutual draw settlement (DRAW +1 / +1)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f204", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
        pX.offer_draw(gid)
        offer = pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=3.0)
        if not offer:
            raise RuntimeError("Opponent did not receive OFFER_DRAW")
        pO.respond_draw(gid, accept=True)
        go_x = pX.wait_for_game_over(gid, timeout=5.0)
        go_o = pO.wait_for_game_over(gid, timeout=5.0)
        grow = suite.db.get_game(gid)
        ux = suite.db.get_user(pX.username)
        uo = suite.db.get_user(pO.username)
        if (
            go_x == ["GAME_OVER", str(gid), "DRAW", "NONE", "MUTUAL_AGREEMENT"]
            and go_o == go_x
            and grow and grow[3] == "FINISHED" and grow[4] == "DRAW" and grow[6] is None
            and ux and ux[4:] == (1, 0, 1, 0)
            and uo and uo[4:] == (1, 0, 1, 0)
        ):
            res.passed = True
            res.details = f"gid={gid} DRAW MUTUAL_AGREEMENT settled: X=(1,0,1,0), O=(1,0,1,0)"
        else:
            res.details = f"go_x={go_x}, go_o={go_o}, grow={grow}, ux={ux}, uo={uo}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f2_05(suite):
    res = TestCaseResult("T1-F2-05", "1", "Resignation settlement (RESIGN +3 / +0)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f205", 2)
        gid, pX, pO = suite.start_match(clients[0], clients[1])
        suite.play_moves(gid, pX, pO, [(5, 5), (5, 6)])
        pX.resign(gid)
        go_x = pX.wait_for_game_over(gid, timeout=5.0)
        go_o = pO.wait_for_game_over(gid, timeout=5.0)
        grow = suite.db.get_game(gid)
        ux = suite.db.get_user(pX.username)
        uo = suite.db.get_user(pO.username)
        if (
            go_x == ["GAME_OVER", str(gid), "RESIGN", pO.username, "RESIGNATION"]
            and go_o == go_x
            and grow and grow[3] == "FINISHED" and grow[4] == "RESIGN" and grow[6] == pO.user_id
            and uo and uo[4:] == (3, 1, 0, 0)
            and ux and ux[4:] == (0, 0, 0, 1)
        ):
            res.passed = True
            res.details = f"gid={gid} RESIGN settled: winner O=(3,1,0,0), loser X=(0,0,0,1)"
        else:
            res.details = f"go_x={go_x}, grow={grow}, ux={ux}, uo={uo}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
