import socket
import struct
import time
from g4.client import G4TestClient
from g4.support import PROTO_MAX_PAYLOAD_SIZE, TestCaseResult, get_open_fd_count
from typing import List


def case_t2_f1_01(suite):
    res = TestCaseResult("T2-F1-01", "2", "ONLINE_LIST with 22 concurrent clients (no 13-user truncation)")
    t0 = time.time()
    clients: List[G4TestClient] = []
    try:
        clients = suite.reg_and_login("t2f101", 22)
        time.sleep(0.15)
        clients[0].clear_received_msgs()
        ok, cnt, states, raw = clients[0].get_online(timeout=3.0)
        expected = [f"t2f101_{i:02d}" for i in range(1, 23)]
        missing = [u for u in expected if u not in states]
        sizes = clients[0].get_frame_sizes()
        if ok and cnt >= 22 and not missing and len(raw) >= 25 and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes):
            res.passed = True
            res.details = f"22 users present in ONLINE_LIST (declared={cnt}, tokens={len(raw)}, max_frame={max(sizes) if sizes else 0}B)"
        else:
            res.details = f"ok={ok}, cnt={cnt}, tokens={len(raw)}, missing={missing}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t2_f1_02(suite):
    res = TestCaseResult("T2-F1-02", "2", "Duplicate username registration (COLLATE NOCASE) rejected (ERR 202)")
    t0 = time.time()
    c1 = suite.make_client("T2F102_1")
    c2 = suite.make_client("T2F102_2")
    try:
        ok1, _ = c1.register("t2f102_CaseUser", "Pass123!")
        ok2, resp2 = c2.register("t2f102_caseuser", "Pass123!")
        _, code, _ = G4TestClient.parse_err(resp2)
        cnt = suite.db.count_users("t2f102_CaseUser")
        if ok1 and not ok2 and code == 202 and cnt == 1:
            res.passed = True
            res.details = "Case-variant duplicate rejected with ERR 202; DB count == 1"
        else:
            res.details = f"ok1={ok1}, ok2={ok2}, resp2={resp2}, cnt={cnt}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record(res, t0)


def case_t2_f1_03(suite):
    res = TestCaseResult("T2-F1-03", "2", "Wrong password & 5-attempt brute-force lockout (ERR 201)")
    t0 = time.time()
    c = suite.make_client("T2F103")
    try:
        assert c.register("t2f103_lock", "CorrectPass1!")[0]
        codes = []
        for i in range(5):
            ok, resp = c.login("t2f103_lock", f"WrongPass{i}")
            _, code, _ = G4TestClient.parse_err(resp)
            codes.append((ok, code))
        ok6, resp6 = c.login("t2f103_lock", "CorrectPass1!")
        _, code6, _ = G4TestClient.parse_err(resp6)
        if all((not ok and code == 201) for ok, code in codes) and not ok6 and code6 == 201:
            res.passed = True
            res.details = "5 wrong attempts + 6th correct password within lockout all returned ERR 201"
        else:
            res.details = f"codes={codes}, ok6={ok6}, resp6={resp6}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c.close()
    suite.record(res, t0)


def case_t2_f1_04(suite):
    res = TestCaseResult("T2-F1-04", "2", "Duplicate active session login rejection (ERR 203)")
    t0 = time.time()
    c1 = suite.make_client("T2F104_1")
    c2 = suite.make_client("T2F104_2")
    try:
        assert c1.register("t2f104_dup", "Pass123!")[0]
        assert c1.login("t2f104_dup", "Pass123!")[0]
        ok2, resp2 = c2.login("t2f104_dup", "Pass123!")
        _, code2, _ = G4TestClient.parse_err(resp2)
        pong1 = c1.ping("alive_after_dup", timeout=1.5)
        if not ok2 and code2 == 203 and pong1 == ["PONG", "alive_after_dup"]:
            res.passed = True
            res.details = "Duplicate login rejected with ERR 203 while original session remained active"
        else:
            res.details = f"ok2={ok2}, resp2={resp2}, pong1={pong1}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c1.close()
        c2.close()
    suite.record(res, t0)


def case_t2_f1_05(suite):
    res = TestCaseResult("T2-F1-05", "2", "Oversized / zero-length / malformed frames on TCP wire + FD recovery")
    t0 = time.time()
    canary = None
    try:
        # Warm-up DB + record clean baseline
        w = suite.make_client("T2F105_warm")
        w.register("t2f105_warm", "Pass123!")
        w.close()
        time.sleep(0.25)
        base_fds = get_open_fd_count(suite.server_pid)

        canary = suite.make_client("T2F105_canary")
        assert canary.register("t2f105_canary", "Pass123!")[0]
        assert canary.login("t2f105_canary", "Pass123!")[0]

        bad_frames = [
            ("zero_len", struct.pack("!I", 0)),
            ("len_4097", struct.pack("!I", 4097) + (b"A" * 4096) + b"\n"),
            ("len_65537", struct.pack("!I", 65537)),
            ("no_newline", struct.pack("!I", 10) + b"PING\thello"),
        ]
        closed_ok = True
        for label, raw_bytes in bad_frames:
            s = socket.create_connection((suite.host, suite.port), timeout=2.0)
            s.settimeout(2.0)
            try:
                s.sendall(raw_bytes)
                # Drain until EOF/RST
                got_eof = False
                deadline = time.time() + 2.0
                while time.time() < deadline:
                    try:
                        data = s.recv(1024)
                        if not data:
                            got_eof = True
                            break
                    except (ConnectionResetError, BrokenPipeError, OSError):
                        got_eof = True
                        break
                if not got_eof:
                    closed_ok = False
            finally:
                s.close()

        pong = canary.ping("still_healthy", timeout=2.0)
        canary.close()
        canary = None
        time.sleep(0.3)
        after_fds = get_open_fd_count(suite.server_pid)
        fd_ok = (base_fds is None) or (after_fds == base_fds)
        if closed_ok and pong == ["PONG", "still_healthy"] and fd_ok:
            res.passed = True
            res.details = f"All 4 malformed sockets dropped; canary survived; FDs base={base_fds} after={after_fds}"
        else:
            res.details = f"closed_ok={closed_ok}, pong={pong}, base_fds={base_fds}, after_fds={after_fds}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        if canary:
            canary.close()
    suite.record(res, t0)


def case_t2_f1_06(suite):
    res = TestCaseResult("T2-F1-06", "2", "Malformed tokens & uint32 overflow in protocol commands (ERR 102/101)")
    t0 = time.time()
    c = suite.make_client("T2F106")
    try:
        c.send_raw("REGISTER\t4294967296\tu\tp")
        r1 = c.wait_for_msg("ERR", timeout=2.0)
        c.send_raw("LOGIN\t-1\tu\tp")
        r2 = c.wait_for_msg("ERR", timeout=2.0)
        c.send_raw("MOVE\tabc\t1\t7\t7")
        r3 = c.wait_for_msg("ERR", timeout=2.0)
        c.send_raw("UNKNOWN_CMD\t1")
        r4 = c.wait_for_msg("ERR", timeout=2.0)
        pong = c.ping("after_bad_tokens", timeout=1.5)
        codes = [G4TestClient.parse_err(x)[1] for x in (r1, r2, r3, r4)]
        if (
            codes[0] in (100, 102) and codes[1] in (100, 102)
            and codes[2] in (100, 102) and codes[3] == 101
            and pong == ["PONG", "after_bad_tokens"]
        ):
            res.passed = True
            res.details = f"Returned ERR codes {codes} cleanly and kept socket alive"
        else:
            res.details = f"codes={codes}, r1..r4={(r1, r2, r3, r4)}, pong={pong}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        c.close()
    suite.record(res, t0)
