"""Chạy bộ G2. Các kịch bản nằm trong tests/g2/."""

import argparse
import os
import re
import socket
import struct
import subprocess
import sys
import time
from g2 import commands, connections, framing
from g2.support import (
    COLOR_CYAN,
    COLOR_GREEN,
    COLOR_RED,
    COLOR_RESET,
    COLOR_YELLOW,
    TestCaseResult,
    TestLogger,
)
from typing import List, Optional, Set

class G2TestSuite:
    def __init__(self, host: str, port: int, server_pid: Optional[int], logger: TestLogger):
        self.host = host
        self.port = port
        self.server_pid = server_pid
        self.logger = logger
        self.results: List[TestCaseResult] = []
        self.base_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
        self.server_bin = os.path.join(self.base_dir, "bin", "caro_server")
        self.client_bin = os.path.join(self.base_dir, "bin", "caro_client")
        if sys.platform == "win32":
            if not os.path.exists(self.server_bin):
                self.server_bin += ".exe"
            if not os.path.exists(self.client_bin):
                self.client_bin += ".exe"

    @staticmethod
    def pack_frame(payload_str: str) -> bytes:
        """Packs string payload into 4-byte big-endian length + payload (ensuring newline)."""
        if not payload_str.endswith("\n"):
            payload_str += "\n"
        payload_bytes = payload_str.encode("utf-8")
        header = struct.pack("!I", len(payload_bytes))
        return header + payload_bytes

    @staticmethod
    def unpack_frame(sock: socket.socket, timeout: float = 3.0) -> Optional[str]:
        """Reads a complete big-endian 4-byte framed message. Returns None on EOF/error."""
        sock.settimeout(timeout)
        header = b""
        try:
            while len(header) < 4:
                chunk = sock.recv(4 - len(header))
                if not chunk:
                    return None
                header += chunk
            payload_len = struct.unpack("!I", header)[0]
            payload = b""
            while len(payload) < payload_len:
                chunk = sock.recv(payload_len - len(payload))
                if not chunk:
                    return None
                payload += chunk
            return payload.decode("utf-8", errors="replace")
        except (socket.timeout, ConnectionResetError, BrokenPipeError, OSError):
            return None

    def connect_socket(self, timeout: float = 3.0) -> socket.socket:
        """Creates and connects a TCP stream socket to target server."""
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout)
        s.connect((self.host, self.port))
        return s

    def record_result(self, result: TestCaseResult):
        self.results.append(result)
        status_str = f"{COLOR_GREEN}PASS{COLOR_RESET}" if result.passed else f"{COLOR_RED}FAIL{COLOR_RESET}"
        self.logger.log(f"[{result.case_id}] {result.group} - {result.description}: {status_str} ({result.duration_ms:.1f}ms)")
        if result.details:
            self.logger.log(f"    Details: {result.details}", COLOR_YELLOW if not result.passed else "")

    def get_process_fds(self) -> Optional[Set[str]]:
        """Reads the set of open file descriptors for the server PID from /proc/<pid>/fd."""
        if not self.server_pid:
            return None
        fd_dir = f"/proc/{self.server_pid}/fd"
        if not os.path.exists(fd_dir):
            return None
        try:
            return set(os.listdir(fd_dir))
        except (FileNotFoundError, PermissionError):
            return None

    def run_all(self) -> bool:
        self.logger.raw_log("========================================================================================")
        self.logger.raw_log("             CARO ONLINE C11/LINUX — COMPREHENSIVE E2E TEST SUITE (G2)                  ")
        self.logger.raw_log("========================================================================================")
        self.logger.raw_log(f"Execution Timestamp : {time.strftime('%Y-%m-%dT%H:%M:%SZ')}")
        self.logger.raw_log(f"Platform            : {sys.platform} (Linux / WSL POSIX C11)")
        self.logger.raw_log(f"Server Target       : {self.host}:{self.port}")
        self.logger.raw_log(f"Server PID          : {self.server_pid if self.server_pid else 'N/A'}")
        self.logger.raw_log(f"Log File Destination: {self.logger.log_path}")
        self.logger.raw_log("----------------------------------------------------------------------------------------\n")

        # 1. 20 Concurrent Connections Bot
        self.logger.log(">>> EXECUTING GROUP 1: 20 CONCURRENT CONNECTIONS BOT (AC 1)", COLOR_CYAN)
        connections.run_bot_20_concurrent_workloads(self)
        connections.run_bot_connection_storm(self)

        # 2. Framing & Edge Cases
        self.logger.log("\n>>> EXECUTING GROUP 2: FRAMING & ADVERSE NETWORK EDGE CASES (AC 2)", COLOR_CYAN)
        framing.run_edge_split_header_1_3(self)
        framing.run_edge_split_header_2_2(self)
        framing.run_edge_split_header_and_payload(self)
        framing.run_edge_extreme_body_fragmentation(self)
        framing.run_edge_coalesced_frames(self)
        framing.run_edge_coalesced_with_partial_tail(self)
        framing.run_edge_oversized_header(self)
        framing.run_edge_oversized_4kb_header(self)
        framing.run_edge_zero_length_header(self)
        framing.run_edge_missing_newline(self)
        framing.run_edge_incomplete_header_sudden_close(self)

        # 3. Linux /proc/<pid>/fd Baseline Recovery Tracking & Canaries
        self.logger.log("\n>>> EXECUTING GROUP 3: /proc/<pid>/fd BASELINE RECOVERY & CANARY SURVIVAL (AC 3)", COLOR_CYAN)
        connections.run_fd_baseline_recovery_and_canaries(self)

        # 4. Protocol Parser Rejection Checks
        self.logger.log("\n>>> EXECUTING GROUP 4: PROTOCOL PARSER REJECTIONS (AC 5)", COLOR_CYAN)
        commands.run_parser_rejection_tests(self)

        # 5. Client CLI Verification
        self.logger.log("\n>>> EXECUTING GROUP 5: CLIENT CLI DISPLAY & DISCONNECT BEHAVIOR (AC 5)", COLOR_CYAN)
        commands.run_client_cli_tests(self)

        # Summary Generation
        total_tests = len(self.results)
        passed_tests = sum(1 for r in self.results if r.passed)
        failed_tests = total_tests - passed_tests
        pass_rate = (passed_tests / total_tests) * 100.0 if total_tests > 0 else 0.0

        self.logger.raw_log("\n========================================================================================")
        self.logger.raw_log("                               E2E TEST SUMMARY MATRIX                                  ")
        self.logger.raw_log("========================================================================================")
        header = f"{'Case ID':<16} | {'Group':<24} | {'Result':<6} | {'Time (ms)':<9} | {'Description'}"
        self.logger.raw_log(header)
        self.logger.raw_log("-" * len(header))

        for r in self.results:
            status = "PASS" if r.passed else "FAIL"
            line = f"{r.case_id:<16} | {r.group:<24} | {status:<6} | {r.duration_ms:>9.1f} | {r.description}"
            self.logger.raw_log(line)

        self.logger.raw_log("========================================================================================")
        summary_line = (f"FINAL OUTCOME: {passed_tests} / {total_tests} SUITES PASSED "
                        f"({pass_rate:.1f}%) — " +
                        ("ALL CRITERIA VERIFIED (PASS)" if failed_tests == 0 else f"{failed_tests} FAILED"))
        self.logger.raw_log(summary_line)
        self.logger.raw_log("========================================================================================")

        return failed_tests == 0

def find_server_pid_by_port(port: int) -> Optional[int]:
    """Attempts to find the PID of the process listening on the specified port."""
    try:
        out = subprocess.check_output(["ss", "-tulpn"], text=True, stderr=subprocess.DEVNULL)
        for line in out.splitlines():
            if f":{port} " in line and "pid=" in line:
                m = re.search(r'pid=(\d+)', line)
                if m:
                    return int(m.group(1))
    except Exception:
        pass
    try:
        out = subprocess.check_output(["lsof", "-t", "-i", f":{port}"], text=True, stderr=subprocess.DEVNULL)
        lines = out.strip().split()
        if lines:
            return int(lines[0])
    except Exception:
        pass
    return None

def main():
    parser = argparse.ArgumentParser(description="Caro Online Milestone G2 Comprehensive E2E Test Suite")
    parser.add_argument("--host", default="127.0.0.1", help="Target server host (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=9200, help="Target server port (default: 9200)")
    parser.add_argument("--pid", type=int, default=None, help="Server process PID (for /proc/<pid>/fd tracking)")
    parser.add_argument("--log", default=os.path.join(os.path.dirname(__file__), "test_g2_results.log"),
                        help="Path to output test log file")
    args = parser.parse_args()

    server_pid = args.pid
    if server_pid is None:
        server_pid = find_server_pid_by_port(args.port)

    logger = TestLogger(args.log)
    suite = G2TestSuite(args.host, args.port, server_pid, logger)
    success = suite.run_all()
    logger.close()

    sys.exit(0 if success else 1)

if __name__ == "__main__":
    main()
