import os
import time
from g3.support import COLOR_CYAN, TestCaseResult


def run_tier4_real_world(suite):
    suite.logger.raw_log("\n" + "=" * 80)
    suite.logger.log(">>> EXECUTING TIER 4: REAL-WORLD APPLICATION SCENARIOS", COLOR_CYAN)
    suite.logger.raw_log("=" * 80)

    # TC-T4-01: 4 Accounts Playing 2 Concurrent Independent Matches (Zero Event Leakage)
    res = TestCaseResult("TC-T4-01", "Tier 4: Real-World Scenarios", "4 accounts playing 2 concurrent matches with zero cross-event leakage")
    t0 = time.time()
    u1 = suite.make_client("U1")
    u2 = suite.make_client("U2")
    u3 = suite.make_client("U3")
    u4 = suite.make_client("U4")
    g1_id = 0
    g2_id = 0
    try:
        # Register & Login 4 accounts
        for c, name in [(u1, "user_rw_1"), (u2, "user_rw_2"), (u3, "user_rw_3"), (u4, "user_rw_4")]:
            c.register(name, "Pass123!_RW")
            c.login(name, "Pass123!_RW")

        # Match 1: U1 vs U2
        u1.challenge("user_rw_2")
        req1 = u2.wait_for_challenge_req(timeout=3.0)
        if not req1:
            raise RuntimeError("Match 1 challenge request failed")
        u2.respond_challenge(req1[0], accept=True)
        gs1_u1 = u1.wait_for_game_start(timeout=3.0)
        gs1_u2 = u2.wait_for_game_start(timeout=3.0)
        g1_id = gs1_u1[0]

        # Match 2: U3 vs U4
        u3.challenge("user_rw_4")
        req2 = u4.wait_for_challenge_req(timeout=3.0)
        if not req2:
            raise RuntimeError("Match 2 challenge request failed")
        u4.respond_challenge(req2[0], accept=True)
        gs2_u3 = u3.wait_for_game_start(timeout=3.0)
        gs2_u4 = u4.wait_for_game_start(timeout=3.0)
        g2_id = gs2_u3[0]

        if g1_id == g2_id:
            raise RuntimeError(f"Match IDs collided: {g1_id}")

        # Interleave moves in both games at identical coordinates (7, 7)
        # Match 1, Move 1: U1 (X) -> (7, 7)
        u1_pX = u1 if gs1_u1[1] == "X" else u2
        u1_pO = u2 if u1_pX == u1 else u1
        u1_pX.send_move(g1_id, seq=1, row=7, col=7)
        u1_pO.wait_for_move_broadcast(g1_id, seq=1)

        # Match 2, Move 1: U3 (X) -> (7, 7) (Independent board allows same coordinate!)
        u2_pX = u3 if gs2_u3[1] == "X" else u4
        u2_pO = u4 if u2_pX == u3 else u3
        u2_pX.send_move(g2_id, seq=1, row=7, col=7)
        u2_pO.wait_for_move_broadcast(g2_id, seq=1)

        # Match 1, Move 2: U1 (O) -> (6, 6)
        u1_pO.send_move(g1_id, seq=2, row=6, col=6)
        u1_pX.wait_for_move_broadcast(g1_id, seq=2)

        # Match 2, Move 2: U2 (O) -> (6, 6)
        u2_pO.send_move(g2_id, seq=2, row=6, col=6)
        u2_pX.wait_for_move_broadcast(g2_id, seq=2)

        # Verify Zero Cross-Match Event Leakage:
        # U1 & U2 must NEVER have received any game-scoped packet belonging to g2_id
        m1_msgs = u1.get_received_msgs() + u2.get_received_msgs()
        leakage_m1 = [m for m in m1_msgs if suite.is_game_event(m, g2_id)]

        # U3 & U4 must NEVER have received any game-scoped packet belonging to g1_id
        m2_msgs = u3.get_received_msgs() + u4.get_received_msgs()
        leakage_m2 = [m for m in m2_msgs if suite.is_game_event(m, g1_id)]

        if not leakage_m1 and not leakage_m2:
            res.passed = True
            res.details = f"2 concurrent matches active (G1={g1_id}, G2={g2_id}) with 0 cross-event leakage"
        else:
            res.details = f"Leakage detected! M1 leak: {leakage_m1}, M2 leak: {leakage_m2}"
    except Exception as e:
        res.details = f"Exception: {e}"
    suite.record_result(res, t0)

    # TC-T4-02: Asynchronous Match Conclusion Isolation
    res = TestCaseResult("TC-T4-02", "Tier 4: Real-World Scenarios", "Match 1 early conclusion does not disrupt ongoing Match 2")
    t0 = time.time()
    try:
        if g1_id and g2_id:
            # Conclude Match 1 early via resignation by u1_pO
            u1_pO.resign(g1_id)
            go1_a = u1_pX.wait_for_game_over(g1_id, timeout=3.0)
            go1_b = u1_pO.wait_for_game_over(g1_id, timeout=3.0)

            # Verify Match 2 participants received 0 interruption or conclusion packets from Match 1
            m2_msgs = u3.get_received_msgs() + u4.get_received_msgs()
            m2_leak = [m for m in m2_msgs if suite.is_game_event(m, g1_id)]
            # Ensure no premature termination event for Match 2 before Match 2 resigns
            premature_go = []
            for m in m2_msgs:
                toks = m.strip("\r\n").split("\t")
                if toks and toks[0] == "GAME_OVER" and len(toks) > 1 and toks[1] == str(g2_id):
                    premature_go.append(m)
            if premature_go:
                m2_leak.extend(premature_go)

            # Match 2 continues valid gameplay uninterrupted: seq 3
            ok, ack3 = u2_pX.send_move(g2_id, seq=3, row=8, col=8)
            bcast3 = u2_pO.wait_for_move_broadcast(g2_id, seq=3)

            # Match 2 then concludes cleanly
            u2_pO.resign(g2_id)
            go2_a = u2_pX.wait_for_game_over(g2_id, timeout=3.0)
            go2_b = u2_pO.wait_for_game_over(g2_id, timeout=3.0)

            if go1_a and ok and bcast3 and go2_a and not m2_leak:
                res.passed = True
                res.details = f"Match 1 concluded early; Match 2 continued and concluded cleanly with zero interference"
            else:
                res.details = f"Isolation violated or moves failed: go1={go1_a}, m2_ack={ack3}, go2={go2_a}, m2_leak={m2_leak}"
        else:
            res.details = "Prerequisite games not established in TC-T4-01"
    except Exception as e:
        res.details = f"Exception: {e}"
    suite.record_result(res, t0)

    # TC-T4-03: Verification of Structured Per-Game Move Logs (logs/game_<id>.log)
    res = TestCaseResult("TC-T4-03", "Tier 4: Real-World Scenarios", "Per-game structured logs (logs/game_<id>.log) verified on disk")
    t0 = time.time()
    try:
        log1_path = os.path.join("logs", f"game_{g1_id}.log")
        log2_path = os.path.join("logs", f"game_{g2_id}.log")

        log1_exists = os.path.exists(log1_path)
        log2_exists = os.path.exists(log2_path)

        if log1_exists and log2_exists:
            with open(log1_path, "r", encoding="utf-8", errors="replace") as f1:
                c1 = f1.read()
            with open(log2_path, "r", encoding="utf-8", errors="replace") as f2:
                c2 = f2.read()

            # Assert non-empty and structured content
            if len(c1) > 10 and len(c2) > 10:
                res.passed = True
                res.details = f"Logs verified: {log1_path} ({len(c1)} bytes), {log2_path} ({len(c2)} bytes)"
            else:
                res.details = f"Logs empty or truncated: len(c1)={len(c1)}, len(c2)={len(c2)}"
        else:
            res.details = f"Log files missing on disk: log1={log1_exists} ({log1_path}), log2={log2_exists} ({log2_path})"
    except Exception as e:
        res.details = f"Exception: {e}"
    suite.record_result(res, t0)

    # TC-T4-04: Full Lifecycle Lobby Re-entry & Cross-Pairing Rematch
    res = TestCaseResult("TC-T4-04", "Tier 4: Real-World Scenarios", "Clean lobby recycling and cross-pairing rematch (U1 vs U3)")
    t0 = time.time()
    try:
        # U1 (from Game 1) now challenges U3 (from Game 2)
        u1.challenge("user_rw_3")
        req3 = u3.wait_for_challenge_req(timeout=3.0)
        if req3:
            u3.respond_challenge(req3[0], accept=True)
            gs3_u1 = u1.wait_for_game_start(timeout=3.0)
            gs3_u3 = u3.wait_for_game_start(timeout=3.0)

            if gs3_u1 and gs3_u3:
                g3_id = gs3_u1[0]
                # Verify game sequence starts cleanly from seq 1
                pX = u1 if gs3_u1[1] == "X" else u3
                pO = u3 if pX == u1 else u1

                ok, ack = pX.send_move(g3_id, seq=1, row=7, col=7)
                bcast = pO.wait_for_move_broadcast(g3_id, seq=1)

                if ok and bcast:
                    res.passed = True
                    res.details = f"Cross-pairing rematch succeeded cleanly: G3_ID={g3_id}, seq 1 verified"
                else:
                    res.details = f"Rematch move failed: ack={ack}, bcast={bcast}"
            else:
                res.details = f"GAME_START failed on rematch: gs1={gs3_u1}, gs3={gs3_u3}"
        else:
            res.details = "Cross-pairing challenge failed"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        u1.close()
        u2.close()
        u3.close()
        u4.close()
    suite.record_result(res, t0)
