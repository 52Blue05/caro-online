import struct
import threading
import time
from g2.support import TestCaseResult
from typing import List


def run_bot_20_concurrent_workloads(suite):
    result = TestCaseResult("BOT-CONCUR-01", "20-Client Concurrency",
                            "20 simultaneous TCP connections with mixed workloads (rapid, fragmented, coalesced, slow)")
    start_time = time.time()
    num_clients = 20
    barrier = threading.Barrier(num_clients)
    thread_errors = []
    rtt_records = []
    lock = threading.Lock()

    def worker_rapid_ping(idx: int, rounds: int = 10):
        try:
            s = suite.connect_socket(timeout=5.0)
            barrier.wait(timeout=5.0)
            for seq in range(rounds):
                token = f"rapid_w{idx}_seq{seq}"
                t0 = time.time()
                s.sendall(suite.pack_frame(f"PING\t{token}"))
                resp = suite.unpack_frame(s, timeout=4.0)
                rtt = (time.time() - t0) * 1000.0
                with lock:
                    rtt_records.append(rtt)
                expected = f"PONG\t{token}\n"
                if resp != expected:
                    raise ValueError(f"Worker {idx} seq {seq} mismatch: expected {repr(expected)}, got {repr(resp)}")
            s.close()
        except Exception as e:
            with lock:
                thread_errors.append(f"Rapid Worker {idx}: {str(e)}")

    def worker_fragmented_stream(idx: int, rounds: int = 3):
        try:
            s = suite.connect_socket(timeout=5.0)
            barrier.wait(timeout=5.0)
            for seq in range(rounds):
                token = f"frag_w{idx}_seq{seq}"
                frame = suite.pack_frame(f"PING\t{token}")
                # Send byte-by-byte with small delays
                for b in frame:
                    s.sendall(bytes([b]))
                    time.sleep(0.005)
                resp = suite.unpack_frame(s, timeout=4.0)
                expected = f"PONG\t{token}\n"
                if resp != expected:
                    raise ValueError(f"Frag Worker {idx} seq {seq} mismatch: expected {repr(expected)}, got {repr(resp)}")
            s.close()
        except Exception as e:
            with lock:
                thread_errors.append(f"Frag Worker {idx}: {str(e)}")

    def worker_coalesced_burst(idx: int, rounds: int = 3):
        try:
            s = suite.connect_socket(timeout=5.0)
            barrier.wait(timeout=5.0)
            for seq in range(rounds):
                tokens = [f"coal_w{idx}_seq{seq}_f{f}" for f in range(3)]
                merged_bytes = b"".join([suite.pack_frame(f"PING\t{t}") for t in tokens])
                s.sendall(merged_bytes)
                for t in tokens:
                    resp = suite.unpack_frame(s, timeout=4.0)
                    expected = f"PONG\t{t}\n"
                    if resp != expected:
                        raise ValueError(f"Coal Worker {idx} seq {seq} token {t} mismatch: expected {repr(expected)}, got {repr(resp)}")
            s.close()
        except Exception as e:
            with lock:
                thread_errors.append(f"Coal Worker {idx}: {str(e)}")

    def worker_slow_drip(idx: int, rounds: int = 2):
        try:
            s = suite.connect_socket(timeout=8.0)
            barrier.wait(timeout=5.0)
            for seq in range(rounds):
                token = f"slow_w{idx}_seq{seq}"
                frame = suite.pack_frame(f"PING\t{token}")
                # Drip bytes with 15ms delays
                for b in frame:
                    s.sendall(bytes([b]))
                    time.sleep(0.015)
                resp = suite.unpack_frame(s, timeout=5.0)
                expected = f"PONG\t{token}\n"
                if resp != expected:
                    raise ValueError(f"Slow Worker {idx} mismatch: expected {repr(expected)}, got {repr(resp)}")
            s.close()
        except Exception as e:
            with lock:
                thread_errors.append(f"Slow Worker {idx}: {str(e)}")

    threads: List[threading.Thread] = []
    # Workers 0..9: Rapid Pingers (10 workers)
    for i in range(10):
        threads.append(threading.Thread(target=worker_rapid_ping, args=(i, 10)))
    # Workers 10..13: Fragmented Streamers (4 workers)
    for i in range(10, 14):
        threads.append(threading.Thread(target=worker_fragmented_stream, args=(i, 3)))
    # Workers 14..17: Coalesced Bursters (4 workers)
    for i in range(14, 18):
        threads.append(threading.Thread(target=worker_coalesced_burst, args=(i, 3)))
    # Workers 18..19: Slow Drip Senders (2 workers)
    for i in range(18, 20):
        threads.append(threading.Thread(target=worker_slow_drip, args=(i, 2)))

    for t in threads:
        t.daemon = True
        t.start()
    for t in threads:
        t.join(timeout=12.0)

    result.duration_ms = (time.time() - start_time) * 1000.0
    if not thread_errors and len(rtt_records) >= 100:
        avg_rtt = sum(rtt_records) / len(rtt_records)
        max_rtt = max(rtt_records)
        min_rtt = min(rtt_records)
        result.passed = True
        result.details = (f"All 20 workers finished successfully (100% success rate). "
                          f"Processed {len(rtt_records)} rapid transactions. "
                          f"RTT (ms): min={min_rtt:.2f}, avg={avg_rtt:.2f}, max={max_rtt:.2f}")
    else:
        result.passed = False
        result.details = f"Errors encountered ({len(thread_errors)}): " + "; ".join(thread_errors[:5])

    suite.record_result(result)


def run_bot_connection_storm(suite):
    result = TestCaseResult("BOT-CONCUR-02", "20-Client Concurrency",
                            "Sequential and concurrent connect/ping/disconnect churn (20 iterations)")
    start_time = time.time()
    storm_errors = []
    try:
        for i in range(20):
            s = suite.connect_socket(timeout=3.0)
            token = f"storm_churn_{i}"
            s.sendall(suite.pack_frame(f"PING\t{token}"))
            resp = suite.unpack_frame(s, timeout=2.0)
            s.close()
            if resp != f"PONG\t{token}\n":
                storm_errors.append(f"Iteration {i} mismatch: got {repr(resp)}")
                break
        result.duration_ms = (time.time() - start_time) * 1000.0
        if not storm_errors:
            result.passed = True
            result.details = "20 rapid connect/ping/disconnect cycles passed cleanly without socket drops"
        else:
            result.passed = False
            result.details = "; ".join(storm_errors)
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Exception: {str(e)}"
    suite.record_result(result)


def run_fd_baseline_recovery_and_canaries(suite):
    result = TestCaseResult("FD-TRACK-01", "FD Leak Tracking",
                            "Linux /proc/<pid>/fd baseline recovery after churn storm & canary survival (AC 3)")
    start_time = time.time()

    # Chờ lệnh đóng socket của ca trước được xử lý trước khi lấy mốc.
    initial_fds = suite.get_process_fds()
    stable_since = time.monotonic()
    deadline = stable_since + 2.0
    while initial_fds is not None and time.monotonic() - stable_since < 0.20:
        time.sleep(0.025)
        current = suite.get_process_fds()
        if current != initial_fds:
            initial_fds = current
            stable_since = time.monotonic()
        if time.monotonic() >= deadline:
            result.details = "Server FD baseline did not stabilize within 2s"
            result.passed = False
            suite.record_result(result)
            return
    if initial_fds is None:
        # If not running on Linux procfs or PID unavailable, fallback test
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Cannot read /proc/{suite.server_pid}/fd. Ensure server PID is valid and running on Linux."
        suite.record_result(result)
        return

    baseline_count = len(initial_fds)
    suite.logger.log(f"[*] Initial Server Baseline FD Count: {baseline_count} (FDs: {sorted(list(initial_fds), key=int)})")

    canary_a = None
    canary_b = None
    try:
        # 1. Establish 2 Persistent Canary Clients
        canary_a = suite.connect_socket(timeout=3.0)
        canary_b = suite.connect_socket(timeout=3.0)
        # Verify initial Canary PING
        canary_a.sendall(suite.pack_frame("PING\tcanary_a_init"))
        canary_b.sendall(suite.pack_frame("PING\tcanary_b_init"))
        if (suite.unpack_frame(canary_a) != "PONG\tcanary_a_init\n" or
            suite.unpack_frame(canary_b) != "PONG\tcanary_b_init\n"):
            raise AssertionError("Canary initial PING/PONG failed")

        canary_fds = suite.get_process_fds()
        if len(canary_fds) != baseline_count + 2:
            raise AssertionError(f"Expected {baseline_count + 2} FDs after canary connect, got {len(canary_fds)}")

        # 2. Trigger Churn Storm:
        # Wave 1: 20 concurrent connections
        wave1 = []
        for i in range(20):
            s = suite.connect_socket(timeout=3.0)
            wave1.append(s)
        time.sleep(0.05)
        peak_fds = len(suite.get_process_fds())
        for s in wave1:
            s.close()
        time.sleep(0.1)

        # Wave 2: 20 connections triggering server-side disconnections (oversized / malformed)
        for i in range(20):
            try:
                sc = suite.connect_socket(timeout=2.0)
                sc.sendall(struct.pack("!I", 100000))
                sc.recv(1024)
                sc.close()
            except Exception:
                pass
        time.sleep(0.1)

        # Wave 3: 20 rapid sequential connections
        for i in range(20):
            sc = suite.connect_socket(timeout=2.0)
            sc.sendall(suite.pack_frame(f"PING\tchurn_wave3_{i}"))
            suite.unpack_frame(sc, timeout=1.0)
            sc.close()

        # 3. Allow event loop and OS kernel to settle
        time.sleep(0.3)

        # 4. Check FD Count before closing canaries (MUST be baseline_count + 2)
        settled_fds = suite.get_process_fds()
        if len(settled_fds) != baseline_count + 2:
            leaked = settled_fds - initial_fds
            raise AssertionError(
                f"FD Leak Detected! Baseline={baseline_count}, Expected={baseline_count + 2}, "
                f"Actual={len(settled_fds)}, Leaked FDs={leaked}"
            )

        # 5. Verify Canary Survival & Health
        canary_a.sendall(suite.pack_frame("PING\tcanary_a_post_storm"))
        canary_b.sendall(suite.pack_frame("PING\tcanary_b_post_storm"))
        r_a = suite.unpack_frame(canary_a, timeout=2.0)
        r_b = suite.unpack_frame(canary_b, timeout=2.0)
        if (r_a != "PONG\tcanary_a_post_storm\n" or
            r_b != "PONG\tcanary_b_post_storm\n"):
            raise AssertionError(f"Canary health check failed: A={repr(r_a)}, B={repr(r_b)}")

        # 6. Close Canaries
        canary_a.close()
        canary_b.close()
        canary_a = None
        canary_b = None
        time.sleep(0.2)

        # 7. Final Baseline Check (MUST be EXACTLY baseline_count)
        final_fds = suite.get_process_fds()
        if len(final_fds) != baseline_count:
            raise AssertionError(
                f"Final FD Count Mismatch! Initial={baseline_count}, Final={len(final_fds)}, "
                f"Leaked={final_fds - initial_fds}"
            )

        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = True
        result.details = (f"Baseline: {baseline_count} FDs -> Peak: {peak_fds} FDs -> "
                          f"Final: {len(final_fds)} FDs (0 leaked descriptors). "
                          f"Canary peers survived 60 churn cycles unperturbed.")
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"FD Tracking Assertion Failed: {str(e)}"
    finally:
        if canary_a:
            canary_a.close()
        if canary_b:
            canary_b.close()

    suite.record_result(result)
