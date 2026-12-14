"""Chạy bộ G3. Các kịch bản nằm trong tests/g3/."""

import argparse
import sys
import time
from g3 import boundaries, features, interactions, parallel
from g3.client import G3TestClient
from g3.support import COLOR_CYAN, COLOR_GREEN, COLOR_RED, COLOR_RESET, TestCaseResult, TestLogger
from typing import List, Optional

class G3TestSuite:
    def __init__(self, host: str, port: int, server_pid: Optional[int], db_path: str, logger: TestLogger, invite_timeout: float = 32.0):
        self.host = host
        self.port = port
        self.server_pid = server_pid
        self.db_path = db_path
        self.logger = logger
        self.invite_timeout = invite_timeout
        self.results: List[TestCaseResult] = []

    def make_client(self, name: str) -> G3TestClient:
        c = G3TestClient(self.host, self.port, name=name)
        c.connect()
        return c

    @staticmethod
    def is_game_event(raw_msg: str, forbidden_game_id: int) -> bool:
        """
        Determines whether raw_msg belongs to forbidden_game_id via strict token parsing.
        Prevents false positive leakage detection caused by substring matching on sequence numbers.
        """
        game_cmds = {
            "GAME_START", "MOVE", "MOVE_ACK", "MOVE_BROADCAST",
            "OFFER_DRAW", "DRAW_RESP", "RESIGN", "GAME_OVER"
        }
        tokens = raw_msg.strip("\r\n").split("\t")
        if len(tokens) < 2:
            return False
        cmd = tokens[0]
        str_gid = str(forbidden_game_id)
        if cmd in game_cmds and tokens[1] == str_gid:
            return True
        if cmd == "ERR" and len(tokens) >= 4 and tokens[1] == str_gid:
            return True
        return False

    def record_result(self, res: TestCaseResult, start_time: float):
        res.duration_ms = (time.time() - start_time) * 1000.0
        self.results.append(res)
        status_str = f"{COLOR_GREEN}PASS{COLOR_RESET}" if res.passed else f"{COLOR_RED}FAIL{COLOR_RESET}"
        self.logger.log(
            f"[{res.case_id}] {res.group} - {res.description}: {status_str} ({res.duration_ms:.1f}ms)",
            COLOR_GREEN if res.passed else COLOR_RED
        )
        if res.details:
            self.logger.log(f"    Details: {res.details}")

    def print_summary(self) -> int:
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.raw_log(f"{'E2E TEST SUMMARY MATRIX':^90}")
        self.logger.raw_log("=" * 90)
        self.logger.raw_log(f"{'Case ID':<15} | {'Group':<28} | {'Result':<6} | {'Time (ms)':>9} | Description")
        self.logger.raw_log("-" * 90)

        passed_count = 0
        total_count = len(self.results)

        for r in self.results:
            if r.passed:
                passed_count += 1
                res_col = f"{COLOR_GREEN}PASS{COLOR_RESET}"
            else:
                res_col = f"{COLOR_RED}FAIL{COLOR_RESET}"
            self.logger.raw_log(f"{r.case_id:<15} | {r.group:<28} | {res_col:<15} | {r.duration_ms:>9.1f} | {r.description}")

        pass_rate = (passed_count / total_count * 100.0) if total_count > 0 else 0.0
        self.logger.raw_log("=" * 90)
        summary_line = f"FINAL OUTCOME: {passed_count} / {total_count} TEST CASES PASSED ({pass_rate:.1f}%)"
        if passed_count == total_count and total_count > 0:
            self.logger.log(f"{summary_line} — ALL CRITERIA VERIFIED (PASS)", COLOR_GREEN)
            return 0
        else:
            self.logger.log(f"{summary_line} — CRITERIA NOT MET (FAIL)", COLOR_RED)
            return 1

def main():
    parser = argparse.ArgumentParser(description="Milestone G3 Automated 4-Tier E2E Test Suite")
    parser.add_argument("--host", default="127.0.0.1", help="Target server host (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=9350, help="Target server port (default: 9350)")
    parser.add_argument("--pid", type=int, default=None, help="Target server PID for monitoring")
    parser.add_argument("--db", default="tests/test_g3.db", help="Target SQLite database path")
    parser.add_argument("--log", default="tests/test_g3_results.log", help="Output execution log path")
    parser.add_argument("--invite-timeout", type=float, default=32.0, help="Timeout in seconds for invite expiration TC-T2-05")
    args = parser.parse_args()

    logger = TestLogger(args.log)
    suite = G3TestSuite(
        host=args.host,
        port=args.port,
        server_pid=args.pid,
        db_path=args.db,
        logger=logger,
        invite_timeout=args.invite_timeout
    )

    logger.log("=================================================================", COLOR_CYAN)
    logger.log("   CARO ONLINE C11/LINUX - MILESTONE G3 AUTOMATED TEST SUITE    ", COLOR_CYAN)
    logger.log("=================================================================", COLOR_CYAN)
    logger.log(f"Target Server : {args.host}:{args.port}")
    logger.log(f"Database Path : {args.db}")
    logger.log(f"Execution Log : {args.log}")
    if args.pid:
        logger.log(f"Server PID    : {args.pid}")

    try:
        features.run_tier1_features(suite)
        boundaries.run_tier2_boundary_corner(suite)
        interactions.run_tier3_cross_features(suite)
        parallel.run_tier4_real_world(suite)
        status = suite.print_summary()
    finally:
        logger.close()

    sys.exit(status)

if __name__ == "__main__":
    main()
