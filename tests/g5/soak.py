import os
import subprocess
import time
from g5.cli import CaroCLIDriver
from g5.client import G5TestClient
from g5.support import TestCaseResult
from typing import List


def run_t5h3(suite):
    res = TestCaseResult(
        "T5H3-01",
        "T5H3",
        "2-CLI interactive async invite/move while waiting on stdin + ss -tan + no cross-match leakage",
    )
    t0 = time.time()
    cli1 = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    cli2 = CaroCLIDriver(suite.client_bin, suite.host, suite.port)
    bg_clients: List[G5TestClient] = []
    try:
        # Start 2 background protocol clients in a separate match to verify zero cross-match leakage
        bg_clients = suite.reg_and_login("t5h3_bg", 2)
        bg_gid, bg_x, bg_o = suite.start_match(bg_clients[0], bg_clients[1])

        cli1.start()
        cli2.start()
        assert cli1.wait_for_regex(r"caro\s*\(guest\)>", timeout=4.0)[0]
        assert cli2.wait_for_regex(r"caro\s*\(guest\)>", timeout=4.0)[0]

        for drv, uname in ((cli1, "t5h3_cli1"), (cli2, "t5h3_cli2")):
            drv.send_line(f"register {uname} Pass123!")
            assert drv.wait_for_regex(r"(registr|success|ok)", timeout=4.0)[0]
            drv.send_line(f"login {uname} Pass123!")
            assert drv.wait_for_regex(r"(login successful|@lobby)", timeout=4.0)[0]

        # Capture ss -tan socket/network state while all connections are active
        ss_out = subprocess.check_output(["ss", "-tan"], text=True, timeout=5.0)
        ss_lines = [ln for ln in ss_out.splitlines() if f":{suite.port}" in ln or ln.startswith("State")]
        os.makedirs(os.path.dirname(os.path.abspath(suite.ss_log)), exist_ok=True)
        with open(suite.ss_log, "w", encoding="utf-8") as f:
            f.write(f"# ss -tan captured for port {suite.port} at {time.strftime('%Y-%m-%d %H:%M:%S')}\n")
            f.write("\n".join(ss_lines) + "\n")

        listen_cnt = sum(1 for ln in ss_lines if "LISTEN" in ln and f":{suite.port}" in ln)
        estab_cnt = sum(1 for ln in ss_lines if "ESTAB" in ln and f":{suite.port}" in ln)
        assert listen_cnt >= 1 and estab_cnt >= 4, f"Unexpected ss -tan counts: listen={listen_cnt}, estab={estab_cnt}"

        # cli1 challenges cli2 while cli2 is idle waiting on stdin
        p_cli2 = cli2.mark()
        cli1.send_line("challenge t5h3_cli2")
        ok_inv, _ = cli2.wait_for_regex(r"CHALLENGE.*t5h3_cli1", timeout=4.0, from_pos=p_cli2)
        assert ok_inv, "cli2 did not receive CHALLENGE while waiting on stdin"

        p_cli1_start = cli1.mark()
        p_cli2_start = cli2.mark()
        cli2.send_line("accept")
        assert cli1.wait_for_regex(r"(?:MATCH STARTED|Match\s*#\d+)", timeout=4.0, from_pos=p_cli1_start)[0]
        assert cli2.wait_for_regex(r"(?:MATCH STARTED|Match\s*#\d+)", timeout=4.0, from_pos=p_cli2_start)[0]

        # Background match plays moves; verify cli1 & cli2 do NOT see bg_gid or bg moves
        assert bg_x.send_move(bg_gid, 1, 12, 12, timeout=4.0)[0]
        assert bg_o.wait_for_move_broadcast(bg_gid, seq=1, timeout=4.0) is not None
        assert bg_o.send_move(bg_gid, 2, 12, 13, timeout=4.0)[0]
        assert bg_x.wait_for_move_broadcast(bg_gid, seq=2, timeout=4.0) is not None
        time.sleep(0.2)
        for drv, lbl in ((cli1, "cli1"), (cli2, "cli2")):
            out_after = drv.get_output(p_cli1_start if drv is cli1 else p_cli2_start)
            assert f"Match #{bg_gid}" not in out_after, f"Cross-match leakage of bg_gid in {lbl}"
            assert "(12, 12)" not in out_after and "(12,12)" not in out_after, f"Cross-match move leakage in {lbl}"

        # cli1 plays move 7 7 -> cli2 receives it immediately while waiting on stdin
        p_cli2_mv = cli2.mark()
        cli1.send_line("move 7 7")
        assert cli2.wait_for_regex(r"\[X\]", timeout=4.0, from_pos=p_cli2_mv)[0]
        assert cli2.wait_for_regex(r"TURN\s*#2", timeout=4.0, from_pos=p_cli2_mv)[0]

        # cli2 plays move 7 8 -> cli1 receives it immediately while waiting on stdin
        p_cli1_mv = cli1.mark()
        cli2.send_line("move 7 8")
        assert cli1.wait_for_regex(r"\[O\]", timeout=4.0, from_pos=p_cli1_mv)[0]
        assert cli1.wait_for_regex(r"TURN\s*#3", timeout=4.0, from_pos=p_cli1_mv)[0]

        cli1.send_line("resign")
        assert cli1.wait_for_regex(r"(game over|you lost|resign|@lobby)", timeout=4.0)[0]
        assert cli2.wait_for_regex(r"(game over|you won|resign|@lobby)", timeout=4.0)[0]

        cli1.send_line("quit")
        cli2.send_line("quit")
        rc1 = cli1.wait_exit(timeout=3.0)
        rc2 = cli2.wait_exit(timeout=3.0)
        assert rc1 == 0 and rc2 == 0, f"Unexpected CLI exit codes: rc1={rc1}, rc2={rc2}"

        res.passed = True
        res.details = (
            f"2-CLI async invite/move OK, no bg_gid={bg_gid} leakage, "
            f"ss -tan verified (LISTEN={listen_cnt}, ESTAB={estab_cnt})"
        )
    except Exception as exc:
        res.details = f"Exception: {exc}"
    finally:
        cli1.terminate()
        cli2.terminate()
        for cl in bg_clients:
            cl.close()
    suite.record(res, t0)
