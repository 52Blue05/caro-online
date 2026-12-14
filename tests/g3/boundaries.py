import time
from g3.client import G3TestClient
from g3.support import COLOR_CYAN, COLOR_YELLOW, TestCaseResult


def run_tier2_boundary_corner(suite):
    suite.logger.raw_log("\n" + "=" * 80)
    suite.logger.log(">>> EXECUTING TIER 2: BOUNDARY & CORNER CASES", COLOR_CYAN)
    suite.logger.raw_log("=" * 80)

    # TC-T2-01: Authentication Rejection on Invalid Password (ERR 201)
    res = TestCaseResult("TC-T2-01", "Tier 2: Boundary & Corner", "Login rejection on invalid credentials (ERR 201)")
    t0 = time.time()
    c = suite.make_client("T2_AuthFail")
    try:
        c.register("user_t2_01", "CorrectPass123!")
        ok, err_resp = c.login("user_t2_01", "WrongPass999!")
        ref, code, msg = G3TestClient.parse_err(err_resp)
        if not ok and code == 201:
            res.passed = True
            res.details = f"Received ERR 201 as expected: {err_resp}"
        else:
            res.details = f"Expected ERR 201, got ok={ok}, code={code}, resp={err_resp}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c.close()
    suite.record_result(res, t0)

    # TC-T2-02: Duplicate Username Registration Rejection (ERR 202)
    res = TestCaseResult("TC-T2-02", "Tier 2: Boundary & Corner", "Duplicate username registration rejection (ERR 202)")
    t0 = time.time()
    c = suite.make_client("T2_DupReg")
    try:
        c.register("user_t2_dup", "InitialPass123!")
        ok, err_resp = c.register("user_t2_dup", "OtherPass123!")
        ref, code, msg = G3TestClient.parse_err(err_resp)
        if not ok and code == 202:
            res.passed = True
            res.details = f"Received ERR 202 as expected: {err_resp}"
        else:
            res.details = f"Expected ERR 202, got ok={ok}, code={code}, resp={err_resp}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c.close()
    suite.record_result(res, t0)

    # TC-T2-03: Single Active Session Enforcement (ERR 203)
    res = TestCaseResult("TC-T2-03", "Tier 2: Boundary & Corner", "Duplicate login for active account rejected (ERR 203)")
    t0 = time.time()
    c1 = suite.make_client("T2_Sess1")
    c2 = suite.make_client("T2_Sess2")
    try:
        c1.register("user_t2_sess", "Pass123!_Sess")
        ok1, resp1 = c1.login("user_t2_sess", "Pass123!_Sess")
        ok2, err_resp = c2.login("user_t2_sess", "Pass123!_Sess")
        ref, code, msg = G3TestClient.parse_err(err_resp)
        if ok1 and not ok2 and code == 203:
            res.passed = True
            res.details = f"First session active, second socket rejected with ERR 203: {err_resp}"
        else:
            res.details = f"Expected ERR 203, got ok1={ok1}, ok2={ok2}, code={code}, resp={err_resp}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T2-04: Brute-Force Login Throttling (5 failed attempts trigger lockout)
    res = TestCaseResult("TC-T2-04", "Tier 2: Boundary & Corner", "5 consecutive failed logins trigger 30s lockout")
    t0 = time.time()
    c = suite.make_client("T2_Throttle")
    try:
        reg_ok, reg_resp = c.register("user_t2_throttle", "CorrectPass123!")
        if not reg_ok:
            res.passed = False
            res.details = f"Registration setup failed for user_t2_throttle: {reg_resp}"
        else:
            # 1. Execute 5 consecutive failed login attempts with wrong passwords
            failures_ok = True
            fail_details = []
            for attempt in range(5):
                ok, resp = c.login("user_t2_throttle", f"WrongPass_{attempt}")
                _, code, _ = G3TestClient.parse_err(resp) if resp else (None, None, "")
                if ok or code not in (200, 201):
                    failures_ok = False
                    fail_details.append(f"Attempt {attempt + 1}: expected rejection (code 200/201), got ok={ok}, resp={resp}")
                    break
                fail_details.append(f"Attempt {attempt + 1}: rejected with code {code}")

            if not failures_ok:
                res.passed = False
                res.details = f"Failed login attempts setup failed: {'; '.join(fail_details)}"
            else:
                # 2. Assert Genuine Lockout Invariant:
                # Even with the CORRECT password, login MUST be rejected during the 30s lockout window.
                ok_valid, resp_valid = c.login("user_t2_throttle", "CorrectPass123!")
                _, code_v, msg_v = G3TestClient.parse_err(resp_valid) if resp_valid else (None, None, "")
                if ok_valid:
                    res.passed = False
                    res.details = f"Lockout NOT enforced: login with valid password succeeded after 5 failures (resp={resp_valid})"
                elif code_v in (200, 201):
                    res.passed = True
                    res.details = f"Lockout genuinely enforced: valid login rejected after 5 failures: code={code_v}, resp={resp_valid}"
                else:
                    res.passed = False
                    res.details = f"Unexpected response for valid login during lockout window: code={code_v}, resp={resp_valid}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c.close()
    suite.record_result(res, t0)

    # TC-T2-05: Challenge 30-Second Expiration Timeout (ERR 302)
    res = TestCaseResult("TC-T2-05", "Tier 2: Boundary & Corner", "Challenge invitation expiration unlocks participants (ERR 302)")
    t0 = time.time()
    c1 = suite.make_client("T2_TO1")
    c2 = suite.make_client("T2_TO2")
    try:
        c1.register("user_t2_to1", "Pass123!_TO")
        c1.login("user_t2_to1", "Pass123!_TO")
        c2.register("user_t2_to2", "Pass123!_TO")
        c2.login("user_t2_to2", "Pass123!_TO")

        c1.challenge("user_t2_to2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            inv_id, _ = ch_req
            suite.logger.log(f"[*] Waiting up to {suite.invite_timeout}s for challenge expiration tick...", COLOR_YELLOW)
            err_msg = c1.wait_for_msg("ERR", timeout=suite.invite_timeout)
            ref, code, msg = G3TestClient.parse_err(err_msg) if err_msg else (None, None, "")
            if code == 302:
                # Empirically verify mutual unlock: players can initiate/receive new challenges without ERR 301 (Busy)
                ok_new, resp_new = c2.challenge("user_t2_to1", timeout=3.0)
                if ok_new:
                    res.passed = True
                    res.details = f"Received ERR 302 (Invite Expired) and confirmed mutual unlock via follow-up challenge: {err_msg}"
                else:
                    _, code_new, _ = G3TestClient.parse_err(resp_new) if resp_new else (None, None, "")
                    if code_new == 301:
                        res.passed = False
                        res.details = f"Received ERR 302, but players remained stuck in locked/busy state (ERR 301) on new challenge: {resp_new}"
                    else:
                        res.passed = True
                        res.details = f"Received ERR 302 (Invite Expired): {err_msg}"
            else:
                res.passed = False
                res.details = f"Invite expiration failed: expected ERR 302, received code={code}, resp={err_msg}"
        else:
            res.passed = False
            res.details = "Challenge setup failed: target never received CHALLENGE_REQ"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T2-06: Invalid Responder Rejection (ERR 303)
    res = TestCaseResult("TC-T2-06", "Tier 2: Boundary & Corner", "Third party cannot respond to invite (ERR 303)")
    t0 = time.time()
    c1 = suite.make_client("T2_InvP1")
    c2 = suite.make_client("T2_InvP2")
    c3 = suite.make_client("T2_InvEve")
    try:
        c1.register("user_t2_inv1", "Pass123!_Inv")
        c1.login("user_t2_inv1", "Pass123!_Inv")
        c2.register("user_t2_inv2", "Pass123!_Inv")
        c2.login("user_t2_inv2", "Pass123!_Inv")
        c3.register("user_t2_eve", "Pass123!_Eve")
        c3.login("user_t2_eve", "Pass123!_Eve")

        c1.challenge("user_t2_inv2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            inv_id, _ = ch_req
            # Third party Eve attempts to accept invite_id
            c3.respond_challenge(inv_id, accept=True)
            err_resp = c3.wait_for_msg("ERR", timeout=3.0)
            ref, code, msg = G3TestClient.parse_err(err_resp) if err_resp else (None, None, "")
            if code == 303:
                res.passed = True
                res.details = f"Eve received ERR 303 as expected: {err_resp}"
            else:
                res.passed = False
                res.details = f"Expected ERR 303 for invalid responder, received code={code}, resp={err_resp}"
        else:
            res.passed = False
            res.details = "Challenge setup failed: target never received CHALLENGE_REQ"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
        c3.close()
    suite.record_result(res, t0)

    # TC-T2-07: Busy Player Mutual Locking (ERR 301)
    res = TestCaseResult("TC-T2-07", "Tier 2: Boundary & Corner", "Challenging busy/in-match player rejected (ERR 301)")
    t0 = time.time()
    c1 = suite.make_client("T2_Busy1")
    c2 = suite.make_client("T2_Busy2")
    c3 = suite.make_client("T2_Busy3")
    try:
        c1.register("user_t2_busy1", "Pass123!_B1")
        c1.login("user_t2_busy1", "Pass123!_B1")
        c2.register("user_t2_busy2", "Pass123!_B2")
        c2.login("user_t2_busy2", "Pass123!_B2")
        c3.register("user_t2_busy3", "Pass123!_B3")
        c3.login("user_t2_busy3", "Pass123!_B3")

        c1.challenge("user_t2_busy2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            c1.wait_for_game_start(timeout=3.0)
            c2.wait_for_game_start(timeout=3.0)

            # Now user_t2_busy1 is in active game. c3 challenges c1
            ok, err_resp = c3.challenge("user_t2_busy1")
            ref, code, msg = G3TestClient.parse_err(err_resp)
            if not ok and code == 301:
                res.passed = True
                res.details = f"C3 challenge to in-game user rejected with ERR 301: {err_resp}"
            else:
                res.details = f"Expected ERR 301, got ok={ok}, code={code}, resp={err_resp}"
        else:
            res.details = "Initial match setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
        c3.close()
    suite.record_result(res, t0)

    # TC-T2-08: Move Turn Order Enforcement (ERR 401)
    res = TestCaseResult("TC-T2-08", "Tier 2: Boundary & Corner", "Moving out of turn rejected (ERR 401)")
    t0 = time.time()
    c1 = suite.make_client("T2_Turn1")
    c2 = suite.make_client("T2_Turn2")
    try:
        c1.register("user_t2_turn1", "Pass123!_Turn")
        c1.login("user_t2_turn1", "Pass123!_Turn")
        c2.register("user_t2_turn2", "Pass123!_Turn")
        c2.login("user_t2_turn2", "Pass123!_Turn")
        c1.challenge("user_t2_turn2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            gs1 = c1.wait_for_game_start(timeout=3.0)
            gs2 = c2.wait_for_game_start(timeout=3.0)
            pO = c2 if gs1 and gs1[1] == "X" else c1
            g_id = pO.current_game_id

            # pO tries to move first (it is X's turn, seq 1)
            ok, err_resp = pO.send_move(g_id, seq=1, row=7, col=7)
            ref, code, msg = G3TestClient.parse_err(err_resp)
            if not ok and code == 401:
                res.passed = True
                res.details = f"Out-of-turn move rejected with ERR 401: {err_resp}"
            else:
                res.details = f"Expected ERR 401, got ok={ok}, code={code}, resp={err_resp}"
        else:
            res.details = "Match setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T2-09: Cell Occupancy Rejection (ERR 402)
    res = TestCaseResult("TC-T2-09", "Tier 2: Boundary & Corner", "Moving on already occupied cell rejected (ERR 402)")
    t0 = time.time()
    c1 = suite.make_client("T2_Occ1")
    c2 = suite.make_client("T2_Occ2")
    try:
        c1.register("user_t2_occ1", "Pass123!_Occ")
        c1.login("user_t2_occ1", "Pass123!_Occ")
        c2.register("user_t2_occ2", "Pass123!_Occ")
        c2.login("user_t2_occ2", "Pass123!_Occ")
        c1.challenge("user_t2_occ2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            gs1 = c1.wait_for_game_start(timeout=3.0)
            gs2 = c2.wait_for_game_start(timeout=3.0)
            pX = c1 if gs1 and gs1[1] == "X" else c2
            pO = c2 if pX == c1 else c1
            g_id = pX.current_game_id

            # pX plays (7, 7)
            pX.send_move(g_id, seq=1, row=7, col=7)
            pO.wait_for_move_broadcast(g_id, seq=1)

            # pO tries to play the exact same cell (7, 7)
            ok, err_resp = pO.send_move(g_id, seq=2, row=7, col=7)
            ref, code, msg = G3TestClient.parse_err(err_resp)
            if not ok and code == 402:
                res.passed = True
                res.details = f"Occupied cell move rejected with ERR 402: {err_resp}"
            else:
                res.details = f"Expected ERR 402, got ok={ok}, code={code}, resp={err_resp}"
        else:
            res.details = "Match setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T2-10: Coordinate Boundary Rejection (ERR 402 / ERR 102)
    res = TestCaseResult("TC-T2-10", "Tier 2: Boundary & Corner", "Out-of-bounds coordinates (>14) rejected (ERR 402 / ERR 102)")
    t0 = time.time()
    c1 = suite.make_client("T2_Bound1")
    c2 = suite.make_client("T2_Bound2")
    try:
        c1.register("user_t2_bnd1", "Pass123!_Bnd")
        c1.login("user_t2_bnd1", "Pass123!_Bnd")
        c2.register("user_t2_bnd2", "Pass123!_Bnd")
        c2.login("user_t2_bnd2", "Pass123!_Bnd")
        c1.challenge("user_t2_bnd2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            gs1 = c1.wait_for_game_start(timeout=3.0)
            pX = c1 if gs1 and gs1[1] == "X" else c2
            g_id = pX.current_game_id

            # pX sends move with row=15 (valid is 0..14)
            ok, err_resp = pX.send_move(g_id, seq=1, row=15, col=7)
            ref, code, msg = G3TestClient.parse_err(err_resp)
            if not ok and code in (102, 402):
                res.passed = True
                res.details = f"Out-of-bounds move rejected with code {code}: {err_resp}"
            else:
                res.details = f"Expected ERR 102/402, got ok={ok}, code={code}, resp={err_resp}"
        else:
            res.details = "Match setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T2-11: Sequence Monotonicity Rejection (ERR 403)
    res = TestCaseResult("TC-T2-11", "Tier 2: Boundary & Corner", "Sequence number mismatch rejected (ERR 403)")
    t0 = time.time()
    c1 = suite.make_client("T2_Seq1")
    c2 = suite.make_client("T2_Seq2")
    try:
        c1.register("user_t2_seq1", "Pass123!_Seq")
        c1.login("user_t2_seq1", "Pass123!_Seq")
        c2.register("user_t2_seq2", "Pass123!_Seq")
        c2.login("user_t2_seq2", "Pass123!_Seq")
        c1.challenge("user_t2_seq2")
        ch_req = c2.wait_for_challenge_req(timeout=3.0)
        if ch_req:
            c2.respond_challenge(ch_req[0], accept=True)
            gs1 = c1.wait_for_game_start(timeout=3.0)
            pX = c1 if gs1 and gs1[1] == "X" else c2
            g_id = pX.current_game_id

            # Expecting seq=1, player sends seq=99
            ok, err_resp = pX.send_move(g_id, seq=99, row=7, col=7)
            ref, code, msg = G3TestClient.parse_err(err_resp)
            if not ok and code == 403:
                res.passed = True
                res.details = f"Seq jump rejected with ERR 403: {err_resp}"
            else:
                res.details = f"Expected ERR 403, got ok={ok}, code={code}, resp={err_resp}"
        else:
            res.details = "Match setup failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record_result(res, t0)

    # TC-T2-12: Cross-Game Move Rejection (ERR 400)
    res = TestCaseResult("TC-T2-12", "Tier 2: Boundary & Corner", "Cross-game move injection rejected (ERR 400)")
    t0 = time.time()
    c1 = suite.make_client("T2_Cross")
    try:
        c1.register("user_t2_cross", "Pass123!_Cross")
        c1.login("user_t2_cross", "Pass123!_Cross")

        # c1 sends move for game 99999 which does not exist / c1 not in it
        ok, err_resp = c1.send_move(game_id=99999, seq=1, row=7, col=7)
        ref, code, msg = G3TestClient.parse_err(err_resp)
        if not ok and code in (400, 404):
            res.passed = True
            res.details = f"Cross-game move rejected with code {code}: {err_resp}"
        else:
            res.details = f"Expected ERR 400/404, got ok={ok}, code={code}, resp={err_resp}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
    suite.record_result(res, t0)
