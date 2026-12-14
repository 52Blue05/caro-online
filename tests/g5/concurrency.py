import os
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from g5.client import G5TestClient
from g5.support import TestCaseResult, get_open_fd_count, percentile
from typing import List, Tuple


def run_t5h1(suite):
    res = TestCaseResult(
        "T5H1-01",
        "T5H1",
        f"20-account / 10-concurrent-match load test (duration={suite.duration:.1f}s)",
    )
    t0 = time.time()
    clients: List[G5TestClient] = []
    latencies_ms: List[float] = []
    lat_lock = threading.Lock()
    total_matches = 0
    total_moves = 0
    game_ids: List[int] = []

    try:
        warm = suite.make_client("t5h1_warm")
        warm.register("t5h1_warm", "Pass123!")
        warm.close()
        time.sleep(0.25)
        base_fds = get_open_fd_count(suite.server_pid)

        clients = suite.reg_and_login("g5_load", 20)
        ok_ol, cnt_ol, states, _ = clients[0].get_online(timeout=5.0)
        assert ok_ol and cnt_ol >= 20
        assert all(states.get(f"g5_load_{i:02d}") == "LOBBY" for i in range(1, 21))

        deadline = time.time() + suite.duration
        round_idx = 0
        while round_idx == 0 or time.time() < deadline:
            round_idx += 1
            # Initiate all 10 challenges
            for i in range(10):
                ok_c, resp_c, _ = clients[2 * i].challenge(clients[2 * i + 1].username, timeout=5.0)
                assert ok_c, f"Round {round_idx} challenge {i} failed: {resp_c}"
            for i in range(10):
                req = clients[2 * i + 1].wait_for_challenge_req(timeout=5.0)
                assert req is not None, f"Round {round_idx} missing CHALLENGE_REQ on pair {i}"
                clients[2 * i + 1].respond_challenge(req[0], accept=True)

            # Barrier: wait for ALL 10 GAME_START pairs (20 GAME_START messages) BEFORE playing moves
            matches: List[Tuple[int, G5TestClient, G5TestClient]] = []
            for i in range(10):
                c1, c2 = clients[2 * i], clients[2 * i + 1]
                gs1 = c1.wait_for_game_start(timeout=6.0)
                gs2 = c2.wait_for_game_start(timeout=6.0)
                assert gs1 is not None and gs2 is not None, f"Round {round_idx} missing GAME_START on pair {i}"
                assert gs1[0] == gs2[0], f"Round {round_idx} game_id mismatch"
                pX = c1 if gs1[1] == "X" else c2
                pO = c2 if pX is c1 else c1
                matches.append((gs1[0], pX, pO))

            assert len({m[0] for m in matches}) == 10, "Expected 10 distinct concurrent game IDs"

            # Play all 10 matches concurrently
            def play_match(m: Tuple[int, G5TestClient, G5TestClient]) -> int:
                gid, pX, pO = m
                local_lats: List[float] = []
                mv_cnt = suite.play_win_match(gid, pX, pO, latencies=local_lats, timeout=8.0)
                with lat_lock:
                    latencies_ms.extend(local_lats)
                return mv_cnt

            with ThreadPoolExecutor(max_workers=10) as pool:
                futs = [pool.submit(play_match, m) for m in matches]
                for f in futs:
                    total_moves += f.result()

            total_matches += 10
            game_ids.extend(m[0] for m in matches)
            for cl in clients:
                cl.drain_queue()

        # Compute latency stats
        latencies_ms.sort()
        p50 = percentile(latencies_ms, 50.0)
        p95 = percentile(latencies_ms, 95.0)
        max_lat = latencies_ms[-1] if latencies_ms else 0.0
        avg_lat = sum(latencies_ms) / len(latencies_ms) if latencies_ms else 0.0

        # Verify DB persistence, scoring, and disk game logs
        db_users = suite.db.get_users_by_prefix("g5_load_")
        assert len(db_users) == 20, f"Expected 20 DB users, got {len(db_users)}"
        total_pts = sum(u[2] for u in db_users)
        total_wins = sum(u[3] for u in db_users)
        total_draws = sum(u[4] for u in db_users)
        total_losses = sum(u[5] for u in db_users)
        assert total_pts == total_matches * 3, f"Points mismatch: {total_pts} != {total_matches * 3}"
        assert total_wins == total_matches and total_losses == total_matches and total_draws == 0

        for gid in game_ids:
            g_row = suite.db.get_game(gid)
            assert g_row is not None and g_row[3] == "FINISHED" and g_row[4] == "WIN", f"Bad DB game {gid}: {g_row}"
            assert suite.db.get_move_count(gid) == 9, f"Bad move count for gid={gid}"
            log_file = os.path.join("logs", f"game_{gid}.log")
            assert os.path.isfile(log_file), f"Missing disk game log: {log_file}"

        # Verify wire leaderboard & game log query on last game
        ok_lb, _, rows, _ = clients[0].get_leaderboard(limit=50, offset=0, timeout=5.0)
        assert ok_lb
        load_rows = [r for r in rows if str(r["username"]).startswith("g5_load_")]
        assert len(load_rows) == 20 and sum(int(r["points"]) for r in load_rows) == total_matches * 3

        ok_gl, gl_sum, gl_moves, _ = clients[0].get_game_log(game_ids[-1], timeout=5.0)
        assert ok_gl and gl_sum is not None and len(gl_moves) == 9

        for cl in clients:
            cl.close()
        clients = []
        time.sleep(0.5)
        end_fds = get_open_fd_count(suite.server_pid)
        fd_ok = (base_fds is None or end_fds == base_fds)
        assert fd_ok, f"FD leak after load test: base={base_fds}, end={end_fds}"

        suite.load_metrics = {
            "rounds": round_idx,
            "matches": total_matches,
            "moves": total_moves,
            "p50_ms": p50,
            "p95_ms": p95,
            "avg_ms": avg_lat,
            "max_ms": max_lat,
            "base_fds": base_fds,
            "end_fds": end_fds,
        }
        res.passed = True
        res.details = (
            f"rounds={round_idx}, matches={total_matches}, moves={total_moves}, "
            f"p50={p50:.2f}ms, p95={p95:.2f}ms, max={max_lat:.2f}ms, FDs={base_fds}->{end_fds}"
        )
    except Exception as exc:
        res.details = f"Exception: {exc}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
