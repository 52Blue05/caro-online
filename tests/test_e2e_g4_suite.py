"""Chạy bộ G4. Các kịch bản nằm trong tests/g4/."""

import argparse
import os
import re
import signal
import socket
import subprocess
import sys
import time
from g4 import (
    t1_accounts,
    t1_cli,
    t1_history,
    t1_matches,
    t1_ranking,
    t2_accounts,
    t2_cli,
    t2_history,
    t2_matches,
    t2_ranking,
    t3_recovery,
    t3_sessions,
    t3_transactions,
    t4_tournament,
    t4_workloads,
)
from g4.client import G4TestClient
from g4.support import (
    COLOR_CYAN,
    COLOR_GREEN,
    COLOR_RED,
    COLOR_RESET,
    DBVerifier,
    TEST_CATALOG,
    TestCaseResult,
    TestLogger,
)
from typing import List, Optional, Tuple

class G4E2ETestSuite:
    def __init__(
        self,
        host: str,
        port: int,
        db_path: str,
        server_pid: Optional[int],
        server_bin: str,
        client_bin: str,
        logger: TestLogger,
        invite_timeout: float,
        crash_port: int,
        crash_db: str,
        crash_pid_file: str,
    ):
        self.host = host
        self.port = port
        self.db_path = db_path
        self.server_pid = server_pid
        self.server_bin = server_bin
        self.client_bin = client_bin
        self.logger = logger
        self.invite_timeout = invite_timeout
        self.crash_port = crash_port
        self.crash_db = crash_db
        self.crash_pid_file = crash_pid_file
        self.db = DBVerifier(db_path)
        self.results: List[TestCaseResult] = []

    def make_client(self, name: str, port: Optional[int] = None) -> G4TestClient:
        c = G4TestClient(self.host, port or self.port, name=name)
        c.connect()
        return c

    def record(self, res: TestCaseResult, start_ts: float):
        res.duration_ms = (time.time() - start_ts) * 1000.0
        self.results.append(res)
        status = f"{COLOR_GREEN}PASS{COLOR_RESET}" if res.passed else f"{COLOR_RED}FAIL{COLOR_RESET}"
        self.logger.log(
            f"[{res.case_id}] Tier {res.group} - {res.description}: {status} ({res.duration_ms:.1f}ms)",
            COLOR_GREEN if res.passed else COLOR_RED,
        )
        if res.details:
            self.logger.log(f"    Details: {res.details}")

    def reg_and_login(self, prefix: str, count: int, port: Optional[int] = None) -> List[G4TestClient]:
        clients: List[G4TestClient] = []
        for i in range(1, count + 1):
            uname = f"{prefix}_{i:02d}"
            c = self.make_client(uname, port=port)
            ok, resp = c.register(uname, "Pass123!")
            if not ok:
                raise RuntimeError(f"Register failed for {uname}: {resp}")
            ok, resp = c.login(uname, "Pass123!")
            if not ok:
                raise RuntimeError(f"Login failed for {uname}: {resp}")
            clients.append(c)
        return clients

    def start_match(self, challenger: G4TestClient, target: G4TestClient) -> Tuple[int, G4TestClient, G4TestClient]:
        challenger.drain_queue()
        target.drain_queue()
        ok, resp, _ = challenger.challenge(target.username)
        if not ok:
            raise RuntimeError(f"Challenge {challenger.username}->{target.username} failed: {resp}")
        req = target.wait_for_challenge_req(timeout=3.0)
        if not req:
            raise RuntimeError(f"{target.username} did not receive CHALLENGE_REQ")
        target.respond_challenge(req[0], accept=True)
        gs1 = challenger.wait_for_game_start(timeout=5.0)
        gs2 = target.wait_for_game_start(timeout=5.0)
        if not gs1 or not gs2 or gs1[0] != gs2[0]:
            raise RuntimeError(f"GAME_START mismatch: gs1={gs1}, gs2={gs2}")
        pX = challenger if gs1[1] == "X" else target
        pO = target if pX is challenger else challenger
        return gs1[0], pX, pO

    def play_moves(self, gid: int, pX: G4TestClient, pO: G4TestClient, moves: List[Tuple[int, int]], start_seq: int = 1, timeout: float = 3.0):
        for idx, (r, c) in enumerate(moves):
            seq = start_seq + idx
            mover = pX if (seq % 2 == 1) else pO
            other = pO if mover is pX else pX
            ok, resp = mover.send_move(gid, seq, r, c, timeout=timeout)
            if not ok:
                raise RuntimeError(f"MOVE seq={seq} ({r},{c}) failed on game {gid}: {resp}")
            bcast = other.wait_for_move_broadcast(gid, seq=seq, timeout=timeout)
            if not bcast:
                raise RuntimeError(f"MOVE_BROADCAST seq={seq} missing on game {gid}")

    def play_quick_win(self, pX: G4TestClient, pO: G4TestClient, row: int = 7) -> int:
        gid, pX, pO = self.start_match(pX, pO)
        # 9-move win for X: (row,0)..(row,4), O at (0,0)..(0,3)
        opp_row = 0 if row != 0 else 14
        moves = [
            (row, 0), (opp_row, 0),
            (row, 1), (opp_row, 1),
            (row, 2), (opp_row, 2),
            (row, 3), (opp_row, 3),
            (row, 4),
        ]
        self.play_moves(gid, pX, pO, moves)
        go_x = pX.wait_for_game_over(gid, timeout=5.0)
        go_o = pO.wait_for_game_over(gid, timeout=5.0)
        if not go_x or not go_o:
            raise RuntimeError(f"GAME_OVER missing for game {gid}: x={go_x}, o={go_o}")
        return gid

    @staticmethod
    def parse_disk_game_log(gid: int) -> Tuple[str, List[Tuple[int, str, str, int, int]]]:
        path = os.path.join("logs", f"game_{gid}.log")
        if not os.path.exists(path):
            raise FileNotFoundError(f"Disk log missing: {path}")
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            content = f.read()
        move_re = re.compile(
            r"^\s*(\d+)\s+\d{4}-\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2}\s+([XO])\s+(\S+)\s+\(\s*(\d+),\s*(\d+)\)",
            re.MULTILINE,
        )
        parsed_moves = [
            (int(m.group(1)), m.group(2), m.group(3), int(m.group(4)), int(m.group(5)))
            for m in move_re.finditer(content)
        ]
        return content, parsed_moves

    def start_isolated_server(self, port: int, db_path: str, clean_db: bool = True, log_suffix: str = "crash") -> subprocess.Popen:
        if clean_db:
            for ext in ("", "-wal", "-shm"):
                p = db_path + ext
                if os.path.exists(p):
                    os.remove(p)
        env = os.environ.copy()
        env["CARO_INVITE_TIMEOUT"] = str(self.invite_timeout)
        log_path = f"tests/test_e2e_g4_{log_suffix}_server.log"
        log_f = open(log_path, "a", encoding="utf-8")
        proc = subprocess.Popen(
            [self.server_bin, "-h", self.host, "-p", str(port), "-d", db_path],
            stdout=log_f,
            stderr=subprocess.STDOUT,
            env=env,
        )
        log_f.close()
        with open(self.crash_pid_file, "w", encoding="utf-8") as pf:
            pf.write(str(proc.pid))

        deadline = time.time() + 5.0
        ready = False
        while time.time() < deadline:
            if proc.poll() is not None:
                raise RuntimeError(f"Isolated server exited prematurely with code {proc.returncode}")
            try:
                s = socket.create_connection((self.host, port), timeout=0.2)
                s.close()
                ready = True
                break
            except OSError:
                time.sleep(0.08)
        if not ready:
            proc.kill()
            proc.wait(timeout=2.0)
            raise RuntimeError(f"Isolated server on port {port} did not become ready within 5s")
        return proc

    def stop_isolated_server(self, proc: Optional[subprocess.Popen], sigkill: bool = False):
        if proc is not None and proc.poll() is None:
            if sigkill:
                os.kill(proc.pid, signal.SIGKILL)
            else:
                proc.terminate()
            try:
                proc.wait(timeout=3.0)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=2.0)
        if os.path.exists(self.crash_pid_file):
            try:
                os.remove(self.crash_pid_file)
            except OSError:
                pass

    def run_tier1(self):
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.log(">>> EXECUTING TIER 1: FEATURE COVERAGE (27 TESTS)", COLOR_CYAN)
        self.logger.raw_log("=" * 90)
        t1_accounts.case_t1_f1_01(self)
        t1_accounts.case_t1_f1_02(self)
        t1_accounts.case_t1_f1_03(self)
        t1_accounts.case_t1_f1_04(self)
        t1_accounts.case_t1_f1_05(self)
        t1_matches.case_t1_f2_01(self)
        t1_matches.case_t1_f2_02(self)
        t1_matches.case_t1_f2_03(self)
        t1_matches.case_t1_f2_04(self)
        t1_matches.case_t1_f2_05(self)
        t1_ranking.case_t1_f3_01(self)
        t1_ranking.case_t1_f3_02(self)
        t1_ranking.case_t1_f3_03(self)
        t1_ranking.case_t1_f3_04(self)
        t1_ranking.case_t1_f3_05(self)
        t1_history.case_t1_f4_01(self)
        t1_history.case_t1_f4_02(self)
        t1_history.case_t1_f4_03(self)
        t1_history.case_t1_f4_04(self)
        t1_history.case_t1_f4_05(self)
        t1_cli.case_t1_f5_01(self)
        t1_cli.case_t1_f5_02(self)
        t1_cli.case_t1_f5_03(self)
        t1_cli.case_t1_f5_04(self)
        t1_cli.case_t1_f5_05(self)
        t1_cli.case_t1_f5_06(self)
        t1_cli.case_t1_f5_07(self)

    def run_tier2(self):
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.log(">>> EXECUTING TIER 2: BOUNDARY & CORNER CASES (31 TESTS)", COLOR_CYAN)
        self.logger.raw_log("=" * 90)
        t2_accounts.case_t2_f1_01(self)
        t2_accounts.case_t2_f1_02(self)
        t2_accounts.case_t2_f1_03(self)
        t2_accounts.case_t2_f1_04(self)
        t2_accounts.case_t2_f1_05(self)
        t2_accounts.case_t2_f1_06(self)
        t2_matches.case_t2_f2_01(self)
        t2_matches.case_t2_f2_02(self)
        t2_matches.case_t2_f2_03(self)
        t2_matches.case_t2_f2_04(self)
        t2_matches.case_t2_f2_05(self)
        t2_matches.case_t2_f2_06(self)
        t2_matches.case_t2_f2_07(self)
        t2_ranking.case_t2_f3_01(self)
        t2_ranking.case_t2_f3_02(self)
        t2_ranking.case_t2_f3_03(self)
        t2_ranking.case_t2_f3_04(self)
        t2_ranking.case_t2_f3_05(self)
        t2_ranking.case_t2_f3_06(self)
        t2_history.case_t2_f4_01(self)
        t2_history.case_t2_f4_02(self)
        t2_history.case_t2_f4_03(self)
        t2_history.case_t2_f4_04(self)
        t2_history.case_t2_f4_05(self)
        t2_history.case_t2_f4_06(self)
        t2_cli.case_t2_f5_01(self)
        t2_cli.case_t2_f5_02(self)
        t2_cli.case_t2_f5_03(self)
        t2_cli.case_t2_f5_04(self)
        t2_cli.case_t2_f5_05(self)
        t2_cli.case_t2_f5_06(self)

    def run_tier3(self):
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.log(">>> EXECUTING TIER 3: CROSS-FEATURE COMBINATIONS (16 TESTS)", COLOR_CYAN)
        self.logger.raw_log("=" * 90)
        t3_transactions.case_t3_01(self)
        t3_transactions.case_t3_02(self)
        t3_transactions.case_t3_03(self)
        t3_transactions.case_t3_04(self)
        t3_transactions.case_t3_05(self)
        t3_sessions.case_t3_06(self)
        t3_sessions.case_t3_07(self)
        t3_sessions.case_t3_08(self)
        t3_sessions.case_t3_09(self)
        t3_sessions.case_t3_10(self)
        t3_sessions.case_t3_11(self)
        t3_recovery.case_t3_12(self)
        t3_recovery.case_t3_13(self)
        t3_recovery.case_t3_14(self)
        t3_recovery.case_t3_15(self)
        t3_recovery.case_t3_16(self)

    def run_tier4(self):
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.log(">>> EXECUTING TIER 4: REAL-WORLD APPLICATION SCENARIOS (7 TESTS)", COLOR_CYAN)
        self.logger.raw_log("=" * 90)
        t4_tournament.case_t4_01(self)
        t4_tournament.case_t4_02(self)
        t4_tournament.case_t4_03(self)
        t4_workloads.case_t4_04(self)
        t4_workloads.case_t4_05(self)
        t4_workloads.case_t4_06(self)
        t4_workloads.case_t4_07(self)

    def print_summary(self) -> int:
        self.logger.raw_log("\n" + "=" * 96)
        self.logger.raw_log(f"{'WEEK 4 (G4) OPAQUE-BOX E2E TEST SUMMARY':^96}")
        self.logger.raw_log("=" * 96)
        self.logger.raw_log(f"{'Case ID':<12} | {'Tier':<6} | {'Result':<6} | {'Time (ms)':>9} | Description")
        self.logger.raw_log("-" * 96)
        passed = 0
        for r in self.results:
            if r.passed:
                passed += 1
            tag = "PASS" if r.passed else "FAIL"
            self.logger.raw_log(f"{r.case_id:<12} | {r.group:<6} | {tag:<6} | {r.duration_ms:>9.1f} | {r.description}")
        total = len(self.results)
        pct = (passed / total * 100.0) if total > 0 else 0.0
        self.logger.raw_log("=" * 96)
        summary = f"FINAL OUTCOME: {passed} / {total} TEST CASES PASSED ({pct:.1f}%)"
        if passed == total and total > 0:
            self.logger.log(f"{summary} -- ALL CRITERIA VERIFIED (PASS)", COLOR_GREEN)
            return 0
        self.logger.log(f"{summary} -- CRITERIA NOT MET (FAIL)", COLOR_RED)
        return 1

def main():
    parser = argparse.ArgumentParser(description="Week 4 (G4) 4-Tier Opaque-Box E2E Test Suite (81 Tests)")
    parser.add_argument("--host", default="127.0.0.1", help="Target server host")
    parser.add_argument("--port", type=int, default=9410, help="Target server port")
    parser.add_argument("--db", default="tests/test_e2e_g4.db", help="Target SQLite DB path")
    parser.add_argument("--pid", type=int, default=None, help="Target server PID for /proc/<pid>/fd checks")
    parser.add_argument("--server-bin", default="./bin/caro_server", help="Path to caro_server binary")
    parser.add_argument("--client-bin", default="./bin/caro_client", help="Path to caro_client binary")
    parser.add_argument("--log", default="tests/test_e2e_g4_results.log", help="Results log path")
    parser.add_argument("--invite-timeout", type=float, default=1.0, help="Configured CARO_INVITE_TIMEOUT")
    parser.add_argument("--tier", choices=["1", "2", "3", "4", "all"], default="all", help="Tier filter")
    parser.add_argument("--crash-port", type=int, default=9411, help="Isolated port for crash/empty-DB sub-tests")
    parser.add_argument("--crash-db", default="tests/test_e2e_g4_crash.db", help="Isolated DB for crash/empty-DB sub-tests")
    parser.add_argument("--crash-pid-file", default="tests/test_e2e_g4_crash.pid", help="PID file for crash sub-server")
    parser.add_argument("--list", action="store_true", help="List all 81 E2E test cases and exit")
    args = parser.parse_args()

    if args.list:
        for cid, tier, desc in TEST_CATALOG:
            if args.tier == "all" or args.tier == tier:
                print(f"{cid}\tTier {tier}\t{desc}")
        sys.exit(0)

    logger = TestLogger(args.log)
    suite = G4E2ETestSuite(
        host=args.host,
        port=args.port,
        db_path=args.db,
        server_pid=args.pid,
        server_bin=args.server_bin,
        client_bin=args.client_bin,
        logger=logger,
        invite_timeout=args.invite_timeout,
        crash_port=args.crash_port,
        crash_db=args.crash_db,
        crash_pid_file=args.crash_pid_file,
    )

    logger.log("=================================================================", COLOR_CYAN)
    logger.log("   CARO ONLINE C11/LINUX - WEEK 4 (G4) E2E TEST SUITE            ", COLOR_CYAN)
    logger.log("=================================================================", COLOR_CYAN)
    logger.log(f"Target Server : {args.host}:{args.port} (crash sub-port: {args.crash_port})")
    logger.log(f"Database Path : {args.db}")
    logger.log(f"Results Log   : {args.log}")
    logger.log(f"Tier Filter   : {args.tier}")
    if args.pid:
        logger.log(f"Server PID    : {args.pid}")

    try:
        if args.tier in ("1", "all"):
            suite.run_tier1()
        if args.tier in ("2", "all"):
            suite.run_tier2()
        if args.tier in ("3", "all"):
            suite.run_tier3()
        if args.tier in ("4", "all"):
            suite.run_tier4()
        status = suite.print_summary()
    finally:
        logger.close()

    sys.exit(status)

if __name__ == "__main__":
    main()
