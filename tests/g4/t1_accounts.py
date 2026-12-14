import time
from g4.client import G4TestClient
from g4.support import TestCaseResult
from typing import List


def case_t1_f1_01(suite):
    res = TestCaseResult("T1-F1-01", "1", "Register new account & verify DB persistence")
    t0 = time.time()
    c = suite.make_client("T1F101")
    try:
        ok, resp = c.register("t1f101_a", "Pass123!")
        row = suite.db.get_user("t1f101_a")
        if ok and len(resp) >= 4 and row and int(resp[2]) == row[0] and row[1] == "t1f101_a":
            if row[2] != "" and row[3] != "Pass123!" and row[4:] == (0, 0, 0, 0):
                res.passed = True
                res.details = f"uid={row[0]}, salted hash persisted, initial stats=(0,0,0,0)"
            else:
                res.details = f"Unexpected DB row values: {row}"
        else:
            res.details = f"Register wire={resp}, DB={row}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c.close()
    suite.record(res, t0)


def case_t1_f1_02(suite):
    res = TestCaseResult("T1-F1-02", "1", "Login with valid credentials & receive stats + ONLINE_LIST")
    t0 = time.time()
    c = suite.make_client("T1F102")
    try:
        c.register("t1f102_a", "Pass123!")
        c.drain_queue()
        ok, resp = c.login("t1f102_a", "Pass123!")
        ol = c.wait_for_msg("ONLINE_LIST", timeout=2.0, predicate=lambda t: any("t1f102_a:LOBBY" in x for x in t[3:]))
        if ok and len(resp) >= 7 and resp[3:7] == ["0", "0", "0", "0"] and ol:
            res.passed = True
            res.details = f"LOGIN OK uid={resp[2]} stats=(0,0,0,0), ONLINE_LIST broadcast included t1f102_a:LOBBY"
        else:
            res.details = f"LOGIN={resp}, ONLINE_LIST={ol}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c.close()
    suite.record(res, t0)


def case_t1_f1_03(suite):
    res = TestCaseResult("T1-F1-03", "1", "GET_ONLINE reflects 15 concurrent logged-in users without truncation")
    t0 = time.time()
    clients: List[G4TestClient] = []
    try:
        clients = suite.reg_and_login("t1f103", 15)
        time.sleep(0.1)
        ok, cnt, states, raw = clients[0].get_online(timeout=3.0)
        expected = [f"t1f103_{i:02d}" for i in range(1, 16)]
        missing = [u for u in expected if states.get(u) != "LOBBY"]
        if ok and cnt >= 15 and not missing:
            res.passed = True
            res.details = f"All 15 accounts present as LOBBY in ONLINE_LIST (declared_count={cnt}, tokens={len(raw)})"
        else:
            res.details = f"ok={ok}, cnt={cnt}, missing={missing}, states_count={len(states)}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f1_04(suite):
    res = TestCaseResult("T1-F1-04", "1", "ONLINE_LIST state transitions (LOBBY -> BUSY -> IN_GAME -> LOBBY)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f104", 3)
        u1, u2, u3 = clients
        ok1, _, s1, _ = u3.get_online()
        ok_ch, resp_ch, _ = u1.challenge(u2.username)
        req = u2.wait_for_challenge_req(timeout=3.0)
        ok2, _, s2, _ = u3.get_online()
        if req:
            u2.respond_challenge(req[0], accept=True)
        gs1 = u1.wait_for_game_start(timeout=4.0)
        gs2 = u2.wait_for_game_start(timeout=4.0)
        ok3, _, s3, _ = u3.get_online()
        if gs1:
            u1.resign(gs1[0])
            u1.wait_for_game_over(gs1[0], timeout=4.0)
            u2.wait_for_game_over(gs1[0], timeout=4.0)
        time.sleep(0.15)
        ok4, _, s4, _ = u3.get_online()
        if (
            ok1 and ok_ch and req and gs1 and gs2 and ok2 and ok3 and ok4
            and s1.get(u1.username) == "LOBBY" and s1.get(u2.username) == "LOBBY"
            and s2.get(u1.username) == "BUSY" and s2.get(u2.username) == "BUSY"
            and s3.get(u1.username) == "IN_GAME" and s3.get(u2.username) == "IN_GAME"
            and s4.get(u1.username) == "LOBBY" and s4.get(u2.username) == "LOBBY"
        ):
            res.passed = True
            res.details = "Observed exact LOBBY -> BUSY -> IN_GAME -> LOBBY transitions"
        else:
            res.details = f"s1={s1}, s2={s2}, s3={s3}, s4={s4}, ch={resp_ch}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f1_05(suite):
    res = TestCaseResult("T1-F1-05", "1", "PING / PONG liveness under authenticated G4 server")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f105", 1)
        c = clients[0]
        pong = c.ping("e2e_g4_hb", timeout=1.0)
        ok_ol, _, states, _ = c.get_online(timeout=2.0)
        if pong == ["PONG", "e2e_g4_hb"] and ok_ol and states.get(c.username) == "LOBBY":
            res.passed = True
            res.details = "PONG echoed e2e_g4_hb and connection remained in LOBBY"
        else:
            res.details = f"pong={pong}, ok_ol={ok_ol}, states={states}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
