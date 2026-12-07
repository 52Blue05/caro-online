#!/usr/bin/env python3
"""
tests/test_g5_suite.py - Week 5 (G5) Load, Contention & Interactive E2E Test Suite
Group 8 Online Caro (Gomoku) - C11 / POSIX / SQLite3

Covers:
  - T5H1: 20-authenticated-account, 10-concurrent-match sustained load test
          with configurable --duration (default 15s, supports 1800s soak),
          GAME_START barrier, p50/p95 move latency (ms), DB/scoring/log checks,
          and server FD baseline verification.
  - T5H2: Protocol & state contention under concurrent match load:
          malformed/oversized/zero-len/fragmented/coalesced frames, slow peer
          (recv stalled), abrupt disconnects, duplicate/expired invites, and
          invalid MOVE (wrong game/turn/seq/OOB).
  - T5H3: 2-CLI interactive test + `ss -tan` socket/network verification
          saved to tests/g5_ss.log proving async invite/move delivery while
          waiting on stdin without cross-match leakage.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
import queue
import re
import socket
import sqlite3
import struct
import subprocess
import sys
import threading
import time
from typing import Callable, Dict, List, Optional, Tuple


PROTO_MAX_PAYLOAD_SIZE = 4096


class TestLogger:
    def __init__(self, log_path: str):
        self.log_path = log_path
        os.makedirs(os.path.dirname(os.path.abspath(log_path)), exist_ok=True)
        self.log_file = open(self.log_path, "w", encoding="utf-8")

    def log(self, text: str):
        timestamp = time.strftime("%Y-%m-%d %H:%M:%S")
        formatted = f"[{timestamp}] {text}"
        print(formatted, flush=True)
        self.log_file.write(formatted + "\n")
        self.log_file.flush()

    def raw_log(self, text: str):
        print(text, flush=True)
        self.log_file.write(text + "\n")
        self.log_file.flush()

    def close(self):
        if self.log_file:
            self.log_file.close()
            self.log_file = None


class TestCaseResult:
    def __init__(self, case_id: str, group: str, description: str):
        self.case_id = case_id
        self.group = group
        self.description = description
        self.passed = False
        self.duration_ms = 0.0
        self.details = ""


def get_open_fd_count(pid: Optional[int]) -> Optional[int]:
    if pid is None:
        return None
    fd_dir = f"/proc/{pid}/fd"
    if not os.path.isdir(fd_dir):
        return None
    return len(os.listdir(fd_dir))


def percentile(sorted_vals: List[float], p: float) -> float:
    if not sorted_vals:
        return 0.0
    if len(sorted_vals) == 1:
        return sorted_vals[0]
    idx = (len(sorted_vals) - 1) * (p / 100.0)
    lo = int(idx)
    hi = min(lo + 1, len(sorted_vals) - 1)
    frac = idx - lo
    return sorted_vals[lo] * (1.0 - frac) + sorted_vals[hi] * frac


class DBVerifier:
    """Direct SQLite ground-truth reader."""

    def __init__(self, db_path: str):
        self.db_path = db_path

    def _connect(self) -> sqlite3.Connection:
        return sqlite3.connect(self.db_path, timeout=15.0)

    def get_users_by_prefix(self, prefix: str) -> List[Tuple[int, str, int, int, int, int]]:
        conn = self._connect()
        try:
            cur = conn.execute(
                "SELECT id, username, points, wins, draws, losses "
                "FROM users WHERE username LIKE ? ORDER BY username ASC",
                (prefix + "%",),
            )
            return cur.fetchall()
        finally:
            conn.close()

    def get_game(self, game_id: int) -> Optional[Tuple]:
        conn = self._connect()
        try:
            cur = conn.execute(
                "SELECT id, player_x_id, player_o_id, status, outcome, reason, winner_id "
                "FROM games WHERE id = ?",
                (game_id,),
            )
            return cur.fetchone()
        finally:
            conn.close()

    def get_move_count(self, game_id: int) -> int:
        conn = self._connect()
        try:
            return conn.execute(
                "SELECT COUNT(*) FROM moves WHERE game_id = ?", (game_id,)
            ).fetchone()[0]
        finally:
            conn.close()


class G5TestClient:
    """Asynchronous TCP client for the Caro binary wire protocol."""

    def __init__(self, host: str, port: int, name: str = "Client", keep_history: bool = False):
        self.host = host
        self.port = port
        self.name = name
        self.keep_history = keep_history
        self.sock: Optional[socket.socket] = None
        self.rx_queue: queue.Queue = queue.Queue()
        self.running = False
        self.eof_seen = False
        self.reader_thread: Optional[threading.Thread] = None
        self.req_counter = 1000
        self.user_id = 0
        self.username = ""
        self.current_game_id = 0
        self.my_piece = ""
        self.all_received_msgs: List[str] = []
        self.lock = threading.Lock()

    def connect(self, timeout: float = 4.0, start_reader: bool = True, rcvbuf: Optional[int] = None):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.settimeout(timeout)
        if rcvbuf is not None:
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
        self.sock.connect((self.host, self.port))
        self.running = True
        self.eof_seen = False
        if start_reader:
            self.reader_thread = threading.Thread(target=self._reader_loop, daemon=True)
            self.reader_thread.start()

    def _reader_loop(self):
        buf = bytearray()
        while self.running:
            sock = self.sock
            if not sock or not self.running:
                break
            try:
                sock.settimeout(0.25)
                chunk = sock.recv(4096)
                if not chunk:
                    self.eof_seen = True
                    break
                buf.extend(chunk)
                while len(buf) >= 4:
                    payload_len = struct.unpack("!I", buf[:4])[0]
                    if len(buf) < 4 + payload_len:
                        break
                    payload_bytes = bytes(buf[4:4 + payload_len])
                    del buf[:4 + payload_len]
                    payload_str = payload_bytes.decode("utf-8", errors="replace")
                    if self.keep_history:
                        with self.lock:
                            self.all_received_msgs.append(payload_str)
                    self.rx_queue.put((payload_len, payload_str))
            except socket.timeout:
                continue
            except (ConnectionResetError, BrokenPipeError, OSError, AttributeError):
                self.eof_seen = True
                break
        self.running = False

    @staticmethod
    def pack_frame(payload_str: str) -> bytes:
        if not payload_str.endswith("\n"):
            payload_str += "\n"
        b_pay = payload_str.encode("utf-8")
        return struct.pack("!I", len(b_pay)) + b_pay

    def send_raw(self, payload_str: str):
        if not self.sock:
            raise RuntimeError(f"[{self.name}] Socket not connected")
        self.sock.sendall(self.pack_frame(payload_str))

    def send_raw_bytes(self, data: bytes):
        if not self.sock:
            raise RuntimeError(f"[{self.name}] Socket not connected")
        self.sock.sendall(data)

    def next_req_id(self) -> int:
        self.req_counter += 1
        return self.req_counter

    def drain_queue(self) -> List[str]:
        drained = []
        while not self.rx_queue.empty():
            try:
                _, msg = self.rx_queue.get_nowait()
                drained.append(msg)
            except queue.Empty:
                break
        return drained

    def wait_for_msg(
        self,
        cmd: Optional[str] = None,
        ref_id: Optional[int] = None,
        timeout: float = 4.0,
        predicate: Optional[Callable[[List[str]], bool]] = None,
    ) -> Optional[List[str]]:
        deadline = time.time() + timeout
        unmatched = []
        result = None
        while time.time() < deadline:
            remaining = max(0.02, deadline - time.time())
            try:
                plen, raw_msg = self.rx_queue.get(timeout=min(remaining, 0.2))
            except queue.Empty:
                continue
            tokens = raw_msg.strip("\r\n").split("\t")
            msg_cmd = tokens[0] if tokens else ""
            match = True
            if cmd is not None and msg_cmd != cmd:
                match = False
            if match and ref_id is not None:
                ref_match = False
                if msg_cmd == "ERR":
                    if len(tokens) >= 4:
                        try:
                            ref_match = int(tokens[1]) == ref_id
                        except ValueError:
                            ref_match = False
                    else:
                        ref_match = True
                elif len(tokens) > 1:
                    try:
                        ref_match = int(tokens[1]) == ref_id
                    except ValueError:
                        ref_match = False
                if not ref_match:
                    match = False
            if match and predicate is not None and not predicate(tokens):
                match = False
            if match:
                result = tokens
                break
            unmatched.append((plen, raw_msg))
        for item in unmatched:
            self.rx_queue.put(item)
        return result

    def wait_for_cmd_or_err(
        self, expected_cmd: str, req_id: Optional[int] = None, timeout: float = 4.0
    ) -> Optional[List[str]]:
        deadline = time.time() + timeout
        unmatched = []
        result = None
        while time.time() < deadline:
            remaining = max(0.02, deadline - time.time())
            try:
                plen, raw_msg = self.rx_queue.get(timeout=min(remaining, 0.2))
            except queue.Empty:
                continue
            tokens = raw_msg.strip("\r\n").split("\t")
            msg_cmd = tokens[0] if tokens else ""
            if msg_cmd == expected_cmd:
                if req_id is not None and len(tokens) > 1:
                    try:
                        if int(tokens[1]) != req_id:
                            unmatched.append((plen, raw_msg))
                            continue
                    except ValueError:
                        pass
                result = tokens
                break
            if msg_cmd == "ERR":
                if req_id is not None and len(tokens) >= 4:
                    try:
                        if int(tokens[1]) != req_id:
                            unmatched.append((plen, raw_msg))
                            continue
                    except ValueError:
                        pass
                result = tokens
                break
            unmatched.append((plen, raw_msg))
        for item in unmatched:
            self.rx_queue.put(item)
        return result

    @staticmethod
    def parse_err(tokens: List[str]) -> Tuple[Optional[int], Optional[int], str]:
        if not tokens or tokens[0] != "ERR":
            return None, None, ""
        if len(tokens) >= 4:
            try:
                ref_id = int(tokens[1])
            except ValueError:
                ref_id = None
            try:
                err_code = int(tokens[2])
            except ValueError:
                err_code = None
            return ref_id, err_code, tokens[3]
        if len(tokens) >= 2:
            try:
                err_code = int(tokens[1])
            except ValueError:
                err_code = None
            return None, err_code, tokens[2] if len(tokens) >= 3 else ""
        return None, None, ""

    def ping(self, echo: str = "hb", timeout: float = 3.0) -> Optional[List[str]]:
        self.send_raw(f"PING\t{echo}")
        return self.wait_for_msg("PONG", timeout=timeout, predicate=lambda t: len(t) >= 2 and t[1] == echo)

    def register(self, username: str, password: str, timeout: float = 4.0) -> Tuple[bool, List[str]]:
        req_id = self.next_req_id()
        self.send_raw(f"REGISTER\t{req_id}\t{username}\t{password}")
        resp = self.wait_for_cmd_or_err("OK", req_id=req_id, timeout=timeout)
        if resp and resp[0] == "OK":
            if len(resp) >= 3:
                try:
                    self.user_id = int(resp[2])
                except ValueError:
                    pass
            return True, resp
        return False, resp if resp else []

    def login(self, username: str, password: str, timeout: float = 4.0) -> Tuple[bool, List[str]]:
        req_id = self.next_req_id()
        self.send_raw(f"LOGIN\t{req_id}\t{username}\t{password}")
        resp = self.wait_for_cmd_or_err("OK", req_id=req_id, timeout=timeout)
        if resp and resp[0] == "OK":
            self.username = username
            if len(resp) >= 3:
                try:
                    self.user_id = int(resp[2])
                except ValueError:
                    pass
            return True, resp
        return False, resp if resp else []

    def get_online(self, timeout: float = 4.0) -> Tuple[bool, int, Dict[str, str], List[str]]:
        req_id = self.next_req_id()
        self.send_raw(f"GET_ONLINE\t{req_id}")
        resp = self.wait_for_cmd_or_err("ONLINE_LIST", req_id=req_id, timeout=timeout)
        if not resp or resp[0] != "ONLINE_LIST":
            return False, 0, {}, resp if resp else []
        declared_cnt = int(resp[2]) if len(resp) > 2 and resp[2].isdigit() else 0
        states: Dict[str, str] = {}
        for item in resp[3:]:
            if ":" in item:
                uname, st = item.rsplit(":", 1)
                if not uname.startswith("Guest_"):
                    states[uname] = st
        return True, declared_cnt, states, resp

    def challenge(self, target_user: str, timeout: float = 4.0) -> Tuple[bool, List[str], int]:
        req_id = self.next_req_id()
        self.send_raw(f"CHALLENGE\t{req_id}\t{target_user}")
        resp = self.wait_for_cmd_or_err("OK", req_id=req_id, timeout=timeout)
        if resp and resp[0] == "OK":
            return True, resp, req_id
        return False, resp if resp else [], req_id

    def wait_for_challenge_req(self, timeout: float = 4.0) -> Optional[Tuple[int, str]]:
        msg = self.wait_for_msg("CHALLENGE_REQ", timeout=timeout)
        if msg and len(msg) >= 3:
            try:
                invite_id = int(msg[1])
                challenger = msg[3] if len(msg) >= 4 and msg[2].isdigit() else msg[2]
                return invite_id, challenger
            except ValueError:
                return None
        return None

    def respond_challenge(self, invite_id: int, accept: bool):
        self.send_raw(f"CHALLENGE_RESP\t{invite_id}\t{'1' if accept else '0'}")

    def wait_for_game_start(self, timeout: float = 6.0) -> Optional[Tuple[int, str, str]]:
        msg = self.wait_for_msg("GAME_START", timeout=timeout)
        if msg and len(msg) >= 4:
            try:
                gid = int(msg[1])
                role = msg[2]
                opp = msg[3]
                self.current_game_id = gid
                self.my_piece = role
                return gid, role, opp
            except ValueError:
                return None
        return None

    def send_move(self, game_id: int, seq: int, row: int, col: int, timeout: float = 5.0) -> Tuple[bool, List[str]]:
        self.send_raw(f"MOVE\t{game_id}\t{seq}\t{row}\t{col}")
        resp = self.wait_for_cmd_or_err("MOVE_ACK", req_id=game_id, timeout=timeout)
        if resp and resp[0] == "MOVE_ACK":
            return True, resp
        return False, resp if resp else []

    def wait_for_move_broadcast(
        self, game_id: Optional[int] = None, seq: Optional[int] = None, timeout: float = 5.0
    ) -> Optional[List[str]]:
        def pred(t: List[str]) -> bool:
            if game_id is not None and (len(t) <= 1 or t[1] != str(game_id)):
                return False
            if seq is not None and (len(t) <= 2 or t[2] != str(seq)):
                return False
            return True

        return self.wait_for_msg("MOVE_BROADCAST", timeout=timeout, predicate=pred)

    def wait_for_game_over(self, game_id: Optional[int] = None, timeout: float = 6.0) -> Optional[List[str]]:
        return self.wait_for_msg(
            "GAME_OVER",
            timeout=timeout,
            predicate=lambda t: game_id is None or (len(t) > 1 and t[1] == str(game_id)),
        )

    def get_leaderboard(
        self, limit: int, offset: int, timeout: float = 5.0
    ) -> Tuple[bool, Dict[str, int], List[Dict[str, object]], List[str]]:
        req_id = self.next_req_id()
        self.send_raw(f"GET_LEADERBOARD\t{req_id}\t{limit}\t{offset}")
        hdr = self.wait_for_cmd_or_err("LEADERBOARD_HDR", req_id=req_id, timeout=timeout)
        if not hdr or hdr[0] != "LEADERBOARD_HDR" or len(hdr) < 5:
            return False, {}, [], hdr if hdr else []
        meta = {"total": int(hdr[2]), "offset": int(hdr[3]), "count": int(hdr[4])}
        rows: List[Dict[str, object]] = []
        deadline = time.time() + timeout
        end_seen = False
        end_count = -1
        while time.time() < deadline:
            remaining = max(0.05, deadline - time.time())
            msg = self.wait_for_msg(
                ref_id=req_id,
                timeout=remaining,
                predicate=lambda t: t[0] in ("LEADERBOARD_ROW", "LEADERBOARD_END", "ERR"),
            )
            if not msg:
                break
            if msg[0] == "ERR":
                return False, meta, rows, msg
            if msg[0] == "LEADERBOARD_ROW":
                rows.append({
                    "rank": int(msg[2]),
                    "username": msg[3],
                    "points": int(msg[4]),
                    "wins": int(msg[5]),
                    "draws": int(msg[6]),
                    "losses": int(msg[7]),
                })
            elif msg[0] == "LEADERBOARD_END":
                end_seen = True
                end_count = int(msg[2]) if len(msg) > 2 else -1
                break
        if not end_seen or end_count != meta["count"] or len(rows) != meta["count"]:
            return False, meta, rows, []
        return True, meta, rows, hdr

    def collect_game_log(
        self, req_id: int, game_id: int, timeout: float = 6.0
    ) -> Tuple[bool, Optional[Dict[str, object]], List[Dict[str, object]], List[str]]:
        def match_hdr_or_err(t: List[str]) -> bool:
            if t[0] == "GAME_LOG_HDR":
                return len(t) >= 10 and t[1] == str(req_id) and t[2] == str(game_id)
            if t[0] == "ERR":
                if len(t) >= 4:
                    return t[1] == str(req_id)
                return req_id != 0
            return False

        hdr = self.wait_for_msg(timeout=timeout, predicate=match_hdr_or_err)
        if not hdr or hdr[0] != "GAME_LOG_HDR":
            return False, None, [], hdr if hdr else []
        summary = {
            "game_id": int(hdr[2]),
            "player_x": hdr[3],
            "player_o": hdr[4],
            "status": hdr[5],
            "outcome": hdr[6],
            "winner": hdr[7],
            "reason": hdr[8],
            "total_moves": int(hdr[9]),
        }
        moves: List[Dict[str, object]] = []
        deadline = time.time() + timeout
        end_seen = False
        while time.time() < deadline:
            remaining = max(0.05, deadline - time.time())
            msg = self.wait_for_msg(
                timeout=remaining,
                predicate=lambda t: t[0] in ("GAME_LOG_MOVE", "GAME_LOG_END", "ERR")
                and len(t) >= 3
                and t[1] == str(req_id)
                and t[2] == str(game_id),
            )
            if not msg:
                break
            if msg[0] == "ERR":
                return False, summary, moves, msg
            if msg[0] == "GAME_LOG_MOVE":
                moves.append({
                    "seq": int(msg[3]),
                    "stone": msg[4],
                    "username": msg[5],
                    "row": int(msg[6]),
                    "col": int(msg[7]),
                })
            elif msg[0] == "GAME_LOG_END":
                end_seen = True
                break
        if not end_seen or len(moves) != summary["total_moves"]:
            return False, summary, moves, []
        return True, summary, moves, hdr

    def get_game_log(self, game_id: int, timeout: float = 6.0):
        req_id = self.next_req_id()
        self.send_raw(f"GET_GAME_LOG\t{req_id}\t{game_id}")
        return self.collect_game_log(req_id, game_id, timeout=timeout)

    def close(self, abrupt_rst: bool = False):
        self.running = False
        if self.sock:
            try:
                if abrupt_rst:
                    self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
                self.sock.close()
            except OSError:
                pass
            self.sock = None
        if self.reader_thread and self.reader_thread.is_alive():
            self.reader_thread.join(timeout=1.0)


class CaroCLIDriver:
    """Drives ./bin/caro_client over stdin/stdout pipes using non-blocking raw reads."""

    def __init__(self, client_bin: str, host: str, port: int):
        self.client_bin = client_bin
        self.host = host
        self.port = port
        self.proc: Optional[subprocess.Popen] = None
        self.output = ""
        self.cond = threading.Condition()
        self.reader_thread: Optional[threading.Thread] = None

    def start(self):
        self.proc = subprocess.Popen(
            [self.client_bin, "-h", self.host, "-p", str(self.port)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        self.reader_thread = threading.Thread(target=self._read_loop, daemon=True)
        self.reader_thread.start()

    def _read_loop(self):
        assert self.proc and self.proc.stdout
        fd = self.proc.stdout.fileno()
        while True:
            try:
                chunk = os.read(fd, 4096)
                if not chunk:
                    break
                text = chunk.decode("utf-8", errors="replace")
                with self.cond:
                    self.output += text
                    self.cond.notify_all()
            except OSError:
                break

    def mark(self) -> int:
        with self.cond:
            return len(self.output)

    def get_output(self, from_pos: int = 0) -> str:
        with self.cond:
            return self.output[from_pos:]

    def send_line(self, line: str):
        if not self.proc or not self.proc.stdin:
            raise RuntimeError("CLI stdin not available")
        self.proc.stdin.write((line + "\n").encode("utf-8"))
        self.proc.stdin.flush()

    def wait_for_regex(self, pattern: str, timeout: float = 5.0, from_pos: int = 0) -> Tuple[bool, Optional[re.Match]]:
        regex = re.compile(pattern, re.IGNORECASE | re.MULTILINE)
        deadline = time.time() + timeout
        with self.cond:
            while True:
                m = regex.search(self.output, from_pos)
                if m:
                    return True, m
                remaining = deadline - time.time()
                if remaining <= 0:
                    return False, None
                self.cond.wait(timeout=min(remaining, 0.2))

    def wait_exit(self, timeout: float = 3.0) -> Optional[int]:
        if not self.proc:
            return None
        try:
            return self.proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            return None

    def terminate(self):
        if self.proc:
            try:
                if self.proc.stdin:
                    self.proc.stdin.close()
            except OSError:
                pass
            if self.proc.poll() is None:
                self.proc.terminate()
                try:
                    self.proc.wait(timeout=2.0)
                except subprocess.TimeoutExpired:
                    self.proc.kill()
                    self.proc.wait(timeout=1.0)
            self.proc = None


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

    # -------------------------------------------------------------------------
    # T5H1: 20-account, 10-concurrent-match sustained load test
    # -------------------------------------------------------------------------
    def run_t5h1(self):
        res = TestCaseResult(
            "T5H1-01",
            "T5H1",
            f"20-account / 10-concurrent-match load test (duration={self.duration:.1f}s)",
        )
        t0 = time.time()
        clients: List[G5TestClient] = []
        latencies_ms: List[float] = []
        lat_lock = threading.Lock()
        total_matches = 0
        total_moves = 0
        game_ids: List[int] = []

        try:
            warm = self.make_client("t5h1_warm")
            warm.register("t5h1_warm", "Pass123!")
            warm.close()
            time.sleep(0.25)
            base_fds = get_open_fd_count(self.server_pid)

            clients = self.reg_and_login("g5_load", 20)
            ok_ol, cnt_ol, states, _ = clients[0].get_online(timeout=5.0)
            assert ok_ol and cnt_ol >= 20
            assert all(states.get(f"g5_load_{i:02d}") == "LOBBY" for i in range(1, 21))

            deadline = time.time() + self.duration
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
                    mv_cnt = self.play_win_match(gid, pX, pO, latencies=local_lats, timeout=8.0)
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
            db_users = self.db.get_users_by_prefix("g5_load_")
            assert len(db_users) == 20, f"Expected 20 DB users, got {len(db_users)}"
            total_pts = sum(u[2] for u in db_users)
            total_wins = sum(u[3] for u in db_users)
            total_draws = sum(u[4] for u in db_users)
            total_losses = sum(u[5] for u in db_users)
            assert total_pts == total_matches * 3, f"Points mismatch: {total_pts} != {total_matches * 3}"
            assert total_wins == total_matches and total_losses == total_matches and total_draws == 0

            for gid in game_ids:
                g_row = self.db.get_game(gid)
                assert g_row is not None and g_row[3] == "FINISHED" and g_row[4] == "WIN", f"Bad DB game {gid}: {g_row}"
                assert self.db.get_move_count(gid) == 9, f"Bad move count for gid={gid}"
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
            end_fds = get_open_fd_count(self.server_pid)
            fd_ok = (base_fds is None or end_fds == base_fds)
            assert fd_ok, f"FD leak after load test: base={base_fds}, end={end_fds}"

            self.load_metrics = {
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
        self.record(res, t0)

    # -------------------------------------------------------------------------
    # T5H2: Protocol & state contention tests under concurrent load
    # -------------------------------------------------------------------------
    def run_t5h2(self):
        # T5H2-01: Malformed, oversized, zero-len, fragmented, coalesced frames under load
        res = TestCaseResult(
            "T5H2-01",
            "T5H2",
            "Malformed/oversized/zero-len/fragmented/coalesced frames under concurrent load",
        )
        t0 = time.time()
        bg_clients: List[G5TestClient] = []
        extra: List[G5TestClient] = []
        try:
            bg_clients, bg_thread, bg_errors = self.run_background_matches("t5h2_bg1", 4)

            # 1. Oversized frame (> 4096)
            c_over = self.make_client("over")
            extra.append(c_over)
            c_over.send_raw_bytes(struct.pack("!I", 5000) + b"A" * 128)
            time.sleep(0.15)

            # 2. Zero-length frame
            c_zero = self.make_client("zero")
            extra.append(c_zero)
            c_zero.send_raw_bytes(struct.pack("!I", 0))
            time.sleep(0.1)

            # 3. Malformed command
            c_mal = self.make_client("mal")
            extra.append(c_mal)
            c_mal.send_raw("NOT_A_REAL_CMD\t123\tfoo")
            err_msg = c_mal.wait_for_msg("ERR", timeout=3.0)
            assert err_msg is not None, "Expected ERR for malformed command"

            # 4. Fragmented valid frame (2 bytes at a time)
            c_frag = self.make_client("frag")
            extra.append(c_frag)
            frame = G5TestClient.pack_frame("PING\tfrag_ok")
            for i in range(0, len(frame), 2):
                c_frag.send_raw_bytes(frame[i:i + 2])
                time.sleep(0.01)
            pong_f = c_frag.wait_for_msg("PONG", timeout=3.0, predicate=lambda t: len(t) >= 2 and t[1] == "frag_ok")
            assert pong_f is not None, "Fragmented PING failed"

            # 5. Coalesced frames in a single TCP sendall
            c_coal = self.make_client("coal")
            extra.append(c_coal)
            c_coal.register("t5h2_coal", "Pass123!")
            c_coal.login("t5h2_coal", "Pass123!")
            rid = c_coal.next_req_id()
            coalesced = (
                G5TestClient.pack_frame("PING\tc1")
                + G5TestClient.pack_frame(f"GET_ONLINE\t{rid}")
                + G5TestClient.pack_frame("PING\tc2")
            )
            c_coal.send_raw_bytes(coalesced)
            assert c_coal.wait_for_msg("PONG", timeout=3.0, predicate=lambda t: len(t) >= 2 and t[1] == "c1")
            assert c_coal.wait_for_msg("ONLINE_LIST", ref_id=rid, timeout=3.0)
            assert c_coal.wait_for_msg("PONG", timeout=3.0, predicate=lambda t: len(t) >= 2 and t[1] == "c2")

            bg_thread.join(timeout=15.0)
            assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
            res.passed = True
            res.details = "Oversized/zero/malformed/fragmented/coalesced handled; 4 background matches unaffected"
        except Exception as exc:
            res.details = f"Exception: {exc}"
        finally:
            for cl in extra + bg_clients:
                cl.close()
        self.record(res, t0)

        # T5H2-02: Slow peer (recv stalled) under concurrent load
        res = TestCaseResult(
            "T5H2-02",
            "T5H2",
            "Slow peer (recv stalled) does not stall active concurrent matches",
        )
        t0 = time.time()
        bg_clients = []
        slow_peer: Optional[G5TestClient] = None
        try:
            # Connect slow peer with small SO_RCVBUF and NO reader thread (stalled recv)
            slow_peer = self.make_client("slow_peer", start_reader=False, rcvbuf=4096)
            req_id = slow_peer.next_req_id()
            slow_peer.send_raw(f"REGISTER\t{req_id}\tt5h2_slow\tPass123!")
            time.sleep(0.1)
            req_id = slow_peer.next_req_id()
            slow_peer.send_raw(f"LOGIN\t{req_id}\tt5h2_slow\tPass123!")
            time.sleep(0.1)

            bg_clients, bg_thread, bg_errors = self.run_background_matches("t5h2_bg2", 4)

            # Flood slow_peer's server TX path with GET_ONLINE requests while never calling recv()
            for _ in range(40):
                rid = slow_peer.next_req_id()
                try:
                    slow_peer.send_raw(f"GET_ONLINE\t{rid}")
                except OSError:
                    break

            bg_thread.join(timeout=15.0)
            assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
            res.passed = True
            res.details = "4 background matches completed cleanly while slow peer recv was stalled"
        except Exception as exc:
            res.details = f"Exception: {exc}"
        finally:
            if slow_peer:
                slow_peer.close(abrupt_rst=True)
            for cl in bg_clients:
                cl.close()
        self.record(res, t0)

        # T5H2-03: Abrupt disconnects under concurrent load
        res = TestCaseResult(
            "T5H2-03",
            "T5H2",
            "Abrupt TCP RST disconnects during match/challenge settle cleanly under load",
        )
        t0 = time.time()
        bg_clients = []
        victims: List[G5TestClient] = []
        try:
            bg_clients, bg_thread, bg_errors = self.run_background_matches("t5h2_bg3", 4)
            victims = self.reg_and_login("t5h2_vic", 2)
            gid, pX, pO = self.start_match(victims[0], victims[1])
            assert pX.send_move(gid, 1, 7, 7, timeout=4.0)[0]
            assert pO.wait_for_move_broadcast(gid, seq=1, timeout=4.0)

            # Abrupt TCP RST on pX
            pX.close(abrupt_rst=True)
            go = pO.wait_for_game_over(gid, timeout=6.0)
            assert go is not None, "Survivor did not receive GAME_OVER after peer RST"
            g_row = self.db.get_game(gid)
            assert g_row is not None and g_row[3] == "FINISHED", f"Disconnected game not FINISHED: {g_row}"

            bg_thread.join(timeout=15.0)
            assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
            res.passed = True
            res.details = f"Abrupt RST settled gid={gid} ({go}); 4 background matches unaffected"
        except Exception as exc:
            res.details = f"Exception: {exc}"
        finally:
            for cl in victims + bg_clients:
                cl.close()
        self.record(res, t0)

        # T5H2-04: Duplicate and expired invites under concurrent load
        res = TestCaseResult(
            "T5H2-04",
            "T5H2",
            "Duplicate & expired invites rejected cleanly while background matches proceed",
        )
        t0 = time.time()
        bg_clients = []
        inv_clients: List[G5TestClient] = []
        try:
            bg_clients, bg_thread, bg_errors = self.run_background_matches("t5h2_bg4", 4)
            inv_clients = self.reg_and_login("t5h2_inv", 3)
            cA, cB, cC = inv_clients

            ok_c, _, _ = cA.challenge(cB.username, timeout=4.0)
            assert ok_c
            req = cB.wait_for_challenge_req(timeout=4.0)
            assert req is not None
            invite_id = req[0]

            # Duplicate challenge from A and third-party challenge from C while B is BUSY
            ok_dup, resp_dup, _ = cA.challenge(cB.username, timeout=4.0)
            assert not ok_dup and G5TestClient.parse_err(resp_dup)[1] in (301, 303), f"Unexpected dup resp: {resp_dup}"
            ok_c3, resp_c3, _ = cC.challenge(cB.username, timeout=4.0)
            assert not ok_c3 and G5TestClient.parse_err(resp_c3)[1] == 301, f"Unexpected busy resp: {resp_c3}"

            # Wait for invite expiration, then try to accept
            time.sleep(self.invite_timeout + 0.6)
            cB.respond_challenge(invite_id, accept=True)
            exp_err = cB.wait_for_msg("ERR", timeout=4.0)
            assert exp_err is not None and G5TestClient.parse_err(exp_err)[1] in (302, 303), f"Expected expired err: {exp_err}"

            # Verify both return to LOBBY and can start a fresh match
            gid, pX, pO = self.start_match(cA, cB)
            self.play_win_match(gid, pX, pO, timeout=6.0)

            bg_thread.join(timeout=15.0)
            assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
            res.passed = True
            res.details = "Duplicate (ERR 301) & expired (ERR 302/303) invites handled; post-expiry match & 4 bg matches OK"
        except Exception as exc:
            res.details = f"Exception: {exc}"
        finally:
            for cl in inv_clients + bg_clients:
                cl.close()
        self.record(res, t0)

        # T5H2-05: Invalid MOVE (wrong game, wrong turn, wrong seq, OOB) under load
        res = TestCaseResult(
            "T5H2-05",
            "T5H2",
            "Invalid MOVE (wrong game/turn/seq/OOB) rejected without corrupting match or bg load",
        )
        t0 = time.time()
        bg_clients = []
        mv_clients: List[G5TestClient] = []
        try:
            bg_clients, bg_thread, bg_errors = self.run_background_matches("t5h2_bg5", 4)
            mv_clients = self.reg_and_login("t5h2_mv", 2)
            gid, pX, pO = self.start_match(mv_clients[0], mv_clients[1])

            # 1. Wrong turn (pO moves first) -> ERR 401
            ok1, r1 = pO.send_move(gid, 1, 7, 7, timeout=4.0)
            assert not ok1 and G5TestClient.parse_err(r1)[1] == 401, f"Expected 401, got {r1}"

            # 2. Wrong seq (seq=99) -> ERR 403
            ok2, r2 = pX.send_move(gid, 99, 7, 7, timeout=4.0)
            assert not ok2 and G5TestClient.parse_err(r2)[1] == 403, f"Expected 403, got {r2}"

            # 3. Wrong game_id (gid + 9999) -> ERR 400/404
            ok3, r3 = pX.send_move(gid + 9999, 1, 7, 7, timeout=4.0)
            assert not ok3 and G5TestClient.parse_err(r3)[1] in (400, 404), f"Expected 400/404, got {r3}"

            # 4. OOB coords (15, 15) -> ERR 102/402
            ok4, r4 = pX.send_move(gid, 1, 15, 15, timeout=4.0)
            assert not ok4 and G5TestClient.parse_err(r4)[1] in (102, 402), f"Expected 102/402, got {r4}"

            # 5. Valid move (seq=1, 7, 7) still succeeds!
            ok5, r5 = pX.send_move(gid, 1, 7, 7, timeout=4.0)
            assert ok5, f"Valid move after invalid attempts failed: {r5}"
            assert pO.wait_for_move_broadcast(gid, seq=1, timeout=4.0) is not None

            # 6. Occupied cell (seq=2, 7, 7) -> ERR 402, then valid (seq=2, 7, 8) succeeds!
            ok6, r6 = pO.send_move(gid, 2, 7, 7, timeout=4.0)
            assert not ok6 and G5TestClient.parse_err(r6)[1] == 402, f"Expected 402, got {r6}"
            ok7, r7 = pO.send_move(gid, 2, 7, 8, timeout=4.0)
            assert ok7, f"Valid move after occupied attempt failed: {r7}"
            assert pX.wait_for_move_broadcast(gid, seq=2, timeout=4.0) is not None

            bg_thread.join(timeout=15.0)
            assert not bg_thread.is_alive() and not bg_errors, f"Background match errors: {bg_errors}"
            res.passed = True
            res.details = "Wrong turn(401), seq(403), game(400/404), OOB(402) rejected; match & 4 bg matches unaffected"
        except Exception as exc:
            res.details = f"Exception: {exc}"
        finally:
            for cl in mv_clients + bg_clients:
                cl.close()
        self.record(res, t0)

    # -------------------------------------------------------------------------
    # T5H3: 2-CLI interactive test + ss -tan verification
    # -------------------------------------------------------------------------
    def run_t5h3(self):
        res = TestCaseResult(
            "T5H3-01",
            "T5H3",
            "2-CLI interactive async invite/move while waiting on stdin + ss -tan + no cross-match leakage",
        )
        t0 = time.time()
        cli1 = CaroCLIDriver(self.client_bin, self.host, self.port)
        cli2 = CaroCLIDriver(self.client_bin, self.host, self.port)
        bg_clients: List[G5TestClient] = []
        try:
            # Start 2 background protocol clients in a separate match to verify zero cross-match leakage
            bg_clients = self.reg_and_login("t5h3_bg", 2)
            bg_gid, bg_x, bg_o = self.start_match(bg_clients[0], bg_clients[1])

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
            ss_lines = [ln for ln in ss_out.splitlines() if f":{self.port}" in ln or ln.startswith("State")]
            os.makedirs(os.path.dirname(os.path.abspath(self.ss_log)), exist_ok=True)
            with open(self.ss_log, "w", encoding="utf-8") as f:
                f.write(f"# ss -tan captured for port {self.port} at {time.strftime('%Y-%m-%d %H:%M:%S')}\n")
                f.write("\n".join(ss_lines) + "\n")

            listen_cnt = sum(1 for ln in ss_lines if "LISTEN" in ln and f":{self.port}" in ln)
            estab_cnt = sum(1 for ln in ss_lines if "ESTAB" in ln and f":{self.port}" in ln)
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
        self.record(res, t0)

    def run(self) -> int:
        if self.section in ("all", "t5h1"):
            self.run_t5h1()
        if self.section in ("all", "t5h2"):
            self.run_t5h2()
        if self.section in ("all", "t5h3"):
            self.run_t5h3()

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
