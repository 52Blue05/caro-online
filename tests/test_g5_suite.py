"""Chạy bộ G5. Các kịch bản nằm trong tests/g5/."""

import argparse
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from g5 import concurrency, resilience, soak
from g5.client import G5TestClient
from g5.support import DBVerifier, TestCaseResult, TestLogger
from typing import Dict, List, Optional, Tuple

class G5SuiteRunner:
    def __init__(self, args: argparse.Namespace, logger: TestLogger):
        self.host = args.host
        self.port = args.port
        self.db_path = args.db
        self.server_pid = args.pid
        self.client_bin = args.client_bin
        self.ss_log = args.ss_log
        self.invite_timeout = args.invite_timeout
        self.duration = args.duration
        self.section = args.section
        self.logger = logger
        self.db = DBVerifier(args.db)
        self.results: List[TestCaseResult] = []
        self.load_metrics: Dict[str, object] = {}

    def make_client(self, name: str, start_reader: bool = True, rcvbuf: Optional[int] = None) -> G5TestClient:
        cl = G5TestClient(self.host, self.port, name=name)
        cl.connect(start_reader=start_reader, rcvbuf=rcvbuf)
        return cl

    def reg_and_login(self, prefix: str, count: int) -> List[G5TestClient]:
        clients: List[G5TestClient] = []
        for i in range(1, count + 1):
            uname = f"{prefix}_{i:02d}"
            cl = self.make_client(uname)
            ok_r, resp_r = cl.register(uname, "Pass123!")
            assert ok_r, f"register failed for {uname}: {resp_r}"
            ok_l, resp_l = cl.login(uname, "Pass123!")
            assert ok_l, f"login failed for {uname}: {resp_l}"
            clients.append(cl)
        return clients

    def start_match(self, c1: G5TestClient, c2: G5TestClient, timeout: float = 5.0) -> Tuple[int, G5TestClient, G5TestClient]:
        ok_c, resp_c, _ = c1.challenge(c2.username, timeout=timeout)
        assert ok_c, f"challenge {c1.username}->{c2.username} failed: {resp_c}"
        req = c2.wait_for_challenge_req(timeout=timeout)
        assert req is not None, f"{c2.username} did not receive CHALLENGE_REQ"
        c2.respond_challenge(req[0], accept=True)
        gs1 = c1.wait_for_game_start(timeout=timeout)
        gs2 = c2.wait_for_game_start(timeout=timeout)
        assert gs1 is not None and gs2 is not None, "Missing GAME_START"
        assert gs1[0] == gs2[0], f"Mismatched game IDs: {gs1[0]} vs {gs2[0]}"
        pX = c1 if gs1[1] == "X" else c2
        pO = c2 if pX is c1 else c1
        return gs1[0], pX, pO

    def play_win_match(
        self,
        gid: int,
        pX: G5TestClient,
        pO: G5TestClient,
        latencies: Optional[List[float]] = None,
        timeout: float = 6.0,
    ) -> int:
        """Play a 9-move 5-in-a-row win for X and settle end-of-game pushes."""
        moves = [
            (0, 0), (1, 0),
            (0, 1), (1, 1),
            (0, 2), (1, 2),
            (0, 3), (1, 3),
            (0, 4),
        ]
        for idx, (r, c) in enumerate(moves):
            seq = idx + 1
            mover = pX if seq % 2 == 1 else pO
            other = pO if mover is pX else pX
            t0 = time.perf_counter()
            ok, resp = mover.send_move(gid, seq, r, c, timeout=timeout)
            t1 = time.perf_counter()
            assert ok, f"Move failed gid={gid} seq={seq}: {resp}"
            if latencies is not None:
                latencies.append((t1 - t0) * 1000.0)
            bcast = other.wait_for_move_broadcast(gid, seq=seq, timeout=timeout)
            assert bcast is not None, f"Missing MOVE_BROADCAST gid={gid} seq={seq}"

        go_x = pX.wait_for_game_over(gid, timeout=timeout)
        go_o = pO.wait_for_game_over(gid, timeout=timeout)
        assert go_x is not None and go_o is not None, f"Missing GAME_OVER gid={gid}"

        # Wait for pushed GAME_LOG_END (req_id=0) and STATS_UPDATE on both players
        for cl in (pX, pO):
            ok_log, _, _, _ = cl.collect_game_log(0, gid, timeout=timeout)
            assert ok_log, f"Missing pushed game log gid={gid} on {cl.username}"
            st = cl.wait_for_msg("STATS_UPDATE", timeout=timeout)
            assert st is not None, f"Missing STATS_UPDATE gid={gid} on {cl.username}"
        return len(moves)

    def run_background_matches(
        self, prefix: str, num_matches: int, moves_per_match: int = 9
    ) -> Tuple[List[G5TestClient], threading.Thread, List[str]]:
        """Launch `num_matches` concurrent matches in background threads."""
        clients = self.reg_and_login(prefix, num_matches * 2)
        matches = [self.start_match(clients[2 * i], clients[2 * i + 1]) for i in range(num_matches)]
        errors: List[str] = []

        def worker():
            def play_one(m: Tuple[int, G5TestClient, G5TestClient]):
                gid, pX, pO = m
                self.play_win_match(gid, pX, pO, timeout=8.0)

            with ThreadPoolExecutor(max_workers=num_matches) as pool:
                futs = [pool.submit(play_one, m) for m in matches]
                for f in futs:
                    try:
                        f.result()
                    except Exception as exc:
                        errors.append(str(exc))

        t = threading.Thread(target=worker, daemon=True)
        t.start()
        return clients, t, errors

    def record(self, res: TestCaseResult, t0: float):
        res.duration_ms = (time.time() - t0) * 1000.0
        self.results.append(res)
        status = "PASS" if res.passed else "FAIL"
        self.logger.log(f"[{status}] {res.case_id} ({res.duration_ms:.1f} ms) - {res.description} | {res.details}")

    def run(self) -> int:
        if self.section in ("all", "t5h1"):
            concurrency.run_t5h1(self)
        if self.section in ("all", "t5h2"):
            resilience.run_t5h2(self)
        if self.section in ("all", "t5h3"):
            soak.run_t5h3(self)

        passed = sum(1 for r in self.results if r.passed)
        total = len(self.results)
        self.logger.raw_log("=================================================================")
        self.logger.raw_log(f"G5 SUMMARY: {passed}/{total} tests PASSED")
        if self.load_metrics:
            m = self.load_metrics
            self.logger.raw_log(
                f"T5H1 LOAD METRICS: rounds={m['rounds']}, matches={m['matches']}, moves={m['moves']}, "
                f"p50={m['p50_ms']:.2f}ms, p95={m['p95_ms']:.2f}ms, avg={m['avg_ms']:.2f}ms, "
                f"max={m['max_ms']:.2f}ms, FDs={m['base_fds']}->{m['end_fds']}"
            )
        self.logger.raw_log("=================================================================")
        return 0 if passed == total else 1

def main() -> int:
    parser = argparse.ArgumentParser(description="Caro Online Week 5 (G5) Test Suite")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9510)
    parser.add_argument("--db", required=True)
    parser.add_argument("--pid", type=int, default=None)
    parser.add_argument("--client-bin", default="bin/caro_client")
    parser.add_argument("--log", default="tests/g5_results.log")
    parser.add_argument("--ss-log", default="tests/g5_ss.log")
    parser.add_argument("--invite-timeout", type=float, default=1.0)
    parser.add_argument("--duration", type=float, default=15.0)
    parser.add_argument("--section", choices=["all", "t5h1", "t5h2", "t5h3"], default="all")
    args = parser.parse_args()

    logger = TestLogger(args.log)
    try:
        runner = G5SuiteRunner(args, logger)
        return runner.run()
    finally:
        logger.close()

if __name__ == "__main__":
    sys.exit(main())
