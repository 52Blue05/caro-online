import threading
import time
from g3.client import G3TestClient
from g3.support import COLOR_CYAN, TestCaseResult


def run_tier3_cross_features(suite):
    suite.logger.raw_log("\n" + "=" * 80)
    suite.logger.log(">>> EXECUTING TIER 3: CROSS-FEATURE COMBINATIONS", COLOR_CYAN)
    suite.logger.raw_log("=" * 80)

    # TC-T3-01: State Collision: Challenge while active in match rejected
    res = TestCaseResult("TC-T3-01", "Tier 3: Cross-Feature", "Challenge attempt while active in match rejected")
    t0 = time.time()
    c1 = suite.make_client("T3_Col1")
    c2 = suite.make_client("T3_Col2")
    c3 = suite.make_client("T3_Col3")
    try:
        c1.register("user_t3_col1", "Pass123!_Col")
        c1.login("user_t3_col1", "Pass123!_Col")
        c2.register("user_t3_col2", "Pass123!_Col")
        c2.login("user_t3_col2", "Pass123!_Col")
        c3.register("user_t3_col3", "Pass123!_Col")
        c3.login("user_t3_col3", "Pass123!_Col")

        c1.challenge("user_t3_col2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            c1.wait_for_game_start(timeout=3.0)
            c2.wait_for_game_start(timeout=3.0)

            # While playing c2, c1 attempts to challenge c3
            ok, err_resp = c1.challenge("user_t3_col3")
            ref, code, msg = G3TestClient.parse_err(err_resp)
            if not ok and code in (301, 400):
                res.passed = True
                res.details = f"Challenge while in match rejected with code {code}: {err_resp}"
            else:
                res.details = f"Expected ERR 301/400, got ok={ok}, code={code}, resp={err_resp}"
        else:
            res.details = "Match setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
        c3.close()
    suite.record_result(res, t0)

    # TC-T3-02: Disconnect Forfeit in Active Game
    res = TestCaseResult("TC-T3-02", "Tier 3: Cross-Feature", "Sudden disconnect forfeits active match to opponent")
    t0 = time.time()
    c1 = suite.make_client("T3_Disc1")
    c2 = suite.make_client("T3_Disc2")
    try:
        c1.register("user_t3_disc1", "Pass123!_Disc")
        c1.login("user_t3_disc1", "Pass123!_Disc")
        c2.register("user_t3_disc2", "Pass123!_Disc")
        c2.login("user_t3_disc2", "Pass123!_Disc")

        c1.challenge("user_t3_disc2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            c1.wait_for_game_start(timeout=3.0)
            c2.wait_for_game_start(timeout=3.0)
            g_id = c2.current_game_id

            # Abruptly close c1 socket
            c1.close()

            # c2 should receive GAME_OVER with DISCONNECT outcome
            go = c2.wait_for_game_over(g_id, timeout=4.0)
            if go and ("DISCONNECT" in go or "WIN" in go):
                res.passed = True
                res.details = f"Opponent received disconnect game over: {go}"
            else:
                res.details = f"Expected DISCONNECT GAME_OVER, received: {go}"
        else:
            res.details = "Match setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T3-03: Simultaneous Mutual Challenge Race Condition
    res = TestCaseResult("TC-T3-03", "Tier 3: Cross-Feature", "Simultaneous mutual challenge race resolved safely")
    t0 = time.time()
    c1 = suite.make_client("T3_Race1")
    c2 = suite.make_client("T3_Race2")
    try:
        reg1, _ = c1.register("user_t3_race1", "Pass123!_Race")
        log1, _ = c1.login("user_t3_race1", "Pass123!_Race")
        reg2, _ = c2.register("user_t3_race2", "Pass123!_Race")
        log2, _ = c2.login("user_t3_race2", "Pass123!_Race")

        if not (reg1 and log1 and reg2 and log2):
            res.passed = False
            res.details = "Setup failed: registration or login failed for mutual challenge accounts"
        else:
            # Fire challenges concurrently
            req1 = c1.next_req_id()
            req2 = c2.next_req_id()

            t_a = threading.Thread(target=lambda: c1.send_raw(f"CHALLENGE\t{req1}\tuser_t3_race2"))
            t_b = threading.Thread(target=lambda: c2.send_raw(f"CHALLENGE\t{req2}\tuser_t3_race1"))
            t_a.start()
            t_b.start()
            t_a.join()
            t_b.join()

            # Await specific responses for each request ID
            m1 = c1.wait_for_cmd_or_err("OK", req_id=req1, timeout=3.0)
            m2 = c2.wait_for_cmd_or_err("OK", req_id=req2, timeout=3.0)

            # Strict protocol semantic verification:
            # Exactly one client must succeed with OK, and the competing client must be rejected with ERR 301 (Busy).
            # Unimplemented ERR 101, double-success (both OK), or double-busy (both ERR 301) must FAIL.
            c1_ok = (m1 is not None and len(m1) > 0 and m1[0] == "OK")
            c2_ok = (m2 is not None and len(m2) > 0 and m2[0] == "OK")
            _, c1_code, _ = G3TestClient.parse_err(m1) if m1 else (None, None, "")
            _, c2_code, _ = G3TestClient.parse_err(m2) if m2 else (None, None, "")

            if (c1_ok and c2_code == 301) or (c2_ok and c1_code == 301):
                res.passed = True
                winner = "C1" if c1_ok else "C2"
                res.details = f"Mutual challenge race cleanly resolved: {winner} won (OK), loser received ERR 301 (C1={m1}, C2={m2})"
            else:
                res.passed = False
                if c1_code == 101 or c2_code == 101:
                    res.details = f"Feature not implemented (received ERR 101): C1={m1}, C2={m2}"
                elif c1_ok and c2_ok:
                    res.details = f"Race collision violation: BOTH clients received OK (deadlock/double invite): C1={m1}, C2={m2}"
                elif c1_code == 301 and c2_code == 301:
                    res.details = f"Deadlock: BOTH clients received ERR 301 (neither could initiate): C1={m1}, C2={m2}"
                else:
                    res.details = f"Expected exactly 1 OK and 1 ERR 301, received: C1={m1}, C2={m2}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T3-04: Challenger Disconnect During Pending Challenge Invite
    res = TestCaseResult("TC-T3-04", "Tier 3: Cross-Feature", "Disconnect during pending invite safely unlocks target")
    t0 = time.time()
    c1 = suite.make_client("T3_InvDisc1")
    c2 = suite.make_client("T3_InvDisc2")
    c3 = suite.make_client("T3_InvDisc3")
    try:
        c1.register("user_t3_invd1", "Pass123!_Invd")
        c1.login("user_t3_invd1", "Pass123!_Invd")
        c2.register("user_t3_invd2", "Pass123!_Invd")
        c2.login("user_t3_invd2", "Pass123!_Invd")
        c3.register("user_t3_invd3", "Pass123!_Invd")
        c3.login("user_t3_invd3", "Pass123!_Invd")

        c1.challenge("user_t3_invd2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            # Disconnect c1 while invite is pending
            c1.close()
            time.sleep(0.3)

            # Target c2 should be unlocked and able to accept new invites or invite c3
            ok, resp = c3.challenge("user_t3_invd2")
            if ok:
                res.passed = True
                res.details = f"Target unlocked from pending invite and accepted new challenge from C3: {resp}"
            else:
                ref, code, msg = G3TestClient.parse_err(resp)
                res.details = f"Target still locked or failed: code={code}, resp={resp}"
        else:
            res.details = "Invite setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
        c3.close()
    suite.record_result(res, t0)
