import time
from g3.support import COLOR_CYAN, TestCaseResult


def run_tier1_features(suite):
    suite.logger.raw_log("\n" + "=" * 80)
    suite.logger.log(">>> EXECUTING TIER 1: FEATURE COVERAGE (HAPPY PATH)", COLOR_CYAN)
    suite.logger.raw_log("=" * 80)

    # TC-T1-01: User Registration
    res = TestCaseResult("TC-T1-01", "Tier 1: Feature Coverage", "User Registration with valid credentials")
    t0 = time.time()
    c1 = suite.make_client("T1_C1")
    try:
        ok, resp = c1.register("user_t1_01", "Pass123!_Alpha")
        if ok and len(resp) >= 2:
            res.passed = True
            res.details = f"Registration succeeded: {resp}"
        else:
            res.details = f"Expected OK, received: {resp}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
    suite.record_result(res, t0)

    # TC-T1-02: User Login
    res = TestCaseResult("TC-T1-02", "Tier 1: Feature Coverage", "User Login with registered credentials")
    t0 = time.time()
    c1 = suite.make_client("T1_C2")
    try:
        # Ensure isolated user account exists regardless of test execution order
        c1.register("user_t1_02", "Pass123!_Beta")
        ok, resp = c1.login("user_t1_02", "Pass123!_Beta")
        if ok:
            res.passed = True
            res.details = f"Login succeeded: {resp}, username: {c1.username}"
        else:
            res.details = f"Expected OK, received: {resp}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
    suite.record_result(res, t0)

    # TC-T1-03: Challenge Invitation Flow
    res = TestCaseResult("TC-T1-03", "Tier 1: Feature Coverage", "Challenge invitation dispatched and received")
    t0 = time.time()
    c1 = suite.make_client("T1_Ch1")
    c2 = suite.make_client("T1_Ch2")
    try:
        c1.register("user_t1_ch1", "Pass123!_Ch1")
        c1.login("user_t1_ch1", "Pass123!_Ch1")
        c2.register("user_t1_ch2", "Pass123!_Ch2")
        c2.login("user_t1_ch2", "Pass123!_Ch2")

        ok, chal_resp = c1.challenge("user_t1_ch2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)

        if ok and ch_req:
            invite_id_t1, challenger = ch_req
            # Cleanly decline invite to restore both players to unreserved state
            c2.respond_challenge(invite_id_t1, accept=False)
            res.passed = True
            res.details = f"Challenge OK to P1 ({chal_resp}); P2 received CHALLENGE_REQ: invite_id={invite_id_t1}, from={challenger}"
        else:
            res.details = f"Challenge dispatch failed. P1 resp: {chal_resp}, P2 req: {ch_req}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T1-04: Challenge Acceptance & Match Start
    res = TestCaseResult("TC-T1-04", "Tier 1: Feature Coverage", "Challenge accepted, match allocated and GAME_START pushed")
    t0 = time.time()
    c1 = suite.make_client("T1_Acc1")
    c2 = suite.make_client("T1_Acc2")
    try:
        c1.register("user_t1_acc1", "Pass123!_Acc1")
        c1.login("user_t1_acc1", "Pass123!_Acc1")
        c2.register("user_t1_acc2", "Pass123!_Acc2")
        c2.login("user_t1_acc2", "Pass123!_Acc2")

        c1.challenge("user_t1_acc2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            inv_id, _ = ch_req
            c2.respond_challenge(inv_id, accept=True)
            gs1 = c1.wait_for_game_start(timeout=3.0)
            gs2 = c2.wait_for_game_start(timeout=3.0)
            if gs1 and gs2 and gs1[0] == gs2[0]:
                roles = {gs1[1], gs2[1]}
                if roles == {"X", "O"}:
                    res.passed = True
                    res.details = f"Game started cleanly: game_id={gs1[0]}, P1={gs1[1]}, P2={gs2[1]}"
                else:
                    res.details = f"Invalid role distribution: {roles}"
                # Conclude match cleanly to prevent lingering in-game state
                c1.resign(gs1[0])
                c1.wait_for_game_over(gs1[0], timeout=2.0)
                c2.wait_for_game_over(gs1[0], timeout=2.0)
            else:
                res.details = f"GAME_START mismatch or missing: P1={gs1}, P2={gs2}"
        else:
            res.details = "No CHALLENGE_REQ received"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T1-05: In-Game Valid Move with ACK & Opponent Broadcast
    res = TestCaseResult("TC-T1-05", "Tier 1: Feature Coverage", "Valid move generates MOVE_ACK to mover and MOVE_BROADCAST to opponent")
    t0 = time.time()
    c1 = suite.make_client("T1_Mv1")
    c2 = suite.make_client("T1_Mv2")
    try:
        c1.register("user_t1_mv1", "Pass123!_Mv1")
        c1.login("user_t1_mv1", "Pass123!_Mv1")
        c2.register("user_t1_mv2", "Pass123!_Mv2")
        c2.login("user_t1_mv2", "Pass123!_Mv2")

        c1.challenge("user_t1_mv2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            gs1 = c1.wait_for_game_start(timeout=3.0)
            gs2 = c2.wait_for_game_start(timeout=3.0)
            mover = c1 if gs1 and gs1[1] == "X" else c2
            listener = c2 if mover == c1 else c1
            g_id = mover.current_game_id

            ok, ack = mover.send_move(g_id, seq=1, row=7, col=7)
            bcast = listener.wait_for_move_broadcast(game_id=g_id, seq=1, timeout=3.0)

            if ok and ack and bcast:
                if int(ack[3]) == 7 and int(ack[4]) == 7 and int(bcast[3]) == 7 and int(bcast[4]) == 7:
                    res.passed = True
                    res.details = f"Move ACK verified: {ack}, Broadcast verified: {bcast}"
                else:
                    res.details = f"Coordinate mismatch: ack={ack}, bcast={bcast}"
            else:
                res.details = f"Move failed: ack={ack}, bcast={bcast}"

            # Cleanly conclude match
            mover.resign(g_id)
            mover.wait_for_game_over(g_id, timeout=2.0)
            listener.wait_for_game_over(g_id, timeout=2.0)
        else:
            res.details = "Challenge setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T1-06: Match Conclusion via 5-in-a-Row Win
    res = TestCaseResult("TC-T1-06", "Tier 1: Feature Coverage", "Horizontal 5-in-a-row triggers GAME_OVER with WIN outcome")
    t0 = time.time()
    c1 = suite.make_client("T1_W1")
    c2 = suite.make_client("T1_W2")
    try:
        c1.register("user_t1_w1", "Pass123!_Win")
        c1.login("user_t1_w1", "Pass123!_Win")
        c2.register("user_t1_w2", "Pass123!_Win")
        c2.login("user_t1_w2", "Pass123!_Win")
        c1.challenge("user_t1_w2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            gs1 = c1.wait_for_game_start(timeout=3.0)
            gs2 = c2.wait_for_game_start(timeout=3.0)
            pX = c1 if gs1 and gs1[1] == "X" else c2
            pO = c2 if pX == c1 else c1
            g_id = pX.current_game_id

            # Sequence of moves:
            # X: (7, 7) - seq 1
            # O: (6, 7) - seq 2
            # X: (7, 8) - seq 3
            # O: (6, 8) - seq 4
            # X: (7, 9) - seq 5
            # O: (6, 9) - seq 6
            # X: (7, 10) - seq 7
            # O: (6, 10) - seq 8
            # X: (7, 11) - seq 9 (WIN!)
            pX.send_move(g_id, 1, 7, 7)
            pO.wait_for_move_broadcast(g_id, 1)
            pO.send_move(g_id, 2, 6, 7)
            pX.wait_for_move_broadcast(g_id, 2)

            pX.send_move(g_id, 3, 7, 8)
            pO.wait_for_move_broadcast(g_id, 3)
            pO.send_move(g_id, 4, 6, 8)
            pX.wait_for_move_broadcast(g_id, 4)

            pX.send_move(g_id, 5, 7, 9)
            pO.wait_for_move_broadcast(g_id, 5)
            pO.send_move(g_id, 6, 6, 9)
            pX.wait_for_move_broadcast(g_id, 6)

            pX.send_move(g_id, 7, 7, 10)
            pO.wait_for_move_broadcast(g_id, 7)
            pO.send_move(g_id, 8, 6, 10)
            pX.wait_for_move_broadcast(g_id, 8)

            pX.send_move(g_id, 9, 7, 11)
            go_x = pX.wait_for_game_over(g_id, timeout=3.0)
            go_o = pO.wait_for_game_over(g_id, timeout=3.0)

            if go_x and go_o and "WIN" in go_x:
                res.passed = True
                res.details = f"Game Over Win detected: P(X) received {go_x}, P(O) received {go_o}"
            else:
                res.details = f"GAME_OVER missing or not WIN: go_x={go_x}, go_o={go_o}"
        else:
            res.details = "Setup challenge failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T1-07: Match Conclusion via Player Resignation
    res = TestCaseResult("TC-T1-07", "Tier 1: Feature Coverage", "Player resignation triggers GAME_OVER with RESIGN outcome")
    t0 = time.time()
    c1 = suite.make_client("T1_R1")
    c2 = suite.make_client("T1_R2")
    try:
        c1.register("user_t1_r1", "Pass123!_Resign")
        c1.login("user_t1_r1", "Pass123!_Resign")
        c2.register("user_t1_r2", "Pass123!_Resign")
        c2.login("user_t1_r2", "Pass123!_Resign")
        c1.challenge("user_t1_r2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            gs1 = c1.wait_for_game_start(timeout=3.0)
            gs2 = c2.wait_for_game_start(timeout=3.0)
            g_id = c1.current_game_id

            c2.resign(g_id)
            go1 = c1.wait_for_game_over(g_id, timeout=3.0)
            go2 = c2.wait_for_game_over(g_id, timeout=3.0)

            if go1 and go2 and ("RESIGN" in go1 or "WIN" in go1):
                res.passed = True
                res.details = f"Resignation processed cleanly: go1={go1}, go2={go2}"
            else:
                res.details = f"Expected RESIGN game over, received: go1={go1}, go2={go2}"
        else:
            res.details = "Setup challenge failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T1-08: Match Conclusion via Mutual Draw Agreement
    res = TestCaseResult("TC-T1-08", "Tier 1: Feature Coverage", "Mutual draw offer and acceptance triggers GAME_OVER with DRAW outcome")
    t0 = time.time()
    c1 = suite.make_client("T1_D1")
    c2 = suite.make_client("T1_D2")
    try:
        c1.register("user_t1_d1", "Pass123!_Draw")
        c1.login("user_t1_d1", "Pass123!_Draw")
        c2.register("user_t1_d2", "Pass123!_Draw")
        c2.login("user_t1_d2", "Pass123!_Draw")
        c1.challenge("user_t1_d2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            c1.wait_for_game_start(timeout=3.0)
            c2.wait_for_game_start(timeout=3.0)
            g_id = c1.current_game_id

            c1.offer_draw(g_id)
            assert c2.wait_for_msg("OFFER_DRAW", ref_id=g_id, timeout=3.0), "Missing draw offer"
            c2.respond_draw(g_id, accept=True)

            go1 = c1.wait_for_game_over(g_id, timeout=3.0)
            go2 = c2.wait_for_game_over(g_id, timeout=3.0)

            if go1 and go2 and ("DRAW" in go1 or "DRAW" in go2):
                res.passed = True
                res.details = f"Draw agreement settled: go1={go1}, go2={go2}"
            else:
                res.details = f"Expected DRAW game over, received: go1={go1}, go2={go2}"
        else:
            res.details = "Setup challenge failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)
