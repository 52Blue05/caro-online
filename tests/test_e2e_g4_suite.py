#!/usr/bin/env python3
"""
tests/test_e2e_g4_suite.py - Week 4 (G4) Opaque-Box 4-Tier E2E Test Suite
Group 8 Online Caro (Gomoku) - C11 / POSIX / SQLite3

81 opaque-box E2E tests across 4 tiers:
  - Tier 1 (27): Feature Coverage (T1-F1-01..05 .. T1-F5-01..07)
  - Tier 2 (31): Boundary & Corner Cases (T2-F1-01..06 .. T2-F5-01..06)
  - Tier 3 (16): Cross-Feature Combinations (T3-01..T3-16)
  - Tier 4 ( 7): Real-World Application Scenarios (T4-01..T4-07)
"""

import argparse
import os
import queue
import re
import shutil
import signal
import socket
import sqlite3
import struct
import subprocess
import sys
import tempfile
import threading
import time
from typing import Callable, Dict, List, Optional, Tuple


COLOR_GREEN = "\033[92m"
COLOR_RED = "\033[91m"
COLOR_YELLOW = "\033[93m"
COLOR_CYAN = "\033[96m"
COLOR_RESET = "\033[0m"

PROTO_MAX_PAYLOAD_SIZE = 4096


TEST_CATALOG: List[Tuple[str, str, str]] = [
    # Tier 1 (27)
    ("T1-F1-01", "1", "Register new account & verify DB persistence"),
    ("T1-F1-02", "1", "Login with valid credentials & receive stats + ONLINE_LIST"),
    ("T1-F1-03", "1", "GET_ONLINE reflects 15 concurrent logged-in users without truncation"),
    ("T1-F1-04", "1", "ONLINE_LIST state transitions (LOBBY -> BUSY -> IN_GAME -> LOBBY)"),
    ("T1-F1-05", "1", "PING / PONG liveness under authenticated G4 server"),
    ("T1-F2-01", "1", "Challenge, accept & persistent ONGOING game creation + disk log"),
    ("T1-F2-02", "1", "Sequential move execution (MOVE_ACK + MOVE_BROADCAST + DB moves)"),
    ("T1-F2-03", "1", "5-in-a-row win settlement (WIN +3 / LOSS +0)"),
    ("T1-F2-04", "1", "Mutual draw settlement (DRAW +1 / +1)"),
    ("T1-F2-05", "1", "Resignation settlement (RESIGN +3 / +0)"),
    ("T1-F3-01", "1", "Leaderboard reflects single match win (+3 vs 0)"),
    ("T1-F3-02", "1", "Leaderboard reflects draw (+1/+1) & cumulative stats across matches"),
    ("T1-F3-03", "1", "Tie-break rule 1: equal points, higher wins ranks higher"),
    ("T1-F3-04", "1", "Tie-break rule 2: equal points and wins, username ASC"),
    ("T1-F3-05", "1", "Leaderboard pagination (limit=2, offset=0 then offset=2)"),
    ("T1-F4-01", "1", "Both connected players receive full end-of-game log push (req_id=0)"),
    ("T1-F4-02", "1", "GET_GAME_LOG query by participant after match"),
    ("T1-F4-03", "1", "GET_GAME_LOG query by third-party spectator/account"),
    ("T1-F4-04", "1", "GAME_LOG_MOVE fields match DB moves and logs/game_<gid>.log"),
    ("T1-F4-05", "1", "STATS_UPDATE pushed to both connected players + stats consistency"),
    ("T1-F5-01", "1", "Interactive caro_client register + login + online list"),
    ("T1-F5-02", "1", "Interactive caro_client challenge + accept without invite_id"),
    ("T1-F5-03", "1", "Interactive caro_client move entry without manual seq (numeric & Gomoku)"),
    ("T1-F5-04", "1", "Interactive caro_client resign + end-of-game log & stats display"),
    ("T1-F5-05", "1", "Interactive caro_client rank & game log menu commands"),
    ("T1-F5-06", "1", "Interactive caro_client help (rank/log, no manual seq) & board redraw"),
    ("T1-F5-07", "1", "Interactive caro_client draw offer, decline_draw & accept_draw flow"),
    # Tier 2 (31)
    ("T2-F1-01", "2", "ONLINE_LIST with 22 concurrent clients (no 13-user truncation)"),
    ("T2-F1-02", "2", "Duplicate username registration (COLLATE NOCASE) rejected (ERR 202)"),
    ("T2-F1-03", "2", "Wrong password & 5-attempt brute-force lockout (ERR 201)"),
    ("T2-F1-04", "2", "Duplicate active session login rejection (ERR 203)"),
    ("T2-F1-05", "2", "Oversized / zero-length / malformed frames on TCP wire + FD recovery"),
    ("T2-F1-06", "2", "Malformed tokens & uint32 overflow in protocol commands (ERR 102/101)"),
    ("T2-F2-01", "2", "Duplicate settlement / double RESIGN / post-game MOVE idempotency"),
    ("T2-F2-02", "2", "Coalesced double DRAW_RESP accept race idempotency"),
    ("T2-F2-03", "2", "Out-of-turn, OOB, occupied-cell, wrong-seq, cross-game moves"),
    ("T2-F2-04", "2", "Overline (>=6 stones) & all 4 win directions"),
    ("T2-F2-05", "2", "Disconnect during GAME_PENDING_CREATE or pending_move"),
    ("T2-F2-06", "2", "Disconnect during STATE_GAME_OVER_PENDING_COMMIT"),
    ("T2-F2-07", "2", "Non-BUSY DB error (SQLITE_READONLY via chmod 444) returns ERR 501 without false confirmation"),
    ("T2-F3-01", "2", "Empty leaderboard (total=0) on fresh isolated DB"),
    ("T2-F3-02", "2", "Leaderboard pagination with offset >= total"),
    ("T2-F3-03", "2", "Leaderboard boundary limit=0 and huge limit=999999"),
    ("T2-F3-04", "2", "Leaderboard invalid/negative/missing parameters (ERR 102)"),
    ("T2-F3-05", "2", "Leaderboard includes 0-point users and excludes INTERRUPTED points"),
    ("T2-F3-06", "2", "Leaderboard paging across >= 35 users (multi-frame stream > 4096B)"),
    ("T2-F4-01", "2", "GET_GAME_LOG for non-existent game_id=999999 (ERR 404)"),
    ("T2-F4-02", "2", "GET_GAME_LOG for game_id=0, negative, or non-numeric"),
    ("T2-F4-03", "2", "0-move quick resign game log across wire, DB, and disk"),
    ("T2-F4-04", "2", "225-move full-board draw log (no 5-in-a-row)"),
    ("T2-F4-05", "2", "Long game log (>4096 serialized payload bytes across >= 100 moves)"),
    ("T2-F4-06", "2", "GET_GAME_LOG for ONGOING and post-crash INTERRUPTED game"),
    ("T2-F5-01", "2", "caro_client rejects invalid/OOB/non-numeric coords without corrupting seq"),
    ("T2-F5-02", "2", "caro_client rejects occupied cell and out-of-turn move"),
    ("T2-F5-03", "2", "caro_client handles unknown commands & pre-login restricted commands"),
    ("T2-F5-04", "2", "caro_client handles unsolicited CHALLENGE_REQ while idle at prompt"),
    ("T2-F5-05", "2", "caro_client handles log <invalid_id> and rank -1 cleanly"),
    ("T2-F5-06", "2", "caro_client clean exit on stdin EOF (0) and server disconnect (1)"),
    # Tier 3 (16)
    ("T3-01", "3", "Concurrent matches + leaderboard + immediate rematch + ONLINE_LIST"),
    ("T3-02", "3", "SIGKILL crash recovery + FINISHED survival + GET_LEADERBOARD + GET_GAME_LOG"),
    ("T3-03", "3", "SQLITE_BUSY injection during MOVE + board/turn integrity + retry"),
    ("T3-04", "3", "SQLITE_BUSY injection during CREATE_GAME + invite unlock + retry"),
    ("T3-05", "3", "SQLITE_BUSY injection during SETTLE_GAME (RESIGN)"),
    ("T3-06", "3", "caro_client interactive match vs protocol peer + rank & log"),
    ("T3-07", "3", "Disconnect during pending_move + forfeit settlement + log push"),
    ("T3-08", "3", "Disconnect during GAME_PENDING_CREATE + peer recovery"),
    ("T3-09", "3", "Challenge timeout + ONLINE_LIST + re-challenge"),
    ("T3-10", "3", "Draw offer declined -> continued play -> 5-in-a-row win + logs"),
    ("T3-11", "3", "Disconnect forfeit (GAME_OVER DISCONNECT) + scoring + log"),
    ("T3-12", "3", "Post-crash re-login of previous accounts + cumulative ranking"),
    ("T3-13", "3", "REGISTER + LOGIN burst + GET_ONLINE during active matches"),
    ("T3-14", "3", "Coalesced multi-command packet (MOVE/PING + GET_LEADERBOARD)"),
    ("T3-15", "3", "caro_client invited in lobby + decline + re-invite + win"),
    ("T3-16", "3", "Case-insensitive username login + leaderboard + game log consistency"),
    # Tier 4 (7)
    ("T4-01", "4", "10 authenticated clients / 5 concurrent matches (T4H4 flagship + FD check)"),
    ("T4-02", "4", "Tournament + SIGKILL crash + restart persistence & recovery (T4N3/T4N4)"),
    ("T4-03", "4", "Multi-round rematch & tie-break ranking climb"),
    ("T4-04", "4", "Transient SQLITE_BUSY contention under 4 active matches & recovery"),
    ("T4-05", "4", "Full interactive caro_client E2E workflow + rank & log"),
    ("T4-06", "4", "20-client presence & 10-match concurrency workload + FD baseline"),
    ("T4-07", "4", "Long-match (>4096B log) chunked delivery & post-restart cross-ref"),
]


class TestLogger:
    def __init__(self, log_path: str):
        self.log_path = log_path
        os.makedirs(os.path.dirname(os.path.abspath(log_path)), exist_ok=True)
        self.log_file = open(self.log_path, "w", encoding="utf-8")

    def log(self, text: str, color: str = ""):
        timestamp = time.strftime("%Y-%m-%d %H:%M:%S")
        formatted = f"[{timestamp}] {text}"
        if color and sys.stdout.isatty():
            print(f"{color}{formatted}{COLOR_RESET}")
        else:
            print(formatted)
        self.log_file.write(formatted + "\n")
        self.log_file.flush()

    def raw_log(self, text: str):
        print(text)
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


def build_225_draw_moves() -> List[Tuple[int, int]]:
    """
    Deterministic 225-move non-winning pattern filling the 15x15 board.
    Formula: is_x = ((c + (r // 2)) % 4 < 2) ^ ((r % 2) == 1)
    Produces 113 X moves and 112 O moves with max streak 2 in H/V/D1/D2.
    """
    x_cells: List[Tuple[int, int]] = []
    o_cells: List[Tuple[int, int]] = []
    for r in range(15):
        for c in range(15):
            is_x = (((c + (r // 2)) % 4) < 2) ^ ((r % 2) == 1)
            if is_x:
                x_cells.append((r, c))
            else:
                o_cells.append((r, c))
    assert len(x_cells) == 113 and len(o_cells) == 112
    moves: List[Tuple[int, int]] = []
    for i in range(112):
        moves.append(x_cells[i])
        moves.append(o_cells[i])
    moves.append(x_cells[112])
    verify_no_five_in_a_row(moves)
    return moves


def verify_no_five_in_a_row(moves: List[Tuple[int, int]]):
    assert len(moves) == 225
    assert len(set(moves)) == 225
    board = [["" for _ in range(15)] for _ in range(15)]
    for idx, (r, c) in enumerate(moves):
        assert 0 <= r < 15 and 0 <= c < 15
        board[r][c] = "X" if idx % 2 == 0 else "O"
    dirs = ((0, 1), (1, 0), (1, 1), (-1, 1))
    for r in range(15):
        for c in range(15):
            stone = board[r][c]
            for dr, dc in dirs:
                cnt = 0
                rr, cc = r, c
                while 0 <= rr < 15 and 0 <= cc < 15 and board[rr][cc] == stone:
                    cnt += 1
                    rr += dr
                    cc += dc
                assert cnt < 5, f"Unexpected >=5 streak at ({r},{c}) dir=({dr},{dc}) stone={stone}"


def get_open_fd_count(pid: Optional[int]) -> Optional[int]:
    if pid is None:
        return None
    fd_dir = f"/proc/{pid}/fd"
    if not os.path.isdir(fd_dir):
        return None
    return len(os.listdir(fd_dir))


class DBVerifier:
    """Direct SQLite ground-truth reader (opens short-lived connections)."""
    def __init__(self, db_path: str):
        self.db_path = db_path

    def _connect(self) -> sqlite3.Connection:
        return sqlite3.connect(self.db_path, timeout=10.0)

    def get_user(self, username: str) -> Optional[Tuple]:
        conn = self._connect()
        try:
            cur = conn.execute(
                "SELECT id, username, salt, password_hash, points, wins, draws, losses "
                "FROM users WHERE username = ? COLLATE NOCASE",
                (username,),
            )
            return cur.fetchone()
        finally:
            conn.close()

    def get_user_by_id(self, uid: int) -> Optional[Tuple]:
        conn = self._connect()
        try:
            cur = conn.execute(
                "SELECT id, username, points, wins, draws, losses FROM users WHERE id = ?",
                (uid,),
            )
            return cur.fetchone()
        finally:
            conn.close()

    def count_users(self, username_nocase: Optional[str] = None) -> int:
        conn = self._connect()
        try:
            if username_nocase is None:
                return conn.execute("SELECT COUNT(*) FROM users").fetchone()[0]
            return conn.execute(
                "SELECT COUNT(*) FROM users WHERE username = ? COLLATE NOCASE",
                (username_nocase,),
            ).fetchone()[0]
        finally:
            conn.close()

    def get_leaderboard_all(self) -> List[Tuple[str, int, int, int, int]]:
        conn = self._connect()
        try:
            cur = conn.execute(
                "SELECT username, points, wins, draws, losses "
                "FROM users ORDER BY points DESC, wins DESC, username ASC"
            )
            return cur.fetchall()
        finally:
            conn.close()

    def get_game(self, game_id: int) -> Optional[Tuple]:
        conn = self._connect()
        try:
            cur = conn.execute(
                "SELECT id, player_x_id, player_o_id, status, outcome, reason, winner_id, created_at, settled_at "
                "FROM games WHERE id = ?",
                (game_id,),
            )
            return cur.fetchone()
        finally:
            conn.close()

    def get_moves(self, game_id: int) -> List[Tuple[int, int, str, int, int, str]]:
        conn = self._connect()
        try:
            cur = conn.execute(
                "SELECT m.seq, m.user_id, m.stone, m.row, m.col, u.username "
                "FROM moves m JOIN users u ON u.id = m.user_id "
                "WHERE m.game_id = ? ORDER BY m.seq ASC",
                (game_id,),
            )
            return cur.fetchall()
        finally:
            conn.close()


class ExternalWriteLock:
    """Holds an external SQLite WAL write lock via BEGIN EXCLUSIVE."""
    def __init__(self, db_path: str):
        self.db_path = db_path
        self.conn: Optional[sqlite3.Connection] = None

    def acquire(self):
        self.conn = sqlite3.connect(self.db_path, timeout=30.0, isolation_level=None)
        self.conn.execute("BEGIN EXCLUSIVE;")

    def release(self):
        if self.conn is not None:
            try:
                self.conn.execute("ROLLBACK;")
            except sqlite3.Error:
                pass
            try:
                self.conn.close()
            except sqlite3.Error:
                pass
            self.conn = None


class G4TestClient:
    """Asynchronous TCP client for the Caro binary wire protocol."""
    def __init__(self, host: str, port: int, name: str = "Client"):
        self.host = host
        self.port = port
        self.name = name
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
        self.all_frame_sizes: List[int] = []
        self.lock = threading.Lock()

    def connect(self, timeout: float = 3.0):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.settimeout(timeout)
        self.sock.connect((self.host, self.port))
        self.running = True
        self.eof_seen = False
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
                    with self.lock:
                        self.all_received_msgs.append(payload_str)
                        self.all_frame_sizes.append(payload_len)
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

    def get_received_msgs(self) -> List[str]:
        with self.lock:
            return list(self.all_received_msgs)

    def get_frame_sizes(self) -> List[int]:
        with self.lock:
            return list(self.all_frame_sizes)

    def clear_received_msgs(self):
        with self.lock:
            self.all_received_msgs.clear()
            self.all_frame_sizes.clear()

    def wait_for_msg(
        self,
        cmd: Optional[str] = None,
        ref_id: Optional[int] = None,
        timeout: float = 3.0,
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
                            ref_match = (int(tokens[1]) == ref_id)
                        except ValueError:
                            ref_match = False
                    else:
                        ref_match = True
                elif len(tokens) > 1:
                    try:
                        ref_match = (int(tokens[1]) == ref_id)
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
        self, expected_cmd: str, req_id: Optional[int] = None, timeout: float = 3.0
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
        if len(tokens) == 3:
            try:
                err_code = int(tokens[1])
            except ValueError:
                err_code = None
            return None, err_code, tokens[2]
        if len(tokens) == 2:
            try:
                err_code = int(tokens[1])
            except ValueError:
                err_code = None
            return None, err_code, ""
        return None, None, ""

    def ping(self, echo: str = "hb", timeout: float = 2.0) -> Optional[List[str]]:
        self.send_raw(f"PING\t{echo}")
        return self.wait_for_msg("PONG", timeout=timeout, predicate=lambda t: len(t) >= 2 and t[1] == echo)

    def register(self, username: str, password: str, timeout: float = 3.0) -> Tuple[bool, List[str]]:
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

    def login(self, username: str, password: str, timeout: float = 3.0) -> Tuple[bool, List[str]]:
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

    def get_online(self, timeout: float = 3.0) -> Tuple[bool, int, Dict[str, str], List[str]]:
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

    def challenge(self, target_user: str, timeout: float = 3.0) -> Tuple[bool, List[str], int]:
        req_id = self.next_req_id()
        self.send_raw(f"CHALLENGE\t{req_id}\t{target_user}")
        resp = self.wait_for_cmd_or_err("OK", req_id=req_id, timeout=timeout)
        if resp and resp[0] == "OK":
            return True, resp, req_id
        return False, resp if resp else [], req_id

    def wait_for_challenge_req(self, timeout: float = 3.0) -> Optional[Tuple[int, str]]:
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

    def wait_for_game_start(self, timeout: float = 5.0) -> Optional[Tuple[int, str, str]]:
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

    def send_move(self, game_id: int, seq: int, row: int, col: int, timeout: float = 3.0) -> Tuple[bool, List[str]]:
        self.send_raw(f"MOVE\t{game_id}\t{seq}\t{row}\t{col}")
        resp = self.wait_for_cmd_or_err("MOVE_ACK", req_id=game_id, timeout=timeout)
        if resp and resp[0] == "MOVE_ACK":
            return True, resp
        return False, resp if resp else []

    def wait_for_move_broadcast(
        self, game_id: Optional[int] = None, seq: Optional[int] = None, timeout: float = 3.0
    ) -> Optional[List[str]]:
        def pred(t: List[str]) -> bool:
            if game_id is not None and (len(t) <= 1 or t[1] != str(game_id)):
                return False
            if seq is not None and (len(t) <= 2 or t[2] != str(seq)):
                return False
            return True
        return self.wait_for_msg("MOVE_BROADCAST", timeout=timeout, predicate=pred)

    def resign(self, game_id: int):
        self.send_raw(f"RESIGN\t{game_id}")

    def offer_draw(self, game_id: int):
        self.send_raw(f"OFFER_DRAW\t{game_id}")

    def respond_draw(self, game_id: int, accept: bool):
        self.send_raw(f"DRAW_RESP\t{game_id}\t{'1' if accept else '0'}")

    def wait_for_game_over(self, game_id: Optional[int] = None, timeout: float = 5.0) -> Optional[List[str]]:
        def pred(t: List[str]) -> bool:
            return game_id is None or (len(t) > 1 and t[1] == str(game_id))
        return self.wait_for_msg("GAME_OVER", timeout=timeout, predicate=pred)

    def get_leaderboard(
        self, limit: int, offset: int, timeout: float = 5.0
    ) -> Tuple[bool, Dict[str, int], List[Dict[str, object]], List[str]]:
        req_id = self.next_req_id()
        self.send_raw(f"GET_LEADERBOARD\t{req_id}\t{limit}\t{offset}")
        hdr = self.wait_for_cmd_or_err("LEADERBOARD_HDR", req_id=req_id, timeout=timeout)
        if not hdr or hdr[0] != "LEADERBOARD_HDR":
            return False, {}, [], hdr if hdr else []
        if len(hdr) < 5:
            return False, {}, [], hdr
        meta = {
            "total": int(hdr[2]),
            "offset": int(hdr[3]),
            "count": int(hdr[4]),
        }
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
                if len(msg) < 8:
                    return False, meta, rows, msg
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
            return False, meta, rows, ["ERR", str(req_id), "500", f"Incomplete leaderboard end={end_seen} cnt={end_count} rows={len(rows)}"]
        return True, meta, rows, hdr

    def collect_game_log(
        self, req_id: int, game_id: int, timeout: float = 8.0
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
            "req_id": int(hdr[1]),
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
        end_seen = False
        end_total = -1
        deadline = time.time() + timeout

        def match_move_or_end(t: List[str]) -> bool:
            if t[0] in ("GAME_LOG_MOVE", "GAME_LOG_END"):
                return len(t) >= 4 and t[1] == str(req_id) and t[2] == str(game_id)
            if t[0] == "ERR" and len(t) >= 4 and t[1] == str(req_id):
                return True
            return False

        while time.time() < deadline:
            remaining = max(0.05, deadline - time.time())
            msg = self.wait_for_msg(timeout=remaining, predicate=match_move_or_end)
            if not msg:
                break
            if msg[0] == "ERR":
                return False, summary, moves, msg
            if msg[0] == "GAME_LOG_MOVE":
                if len(msg) < 9:
                    return False, summary, moves, msg
                moves.append({
                    "seq": int(msg[3]),
                    "stone": msg[4],
                    "username": msg[5],
                    "row": int(msg[6]),
                    "col": int(msg[7]),
                    "created_at": msg[8],
                })
            elif msg[0] == "GAME_LOG_END":
                end_seen = True
                end_total = int(msg[3])
                break

        if not end_seen or end_total != summary["total_moves"] or len(moves) != summary["total_moves"]:
            return False, summary, moves, [
                "ERR", str(req_id), "500",
                f"Incomplete game log end={end_seen} end_total={end_total} expected={summary['total_moves']} got={len(moves)}"
            ]
        return True, summary, moves, hdr

    def get_game_log(
        self, game_id: int, timeout: float = 8.0
    ) -> Tuple[bool, Optional[Dict[str, object]], List[Dict[str, object]], List[str]]:
        req_id = self.next_req_id()
        self.send_raw(f"GET_GAME_LOG\t{req_id}\t{game_id}")
        return self.collect_game_log(req_id, game_id, timeout=timeout)

    def wait_for_stats_update(self, timeout: float = 1.5) -> Optional[Tuple[int, int, int, int, int]]:
        msg = self.wait_for_msg("STATS_UPDATE", timeout=timeout)
        if msg and len(msg) >= 6:
            try:
                return int(msg[1]), int(msg[2]), int(msg[3]), int(msg[4]), int(msg[5])
            except ValueError:
                return None
        return None

    def abrupt_close(self):
        self.running = False
        s = self.sock
        self.sock = None
        if s:
            try:
                s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            except OSError:
                pass
            try:
                s.close()
            except OSError:
                pass
        if self.reader_thread and self.reader_thread.is_alive():
            self.reader_thread.join(timeout=1.0)

    def close(self):
        self.running = False
        s = self.sock
        self.sock = None
        if s:
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            try:
                s.close()
            except OSError:
                pass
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

    def close_stdin(self):
        if self.proc and self.proc.stdin:
            try:
                self.proc.stdin.close()
            except OSError:
                pass
            self.proc.stdin = None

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
            self.close_stdin()
            if self.proc.poll() is None:
                try:
                    self.proc.terminate()
                    self.proc.wait(timeout=2.0)
                except subprocess.TimeoutExpired:
                    self.proc.kill()
                    self.proc.wait(timeout=2.0)
        if self.reader_thread and self.reader_thread.is_alive():
            self.reader_thread.join(timeout=1.0)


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

    # =========================================================================
    # TIER 1: FEATURE COVERAGE (27 ISOLATED HAPPY-PATH TESTS)
    # =========================================================================
    def run_tier1(self):
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.log(">>> EXECUTING TIER 1: FEATURE COVERAGE (27 TESTS)", COLOR_CYAN)
        self.logger.raw_log("=" * 90)

        # --- Feature Group 1: Registration, Login & Online Presence ---
        # T1-F1-01
        res = TestCaseResult("T1-F1-01", "1", "Register new account & verify DB persistence")
        t0 = time.time()
        c = self.make_client("T1F101")
        try:
            ok, resp = c.register("t1f101_a", "Pass123!")
            row = self.db.get_user("t1f101_a")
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
        self.record(res, t0)

        # T1-F1-02
        res = TestCaseResult("T1-F1-02", "1", "Login with valid credentials & receive stats + ONLINE_LIST")
        t0 = time.time()
        c = self.make_client("T1F102")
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
        self.record(res, t0)

        # T1-F1-03
        res = TestCaseResult("T1-F1-03", "1", "GET_ONLINE reflects 15 concurrent logged-in users without truncation")
        t0 = time.time()
        clients: List[G4TestClient] = []
        try:
            clients = self.reg_and_login("t1f103", 15)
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
        self.record(res, t0)

        # T1-F1-04
        res = TestCaseResult("T1-F1-04", "1", "ONLINE_LIST state transitions (LOBBY -> BUSY -> IN_GAME -> LOBBY)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f104", 3)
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
        self.record(res, t0)

        # T1-F1-05
        res = TestCaseResult("T1-F1-05", "1", "PING / PONG liveness under authenticated G4 server")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f105", 1)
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
        self.record(res, t0)

        # --- Feature Group 2: Match Creation, Moves & Settlement ---
        # T1-F2-01
        res = TestCaseResult("T1-F2-01", "1", "Challenge, accept & persistent ONGOING game creation + disk log")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f201", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            grow = self.db.get_game(gid)
            content, _ = self.parse_disk_game_log(gid)
            if (
                grow and grow[3] == "ONGOING"
                and grow[1] == pX.user_id and grow[2] == pO.user_id
                and f"Match ID   : {gid}" in content
                and pX.username in content and pO.username in content
            ):
                res.passed = True
                res.details = f"gid={gid} ONGOING in DB and logs/game_{gid}.log initialized"
            else:
                res.details = f"grow={grow}, log_len={len(content)}"
            pX.resign(gid)
            pX.wait_for_game_over(gid, timeout=4.0)
            pO.wait_for_game_over(gid, timeout=4.0)
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F2-02
        res = TestCaseResult("T1-F2-02", "1", "Sequential move execution (MOVE_ACK + MOVE_BROADCAST + DB moves)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f202", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            moves = [(7, 7), (7, 8), (6, 7)]
            self.play_moves(gid, pX, pO, moves)
            db_moves = self.db.get_moves(gid)
            expected = [
                (1, pX.user_id, "X", 7, 7, pX.username),
                (2, pO.user_id, "O", 7, 8, pO.username),
                (3, pX.user_id, "X", 6, 7, pX.username),
            ]
            if db_moves == expected:
                res.passed = True
                res.details = f"3 moves verified across MOVE_ACK, MOVE_BROADCAST, and DB moves for gid={gid}"
            else:
                res.details = f"DB moves mismatch: got={db_moves}, expected={expected}"
            pX.resign(gid)
            pX.wait_for_game_over(gid, timeout=4.0)
            pO.wait_for_game_over(gid, timeout=4.0)
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F2-03
        res = TestCaseResult("T1-F2-03", "1", "5-in-a-row win settlement (WIN +3 / LOSS +0)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f203", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            moves = [(7, 0), (0, 0), (7, 1), (0, 1), (7, 2), (0, 2), (7, 3), (0, 3), (7, 4)]
            self.play_moves(gid, pX, pO, moves)
            go_x = pX.wait_for_game_over(gid, timeout=5.0)
            go_o = pO.wait_for_game_over(gid, timeout=5.0)
            grow = self.db.get_game(gid)
            ux = self.db.get_user(pX.username)
            uo = self.db.get_user(pO.username)
            if (
                go_x == ["GAME_OVER", str(gid), "WIN", pX.username, "FIVE_IN_A_ROW"]
                and go_o == go_x
                and grow and grow[3] == "FINISHED" and grow[4] == "WIN"
                and grow[5] == "FIVE_IN_A_ROW" and grow[6] == pX.user_id and grow[8] is not None
                and ux and ux[4:] == (3, 1, 0, 0)
                and uo and uo[4:] == (0, 0, 0, 1)
            ):
                res.passed = True
                res.details = f"gid={gid} WIN FIVE_IN_A_ROW settled: X=(3,1,0,0), O=(0,0,0,1)"
            else:
                res.details = f"go_x={go_x}, go_o={go_o}, grow={grow}, ux={ux}, uo={uo}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F2-04
        res = TestCaseResult("T1-F2-04", "1", "Mutual draw settlement (DRAW +1 / +1)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f204", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
            pX.offer_draw(gid)
            offer = pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=3.0)
            if not offer:
                raise RuntimeError("Opponent did not receive OFFER_DRAW")
            pO.respond_draw(gid, accept=True)
            go_x = pX.wait_for_game_over(gid, timeout=5.0)
            go_o = pO.wait_for_game_over(gid, timeout=5.0)
            grow = self.db.get_game(gid)
            ux = self.db.get_user(pX.username)
            uo = self.db.get_user(pO.username)
            if (
                go_x == ["GAME_OVER", str(gid), "DRAW", "NONE", "MUTUAL_AGREEMENT"]
                and go_o == go_x
                and grow and grow[3] == "FINISHED" and grow[4] == "DRAW" and grow[6] is None
                and ux and ux[4:] == (1, 0, 1, 0)
                and uo and uo[4:] == (1, 0, 1, 0)
            ):
                res.passed = True
                res.details = f"gid={gid} DRAW MUTUAL_AGREEMENT settled: X=(1,0,1,0), O=(1,0,1,0)"
            else:
                res.details = f"go_x={go_x}, go_o={go_o}, grow={grow}, ux={ux}, uo={uo}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F2-05
        res = TestCaseResult("T1-F2-05", "1", "Resignation settlement (RESIGN +3 / +0)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f205", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(5, 5), (5, 6)])
            pX.resign(gid)
            go_x = pX.wait_for_game_over(gid, timeout=5.0)
            go_o = pO.wait_for_game_over(gid, timeout=5.0)
            grow = self.db.get_game(gid)
            ux = self.db.get_user(pX.username)
            uo = self.db.get_user(pO.username)
            if (
                go_x == ["GAME_OVER", str(gid), "RESIGN", pO.username, "RESIGNATION"]
                and go_o == go_x
                and grow and grow[3] == "FINISHED" and grow[4] == "RESIGN" and grow[6] == pO.user_id
                and uo and uo[4:] == (3, 1, 0, 0)
                and ux and ux[4:] == (0, 0, 0, 1)
            ):
                res.passed = True
                res.details = f"gid={gid} RESIGN settled: winner O=(3,1,0,0), loser X=(0,0,0,1)"
            else:
                res.details = f"go_x={go_x}, grow={grow}, ux={ux}, uo={uo}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # --- Feature Group 3: Ranking / Leaderboard ---
        # T1-F3-01
        res = TestCaseResult("T1-F3-01", "1", "Leaderboard reflects single match win (+3 vs 0)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f301", 2)
            a, b = clients
            self.play_quick_win(a, b)
            db_rows = self.db.get_leaderboard_all()
            ok, meta, rows, raw = a.get_leaderboard(limit=len(db_rows) + 10, offset=0)
            by_name = {r["username"]: r for r in rows}
            ra, rb = by_name.get(a.username), by_name.get(b.username)
            wire_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in rows]
            if (
                ok and meta["total"] == len(db_rows) and wire_tuples == db_rows
                and ra and rb and ra["rank"] < rb["rank"]
                and (ra["points"], ra["wins"], ra["draws"], ra["losses"]) == (3, 1, 0, 0)
                and (rb["points"], rb["wins"], rb["draws"], rb["losses"]) == (0, 0, 0, 1)
            ):
                res.passed = True
                res.details = f"Leaderboard matches SQLite ({len(db_rows)} rows), {a.username} rank {ra['rank']} < {b.username} rank {rb['rank']}"
            else:
                res.details = f"ok={ok}, meta={meta}, ra={ra}, rb={rb}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F3-02
        res = TestCaseResult("T1-F3-02", "1", "Leaderboard reflects draw (+1/+1) & cumulative stats across matches")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f302", 3)
            a, b, c = clients
            # A wins vs B -> A(3,1,0,0), B(0,0,0,1)
            self.play_quick_win(a, b)
            # A draws B -> A(4,1,1,0), B(1,0,1,1)
            gid2, pX, pO = self.start_match(a, b)
            pX.offer_draw(gid2)
            pO.wait_for_msg("OFFER_DRAW", ref_id=gid2, timeout=3.0)
            pO.respond_draw(gid2, accept=True)
            pX.wait_for_game_over(gid2, timeout=4.0)
            pO.wait_for_game_over(gid2, timeout=4.0)
            # C wins vs B -> C(3,1,0,0), B(1,0,1,2)
            self.play_quick_win(c, b)

            db_rows = self.db.get_leaderboard_all()
            ok, meta, rows, raw = a.get_leaderboard(limit=len(db_rows) + 10, offset=0)
            by_name = {r["username"]: r for r in rows}
            ra, rc, rb = by_name.get(a.username), by_name.get(c.username), by_name.get(b.username)
            wire_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in rows]
            if (
                ok and wire_tuples == db_rows and ra and rc and rb
                and (ra["points"], ra["wins"], ra["draws"], ra["losses"]) == (4, 1, 1, 0)
                and (rc["points"], rc["wins"], rc["draws"], rc["losses"]) == (3, 1, 0, 0)
                and (rb["points"], rb["wins"], rb["draws"], rb["losses"]) == (1, 0, 1, 2)
                and ra["rank"] < rc["rank"] < rb["rank"]
            ):
                res.passed = True
                res.details = "Cumulative stats A(4,1,1,0) < C(3,1,0,0) < B(1,0,1,2) verified on wire & SQLite"
            else:
                res.details = f"ok={ok}, ra={ra}, rc={rc}, rb={rb}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F3-03
        res = TestCaseResult("T1-F3-03", "1", "Tie-break rule 1: equal points, higher wins ranks higher")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f303", 3)
            # Name w1 alphabetically AFTER d3 so only wins tie-break puts w1 ahead!
            # Wait: create specific usernames to enforce alphabetical disadvantage on w1
            for cl in clients:
                cl.close()
            clients = []
            w1 = self.make_client("W1")
            d3 = self.make_client("D3")
            sp = self.make_client("SP")
            clients = [w1, d3, sp]
            for cl, uname in ((w1, "t1f303_z_w1"), (d3, "t1f303_a_d3"), (sp, "t1f303_m_sp")):
                assert cl.register(uname, "Pass123!")[0]
                assert cl.login(uname, "Pass123!")[0]
            # W1 gets 1 win (3 pts, 1W) vs SP
            self.play_quick_win(w1, sp)
            # D3 gets 3 draws (3 pts, 0W, 3D) vs SP
            for _ in range(3):
                gid, pX, pO = self.start_match(d3, sp)
                pX.offer_draw(gid)
                pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=3.0)
                pO.respond_draw(gid, accept=True)
                pX.wait_for_game_over(gid, timeout=4.0)
                pO.wait_for_game_over(gid, timeout=4.0)

            db_rows = self.db.get_leaderboard_all()
            ok, _, rows, raw = w1.get_leaderboard(limit=len(db_rows) + 10, offset=0)
            by_name = {r["username"]: r for r in rows}
            rw, rd = by_name.get(w1.username), by_name.get(d3.username)
            if ok and rw and rd and rw["points"] == 3 and rd["points"] == 3 and rw["wins"] == 1 and rd["wins"] == 0 and rw["rank"] < rd["rank"]:
                res.passed = True
                res.details = f"{w1.username} (3pts,1W,rank={rw['rank']}) beat {d3.username} (3pts,0W,3D,rank={rd['rank']})"
            else:
                res.details = f"ok={ok}, rw={rw}, rd={rd}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F3-04
        res = TestCaseResult("T1-F3-04", "1", "Tie-break rule 2: equal points and wins, username ASC")
        t0 = time.time()
        clients = []
        try:
            a = self.make_client("Alpha")
            z = self.make_client("Zulu")
            sp = self.make_client("Spar")
            clients = [a, z, sp]
            for cl, uname in ((a, "t1f304_alpha_tb"), (z, "t1f304_zulu_tb"), (sp, "t1f304_spar")):
                assert cl.register(uname, "Pass123!")[0]
                assert cl.login(uname, "Pass123!")[0]
            self.play_quick_win(a, sp)
            self.play_quick_win(z, sp)
            db_rows = self.db.get_leaderboard_all()
            ok, _, rows, raw = a.get_leaderboard(limit=len(db_rows) + 10, offset=0)
            by_name = {r["username"]: r for r in rows}
            ra, rz = by_name.get(a.username), by_name.get(z.username)
            if ok and ra and rz and ra["points"] == rz["points"] == 3 and ra["wins"] == rz["wins"] == 1 and ra["rank"] < rz["rank"]:
                res.passed = True
                res.details = f"{a.username} (rank={ra['rank']}) < {z.username} (rank={rz['rank']}) via username ASC"
            else:
                res.details = f"ok={ok}, ra={ra}, rz={rz}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F3-05
        res = TestCaseResult("T1-F3-05", "1", "Leaderboard pagination (limit=2, offset=0 then offset=2)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f305", 5)
            db_rows = self.db.get_leaderboard_all()
            ok1, m1, r1, raw1 = clients[0].get_leaderboard(limit=2, offset=0)
            ok2, m2, r2, raw2 = clients[0].get_leaderboard(limit=2, offset=2)
            t1_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in r1]
            t2_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in r2]
            if (
                ok1 and ok2 and m1["total"] == m2["total"] == len(db_rows) and len(db_rows) >= 5
                and [r["rank"] for r in r1] == [1, 2]
                and [r["rank"] for r in r2] == [3, 4]
                and t1_tuples == db_rows[0:2]
                and t2_tuples == db_rows[2:4]
            ):
                res.passed = True
                res.details = f"Page 1 (ranks 1,2) & Page 2 (ranks 3,4) match SQLite total={m1['total']}"
            else:
                res.details = f"m1={m1}, r1={r1}, m2={m2}, r2={r2}, raw1={raw1}, raw2={raw2}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # --- Feature Group 4: Structured Game Log & End-of-Game Push ---
        # T1-F4-01
        res = TestCaseResult("T1-F4-01", "1", "Both connected players receive full end-of-game log push (req_id=0)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f401", 2)
            gid = self.play_quick_win(clients[0], clients[1])
            ok_x, sx, mx, rx = clients[0].collect_game_log(0, gid, timeout=5.0)
            ok_o, so, mo, ro = clients[1].collect_game_log(0, gid, timeout=5.0)
            if (
                ok_x and ok_o and sx and so
                and sx["total_moves"] == 9 and so["total_moves"] == 9
                and [m["seq"] for m in mx] == list(range(1, 10))
                and [m["seq"] for m in mo] == list(range(1, 10))
                and mx == mo
            ):
                res.passed = True
                res.details = f"Both players received pushed req_id=0 GAME_LOG_* (9 moves, seq 1..9) for gid={gid}"
            else:
                res.details = f"ok_x={ok_x} rx={rx} sx={sx}; ok_o={ok_o} ro={ro} so={so}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F4-02
        res = TestCaseResult("T1-F4-02", "1", "GET_GAME_LOG query by participant after match")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f402", 2)
            gid = self.play_quick_win(clients[0], clients[1])
            clients[0].collect_game_log(0, gid, timeout=3.0)
            ok, summary, moves, raw = clients[0].get_game_log(gid, timeout=5.0)
            if (
                ok and summary
                and summary["game_id"] == gid
                and summary["player_x"] == clients[0].username
                and summary["player_o"] == clients[1].username
                and summary["status"] == "FINISHED"
                and summary["outcome"] == "WIN"
                and summary["winner"] == clients[0].username
                and summary["reason"] == "FIVE_IN_A_ROW"
                and summary["total_moves"] == 9
                and [m["seq"] for m in moves] == list(range(1, 10))
            ):
                res.passed = True
                res.details = f"GET_GAME_LOG returned complete FINISHED/WIN summary and 9 ordered moves for gid={gid}"
            else:
                res.details = f"ok={ok}, summary={summary}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F4-03
        res = TestCaseResult("T1-F4-03", "1", "GET_GAME_LOG query by third-party spectator/account")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f403", 3)
            gid = self.play_quick_win(clients[0], clients[1])
            ok, summary, moves, raw = clients[2].get_game_log(gid, timeout=5.0)
            db_moves = self.db.get_moves(gid)
            wire_tuples = [(m["seq"], m["stone"], m["username"], m["row"], m["col"]) for m in moves]
            db_tuples = [(m[0], m[2], m[5], m[3], m[4]) for m in db_moves]
            if ok and summary and summary["total_moves"] == 9 and wire_tuples == db_tuples:
                res.passed = True
                res.details = f"Non-participant {clients[2].username} queried gid={gid} matching DB 100%"
            else:
                res.details = f"ok={ok}, summary={summary}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F4-04
        res = TestCaseResult("T1-F4-04", "1", "GAME_LOG_MOVE fields match DB moves and logs/game_<gid>.log")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f404", 2)
            gid = self.play_quick_win(clients[0], clients[1])
            ok, _, moves, raw = clients[0].get_game_log(gid, timeout=5.0)
            db_moves = self.db.get_moves(gid)
            _, disk_moves = self.parse_disk_game_log(gid)
            wire_tuples = [(m["seq"], m["stone"], m["username"], m["row"], m["col"]) for m in moves]
            db_tuples = [(m[0], m[2], m[5], m[3], m[4]) for m in db_moves]
            if ok and len(wire_tuples) == 9 and wire_tuples == db_tuples == disk_moves:
                res.passed = True
                res.details = f"100% 3-way equality across wire GAME_LOG_MOVE, SQLite moves, and logs/game_{gid}.log"
            else:
                res.details = f"ok={ok}, wire={wire_tuples}, db={db_tuples}, disk={disk_moves}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T1-F4-05
        res = TestCaseResult("T1-F4-05", "1", "STATS_UPDATE pushed to both connected players + stats consistency")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t1f405", 2)
            gid = self.play_quick_win(clients[0], clients[1])
            su_x = clients[0].wait_for_stats_update(timeout=1.5)
            su_o = clients[1].wait_for_stats_update(timeout=1.5)
            ux = self.db.get_user(clients[0].username)
            uo = self.db.get_user(clients[1].username)
            # Always verify updated stats via GET_LEADERBOARD and re-LOGIN (and validate STATS_UPDATE strictly if pushed)
            ok_lb, _, rows, _ = clients[0].get_leaderboard(limit=500, offset=0)
            by_name = {r["username"]: r for r in rows}
            clients[0].close()
            c_relogin = self.make_client("T1F405_re")
            ok_re, re_resp = c_relogin.login(clients[0].username, "Pass123!")
            c_relogin.close()

            su_ok = True
            if su_x is not None and ux:
                su_ok = su_ok and (su_x == (ux[0], ux[4], ux[5], ux[6], ux[7]))
            if su_o is not None and uo:
                su_ok = su_ok and (su_o == (uo[0], uo[4], uo[5], uo[6], uo[7]))
            rx_lb = by_name.get(clients[0].username)
            ro_lb = by_name.get(clients[1].username)
            if (
                su_ok and ok_lb and ok_re and len(re_resp) >= 7
                and re_resp[3:7] == ["3", "1", "0", "0"]
                and rx_lb and (rx_lb["points"], rx_lb["wins"], rx_lb["draws"], rx_lb["losses"]) == (3, 1, 0, 0)
                and ro_lb and (ro_lb["points"], ro_lb["wins"], ro_lb["draws"], ro_lb["losses"]) == (0, 0, 0, 1)
            ):
                res.passed = True
                res.details = f"Stats verified (STATS_UPDATE X={su_x}, O={su_o}; re-LOGIN & leaderboard match SQLite)"
            else:
                res.details = f"su_x={su_x}, su_o={su_o}, ok_lb={ok_lb}, re_resp={re_resp}, rx_lb={rx_lb}, ro_lb={ro_lb}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # --- Feature Group 5: Client Interactive Menu Flow (caro_client) ---
        # T1-F5-01
        res = TestCaseResult("T1-F5-01", "1", "Interactive caro_client register + login + online list")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        try:
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            p = cli.mark()
            cli.send_line("register t1f501_u Pass123!")
            ok_reg, _ = cli.wait_for_regex(r"(registr|registered|success|ok|t1f501_u)", timeout=3.0, from_pos=p)
            p = cli.mark()
            cli.send_line("login t1f501_u Pass123!")
            ok_log, _ = cli.wait_for_regex(r"(login successful|logged in|@lobby)", timeout=3.0, from_pos=p)
            p = cli.mark()
            cli.send_line("online")
            ok_onl, _ = cli.wait_for_regex(r"t1f501_u", timeout=3.0, from_pos=p)
            cli.send_line("quit")
            rc = cli.wait_exit(timeout=3.0)
            if ok_reg and ok_log and ok_onl and rc == 0:
                res.passed = True
                res.details = "caro_client registered, logged in, listed t1f501_u online, and exited 0"
            else:
                res.details = f"ok_reg={ok_reg}, ok_log={ok_log}, ok_onl={ok_onl}, rc={rc}, out={cli.get_output()[-400:]}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
        self.record(res, t0)

        # T1-F5-02
        res = TestCaseResult("T1-F5-02", "1", "Interactive caro_client challenge + accept without invite_id")
        t0 = time.time()
        cli_a = CaroCLIDriver(self.client_bin, self.host, self.port)
        cli_b = CaroCLIDriver(self.client_bin, self.host, self.port)
        try:
            cli_a.start()
            cli_b.start()
            cli_a.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli_b.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            for drv, u in ((cli_a, "t1f502_a"), (cli_b, "t1f502_b")):
                drv.send_line(f"register {u} Pass123!")
                drv.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
                drv.send_line(f"login {u} Pass123!")
                drv.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            p_b = cli_b.mark()
            cli_a.send_line("challenge t1f502_b")
            ok_inv, _ = cli_b.wait_for_regex(r"CHALLENGE.*t1f502_a", timeout=3.0, from_pos=p_b)
            p_a = cli_a.mark()
            p_b2 = cli_b.mark()
            cli_b.send_line("accept")
            ok_sa, ma = cli_a.wait_for_regex(r"(?:MATCH STARTED|Match\s*#)(\d+)?", timeout=4.0, from_pos=p_a)
            ok_sb, mb = cli_b.wait_for_regex(r"(?:MATCH STARTED|Match\s*#)(\d+)?", timeout=4.0, from_pos=p_b2)
            # Extract match id from buffer
            m_a = re.search(r"Match\s*#?(\d+)", cli_a.get_output(p_a), re.IGNORECASE)
            m_b = re.search(r"Match\s*#?(\d+)", cli_b.get_output(p_b2), re.IGNORECASE)
            cli_a.send_line("resign")
            cli_a.wait_for_regex(r"(game over|you lost|resign|@lobby)", timeout=4.0)
            cli_a.send_line("quit")
            cli_b.send_line("quit")
            cli_a.wait_exit(timeout=2.0)
            cli_b.wait_exit(timeout=2.0)
            if ok_inv and ok_sa and ok_sb and m_a and m_b and m_a.group(1) == m_b.group(1):
                res.passed = True
                res.details = f"Both caro_client instances started Match #{m_a.group(1)} and rendered board"
            else:
                res.details = f"inv={ok_inv}, sa={ok_sa}, sb={ok_sb}, m_a={m_a}, m_b={m_b}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli_a.terminate()
            cli_b.terminate()
        self.record(res, t0)

        # T1-F5-03
        res = TestCaseResult("T1-F5-03", "1", "Interactive caro_client move entry without manual seq (numeric & Gomoku)")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T1F503_peer")
        try:
            peer.register("t1f503_peer", "Pass123!")
            peer.login("t1f503_peer", "Pass123!")
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t1f503_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t1f503_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            cli.send_line("challenge t1f503_peer")
            req = peer.wait_for_challenge_req(timeout=3.0)
            assert req
            peer.respond_challenge(req[0], accept=True)
            gs = peer.wait_for_game_start(timeout=4.0)
            assert gs
            gid = gs[0]
            cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)

            p = cli.mark()
            cli.send_line("move 7 7")
            b1 = peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
            assert b1 == ["MOVE_BROADCAST", str(gid), "1", "7", "7"]
            ok_brd1, _ = cli.wait_for_regex(r"\[X\]", timeout=3.0, from_pos=p)
            assert peer.send_move(gid, 2, 7, 8)[0]
            cli.wait_for_regex(r"TURN\s*#3", timeout=3.0)
            p2 = cli.mark()
            # Gomoku coordinate H9 -> row=8, col=7
            cli.send_line("H9")
            b3 = peer.wait_for_move_broadcast(gid, seq=3, timeout=3.0)
            assert b3 == ["MOVE_BROADCAST", str(gid), "3", "8", "7"]
            ok_brd2, _ = cli.wait_for_regex(r"\[O\]", timeout=3.0, from_pos=p2)
            cli.send_line("resign")
            peer.wait_for_game_over(gid, timeout=4.0)
            cli.send_line("quit")
            cli.wait_exit(timeout=2.0)
            if ok_brd1 and ok_brd2:
                res.passed = True
                res.details = "caro_client auto-tracked seq=1 (7,7) and seq=3 (H9 -> 8,7) with no manual seq"
            else:
                res.details = f"ok_brd1={ok_brd1}, ok_brd2={ok_brd2}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T1-F5-04
        res = TestCaseResult("T1-F5-04", "1", "Interactive caro_client resign + end-of-game log & stats display")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T1F504_peer")
        try:
            peer.register("t1f504_peer", "Pass123!")
            peer.login("t1f504_peer", "Pass123!")
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t1f504_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t1f504_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            cli.send_line("challenge t1f504_peer")
            req = peer.wait_for_challenge_req(timeout=3.0)
            assert req
            peer.respond_challenge(req[0], accept=True)
            gs = peer.wait_for_game_start(timeout=4.0)
            assert gs
            gid = gs[0]
            cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)
            cli.send_line("move 7 7")
            peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
            p = cli.mark()
            cli.send_line("resign")
            go = peer.wait_for_game_over(gid, timeout=4.0)
            ok_go, _ = cli.wait_for_regex(r"(you lost|game\s*over|resign)", timeout=4.0, from_pos=p)
            ok_log, _ = cli.wait_for_regex(r"(game log|match log|\(7,\s*7\)|7,\s*7|t1f504_cli)", timeout=4.0, from_pos=p)
            ok_lob, _ = cli.wait_for_regex(r"@lobby", timeout=4.0, from_pos=p)
            cli.send_line("quit")
            rc = cli.wait_exit(timeout=2.0)
            if go and ok_go and ok_log and ok_lob and rc == 0:
                res.passed = True
                res.details = f"caro_client displayed resignation, end-of-game log for gid={gid}, and returned to @lobby"
            else:
                res.details = f"go={go}, ok_go={ok_go}, ok_log={ok_log}, ok_lob={ok_lob}, out={cli.get_output(p)[-500:]}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T1-F5-05
        res = TestCaseResult("T1-F5-05", "1", "Interactive caro_client rank & game log menu commands")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T1F505_peer")
        try:
            peer.register("t1f505_peer", "Pass123!")
            peer.login("t1f505_peer", "Pass123!")
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t1f505_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t1f505_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            cli.send_line("challenge t1f505_peer")
            req = peer.wait_for_challenge_req(timeout=3.0)
            assert req
            peer.respond_challenge(req[0], accept=True)
            gs = peer.wait_for_game_start(timeout=4.0)
            assert gs
            gid = gs[0]
            cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)
            cli.send_line("move 6 6")
            peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
            cli.send_line("resign")
            peer.wait_for_game_over(gid, timeout=4.0)
            cli.wait_for_regex(r"@lobby", timeout=4.0)

            p_rank = cli.mark()
            cli.send_line("rank 100")
            ok_rank, _ = cli.wait_for_regex(r"t1f505_peer", timeout=4.0, from_pos=p_rank)
            rank_out = cli.get_output(p_rank)
            peer_line_ok = any(("t1f505_peer" in ln and "3" in ln and "1" in ln) for ln in rank_out.splitlines())

            p_log = cli.mark()
            cli.send_line(f"log {gid}")
            ok_log_hdr, _ = cli.wait_for_regex(rf"(#?{gid}|t1f505_cli)", timeout=4.0, from_pos=p_log)
            ok_log_mv, _ = cli.wait_for_regex(r"(6\s*,\s*6|6\s+6|\(\s*6,\s*6\))", timeout=4.0, from_pos=p_log)
            cli.send_line("quit")
            rc = cli.wait_exit(timeout=2.0)
            if ok_rank and peer_line_ok and ok_log_hdr and ok_log_mv and rc == 0:
                res.passed = True
                res.details = f"caro_client rank and log {gid} commands rendered leaderboard & move history cleanly"
            else:
                res.details = f"ok_rank={ok_rank}, peer_line_ok={peer_line_ok}, ok_log_hdr={ok_log_hdr}, ok_log_mv={ok_log_mv}, out={cli.get_output(p_rank)[-600:]}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T1-F5-06
        res = TestCaseResult("T1-F5-06", "1", "Interactive caro_client help (rank/log, no manual seq) & board redraw")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T1F506_peer")
        try:
            assert peer.register("t1f506_peer", "Pass123!")[0]
            assert peer.login("t1f506_peer", "Pass123!")[0]
            cli.start()
            assert cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)[0]
            cli.send_line("register t1f506_cli Pass123!")
            assert cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)[0]
            cli.send_line("login t1f506_cli Pass123!")
            assert cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)[0]

            # Lobby help: rank, log, and no manual <seq>/[seq]
            p_hl = cli.mark()
            cli.send_line("help")
            assert cli.wait_for_regex(r"quit\s*/\s*exit", timeout=3.0, from_pos=p_hl)[0]
            assert cli.wait_for_regex(r"@lobby", timeout=3.0, from_pos=p_hl)[0]
            help_lobby = cli.get_output(p_hl)
            ok_hl_rank = bool(re.search(r"\brank\b", help_lobby, re.IGNORECASE))
            ok_hl_log = bool(re.search(r"\blog\b", help_lobby, re.IGNORECASE))
            ok_hl_noseq = not re.search(r"<seq>|\[seq\]", help_lobby, re.IGNORECASE)

            # Challenge, accept & play 2 opening moves
            cli.send_line("challenge t1f506_peer")
            req = peer.wait_for_challenge_req(timeout=3.0)
            assert req
            peer.respond_challenge(req[0], accept=True)
            gs = peer.wait_for_game_start(timeout=4.0)
            assert gs
            gid = gs[0]
            assert cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)[0]
            cli.send_line("move 7 7")
            b1 = peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
            assert b1 == ["MOVE_BROADCAST", str(gid), "1", "7", "7"]
            assert peer.send_move(gid, 2, 7, 8)[0]
            assert cli.wait_for_regex(r"TURN\s*#3", timeout=3.0)[0]

            # In-game help: 2-coord move, no manual <seq>, board/draw/accept_draw/decline_draw/resign
            p_hg = cli.mark()
            cli.send_line("help")
            assert cli.wait_for_regex(r"quit\s*/\s*exit", timeout=3.0, from_pos=p_hg)[0]
            assert cli.wait_for_regex(r"TURN\s*#3", timeout=3.0, from_pos=p_hg)[0]
            help_game = cli.get_output(p_hg)
            ok_hg_move = bool(re.search(r"move\s+(?:<row>\s+<col>|<x>\s+<y>)", help_game, re.IGNORECASE))
            ok_hg_noseq = not re.search(r"<seq>|\[seq\]", help_game, re.IGNORECASE)
            ok_hg_cmds = all(
                re.search(rf"\b{kw}\b", help_game, re.IGNORECASE)
                for kw in ("board", "draw", "accept_draw", "decline_draw", "resign")
            )

            # board redraw during active match
            p_brd = cli.mark()
            cli.send_line("board")
            assert cli.wait_for_regex(r"YOUR TURN", timeout=3.0, from_pos=p_brd)[0]
            assert cli.wait_for_regex(r"TURN\s*#3", timeout=3.0, from_pos=p_brd)[0]
            brd_out = cli.get_output(p_brd)
            ok_brd_hdr = bool(re.search(rf"MATCH\s*#{gid}\b", brd_out, re.IGNORECASE))
            ok_brd_cols = bool(re.search(r"00\s+01\s+02.*13\s+14", brd_out))
            ok_brd_rows = all(re.search(rf"^{r:02d}\s*\|", brd_out, re.MULTILINE) for r in range(15))
            ok_brd_stones = bool(re.search(r"^07\s*\|.*X.*\[O\]", brd_out, re.MULTILINE))

            cli.send_line("resign")
            assert peer.wait_for_game_over(gid, timeout=4.0)
            assert cli.wait_for_regex(r"@lobby", timeout=4.0)[0]
            cli.send_line("quit")
            rc = cli.wait_exit(timeout=2.0)

            if (
                ok_hl_rank and ok_hl_log and ok_hl_noseq
                and ok_hg_move and ok_hg_noseq and ok_hg_cmds
                and ok_brd_hdr and ok_brd_cols and ok_brd_rows and ok_brd_stones
                and rc == 0
            ):
                res.passed = True
                res.details = f"caro_client lobby/in-game help (rank/log, no manual seq) & 15x15 board redraw verified for gid={gid}"
            else:
                res.details = (
                    f"lobby=({ok_hl_rank},{ok_hl_log},{ok_hl_noseq}) "
                    f"game=({ok_hg_move},{ok_hg_noseq},{ok_hg_cmds}) "
                    f"board=({ok_brd_hdr},{ok_brd_cols},{ok_brd_rows},{ok_brd_stones}) rc={rc}"
                )
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T1-F5-07
        res = TestCaseResult("T1-F5-07", "1", "Interactive caro_client draw offer, decline_draw & accept_draw flow")
        t0 = time.time()
        cli_a = CaroCLIDriver(self.client_bin, self.host, self.port)
        cli_b = CaroCLIDriver(self.client_bin, self.host, self.port)
        try:
            cli_a.start()
            cli_b.start()
            assert cli_a.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)[0]
            assert cli_b.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)[0]
            for drv, u in ((cli_a, "t1f507_a"), (cli_b, "t1f507_b")):
                drv.send_line(f"register {u} Pass123!")
                assert drv.wait_for_regex(r"(registr|success|ok)", timeout=3.0)[0]
                drv.send_line(f"login {u} Pass123!")
                assert drv.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)[0]

            p_ch = cli_a.mark()
            p_b0 = cli_b.mark()
            cli_a.send_line("challenge t1f507_b")
            assert cli_b.wait_for_regex(r"INCOMING CHALLENGE", timeout=3.0, from_pos=p_b0)[0]
            cli_b.send_line("accept")
            assert cli_a.wait_for_regex(r"MATCH STARTED", timeout=4.0, from_pos=p_ch)[0]
            assert cli_b.wait_for_regex(r"MATCH STARTED", timeout=4.0, from_pos=p_b0)[0]
            m_gid = re.search(r"Match\s*#?(\d+)", cli_a.get_output(p_ch), re.IGNORECASE)
            assert m_gid, f"Could not extract Match ID from: {cli_a.get_output(p_ch)[-300:]}"
            gid = int(m_gid.group(1))

            assert cli_a.wait_for_regex(r"TURN\s*#1", timeout=4.0, from_pos=p_ch)[0]
            cli_a.send_line("move 7 7")
            assert cli_b.wait_for_regex(r"TURN\s*#2", timeout=4.0, from_pos=p_b0)[0]
            cli_b.send_line("move 7 8")
            assert cli_a.wait_for_regex(r"TURN\s*#3", timeout=4.0)[0]

            # Offer + Decline (draw -> decline_draw)
            p_a1 = cli_a.mark()
            p_b1 = cli_b.mark()
            cli_a.send_line("draw")
            assert cli_a.wait_for_regex(r"draw offer sent", timeout=3.0, from_pos=p_a1)[0]
            assert cli_b.wait_for_regex(r"DRAW OFFER", timeout=4.0, from_pos=p_b1)[0]
            p_a2 = cli_a.mark()
            p_b2 = cli_b.mark()
            cli_b.send_line("decline_draw")
            assert cli_b.wait_for_regex(r"declined draw offer|continuing match", timeout=3.0, from_pos=p_b2)[0]
            assert cli_a.wait_for_regex(r"declined your draw offer|match continues", timeout=4.0, from_pos=p_a2)[0]

            # Continued play post-decline
            cli_a.send_line("move 6 7")
            assert cli_b.wait_for_regex(r"TURN\s*#4", timeout=4.0, from_pos=p_b2)[0]
            cli_b.send_line("move 6 8")
            assert cli_a.wait_for_regex(r"TURN\s*#5", timeout=4.0, from_pos=p_a2)[0]

            # Second offer + Accept (offer_draw -> accept_draw)
            p_a3 = cli_a.mark()
            p_b3 = cli_b.mark()
            cli_a.send_line("offer_draw")
            assert cli_b.wait_for_regex(r"DRAW OFFER", timeout=4.0, from_pos=p_b3)[0]
            cli_b.send_line("accept_draw")
            assert cli_a.wait_for_regex(r"(match draw|ended in a draw)", timeout=5.0, from_pos=p_a3)[0]
            assert cli_a.wait_for_regex(r"@lobby", timeout=5.0, from_pos=p_a3)[0]
            assert cli_b.wait_for_regex(r"(match draw|ended in a draw)", timeout=5.0, from_pos=p_b3)[0]
            assert cli_b.wait_for_regex(r"@lobby", timeout=5.0, from_pos=p_b3)[0]

            grow = self.db.get_game(gid)
            mvs = self.db.get_moves(gid)
            ua = self.db.get_user("t1f507_a")
            ub = self.db.get_user("t1f507_b")
            cli_a.send_line("quit")
            cli_b.send_line("quit")
            rc_a = cli_a.wait_exit(timeout=2.0)
            rc_b = cli_b.wait_exit(timeout=2.0)
            if (
                grow and grow[3] == "FINISHED" and grow[4] == "DRAW"
                and grow[5] == "MUTUAL_AGREEMENT" and grow[6] is None
                and len(mvs) == 4
                and ua and ua[4:] == (1, 0, 1, 0)
                and ub and ub[4:] == (1, 0, 1, 0)
                and rc_a == 0 and rc_b == 0
            ):
                res.passed = True
                res.details = f"Interactive draw->decline_draw->play->offer_draw->accept_draw settled gid={gid} as DRAW (+1/+1)"
            else:
                res.details = f"grow={grow}, moves={len(mvs)}, ua={ua}, ub={ub}, rc=({rc_a},{rc_b})"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli_a.terminate()
            cli_b.terminate()
        self.record(res, t0)

    # =========================================================================
    # TIER 2: BOUNDARY & CORNER CASES (31 TESTS)
    # =========================================================================
    def run_tier2(self):
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.log(">>> EXECUTING TIER 2: BOUNDARY & CORNER CASES (31 TESTS)", COLOR_CYAN)
        self.logger.raw_log("=" * 90)

        # --- Feature Group 1 Boundaries ---
        # T2-F1-01
        res = TestCaseResult("T2-F1-01", "2", "ONLINE_LIST with 22 concurrent clients (no 13-user truncation)")
        t0 = time.time()
        clients: List[G4TestClient] = []
        try:
            clients = self.reg_and_login("t2f101", 22)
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
        self.record(res, t0)

        # T2-F1-02
        res = TestCaseResult("T2-F1-02", "2", "Duplicate username registration (COLLATE NOCASE) rejected (ERR 202)")
        t0 = time.time()
        c1 = self.make_client("T2F102_1")
        c2 = self.make_client("T2F102_2")
        try:
            ok1, _ = c1.register("t2f102_CaseUser", "Pass123!")
            ok2, resp2 = c2.register("t2f102_caseuser", "Pass123!")
            _, code, _ = G4TestClient.parse_err(resp2)
            cnt = self.db.count_users("t2f102_CaseUser")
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
        self.record(res, t0)

        # T2-F1-03
        res = TestCaseResult("T2-F1-03", "2", "Wrong password & 5-attempt brute-force lockout (ERR 201)")
        t0 = time.time()
        c = self.make_client("T2F103")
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
        self.record(res, t0)

        # T2-F1-04
        res = TestCaseResult("T2-F1-04", "2", "Duplicate active session login rejection (ERR 203)")
        t0 = time.time()
        c1 = self.make_client("T2F104_1")
        c2 = self.make_client("T2F104_2")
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
        self.record(res, t0)

        # T2-F1-05
        res = TestCaseResult("T2-F1-05", "2", "Oversized / zero-length / malformed frames on TCP wire + FD recovery")
        t0 = time.time()
        canary = None
        try:
            # Warm-up DB + record clean baseline
            w = self.make_client("T2F105_warm")
            w.register("t2f105_warm", "Pass123!")
            w.close()
            time.sleep(0.25)
            base_fds = get_open_fd_count(self.server_pid)

            canary = self.make_client("T2F105_canary")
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
                s = socket.create_connection((self.host, self.port), timeout=2.0)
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
            after_fds = get_open_fd_count(self.server_pid)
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
        self.record(res, t0)

        # T2-F1-06
        res = TestCaseResult("T2-F1-06", "2", "Malformed tokens & uint32 overflow in protocol commands (ERR 102/101)")
        t0 = time.time()
        c = self.make_client("T2F106")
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
        self.record(res, t0)

        # --- Feature Group 2 Boundaries ---
        # T2-F2-01
        res = TestCaseResult("T2-F2-01", "2", "Duplicate settlement / double RESIGN / post-game MOVE idempotency")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f201", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(7, 7)])
            pX.resign(gid)
            go1 = pX.wait_for_game_over(gid, timeout=4.0)
            go2 = pO.wait_for_game_over(gid, timeout=4.0)
            pX.drain_queue()
            pO.drain_queue()
            pX.resign(gid)
            err_resign = pX.wait_for_msg("ERR", timeout=2.0)
            ok_mv, mv_resp = pO.send_move(gid, 2, 0, 0, timeout=2.0)
            extra_go = pX.wait_for_game_over(gid, timeout=0.4) or pO.wait_for_game_over(gid, timeout=0.4)
            ux = self.db.get_user(pX.username)
            uo = self.db.get_user(pO.username)
            _, c_resign, _ = G4TestClient.parse_err(err_resign or [])
            _, c_mv, _ = G4TestClient.parse_err(mv_resp)
            if (
                go1 and go2 and not extra_go and not ok_mv
                and c_resign in (400, 404) and c_mv in (400, 404)
                and uo and uo[4:] == (3, 1, 0, 0)
                and ux and ux[4:] == (0, 0, 0, 1)
            ):
                res.passed = True
                res.details = f"Double RESIGN ({c_resign}) & post-game MOVE ({c_mv}) rejected; scores single-counted"
            else:
                res.details = f"err_resign={err_resign}, mv_resp={mv_resp}, extra_go={extra_go}, ux={ux}, uo={uo}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F2-02
        res = TestCaseResult("T2-F2-02", "2", "Coalesced double DRAW_RESP accept race idempotency")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f202", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
            pX.offer_draw(gid)
            assert pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=3.0)
            coalesced = G4TestClient.pack_frame(f"DRAW_RESP\t{gid}\t1") + G4TestClient.pack_frame(f"DRAW_RESP\t{gid}\t1")
            pO.send_raw_bytes(coalesced)
            go_x = pX.wait_for_game_over(gid, timeout=4.0)
            go_o = pO.wait_for_game_over(gid, timeout=4.0)
            err_dup = pO.wait_for_msg("ERR", timeout=1.5)
            extra_go = pX.wait_for_game_over(gid, timeout=0.4) or pO.wait_for_game_over(gid, timeout=0.4)
            ux = self.db.get_user(pX.username)
            uo = self.db.get_user(pO.username)
            _, c_dup, _ = G4TestClient.parse_err(err_dup or [])
            if (
                go_x and go_x[2] == "DRAW" and go_o == go_x and not extra_go
                and c_dup in (400, 404)
                and ux and ux[4:] == (1, 0, 1, 0)
                and uo and uo[4:] == (1, 0, 1, 0)
            ):
                res.passed = True
                res.details = "Coalesced double DRAW_RESP produced 1 GAME_OVER and +1/+1 draws only"
            else:
                res.details = f"go_x={go_x}, extra_go={extra_go}, err_dup={err_dup}, ux={ux}, uo={uo}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F2-03
        res = TestCaseResult("T2-F2-03", "2", "Out-of-turn, OOB, occupied-cell, wrong-seq, cross-game moves")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f203", 3)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            bystander = clients[2]
            # O moves first -> ERR 401
            ok1, r1 = pO.send_move(gid, 1, 7, 7)
            # X plays OOB (15,0) -> ERR 402/102
            ok2, r2 = pX.send_move(gid, 1, 15, 0)
            # X plays valid (7,7) seq=1
            ok_v1, _ = pX.send_move(gid, 1, 7, 7)
            assert ok_v1 and pO.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
            # O plays occupied (7,7) seq=2 -> ERR 402
            ok3, r3 = pO.send_move(gid, 2, 7, 7)
            # O plays wrong seq=99 -> ERR 403
            ok4, r4 = pO.send_move(gid, 99, 7, 8)
            # Bystander sends MOVE <gid> -> ERR 400
            ok5, r5 = bystander.send_move(gid, 2, 7, 8)
            db_mid = self.db.get_moves(gid)
            # Legal seq=2 by O still works
            ok_v2, _ = pO.send_move(gid, 2, 7, 8)
            c_list = [G4TestClient.parse_err(x)[1] for x in (r1, r2, r3, r4, r5)]
            if (
                not any((ok1, ok2, ok3, ok4, ok5))
                and c_list[0] == 401 and c_list[1] in (402, 102) and c_list[2] == 402
                and c_list[3] == 403 and c_list[4] == 400
                and len(db_mid) == 1 and ok_v2
            ):
                res.passed = True
                res.details = f"All 5 invalid moves rejected {c_list}; board/seq stayed intact for legal seq=2"
            else:
                res.details = f"c_list={c_list}, len(db_mid)={len(db_mid)}, ok_v2={ok_v2}"
            pX.resign(gid)
            pX.wait_for_game_over(gid, timeout=4.0)
            pO.wait_for_game_over(gid, timeout=4.0)
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F2-04
        res = TestCaseResult("T2-F2-04", "2", "Overline (>=6 stones) & all 4 win directions")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f204", 2)
            # 1) Vertical, 2) Main diagonal, 3) Anti-diagonal, 4) Horizontal 6-stone overline (bridge 2 + 3 at col 7)
            patterns = [
                ("vertical", [(2, 3), (2, 10), (3, 3), (3, 10), (4, 3), (4, 10), (5, 3), (5, 10), (6, 3)]),
                ("diag_main", [(1, 1), (0, 10), (2, 2), (0, 11), (3, 3), (0, 12), (4, 4), (0, 13), (5, 5)]),
                ("diag_anti", [(8, 2), (0, 10), (7, 3), (0, 11), (6, 4), (0, 12), (5, 5), (0, 13), (4, 6)]),
                ("overline_6", [(7, 5), (0, 0), (7, 6), (0, 1), (7, 8), (0, 2), (7, 9), (0, 3), (7, 10), (1, 4), (7, 7)]),
            ]
            all_ok = True
            for name, mvs in patterns:
                gid, pX, pO = self.start_match(clients[0], clients[1])
                self.play_moves(gid, pX, pO, mvs)
                go_x = pX.wait_for_game_over(gid, timeout=4.0)
                go_o = pO.wait_for_game_over(gid, timeout=4.0)
                grow = self.db.get_game(gid)
                if not (go_x == ["GAME_OVER", str(gid), "WIN", pX.username, "FIVE_IN_A_ROW"] and go_o == go_x and grow and grow[3] == "FINISHED"):
                    all_ok = False
                    res.details = f"Failed direction {name}: go_x={go_x}, grow={grow}"
                    break
            if all_ok:
                ux = self.db.get_user(clients[0].username)
                uo = self.db.get_user(clients[1].username)
                if ux and uo and ux[4:] == (12, 4, 0, 0) and uo[4:] == (0, 0, 0, 4):
                    res.passed = True
                    res.details = "Vertical, main-diag, anti-diag, and 6-stone overline all won (+12 pts / 4W)"
                else:
                    res.details = f"Unexpected cumulative stats ux={ux}, uo={uo}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F2-05
        res = TestCaseResult("T2-F2-05", "2", "Disconnect during GAME_PENDING_CREATE or pending_move")
        t0 = time.time()
        clients = []
        lock = ExternalWriteLock(self.db_path)
        try:
            clients = self.reg_and_login("t2f205", 3)
            u1, u2, u3 = clients
            # Part A: Disconnect during GAME_PENDING_CREATE
            assert u1.challenge(u2.username)[0]
            req = u2.wait_for_challenge_req(timeout=3.0)
            assert req
            lock.acquire()
            try:
                u2.respond_challenge(req[0], accept=True)
                time.sleep(0.15)
                u1.abrupt_close()
                time.sleep(1.2)
            finally:
                lock.release()
            # Drain u2 notifications and verify u2 can immediately play u3
            time.sleep(0.3)
            u2.drain_queue()
            gid_new, pX, pO = self.start_match(u2, u3)
            pX.resign(gid_new)
            assert pX.wait_for_game_over(gid_new, timeout=4.0)
            assert pO.wait_for_game_over(gid_new, timeout=4.0)
            res.passed = True
            res.details = f"Pending-create disconnect handled cleanly; surviving {u2.username} played new gid={gid_new}"
        except Exception as e:
            lock.release()
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F2-06
        res = TestCaseResult("T2-F2-06", "2", "Disconnect during STATE_GAME_OVER_PENDING_COMMIT")
        t0 = time.time()
        clients = []
        lock = ExternalWriteLock(self.db_path)
        try:
            clients = self.reg_and_login("t2f206", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
            lock.acquire()
            try:
                pX.resign(gid)
                time.sleep(0.15)
                pX.abrupt_close()
                time.sleep(1.2)
            finally:
                lock.release()
            go_o = pO.wait_for_game_over(gid, timeout=5.0)
            ok_log, s_o, _, _ = pO.collect_game_log(0, gid, timeout=5.0)
            grow = self.db.get_game(gid)
            uo = self.db.get_user(pO.username)
            ok_ol, _, states, _ = pO.get_online(timeout=3.0)
            if (
                go_o and go_o[2] in ("RESIGN", "DISCONNECT") and go_o[3] == pO.username
                and ok_log and s_o and s_o["status"] == "FINISHED"
                and grow and grow[3] == "FINISHED" and grow[6] == pO.user_id
                and uo and uo[4:] == (3, 1, 0, 0)
                and ok_ol and states.get(pO.username) == "LOBBY"
            ):
                res.passed = True
                res.details = f"Survivor {pO.username} received GAME_OVER + pushed log + LOBBY despite quitter disconnect during pending settle"
            else:
                res.details = f"go_o={go_o}, ok_log={ok_log}, grow={grow}, uo={uo}, states={states}"
        except Exception as e:
            lock.release()
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F2-07
        res = TestCaseResult("T2-F2-07", "2", "Non-BUSY DB error (SQLITE_READONLY via chmod 444) returns ERR 501 without false confirmation")
        t0 = time.time()
        ro_dir = tempfile.mkdtemp(prefix="caro_g4_ro_")
        ro_db = os.path.join(ro_dir, "ro.db")
        proc = None
        clients = []
        try:
            os.chmod(ro_dir, 0o755)
            # Seed phase: create 2 users and 1 completed match, then stop server cleanly
            proc = self.start_isolated_server(self.crash_port, ro_db, clean_db=True, log_suffix="t2f207")
            a = self.make_client("T2F207_a", port=self.crash_port)
            b = self.make_client("T2F207_b", port=self.crash_port)
            clients.extend([a, b])
            assert a.register("t2f207_a", "Pass123!")[0]
            assert a.login("t2f207_a", "Pass123!")[0]
            assert b.register("t2f207_b", "Pass123!")[0]
            assert b.login("t2f207_b", "Pass123!")[0]
            gid_seed = self.play_quick_win(a, b)
            for cl in clients:
                cl.close()
            clients = []
            self.stop_isolated_server(proc, sigkill=False)
            proc = None

            # Inject SQLITE_READONLY by setting 0444 on cleanly-closed DB files
            for ext in ("", "-wal", "-shm"):
                p = ro_db + ext
                if os.path.exists(p):
                    os.chmod(p, 0o444)

            # Restart isolated server against read-only DB
            proc = self.start_isolated_server(self.crash_port, ro_db, clean_db=False, log_suffix="t2f207")
            a = self.make_client("T2F207_a2", port=self.crash_port)
            b = self.make_client("T2F207_b2", port=self.crash_port)
            clients.extend([a, b])

            ok_la, resp_la = a.login("t2f207_a", "Pass123!")
            ok_lb_login, resp_lb_login = b.login("t2f207_b", "Pass123!")
            assert ok_la and len(resp_la) >= 7 and resp_la[3:7] == ["3", "1", "0", "0"], f"Unexpected a login: {resp_la}"
            assert ok_lb_login and len(resp_lb_login) >= 7 and resp_lb_login[3:7] == ["0", "0", "0", "1"], f"Unexpected b login: {resp_lb_login}"

            ok_lb, _, rows_lb, _ = a.get_leaderboard(limit=10, offset=0, timeout=3.0)
            assert ok_lb and len(rows_lb) == 2, f"Read-only leaderboard failed: ok={ok_lb}, rows={rows_lb}"
            ok_log, s_log, m_log, _ = a.get_game_log(gid_seed, timeout=4.0)
            assert ok_log and s_log and s_log["total_moves"] == 9 and len(m_log) == 9, f"Read-only game log failed: ok={ok_log}, s={s_log}"

            # REGISTER write must fail with ERR 501 and leave user count at 2
            c = self.make_client("T2F207_c", port=self.crash_port)
            clients.append(c)
            ok_reg, resp_reg = c.register("t2f207_new", "Pass123!", timeout=4.0)
            assert not ok_reg and G4TestClient.parse_err(resp_reg)[1] == 501, f"Expected ERR 501 on RO register, got ok={ok_reg}, resp={resp_reg}"
            ro_verifier = DBVerifier(ro_db)
            assert ro_verifier.count_users() == 2, f"Unexpected user count: {ro_verifier.count_users()}"

            # CREATE_GAME write must fail with ERR 501, no false GAME_START, LOBBY restored
            a.drain_queue()
            b.drain_queue()
            assert a.challenge(b.username)[0]
            req = b.wait_for_challenge_req(timeout=3.0)
            assert req
            b.respond_challenge(req[0], accept=True)
            err_a = None
            err_b = None
            err_deadline = time.time() + 4.0
            while time.time() < err_deadline and err_a is None and err_b is None:
                err_a = a.wait_for_msg("ERR", timeout=0.05)
                err_b = b.wait_for_msg("ERR", timeout=0.05)
            if err_a is not None and err_b is None:
                err_b = b.wait_for_msg("ERR", timeout=0.2)
            elif err_b is not None and err_a is None:
                err_a = a.wait_for_msg("ERR", timeout=0.2)
            code_a = G4TestClient.parse_err(err_a or [])[1]
            code_b = G4TestClient.parse_err(err_b or [])[1]
            assert code_a == 501 or code_b == 501, f"Expected ERR 501 on RO CREATE_GAME, got a={err_a}, b={err_b}"
            assert a.wait_for_game_start(timeout=0.5) is None, "False GAME_START on challenger under SQLITE_READONLY"
            assert b.wait_for_game_start(timeout=0.5) is None, "False GAME_START on target under SQLITE_READONLY"
            assert a.ping("ro_alive", timeout=2.0) == ["PONG", "ro_alive"]
            ok_ol, _, states, _ = a.get_online(timeout=3.0)
            assert ok_ol and states.get("t2f207_a") == "LOBBY" and states.get("t2f207_b") == "LOBBY", f"Unexpected states: {states}"

            conn_ro = sqlite3.connect(ro_db, timeout=5.0)
            try:
                games_cnt = conn_ro.execute("SELECT COUNT(*) FROM games").fetchone()[0]
            finally:
                conn_ro.close()
            assert games_cnt == 1, f"Expected games_cnt=1, got {games_cnt}"

            res.passed = True
            res.details = f"SQLITE_READONLY (chmod 0444) preserved reads (gid={gid_seed}) & returned ERR 501 on REGISTER/CREATE_GAME without false GAME_START"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
            self.stop_isolated_server(proc)
            for ext in ("", "-wal", "-shm"):
                p = ro_db + ext
                if os.path.exists(p):
                    try:
                        os.chmod(p, 0o644)
                    except OSError:
                        pass
            shutil.rmtree(ro_dir, ignore_errors=True)
        self.record(res, t0)

        # --- Feature Group 3 Boundaries ---
        # T2-F3-01
        res = TestCaseResult("T2-F3-01", "2", "Empty leaderboard (total=0) on fresh isolated DB")
        t0 = time.time()
        proc = None
        c = None
        try:
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=True, log_suffix="t2f301")
            c = self.make_client("T2F301", port=self.crash_port)
            ok, meta, rows, raw = c.get_leaderboard(limit=10, offset=0, timeout=3.0)
            if ok and meta == {"total": 0, "offset": 0, "count": 0} and rows == []:
                res.passed = True
                res.details = "Empty fresh DB returned LEADERBOARD_HDR(total=0,offset=0,count=0) + LEADERBOARD_END(0)"
            else:
                _, code, _ = G4TestClient.parse_err(raw)
                if not ok and code == 200:
                    # If auth-gated, check single 0-game user after registering
                    assert c.register("t2f301_u", "Pass123!")[0]
                    assert c.login("t2f301_u", "Pass123!")[0]
                    ok2, meta2, rows2, _ = c.get_leaderboard(limit=10, offset=0, timeout=3.0)
                    if ok2 and meta2["total"] == 1 and len(rows2) == 1 and rows2[0]["points"] == 0:
                        res.passed = True
                        res.details = "Auth-gated GET_LEADERBOARD returned ERR 200 for guest and 0-pt user after login"
                    else:
                        res.details = f"Auth-gated fallback failed: ok2={ok2}, meta2={meta2}, rows2={rows2}"
                else:
                    res.details = f"ok={ok}, meta={meta}, rows={rows}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            if c:
                c.close()
            self.stop_isolated_server(proc)
        self.record(res, t0)

        # T2-F3-02
        res = TestCaseResult("T2-F3-02", "2", "Leaderboard pagination with offset >= total")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f302", 2)
            total = self.db.count_users()
            ok1, m1, r1, raw1 = clients[0].get_leaderboard(limit=10, offset=total)
            ok2, m2, r2, raw2 = clients[0].get_leaderboard(limit=10, offset=total + 100)
            if (
                ok1 and ok2
                and m1["total"] == total and m1["offset"] == total and m1["count"] == 0 and r1 == []
                and m2["total"] == total and m2["offset"] == total + 100 and m2["count"] == 0 and r2 == []
            ):
                res.passed = True
                res.details = f"offset={total} and offset={total+100} cleanly returned count=0 and 0 rows"
            else:
                res.details = f"m1={m1} raw1={raw1}, m2={m2} raw2={raw2}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F3-03
        res = TestCaseResult("T2-F3-03", "2", "Leaderboard boundary limit=0 and huge limit=999999")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f303", 1)
            c = clients[0]
            c.clear_received_msgs()
            ok0, m0, r0, raw0 = c.get_leaderboard(limit=0, offset=0)
            _, code0, _ = G4TestClient.parse_err(raw0)
            lim0_ok = (ok0 and m0["count"] == 0 and r0 == []) or (not ok0 and code0 == 102)

            db_rows = self.db.get_leaderboard_all()
            ok_big, m_big, r_big, raw_big = c.get_leaderboard(limit=999999, offset=0, timeout=6.0)
            sizes = c.get_frame_sizes()
            wire_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in r_big]
            if (
                lim0_ok and ok_big and m_big["total"] == len(db_rows)
                and wire_tuples == db_rows[:len(wire_tuples)]
                and len(wire_tuples) == len(db_rows)
                and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes)
            ):
                res.passed = True
                res.details = f"limit=0 handled safely; limit=999999 streamed all {len(r_big)} rows within 4096B frames"
            else:
                res.details = f"lim0_ok={lim0_ok} raw0={raw0}; ok_big={ok_big} m_big={m_big} got={len(r_big)}/{len(db_rows)} raw_big={raw_big}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F3-04
        res = TestCaseResult("T2-F3-04", "2", "Leaderboard invalid/negative/missing parameters (ERR 102)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f304", 1)
            c = clients[0]
            errs = []
            for payload in ("GET_LEADERBOARD\t9101\t-1\t0", "GET_LEADERBOARD\t9102\t10\tabc", "GET_LEADERBOARD\t9103\tabc"):
                req_id = int(payload.split("\t")[1])
                c.send_raw(payload)
                resp = c.wait_for_msg("ERR", ref_id=req_id, timeout=2.0)
                errs.append(G4TestClient.parse_err(resp or [])[1])
            pong = c.ping("lb_err_alive", timeout=1.5)
            if all(code in (100, 102) for code in errs) and pong == ["PONG", "lb_err_alive"]:
                res.passed = True
                res.details = f"Invalid GET_LEADERBOARD params returned {errs} and kept socket alive"
            else:
                res.details = f"errs={errs}, pong={pong}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F3-05
        res = TestCaseResult("T2-F3-05", "2", "Leaderboard includes 0-point users and excludes INTERRUPTED points")
        t0 = time.time()
        proc = None
        clients = []
        try:
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=True, log_suffix="t2f305")
            clients = self.reg_and_login("t2f305", 3, port=self.crash_port)
            # clients[0] stays 0-game user; clients[1] & [2] start game and play 2 moves -> SIGKILL
            gid, pX, pO = self.start_match(clients[1], clients[2])
            self.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
            for cl in clients:
                cl.close()
            clients = []
            self.stop_isolated_server(proc, sigkill=True)
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=False, log_suffix="t2f305")

            q = self.make_client("T2F305_q", port=self.crash_port)
            clients = [q]
            assert q.login("t2f305_01", "Pass123!")[0]
            ok, meta, rows, raw = q.get_leaderboard(limit=10, offset=0)
            by_name = {r["username"]: r for r in rows}
            cdb = DBVerifier(self.crash_db)
            grow = cdb.get_game(gid)
            if (
                ok and meta["total"] == 3 and grow and grow[3] == "INTERRUPTED"
                and all(
                    by_name.get(f"t2f305_{i:02d}")
                    and (by_name[f"t2f305_{i:02d}"]["points"], by_name[f"t2f305_{i:02d}"]["wins"],
                         by_name[f"t2f305_{i:02d}"]["draws"], by_name[f"t2f305_{i:02d}"]["losses"]) == (0, 0, 0, 0)
                    for i in (1, 2, 3)
                )
            ):
                res.passed = True
                res.details = "0-game user and INTERRUPTED-game players all have (0,0,0,0) in leaderboard"
            else:
                res.details = f"ok={ok}, meta={meta}, rows={rows}, grow={grow}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
            self.stop_isolated_server(proc)
        self.record(res, t0)

        # T2-F3-06
        res = TestCaseResult("T2-F3-06", "2", "Leaderboard paging across >= 35 users (multi-frame stream > 4096B)")
        t0 = time.time()
        clients: List[G4TestClient] = []
        try:
            # Register 35 accounts (closing throwaway register sockets in batches to stay well below MAX_CLIENTS)
            for i in range(1, 36):
                c = self.make_client(f"T2F306_{i}")
                assert c.register(f"t2f306_lb_{i:02d}", "Pass123!")[0]
                c.close()
            qc = self.make_client("T2F306_q")
            clients = [qc]
            assert qc.login("t2f306_lb_01", "Pass123!")[0]
            db_rows = self.db.get_leaderboard_all()
            qc.clear_received_msgs()
            ok, meta, rows, raw = qc.get_leaderboard(limit=max(50, len(db_rows) + 10), offset=0, timeout=8.0)
            sizes = qc.get_frame_sizes()
            by_name = {r["username"]: r for r in rows}
            missing = [f"t2f306_lb_{i:02d}" for i in range(1, 36) if f"t2f306_lb_{i:02d}" not in by_name]
            ranks_seq = [r["rank"] for r in rows]
            if (
                ok and len(rows) >= 35 and meta["total"] == len(db_rows)
                and not missing and ranks_seq == list(range(1, len(rows) + 1))
                and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes)
            ):
                res.passed = True
                res.details = f"Streamed {len(rows)} rows (>35) in sequential ranks; all frames <= 4096B"
            else:
                res.details = f"ok={ok}, len={len(rows)}, missing={missing[:5]}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # --- Feature Group 4 Boundaries ---
        # T2-F4-01
        res = TestCaseResult("T2-F4-01", "2", "GET_GAME_LOG for non-existent game_id=999999 (ERR 404)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f401", 1)
            ok, _, _, raw = clients[0].get_game_log(999999, timeout=3.0)
            _, code, _ = G4TestClient.parse_err(raw)
            if not ok and code == 404:
                res.passed = True
                res.details = "Non-existent game_id=999999 returned ERR 404"
            else:
                res.details = f"ok={ok}, raw={raw}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F4-02
        res = TestCaseResult("T2-F4-02", "2", "GET_GAME_LOG for game_id=0, negative, or non-numeric")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f402", 1)
            c = clients[0]
            codes = []
            for req_id, bad_gid in ((9201, "0"), (9202, "-5"), (9203, "xyz")):
                c.send_raw(f"GET_GAME_LOG\t{req_id}\t{bad_gid}")
                resp = c.wait_for_msg("ERR", ref_id=req_id, timeout=2.0)
                codes.append(G4TestClient.parse_err(resp or [])[1])
            pong = c.ping("glog_bad_alive", timeout=1.5)
            if codes[0] in (102, 404) and codes[1] in (100, 102) and codes[2] in (100, 102) and pong == ["PONG", "glog_bad_alive"]:
                res.passed = True
                res.details = f"Invalid GET_GAME_LOG params returned {codes} without crash"
            else:
                res.details = f"codes={codes}, pong={pong}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F4-03
        res = TestCaseResult("T2-F4-03", "2", "0-move quick resign game log across wire, DB, and disk")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t2f403", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            pX.resign(gid)
            assert pX.wait_for_game_over(gid, timeout=4.0)
            assert pO.wait_for_game_over(gid, timeout=4.0)
            ok_px, sx, mx, _ = pX.collect_game_log(0, gid, timeout=4.0)
            ok_po, so, mo, _ = pO.collect_game_log(0, gid, timeout=4.0)
            ok_q, sq, mq, _ = pX.get_game_log(gid, timeout=4.0)
            db_moves = self.db.get_moves(gid)
            content, disk_moves = self.parse_disk_game_log(gid)
            if (
                ok_px and ok_po and ok_q and sx and so and sq
                and sx["total_moves"] == so["total_moves"] == sq["total_moves"] == 0
                and mx == [] and mo == [] and mq == [] and db_moves == [] and disk_moves == []
                and "Total Moves: 0" in content
            ):
                res.passed = True
                res.details = f"0-move resign gid={gid} verified empty move list on push, query, DB, and disk"
            else:
                res.details = f"ok=({ok_px},{ok_po},{ok_q}), sx={sx}, db={len(db_moves)}, disk={len(disk_moves)}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F4-04
        res = TestCaseResult("T2-F4-04", "2", "225-move full-board draw log (no 5-in-a-row)")
        t0 = time.time()
        clients = []
        try:
            moves = build_225_draw_moves()
            clients = self.reg_and_login("t2f404", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, moves, timeout=5.0)
            go_x = pX.wait_for_game_over(gid, timeout=6.0)
            go_o = pO.wait_for_game_over(gid, timeout=6.0)
            ok_x, sx, mx, _ = pX.collect_game_log(0, gid, timeout=10.0)
            ok_o, so, mo, _ = pO.collect_game_log(0, gid, timeout=10.0)
            db_moves = self.db.get_moves(gid)
            grow = self.db.get_game(gid)
            if (
                go_x == ["GAME_OVER", str(gid), "DRAW", "NONE", "BOARD_FULL"]
                and go_o == go_x and grow and grow[3] == "FINISHED" and grow[4] == "DRAW"
                and ok_x and ok_o and sx and so
                and sx["total_moves"] == 225 and so["total_moves"] == 225
                and [m["seq"] for m in mx] == list(range(1, 226))
                and [m["seq"] for m in mo] == list(range(1, 226))
                and len(db_moves) == 225
            ):
                res.passed = True
                res.details = f"225-move BOARD_FULL draw gid={gid} pushed & persisted all 225 moves in seq 1..225"
            else:
                res.details = f"go_x={go_x}, ok=({ok_x},{ok_o}), db_cnt={len(db_moves)}, sx={sx}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F4-05
        res = TestCaseResult("T2-F4-05", "2", "Long game log (>4096 serialized payload bytes across >= 100 moves)")
        t0 = time.time()
        clients = []
        try:
            moves = build_225_draw_moves()[:110]
            clients = self.reg_and_login("t2f405", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, moves, timeout=4.0)
            pX.resign(gid)
            assert pX.wait_for_game_over(gid, timeout=5.0)
            assert pO.wait_for_game_over(gid, timeout=5.0)
            pX.collect_game_log(0, gid, timeout=8.0)
            pX.clear_received_msgs()
            ok_q, sq, mq, _ = pX.get_game_log(gid, timeout=8.0)
            sizes = pX.get_frame_sizes()
            total_wire_bytes = sum(sizes)
            if (
                ok_q and sq and sq["total_moves"] == 110
                and [m["seq"] for m in mq] == list(range(1, 111))
                and total_wire_bytes > PROTO_MAX_PAYLOAD_SIZE
                and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes)
            ):
                res.passed = True
                res.details = f"110-move log streamed {total_wire_bytes}B across frames (all <= 4096B)"
            else:
                res.details = f"ok_q={ok_q}, sq={sq}, total_wire_bytes={total_wire_bytes}, max_frame={max(sizes) if sizes else 0}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T2-F4-06
        res = TestCaseResult("T2-F4-06", "2", "GET_GAME_LOG for ONGOING and post-crash INTERRUPTED game")
        t0 = time.time()
        proc = None
        clients = []
        try:
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=True, log_suffix="t2f406")
            clients = self.reg_and_login("t2f406", 2, port=self.crash_port)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(7, 7), (7, 8), (6, 7)])
            ok_on, s_on, m_on, raw_on = pX.get_game_log(gid, timeout=4.0)
            for cl in clients:
                cl.close()
            clients = []
            self.stop_isolated_server(proc, sigkill=True)
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=False, log_suffix="t2f406")
            q = self.make_client("T2F406_q", port=self.crash_port)
            clients = [q]
            assert q.login("t2f406_01", "Pass123!")[0]
            ok_int, s_int, m_int, raw_int = q.get_game_log(gid, timeout=4.0)
            if (
                ok_on and s_on and s_on["status"] == "ONGOING" and s_on["total_moves"] == 3 and len(m_on) == 3
                and ok_int and s_int and s_int["status"] == "INTERRUPTED"
                and s_int["reason"] == "SERVER_CRASH" and s_int["total_moves"] == 3 and len(m_int) == 3
            ):
                res.passed = True
                res.details = f"gid={gid} transitioned ONGOING (3 moves) -> INTERRUPTED/SERVER_CRASH (3 moves)"
            else:
                res.details = f"on=({ok_on},{s_on},{raw_on}), int=({ok_int},{s_int},{raw_int})"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
            self.stop_isolated_server(proc)
        self.record(res, t0)

        # --- Feature Group 5 Boundaries ---
        # T2-F5-01
        res = TestCaseResult("T2-F5-01", "2", "caro_client rejects invalid/OOB/non-numeric coords without corrupting seq")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T2F501_peer")
        try:
            assert peer.register("t2f501_peer", "Pass123!")[0]
            assert peer.login("t2f501_peer", "Pass123!")[0]
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t2f501_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t2f501_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            cli.send_line("challenge t2f501_peer")
            req = peer.wait_for_challenge_req(timeout=3.0)
            assert req
            peer.respond_challenge(req[0], accept=True)
            gs = peer.wait_for_game_start(timeout=4.0)
            assert gs
            gid = gs[0]
            cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)

            bad_ok = True
            for bad_cmd in ("move 15 0", "move -1 5", "move P1", "move A0", "move foo"):
                p = cli.mark()
                cli.send_line(bad_cmd)
                ok_err, _ = cli.wait_for_regex(r"(invalid|error|out of|range|format|usage)", timeout=2.0, from_pos=p)
                if not ok_err:
                    bad_ok = False
            cli.send_line("move 7 7")
            b1 = peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
            cli.send_line("resign")
            peer.wait_for_game_over(gid, timeout=4.0)
            cli.send_line("quit")
            cli.wait_exit(timeout=2.0)
            if bad_ok and b1 == ["MOVE_BROADCAST", str(gid), "1", "7", "7"]:
                res.passed = True
                res.details = "5 invalid CLI coords rejected locally; valid move 7 7 sent seq=1 intact"
            else:
                res.details = f"bad_ok={bad_ok}, b1={b1}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T2-F5-02
        res = TestCaseResult("T2-F5-02", "2", "caro_client rejects occupied cell and out-of-turn move")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T2F502_peer")
        try:
            assert peer.register("t2f502_peer", "Pass123!")[0]
            assert peer.login("t2f502_peer", "Pass123!")[0]
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t2f502_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t2f502_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            cli.send_line("challenge t2f502_peer")
            req = peer.wait_for_challenge_req(timeout=3.0)
            assert req
            peer.respond_challenge(req[0], accept=True)
            gs = peer.wait_for_game_start(timeout=4.0)
            assert gs
            gid = gs[0]
            cli.wait_for_regex(r"TURN\s*#1", timeout=4.0)
            cli.send_line("move 7 7")
            assert peer.wait_for_move_broadcast(gid, seq=1, timeout=3.0)
            cli.wait_for_regex(r"waiting\.\.\.", timeout=3.0)

            # Out-of-turn move while O's turn
            p_oot = cli.mark()
            cli.send_line("move 8 8")
            ok_oot, _ = cli.wait_for_regex(r"(not your turn|wait|turn)", timeout=2.5, from_pos=p_oot)

            assert peer.send_move(gid, 2, 7, 8)[0]
            cli.wait_for_regex(r"TURN\s*#3", timeout=3.0)

            # Occupied cell (7,7)
            p_occ = cli.mark()
            cli.send_line("move 7 7")
            ok_occ, _ = cli.wait_for_regex(r"(occupied|taken|invalid|error)", timeout=2.5, from_pos=p_occ)

            # Valid seq=3 still works
            cli.send_line("move 6 7")
            b3 = peer.wait_for_move_broadcast(gid, seq=3, timeout=3.0)
            cli.send_line("resign")
            peer.wait_for_game_over(gid, timeout=4.0)
            cli.send_line("quit")
            cli.wait_exit(timeout=2.0)
            if ok_oot and ok_occ and b3 == ["MOVE_BROADCAST", str(gid), "3", "6", "7"]:
                res.passed = True
                res.details = "Out-of-turn and occupied moves rejected without corrupting expected_seq=3"
            else:
                res.details = f"ok_oot={ok_oot}, ok_occ={ok_occ}, b3={b3}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T2-F5-03
        res = TestCaseResult("T2-F5-03", "2", "caro_client handles unknown commands & pre-login restricted commands")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        try:
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            p = cli.mark()
            for cmd in ("online", "challenge bob", "rank", "log 1", "foobar"):
                cli.send_line(cmd)
                time.sleep(0.08)
            ok_msg, _ = cli.wait_for_regex(r"(log in|login|unknown)", timeout=2.5, from_pos=p)
            cli.send_line("register t2f503_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t2f503_cli Pass123!")
            ok_log, _ = cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            cli.send_line("quit")
            rc = cli.wait_exit(timeout=2.0)
            if ok_msg and ok_log and rc == 0:
                res.passed = True
                res.details = "Pre-login/unknown commands safely rejected; subsequent login and quit succeeded"
            else:
                res.details = f"ok_msg={ok_msg}, ok_log={ok_log}, rc={rc}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
        self.record(res, t0)

        # T2-F5-04
        res = TestCaseResult("T2-F5-04", "2", "caro_client handles unsolicited CHALLENGE_REQ while idle at prompt")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T2F504_peer")
        try:
            assert peer.register("t2f504_peer", "Pass123!")[0]
            assert peer.login("t2f504_peer", "Pass123!")[0]
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t2f504_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t2f504_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)

            p = cli.mark()
            assert peer.challenge("t2f504_cli")[0]
            ok_push, _ = cli.wait_for_regex(r"(INCOMING CHALLENGE|t2f504_peer)", timeout=3.0, from_pos=p)
            cli.send_line("accept")
            gs = peer.wait_for_game_start(timeout=4.0)
            ok_match, _ = cli.wait_for_regex(r"(MATCH STARTED|Match\s*#)", timeout=4.0, from_pos=p)
            if gs:
                peer.resign(gs[0])
                peer.wait_for_game_over(gs[0], timeout=4.0)
            cli.send_line("quit")
            cli.wait_exit(timeout=2.0)
            if ok_push and gs and ok_match:
                res.passed = True
                res.details = f"poll() surfaced unsolicited CHALLENGE_REQ immediately; accept started gid={gs[0]}"
            else:
                res.details = f"ok_push={ok_push}, gs={gs}, ok_match={ok_match}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T2-F5-05
        res = TestCaseResult("T2-F5-05", "2", "caro_client handles log <invalid_id> and rank -1 cleanly")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        try:
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t2f505_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t2f505_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)

            p1 = cli.mark()
            cli.send_line("log abc")
            ok1, _ = cli.wait_for_regex(r"(invalid|usage|error|not found|404|102)", timeout=3.0, from_pos=p1)
            p2 = cli.mark()
            cli.send_line("log 999999")
            ok2, _ = cli.wait_for_regex(r"(not found|error|404|failed)", timeout=3.0, from_pos=p2)
            p3 = cli.mark()
            cli.send_line("rank -1")
            ok3, _ = cli.wait_for_regex(r"(invalid|usage|error|102|@lobby|rank)", timeout=3.0, from_pos=p3)
            p4 = cli.mark()
            cli.send_line("online")
            ok4, _ = cli.wait_for_regex(r"t2f505_cli", timeout=3.0, from_pos=p4)
            cli.send_line("quit")
            rc = cli.wait_exit(timeout=2.0)
            if ok1 and ok2 and ok3 and ok4 and rc == 0:
                res.passed = True
                res.details = "Invalid log/rank inputs returned clean errors and preserved lobby state"
            else:
                res.details = f"ok=({ok1},{ok2},{ok3},{ok4}), rc={rc}, tail={cli.get_output()[-400:]}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
        self.record(res, t0)

        # T2-F5-06
        res = TestCaseResult("T2-F5-06", "2", "caro_client clean exit on stdin EOF (0) and server disconnect (1)")
        t0 = time.time()
        cli_eof = CaroCLIDriver(self.client_bin, self.host, self.port)
        cli_kill = None
        proc = None
        try:
            # Part (a): stdin EOF -> exit 0
            cli_eof.start()
            cli_eof.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli_eof.close_stdin()
            rc_eof = cli_eof.wait_exit(timeout=3.0)

            # Part (b): isolated server killed -> non-zero exit (1)
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=True, log_suffix="t2f506")
            cli_kill = CaroCLIDriver(self.client_bin, self.host, self.crash_port)
            cli_kill.start()
            cli_kill.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            self.stop_isolated_server(proc, sigkill=True)
            proc = None
            rc_kill = cli_kill.wait_exit(timeout=3.0)
            ok_lost, _ = cli_kill.wait_for_regex(r"(connection lost|disconnected|closed)", timeout=1.0)
            if rc_eof == 0 and rc_kill is not None and rc_kill != 0 and ok_lost:
                res.passed = True
                res.details = f"stdin EOF exited {rc_eof}; server kill printed connection lost and exited {rc_kill}"
            else:
                res.details = f"rc_eof={rc_eof}, rc_kill={rc_kill}, ok_lost={ok_lost}, out={cli_kill.get_output()}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli_eof.terminate()
            if cli_kill:
                cli_kill.terminate()
            self.stop_isolated_server(proc)
        self.record(res, t0)

    # =========================================================================
    # TIER 3: CROSS-FEATURE COMBINATIONS (16 PAIRWISE TESTS)
    # =========================================================================
    def run_tier3(self):
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.log(">>> EXECUTING TIER 3: CROSS-FEATURE COMBINATIONS (16 TESTS)", COLOR_CYAN)
        self.logger.raw_log("=" * 90)

        # T3-01
        res = TestCaseResult("T3-01", "3", "Concurrent matches + leaderboard + immediate rematch + ONLINE_LIST")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t3_01", 4)
            a, b, c, d = clients
            g1, x1, o1 = self.start_match(a, b)
            g2, x2, o2 = self.start_match(c, d)
            ok_in, _, st_in, _ = a.get_online()
            assert ok_in and st_in.get(a.username) == "IN_GAME" and st_in.get(c.username) == "IN_GAME"

            # Interleave moves; M1 A wins, M2 C draws D
            self.play_moves(g1, x1, o1, [(7, 0), (0, 0), (7, 1), (0, 1), (7, 2), (0, 2), (7, 3), (0, 3)])
            self.play_moves(g2, x2, o2, [(5, 5), (5, 6)])
            assert x1.send_move(g1, 9, 7, 4)[0]
            assert x1.wait_for_game_over(g1, timeout=4.0)
            assert o1.wait_for_game_over(g1, timeout=4.0)
            x1.collect_game_log(0, g1, timeout=4.0)
            o1.collect_game_log(0, g1, timeout=4.0)

            x2.offer_draw(g2)
            assert o2.wait_for_msg("OFFER_DRAW", ref_id=g2, timeout=3.0)
            o2.respond_draw(g2, accept=True)
            assert x2.wait_for_game_over(g2, timeout=4.0)
            assert o2.wait_for_game_over(g2, timeout=4.0)
            x2.collect_game_log(0, g2, timeout=4.0)
            o2.collect_game_log(0, g2, timeout=4.0)

            # Check zero cross-match leakage
            m1_leak = [m for m in a.get_received_msgs() + b.get_received_msgs() if f"\t{g2}\t" in m]
            m2_leak = [m for m in c.get_received_msgs() + d.get_received_msgs() if f"\t{g1}\t" in m]
            ok_lob, _, st_lob, _ = a.get_online()
            ok_lb1, _, rows1, _ = a.get_leaderboard(limit=500, offset=0)
            by1 = {r["username"]: r for r in rows1}

            # Immediate rematch: A vs C (C wins), B vs D (B wins)
            g3 = self.play_quick_win(c, a)
            g4 = self.play_quick_win(b, d)
            ok_lb2, _, rows2, _ = a.get_leaderboard(limit=500, offset=0)
            by2 = {r["username"]: r for r in rows2}
            if (
                not m1_leak and not m2_leak and ok_lob and ok_lb1 and ok_lb2
                and st_lob.get(a.username) == "LOBBY" and st_lob.get(c.username) == "LOBBY"
                and by1[a.username]["points"] == 3 and by1[c.username]["points"] == 1
                and by2[c.username]["points"] == 4 and by2[a.username]["points"] == 3
                and by2[b.username]["points"] == 3 and by2[d.username]["points"] == 1
            ):
                res.passed = True
                res.details = f"2 concurrent matches + rematch ({g1},{g2}->{g3},{g4}) zero leakage, leaderboard accurate"
            else:
                res.details = f"m1_leak={m1_leak}, m2_leak={m2_leak}, by1={by1.get(a.username)}, by2={by2.get(c.username)}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-02
        res = TestCaseResult("T3-02", "3", "SIGKILL crash recovery + FINISHED survival + GET_LEADERBOARD + GET_GAME_LOG")
        t0 = time.time()
        proc = None
        clients = []
        try:
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=True, log_suffix="t3_02")
            clients = self.reg_and_login("t3_02", 4, port=self.crash_port)
            a, b, c, d = clients
            g1 = self.play_quick_win(a, b)
            a.collect_game_log(0, g1, timeout=4.0)
            b.collect_game_log(0, g1, timeout=4.0)
            g2, pX2, pO2 = self.start_match(c, d)
            self.play_moves(g2, pX2, pO2, [(7, 7), (7, 8), (6, 7), (6, 8)])
            for cl in clients:
                cl.close()
            clients = []
            self.stop_isolated_server(proc, sigkill=True)
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=False, log_suffix="t3_02")

            q = self.make_client("T3_02_q", port=self.crash_port)
            clients = [q]
            assert q.login(a.username, "Pass123!")[0]
            ok_lb, _, rows, _ = q.get_leaderboard(limit=10, offset=0)
            by_name = {r["username"]: r for r in rows}
            ok_g1, s1, m1, _ = q.get_game_log(g1, timeout=4.0)
            ok_g2, s2, m2, _ = q.get_game_log(g2, timeout=4.0)
            if (
                ok_lb and ok_g1 and ok_g2 and s1 and s2
                and by_name[a.username]["points"] == 3 and by_name[b.username]["losses"] == 1
                and by_name[c.username]["points"] == 0 and by_name[d.username]["points"] == 0
                and s1["status"] == "FINISHED" and s1["total_moves"] == 9 and len(m1) == 9
                and s2["status"] == "INTERRUPTED" and s2["reason"] == "SERVER_CRASH" and s2["total_moves"] == 4 and len(m2) == 4
            ):
                res.passed = True
                res.details = f"Post-SIGKILL: g1 FINISHED (9 moves, A=3pts) survived; g2 INTERRUPTED (4 moves, 0pts)"
            else:
                res.details = f"ok=({ok_lb},{ok_g1},{ok_g2}), s1={s1}, s2={s2}, by_name={by_name}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
            self.stop_isolated_server(proc)
        self.record(res, t0)

        # T3-03
        res = TestCaseResult("T3-03", "3", "SQLITE_BUSY injection during MOVE + board/turn integrity + retry")
        t0 = time.time()
        clients = []
        lock = ExternalWriteLock(self.db_path)
        try:
            clients = self.reg_and_login("t3_03", 3)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            observer = clients[2]
            lock.acquire()
            try:
                ok_mv, mv_resp = None, None
                pX.send_raw(f"MOVE\t{gid}\t1\t7\t7")
                time.sleep(0.5)
                # Separate non-DB PING must stay responsive while worker waits on busy_timeout
                pong = observer.ping("busy_move_hb", timeout=1.5)
                mv_resp = pX.wait_for_cmd_or_err("MOVE_ACK", req_id=gid, timeout=10.0)
                bcast_during = pO.wait_for_move_broadcast(gid, seq=1, timeout=0.3)
            finally:
                lock.release()

            db_during = self.db.get_moves(gid)
            _, code, _ = G4TestClient.parse_err(mv_resp or [])
            # Retry exact same MOVE seq=1 (7,7) after lock release
            ok_retry, retry_resp = pX.send_move(gid, 1, 7, 7, timeout=4.0)
            bcast_retry = pO.wait_for_move_broadcast(gid, seq=1, timeout=4.0)
            db_after = self.db.get_moves(gid)
            pX.resign(gid)
            assert pX.wait_for_game_over(gid, timeout=4.0)
            assert pO.wait_for_game_over(gid, timeout=4.0)
            if (
                pong == ["PONG", "busy_move_hb"]
                and code == 501 and not bcast_during and len(db_during) == 0
                and ok_retry and bcast_retry and len(db_after) == 1
            ):
                res.passed = True
                res.details = "BUSY move returned ERR 501 without board/turn/seq corruption; PING stayed fast; retry seq=1 succeeded"
            else:
                res.details = f"pong={pong}, mv_resp={mv_resp}, bcast_during={bcast_during}, db_during={len(db_during)}, ok_retry={ok_retry}"
        except Exception as e:
            lock.release()
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-04
        res = TestCaseResult("T3-04", "3", "SQLITE_BUSY injection during CREATE_GAME + invite unlock + retry")
        t0 = time.time()
        clients = []
        lock = ExternalWriteLock(self.db_path)
        try:
            clients = self.reg_and_login("t3_04", 3)
            a, b, obs = clients
            assert a.challenge(b.username)[0]
            req = b.wait_for_challenge_req(timeout=3.0)
            assert req
            lock.acquire()
            try:
                b.respond_challenge(req[0], accept=True)
                time.sleep(0.5)
                pong = obs.ping("busy_create_hb", timeout=1.5)
                err_a = None
                err_b = None
                err_deadline = time.time() + 10.0
                while time.time() < err_deadline and err_a is None and err_b is None:
                    err_a = a.wait_for_msg("ERR", timeout=0.05)
                    err_b = b.wait_for_msg("ERR", timeout=0.05)
                if err_a is not None and err_b is None:
                    err_b = b.wait_for_msg("ERR", timeout=0.2)
                elif err_b is not None and err_a is None:
                    err_a = a.wait_for_msg("ERR", timeout=0.2)
                gs_a = a.wait_for_game_start(timeout=0.3)
                gs_b = b.wait_for_game_start(timeout=0.3)
            finally:
                lock.release()

            time.sleep(0.2)
            ok_ol, _, states, _ = obs.get_online(timeout=3.0)
            c_a = G4TestClient.parse_err(err_a or [])[1]
            c_b = G4TestClient.parse_err(err_b or [])[1]
            # Retry challenge + accept after lock release
            gid, pX, pO = self.start_match(a, b)
            pX.resign(gid)
            assert pX.wait_for_game_over(gid, timeout=4.0)
            assert pO.wait_for_game_over(gid, timeout=4.0)
            if (
                pong == ["PONG", "busy_create_hb"]
                and (c_a == 501 or c_b == 501)
                and not gs_a and not gs_b
                and ok_ol and states.get(a.username) == "LOBBY" and states.get(b.username) == "LOBBY"
            ):
                res.passed = True
                res.details = f"BUSY create returned ERR 501, unlocked both to LOBBY, and retry created gid={gid}"
            else:
                res.details = f"pong={pong}, err_a={err_a}, err_b={err_b}, gs=({gs_a},{gs_b}), states={states}"
        except Exception as e:
            lock.release()
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-05
        res = TestCaseResult("T3-05", "3", "SQLITE_BUSY injection during SETTLE_GAME (RESIGN)")
        t0 = time.time()
        clients = []
        lock = ExternalWriteLock(self.db_path)
        try:
            clients = self.reg_and_login("t3_05", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
            lock.acquire()
            false_go = None
            err_or_msg = None
            try:
                pX.resign(gid)
                # Ensure NO false GAME_OVER is emitted while DB lock is held (>5.5s)
                deadline = time.time() + 5.6
                while time.time() < deadline:
                    false_go = pX.wait_for_game_over(gid, timeout=0.2) or pO.wait_for_game_over(gid, timeout=0.2)
                    if false_go:
                        break
                    err_or_msg = err_or_msg or pX.wait_for_msg("ERR", timeout=0.1) or pO.wait_for_msg("ERR", timeout=0.1)
                if not err_or_msg:
                    err_or_msg = pX.wait_for_msg("ERR", timeout=2.5) or pO.wait_for_msg("ERR", timeout=0.5)
            finally:
                lock.release()

            # After lock release, check whether settlement was rejected (ERR 501) or deferred-retried
            time.sleep(0.4)
            grow = self.db.get_game(gid)
            if grow and grow[3] == "ONGOING":
                pX.resign(gid)
                go_x = pX.wait_for_game_over(gid, timeout=4.0)
                go_o = pO.wait_for_game_over(gid, timeout=4.0)
                assert go_x and go_o
                grow = self.db.get_game(gid)
            else:
                go_x = pX.wait_for_game_over(gid, timeout=3.0)
                go_o = pO.wait_for_game_over(gid, timeout=3.0)

            ux = self.db.get_user(pX.username)
            uo = self.db.get_user(pO.username)
            if (
                not false_go
                and grow and grow[3] == "FINISHED" and grow[6] == pO.user_id
                and uo and uo[4:] == (3, 1, 0, 0)
                and ux and ux[4:] == (0, 0, 0, 1)
            ):
                res.passed = True
                res.details = f"No pre-commit GAME_OVER while locked (err={err_or_msg}); post-lock DB settled cleanly (+3/+0)"
            else:
                res.details = f"false_go={false_go}, err={err_or_msg}, grow={grow}, ux={ux}, uo={uo}"
        except Exception as e:
            lock.release()
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-06
        res = TestCaseResult("T3-06", "3", "caro_client interactive match vs protocol peer + rank & log")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T3_06_peer")
        try:
            assert peer.register("t3_06_peer", "Pass123!")[0]
            assert peer.login("t3_06_peer", "Pass123!")[0]
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t3_06_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t3_06_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            cli.send_line("challenge t3_06_peer")
            req = peer.wait_for_challenge_req(timeout=3.0)
            assert req
            peer.respond_challenge(req[0], accept=True)
            gs = peer.wait_for_game_start(timeout=4.0)
            assert gs
            gid = gs[0]

            # 9-move win for caro_client (X): (7,0)..(7,4), peer plays (0,0)..(0,3)
            for idx in range(5):
                cli.wait_for_regex(rf"TURN\s*#{2*idx + 1}", timeout=4.0)
                cli.send_line(f"move 7 {idx}")
                b = peer.wait_for_move_broadcast(gid, seq=2 * idx + 1, timeout=3.0)
                assert b
                if idx < 4:
                    assert peer.send_move(gid, 2 * idx + 2, 0, idx)[0]
            go_peer = peer.wait_for_game_over(gid, timeout=5.0)
            ok_win, _ = cli.wait_for_regex(r"(you won|game\s*over|five_in_a_row)", timeout=5.0)
            cli.wait_for_regex(r"@lobby", timeout=4.0)

            p_r = cli.mark()
            cli.send_line("rank")
            ok_r, _ = cli.wait_for_regex(r"t3_06_cli", timeout=4.0, from_pos=p_r)
            p_l = cli.mark()
            cli.send_line(f"log {gid}")
            ok_l, _ = cli.wait_for_regex(r"(7\s*,\s*4|7\s+4|\(\s*7,\s*4\))", timeout=4.0, from_pos=p_l)
            cli.send_line("quit")
            rc = cli.wait_exit(timeout=2.0)

            ux = self.db.get_user("t3_06_cli")
            db_mvs = self.db.get_moves(gid)
            if go_peer and ok_win and ok_r and ok_l and rc == 0 and ux and ux[4:] == (3, 1, 0, 0) and len(db_mvs) == 9:
                res.passed = True
                res.details = f"caro_client won 9-move match gid={gid} without manual seq; rank & log matched SQLite"
            else:
                res.details = f"go_peer={go_peer}, ok=({ok_win},{ok_r},{ok_l}), rc={rc}, ux={ux}, mvs={len(db_mvs)}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T3-07
        res = TestCaseResult("T3-07", "3", "Disconnect during pending_move + forfeit settlement + log push")
        t0 = time.time()
        clients = []
        lock = ExternalWriteLock(self.db_path)
        try:
            clients = self.reg_and_login("t3_07", 3)
            u1, u2, u3 = clients
            gid, pX, pO = self.start_match(u1, u2)
            lock.acquire()
            try:
                pX.send_raw(f"MOVE\t{gid}\t1\t7\t7")
                time.sleep(0.15)
                pX.abrupt_close()
                time.sleep(1.3)
            finally:
                lock.release()
            go_o = pO.wait_for_game_over(gid, timeout=5.0)
            ok_log, s_o, _, _ = pO.collect_game_log(0, gid, timeout=5.0)
            grow = self.db.get_game(gid)
            uo = self.db.get_user(pO.username)
            gid_next, nx, no = self.start_match(pO, u3)
            nx.resign(gid_next)
            assert nx.wait_for_game_over(gid_next, timeout=4.0)
            assert no.wait_for_game_over(gid_next, timeout=4.0)
            if (
                go_o and go_o[2] == "DISCONNECT" and go_o[3] == pO.username
                and ok_log and s_o and grow and grow[3] == "FINISHED"
                and uo and uo[4:] == (3, 1, 0, 0)
            ):
                res.passed = True
                res.details = f"Pending-move disconnect settled DISCONNECT forfeit for {pO.username} (+3pts); survivor played gid={gid_next}"
            else:
                res.details = f"go_o={go_o}, ok_log={ok_log}, grow={grow}, uo={uo}"
        except Exception as e:
            lock.release()
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-08
        res = TestCaseResult("T3-08", "3", "Disconnect during GAME_PENDING_CREATE + peer recovery")
        t0 = time.time()
        clients = []
        lock = ExternalWriteLock(self.db_path)
        try:
            clients = self.reg_and_login("t3_08", 3)
            a, b, c = clients
            assert a.challenge(b.username)[0]
            req = b.wait_for_challenge_req(timeout=3.0)
            assert req
            lock.acquire()
            try:
                b.respond_challenge(req[0], accept=True)
                time.sleep(0.15)
                a.abrupt_close()
                time.sleep(1.3)
            finally:
                lock.release()
            time.sleep(0.3)
            b.drain_queue()
            ok_ol, _, states, _ = c.get_online(timeout=3.0)
            gid2, pX2, pO2 = self.start_match(b, c)
            pX2.resign(gid2)
            assert pX2.wait_for_game_over(gid2, timeout=4.0)
            assert pO2.wait_for_game_over(gid2, timeout=4.0)
            if ok_ol and states.get(b.username) == "LOBBY":
                res.passed = True
                res.details = f"Peer {b.username} recovered to LOBBY after pending-create disconnect and completed gid={gid2}"
            else:
                res.details = f"ok_ol={ok_ol}, states={states}"
        except Exception as e:
            lock.release()
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-09
        res = TestCaseResult("T3-09", "3", "Challenge timeout + ONLINE_LIST + re-challenge")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t3_09", 2)
            a, b = clients
            ok, _, req_id = a.challenge(b.username)
            assert ok and b.wait_for_challenge_req(timeout=3.0)
            err = a.wait_for_msg("ERR", ref_id=req_id, timeout=self.invite_timeout + 3.0)
            _, code, _ = G4TestClient.parse_err(err or [])
            time.sleep(0.15)
            ok_ol, _, states, _ = a.get_online(timeout=3.0)
            gid = self.play_quick_win(b, a)
            if code == 302 and ok_ol and states.get(a.username) == "LOBBY" and states.get(b.username) == "LOBBY":
                res.passed = True
                res.details = f"Invite expired with ERR 302, restored LOBBY, and reverse challenge won gid={gid}"
            else:
                res.details = f"err={err}, ok_ol={ok_ol}, states={states}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-10
        res = TestCaseResult("T3-10", "3", "Draw offer declined -> continued play -> 5-in-a-row win + logs")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t3_10", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(7, 0), (0, 0)])
            pX.offer_draw(gid)
            assert pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=3.0)
            pO.respond_draw(gid, accept=False)
            dr = pX.wait_for_msg("DRAW_RESP", ref_id=gid, timeout=3.0)
            assert dr and dr[2] == "0"
            self.play_moves(gid, pX, pO, [(7, 1), (0, 1), (7, 2), (0, 2), (7, 3), (0, 3), (7, 4)], start_seq=3)
            go_x = pX.wait_for_game_over(gid, timeout=4.0)
            go_o = pO.wait_for_game_over(gid, timeout=4.0)
            ok_log, summary, moves, _ = pX.get_game_log(gid, timeout=5.0)
            _, disk_moves = self.parse_disk_game_log(gid)
            if (
                go_x == ["GAME_OVER", str(gid), "WIN", pX.username, "FIVE_IN_A_ROW"] and go_o == go_x
                and ok_log and summary and summary["total_moves"] == 9 and len(moves) == 9 and len(disk_moves) == 9
            ):
                res.passed = True
                res.details = f"Declined draw kept gid={gid} active through 9-move win and full wire+disk logs"
            else:
                res.details = f"dr={dr}, go_x={go_x}, summary={summary}, disk={len(disk_moves)}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-11
        res = TestCaseResult("T3-11", "3", "Disconnect forfeit (GAME_OVER DISCONNECT) + scoring + log")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t3_11", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            self.play_moves(gid, pX, pO, [(7, 7), (7, 8), (6, 7), (6, 8)])
            pO.abrupt_close()
            go_x = pX.wait_for_game_over(gid, timeout=5.0)
            ok_log, s_x, m_x, _ = pX.collect_game_log(0, gid, timeout=5.0)
            grow = self.db.get_game(gid)
            ux = self.db.get_user(pX.username)
            uo = self.db.get_user(pO.username)
            if (
                go_x == ["GAME_OVER", str(gid), "DISCONNECT", pX.username, "DISCONNECT"]
                and ok_log and s_x and s_x["total_moves"] == 4 and len(m_x) == 4
                and grow and grow[3] == "FINISHED" and grow[4] == "DISCONNECT" and grow[6] == pX.user_id
                and ux and ux[4:] == (3, 1, 0, 0) and uo and uo[4:] == (0, 0, 0, 1)
            ):
                res.passed = True
                res.details = f"Disconnect forfeit gid={gid} awarded X +3pts and pushed 4-move log"
            else:
                res.details = f"go_x={go_x}, ok_log={ok_log}, grow={grow}, ux={ux}, uo={uo}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-12
        res = TestCaseResult("T3-12", "3", "Post-crash re-login of previous accounts + cumulative ranking")
        t0 = time.time()
        proc = None
        clients = []
        try:
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=True, log_suffix="t3_12")
            clients = self.reg_and_login("t3_12", 2, port=self.crash_port)
            a, b = clients
            self.play_quick_win(a, b)
            for cl in clients:
                cl.close()
            clients = []
            self.stop_isolated_server(proc, sigkill=True)
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=False, log_suffix="t3_12")

            a2 = self.make_client("T3_12_a", port=self.crash_port)
            b2 = self.make_client("T3_12_b", port=self.crash_port)
            clients = [a2, b2]
            ok_a, resp_a = a2.login("t3_12_01", "Pass123!")
            ok_b, resp_b = b2.login("t3_12_02", "Pass123!")
            assert ok_a and resp_a[3:7] == ["3", "1", "0", "0"]
            assert ok_b and resp_b[3:7] == ["0", "0", "0", "1"]

            # Rematch: B wins vs A -> both (3, 1, 0, 1), ordered alphabetically t3_12_01 < t3_12_02
            self.play_quick_win(b2, a2)
            ok_lb, _, rows, _ = a2.get_leaderboard(limit=10, offset=0)
            if (
                ok_lb and len(rows) == 2
                and rows[0]["username"] == "t3_12_01" and rows[1]["username"] == "t3_12_02"
                and (rows[0]["points"], rows[0]["wins"], rows[0]["draws"], rows[0]["losses"]) == (3, 1, 0, 1)
                and (rows[1]["points"], rows[1]["wins"], rows[1]["draws"], rows[1]["losses"]) == (3, 1, 0, 1)
            ):
                res.passed = True
                res.details = "Post-crash re-login restored (3,1,0,0)/(0,0,0,1); rematch reached tied (3,1,0,1) ordered alphabetically"
            else:
                res.details = f"resp_a={resp_a}, resp_b={resp_b}, rows={rows}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
            self.stop_isolated_server(proc)
        self.record(res, t0)

        # T3-13
        res = TestCaseResult("T3-13", "3", "REGISTER + LOGIN burst + GET_ONLINE during active matches")
        t0 = time.time()
        players = []
        burst = []
        try:
            players = self.reg_and_login("t3_13_p", 6)
            matches = [
                self.start_match(players[0], players[1]),
                self.start_match(players[2], players[3]),
                self.start_match(players[4], players[5]),
            ]
            # 5 new clients register, login, query GET_ONLINE & GET_LEADERBOARD concurrently with active moves
            burst_errors: List[str] = []

            def burst_worker(idx: int):
                c = self.make_client(f"T3_13_b{idx}")
                burst.append(c)
                uname = f"t3_13_b_{idx:02d}"
                if not c.register(uname, "Pass123!")[0]:
                    burst_errors.append(f"reg {uname}")
                    return
                if not c.login(uname, "Pass123!")[0]:
                    burst_errors.append(f"login {uname}")
                    return
                ok_ol, _, st, _ = c.get_online(timeout=4.0)
                if not ok_ol:
                    burst_errors.append(f"online {uname}")
                    return
                for p in players:
                    if st.get(p.username) != "IN_GAME":
                        burst_errors.append(f"{uname} saw {p.username}={st.get(p.username)}")
                        break
                ok_lb, _, _, _ = c.get_leaderboard(limit=20, offset=0, timeout=4.0)
                if not ok_lb:
                    burst_errors.append(f"lb {uname}")

            threads = [threading.Thread(target=burst_worker, args=(i,)) for i in range(1, 6)]
            for th in threads:
                th.start()
            for gid, pX, pO in matches:
                self.play_moves(gid, pX, pO, [(7, 7), (7, 8)])
            for th in threads:
                th.join(timeout=8.0)
            for gid, pX, pO in matches:
                pX.resign(gid)
                assert pX.wait_for_game_over(gid, timeout=4.0)
                assert pO.wait_for_game_over(gid, timeout=4.0)
            if not burst_errors:
                res.passed = True
                res.details = "3 active matches + 5 concurrent register/login/online/leaderboard bursts completed cleanly"
            else:
                res.details = f"burst_errors={burst_errors}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in players + burst:
                cl.close()
        self.record(res, t0)

        # T3-14
        res = TestCaseResult("T3-14", "3", "Coalesced multi-command packet (MOVE/PING + GET_LEADERBOARD)")
        t0 = time.time()
        clients = []
        try:
            clients = self.reg_and_login("t3_14", 2)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            req_lb = pX.next_req_id()
            pkt1 = G4TestClient.pack_frame("PING\tcoal_1") + G4TestClient.pack_frame(f"GET_LEADERBOARD\t{req_lb}\t5\t0")
            pX.send_raw_bytes(pkt1)
            pong = pX.wait_for_msg("PONG", timeout=3.0, predicate=lambda t: len(t) >= 2 and t[1] == "coal_1")
            hdr = pX.wait_for_msg("LEADERBOARD_HDR", ref_id=req_lb, timeout=4.0)
            end = pX.wait_for_msg("LEADERBOARD_END", ref_id=req_lb, timeout=4.0)

            pkt2 = G4TestClient.pack_frame(f"MOVE\t{gid}\t1\t7\t7") + G4TestClient.pack_frame(f"RESIGN\t{gid}")
            pX.send_raw_bytes(pkt2)
            ack = pX.wait_for_msg("MOVE_ACK", ref_id=gid, timeout=4.0)
            bcast = pO.wait_for_move_broadcast(gid, seq=1, timeout=4.0)
            go_x = pX.wait_for_game_over(gid, timeout=4.0)
            go_o = pO.wait_for_game_over(gid, timeout=4.0)
            if pong and hdr and end and ack and bcast and go_x and go_o:
                res.passed = True
                res.details = "Coalesced PING+GET_LEADERBOARD and MOVE+RESIGN frames unpacked and executed in order"
            else:
                res.details = f"pong={pong}, hdr={hdr}, end={end}, ack={ack}, bcast={bcast}, go=({go_x},{go_o})"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T3-15
        res = TestCaseResult("T3-15", "3", "caro_client invited in lobby + decline + re-invite + win")
        t0 = time.time()
        cli = CaroCLIDriver(self.client_bin, self.host, self.port)
        peer = self.make_client("T3_15_peer")
        try:
            assert peer.register("t3_15_peer", "Pass123!")[0]
            assert peer.login("t3_15_peer", "Pass123!")[0]
            cli.start()
            cli.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli.send_line("register t3_15_cli Pass123!")
            cli.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
            cli.send_line("login t3_15_cli Pass123!")
            cli.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)

            assert peer.challenge("t3_15_cli")[0]
            cli.wait_for_regex(r"INCOMING CHALLENGE", timeout=3.0)
            cli.send_line("decline")
            err_dec = peer.wait_for_msg("ERR", timeout=3.0)
            _, c_dec, _ = G4TestClient.parse_err(err_dec or [])
            cli.wait_for_regex(r"@lobby", timeout=3.0)

            assert peer.challenge("t3_15_cli")[0]
            cli.wait_for_regex(r"INCOMING CHALLENGE", timeout=3.0)
            cli.send_line("accept")
            gs = peer.wait_for_game_start(timeout=4.0)
            assert gs
            gid = gs[0]
            cli.wait_for_regex(r"MATCH STARTED", timeout=4.0)
            # Peer is X (challenger), caro_client is O; peer resigns so caro_client wins
            peer.resign(gid)
            go = peer.wait_for_game_over(gid, timeout=4.0)
            ok_won, _ = cli.wait_for_regex(r"(you won|resign|game\s*over)", timeout=4.0)
            cli.send_line("quit")
            rc = cli.wait_exit(timeout=2.0)
            if c_dec == 301 and go and ok_won and rc == 0:
                res.passed = True
                res.details = f"Declined invite returned ERR 301, re-invite started gid={gid}, caro_client won"
            else:
                res.details = f"c_dec={c_dec}, err_dec={err_dec}, go={go}, ok_won={ok_won}, rc={rc}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli.terminate()
            peer.close()
        self.record(res, t0)

        # T3-16
        res = TestCaseResult("T3-16", "3", "Case-insensitive username login + leaderboard + game log consistency")
        t0 = time.time()
        c1 = self.make_client("T3_16_1")
        c2 = self.make_client("T3_16_2")
        try:
            ok_r1, r1 = c1.register("t3_16_MixedCase", "Pass123!")
            assert ok_r1
            uid1 = int(r1[2])
            ok_l1, l1 = c1.login("t3_16_mixedcase", "Pass123!")
            assert ok_l1 and int(l1[2]) == uid1
            assert c2.register("t3_16_Opp", "Pass123!")[0]
            assert c2.login("t3_16_opp", "Pass123!")[0]
            # Note c1.username was set locally to lowercase by login(); check canonical stored name in DB/wire
            gid = self.play_quick_win(c1, c2)
            ok_lb, _, rows, _ = c1.get_leaderboard(limit=500, offset=0)
            ok_gl, summary, moves, _ = c1.get_game_log(gid, timeout=4.0)
            u_db = self.db.get_user_by_id(uid1)
            canonical = u_db[1] if u_db else ""
            lb_match = [r for r in rows if r["username"].lower() == "t3_16_mixedcase"]
            if (
                canonical == "t3_16_MixedCase"
                and ok_lb and lb_match and lb_match[0]["username"] == canonical and lb_match[0]["points"] == 3
                and ok_gl and summary and summary["player_x"] == canonical and moves and moves[0]["username"] == canonical
            ):
                res.passed = True
                res.details = f"Case-insensitive login matched uid={uid1}; leaderboard & game log used canonical '{canonical}'"
            else:
                res.details = f"canonical={canonical}, lb_match={lb_match}, summary={summary}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            c1.close()
            c2.close()
        self.record(res, t0)

    # =========================================================================
    # TIER 4: REAL-WORLD APPLICATION SCENARIOS (7 FULL-WORKLOAD SCENARIOS)
    # =========================================================================
    def run_tier4(self):
        self.logger.raw_log("\n" + "=" * 90)
        self.logger.log(">>> EXECUTING TIER 4: REAL-WORLD APPLICATION SCENARIOS (7 TESTS)", COLOR_CYAN)
        self.logger.raw_log("=" * 90)

        # T4-01
        res = TestCaseResult("T4-01", "4", "10 authenticated clients / 5 concurrent matches (T4H4 flagship + FD check)")
        t0 = time.time()
        clients: List[G4TestClient] = []
        canaries: List[G4TestClient] = []
        try:
            # Warm-up DB + record baseline FD count + 2 persistent canaries
            warm = self.make_client("T4_01_warm")
            warm.register("t4_01_warm", "Pass123!")
            warm.close()
            time.sleep(0.5)
            base_fds = get_open_fd_count(self.server_pid)

            can1 = self.make_client("T4_01_can1")
            can2 = self.make_client("T4_01_can2")
            canaries = [can1, can2]
            if base_fds is not None:
                cur_fds = get_open_fd_count(self.server_pid)
                assert cur_fds == base_fds + 2, f"Expected {base_fds + 2}, got {cur_fds}"

            clients = self.reg_and_login("t4_01", 10)
            time.sleep(0.15)
            ok_ol, _, st_ol, _ = clients[0].get_online(timeout=3.0)
            assert ok_ol and all(st_ol.get(f"t4_01_{i:02d}") == "LOBBY" for i in range(1, 11))

            # Start 5 concurrent matches
            matches = [self.start_match(clients[2 * i], clients[2 * i + 1]) for i in range(5)]
            gids = [m[0] for m in matches]
            assert len(set(gids)) == 5, f"Duplicate game IDs: {gids}"

            # Interleave opening moves across all 5 matches
            # M1 (horz win): (7,0)..(7,4) vs (0,0)..(0,3)
            # M2 (diag win): (1,1)..(5,5) vs (0,10)..(0,13)
            # M3 (draw): 4 moves + mutual draw
            # M4 (resign): 2 moves + X resign
            # M5 (disconnect): 3 moves + O abrupt disconnect
            m1_moves = [(7, 0), (0, 0), (7, 1), (0, 1), (7, 2), (0, 2), (7, 3), (0, 3)]
            m2_moves = [(1, 1), (0, 10), (2, 2), (0, 11), (3, 3), (0, 12), (4, 4), (0, 13)]
            m3_moves = [(6, 6), (6, 7), (5, 6), (5, 7)]
            m4_moves = [(8, 8), (8, 9)]
            m5_moves = [(4, 4), (4, 5), (3, 4)]

            for step in range(8):
                for m_idx, m_list in enumerate((m1_moves, m2_moves, m3_moves, m4_moves, m5_moves)):
                    if step < len(m_list):
                        gid, pX, pO = matches[m_idx]
                        r, c = m_list[step]
                        seq = step + 1
                        mover = pX if seq % 2 == 1 else pO
                        other = pO if mover is pX else pX
                        assert mover.send_move(gid, seq, r, c, timeout=4.0)[0]
                        assert other.wait_for_move_broadcast(gid, seq=seq, timeout=4.0)

            # Conclude all 5 matches
            g1, x1, o1 = matches[0]
            assert x1.send_move(g1, 9, 7, 4, timeout=4.0)[0]
            g2, x2, o2 = matches[1]
            assert x2.send_move(g2, 9, 5, 5, timeout=4.0)[0]
            g3, x3, o3 = matches[2]
            x3.offer_draw(g3)
            assert o3.wait_for_msg("OFFER_DRAW", ref_id=g3, timeout=3.0)
            o3.respond_draw(g3, accept=True)
            g4, x4, o4 = matches[3]
            x4.resign(g4)
            g5, x5, o5 = matches[4]
            o5.abrupt_close()

            # Verify GAME_OVER + pushed GAME_LOG_* (req_id=0) + optional STATS_UPDATE
            for idx, (gid, pX, pO) in enumerate(matches):
                assert pX.wait_for_game_over(gid, timeout=5.0), f"Missing GAME_OVER X for M{idx+1}"
                ok_lx, sx, mx, _ = pX.collect_game_log(0, gid, timeout=5.0)
                assert ok_lx and sx, f"Missing pushed log X for M{idx+1}"
                su_x = pX.wait_for_stats_update(timeout=0.5)
                if su_x is not None:
                    ux_db = self.db.get_user_by_id(pX.user_id)
                    assert ux_db and su_x == (ux_db[0], ux_db[2], ux_db[3], ux_db[4], ux_db[5])
                if idx != 4:
                    assert pO.wait_for_game_over(gid, timeout=5.0), f"Missing GAME_OVER O for M{idx+1}"
                    ok_lo, so, mo, _ = pO.collect_game_log(0, gid, timeout=5.0)
                    assert ok_lo and so and mx == mo, f"Pushed log mismatch O for M{idx+1}"
                    su_o = pO.wait_for_stats_update(timeout=0.5)
                    if su_o is not None:
                        uo_db = self.db.get_user_by_id(pO.user_id)
                        assert uo_db and su_o == (uo_db[0], uo_db[2], uo_db[3], uo_db[4], uo_db[5])

            # Cross-match leak check & DB + disk log + GET_GAME_LOG + GET_LEADERBOARD cross-ref
            for i, (gid, pX, pO) in enumerate(matches):
                other_gids = {g for g in gids if g != gid}
                for raw_msg in pX.get_received_msgs() + pO.get_received_msgs():
                    toks = raw_msg.strip("\r\n").split("\t")
                    if toks[0] in ("GAME_START", "MOVE_ACK", "MOVE_BROADCAST", "GAME_OVER") and len(toks) > 1 and toks[1].isdigit():
                        assert int(toks[1]) not in other_gids, f"Cross-match leak in M{i+1}: {raw_msg}"
                ok_q, sq, mq, _ = x1.get_game_log(gid, timeout=5.0)
                assert ok_q and sq
                db_mvs = self.db.get_moves(gid)
                _, disk_mvs = self.parse_disk_game_log(gid)
                wire_mvs = [(m["seq"], m["stone"], m["username"], m["row"], m["col"]) for m in mq]
                db_cmp = [(m[0], m[2], m[5], m[3], m[4]) for m in db_mvs]
                assert wire_mvs == db_cmp == disk_mvs, f"Log mismatch on gid={gid}"

            ok_lb, _, rows, _ = x1.get_leaderboard(limit=500, offset=0, timeout=5.0)
            assert ok_lb
            t4_names = {f"t4_01_{i:02d}" for i in range(1, 11)}
            t4_rows = [r for r in rows if r["username"] in t4_names]
            assert len(t4_rows) == 10
            assert sum(r["points"] for r in t4_rows) == 14
            assert sum(r["wins"] for r in t4_rows) == 4
            assert sum(r["draws"] for r in t4_rows) == 2
            assert sum(r["losses"] for r in t4_rows) == 4

            # Disconnect all 10 match clients -> check baseline+2 + canary PING -> close canaries -> check baseline
            for cl in clients:
                cl.close()
            clients = []
            time.sleep(0.35)
            mid_fds = get_open_fd_count(self.server_pid)
            assert can1.ping("t4_can1") == ["PONG", "t4_can1"]
            assert can2.ping("t4_can2") == ["PONG", "t4_can2"]
            for ca in canaries:
                ca.close()
            canaries = []
            time.sleep(0.3)
            end_fds = get_open_fd_count(self.server_pid)
            if base_fds is None or (mid_fds == base_fds + 2 and end_fds == base_fds):
                res.passed = True
                res.details = f"5 concurrent matches (14pts,4W,2D,4L) verified across wire/DB/disk; FDs base={base_fds} mid={mid_fds} end={end_fds}"
            else:
                res.details = f"FD mismatch: base={base_fds}, mid={mid_fds}, end={end_fds}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients + canaries:
                cl.close()
        self.record(res, t0)

        # T4-02
        res = TestCaseResult("T4-02", "4", "Tournament + SIGKILL crash + restart persistence & recovery (T4N3/T4N4)")
        t0 = time.time()
        proc = None
        clients = []
        try:
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=True, log_suffix="t4_02")
            clients = self.reg_and_login("t4_02", 6, port=self.crash_port)
            # M1 (win), M2 (win), M3 (draw)
            m1 = self.play_quick_win(clients[0], clients[1])
            m2 = self.play_quick_win(clients[2], clients[3])
            m3, x3, o3 = self.start_match(clients[4], clients[5])
            self.play_moves(m3, x3, o3, [(7, 7), (7, 8)])
            x3.offer_draw(m3)
            assert o3.wait_for_msg("OFFER_DRAW", ref_id=m3, timeout=3.0)
            o3.respond_draw(m3, accept=True)
            assert x3.wait_for_game_over(m3, timeout=4.0)
            assert o3.wait_for_game_over(m3, timeout=4.0)

            # M4 (5 moves ONGOING), M5 (3 moves ONGOING)
            m4, x4, o4 = self.start_match(clients[0], clients[2])
            self.play_moves(m4, x4, o4, [(6, 6), (6, 7), (5, 6), (5, 7), (4, 6)])
            m5, x5, o5 = self.start_match(clients[1], clients[3])
            self.play_moves(m5, x5, o5, [(8, 8), (8, 9), (9, 8)])

            cdb = DBVerifier(self.crash_db)
            pre_lb = cdb.get_leaderboard_all()
            for cl in clients:
                cl.close()
            clients = []
            self.stop_isolated_server(proc, sigkill=True)
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=False, log_suffix="t4_02")

            post_lb = cdb.get_leaderboard_all()
            assert pre_lb == post_lb, f"Points changed across crash! pre={pre_lb}, post={post_lb}"
            for gid_fin in (m1, m2, m3):
                assert cdb.get_game(gid_fin)[3] == "FINISHED"
            for gid_int, expected_mvs in ((m4, 5), (m5, 3)):
                gr = cdb.get_game(gid_int)
                assert gr[3] == "INTERRUPTED" and gr[5] == "SERVER_CRASH" and gr[6] is None
                assert len(cdb.get_moves(gid_int)) == expected_mvs

            clients = [self.make_client("T4_02_1", port=self.crash_port), self.make_client("T4_02_2", port=self.crash_port)]
            assert clients[0].login("t4_02_01", "Pass123!")[0]
            assert clients[1].login("t4_02_02", "Pass123!")[0]
            ok_lb, _, wire_lb, _ = clients[0].get_leaderboard(limit=10, offset=0)
            assert ok_lb and [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in wire_lb] == post_lb
            for gid_chk, exp_st in ((m1, "FINISHED"), (m2, "FINISHED"), (m3, "FINISHED"), (m4, "INTERRUPTED"), (m5, "INTERRUPTED")):
                ok_g, sg, _, _ = clients[0].get_game_log(gid_chk, timeout=4.0)
                assert ok_g and sg["status"] == exp_st

            # New M6 post-restart completes and scores cleanly
            m6 = self.play_quick_win(clients[0], clients[1])
            assert cdb.get_game(m6)[3] == "FINISHED"
            assert cdb.get_user("t4_02_01")[4] == 6
            res.passed = True
            res.details = f"M1..M3 FINISHED survived, M4/M5->INTERRUPTED (0pts), M6 gid={m6} scored +3 post-restart"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
            self.stop_isolated_server(proc)
        self.record(res, t0)

        # T4-03
        res = TestCaseResult("T4-03", "4", "Multi-round rematch & tie-break ranking climb")
        t0 = time.time()
        clients = []
        try:
            names = ["t4_03_alpha", "t4_03_beta", "t4_03_gamma", "t4_03_delta", "t4_03_eps", "t4_03_zeta", "t4_03_spar"]
            for i, nm in enumerate(names):
                c = self.make_client(f"T4_03_{i}")
                assert c.register(nm, "Pass123!")[0]
                assert c.login(nm, "Pass123!")[0]
                clients.append(c)
            alpha, beta, gamma, delta, eps, zeta, spar = clients

            # Engineered standings:
            # gamma: 2W (6 pts), delta: 1W+1D (4 pts), alpha: 1W (3 pts), zeta: 1W (3 pts), beta: 3D (3 pts), eps: 0W 1L (0 pts)
            self.play_quick_win(gamma, spar)
            self.play_quick_win(gamma, spar)
            self.play_quick_win(delta, spar)
            gd, px, po = self.start_match(delta, spar)
            px.offer_draw(gd)
            assert po.wait_for_msg("OFFER_DRAW", ref_id=gd, timeout=3.0)
            po.respond_draw(gd, accept=True)
            assert px.wait_for_game_over(gd, timeout=4.0)
            assert po.wait_for_game_over(gd, timeout=4.0)

            self.play_quick_win(alpha, spar)
            self.play_quick_win(zeta, spar)
            for _ in range(3):
                gb, pxb, pob = self.start_match(beta, spar)
                pxb.offer_draw(gb)
                assert pob.wait_for_msg("OFFER_DRAW", ref_id=gb, timeout=3.0)
                pob.respond_draw(gb, accept=True)
                assert pxb.wait_for_game_over(gb, timeout=4.0)
                assert pob.wait_for_game_over(gb, timeout=4.0)
            self.play_quick_win(spar, eps)

            db_all = self.db.get_leaderboard_all()
            ok_full, _, rows_full, _ = alpha.get_leaderboard(limit=len(db_all) + 10, offset=0)
            assert ok_full
            assert [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in rows_full] == db_all

            # Check relative order among the 6 cohort accounts
            cohort_order = [r["username"] for r in rows_full if r["username"] in names[:-1]]
            expected_order = ["t4_03_gamma", "t4_03_delta", "t4_03_alpha", "t4_03_zeta", "t4_03_beta", "t4_03_eps"]
            assert cohort_order == expected_order, f"Got {cohort_order}, expected {expected_order}"

            # Paginated queries match slices of SQLite ground truth
            for off in (0, 2, 4):
                ok_p, mp, rp, _ = alpha.get_leaderboard(limit=2, offset=off)
                assert ok_p and [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in rp] == db_all[off:off + 2]
            res.passed = True
            res.details = f"Cohort tie-break order {cohort_order} & paginated slices verified against SQLite"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T4-04
        res = TestCaseResult("T4-04", "4", "Transient SQLITE_BUSY contention under 4 active matches & recovery")
        t0 = time.time()
        clients = []
        lock = ExternalWriteLock(self.db_path)
        try:
            clients = self.reg_and_login("t4_04", 10)
            # 4 active matches (0..7) + pair (8,9) for pending CREATE_GAME during BUSY
            matches = [self.start_match(clients[2 * i], clients[2 * i + 1]) for i in range(4)]
            for gid, pX, pO in matches:
                self.play_moves(gid, pX, pO, [(7, 7), (7, 8)])

            assert clients[8].challenge(clients[9].username)[0]
            req89 = clients[9].wait_for_challenge_req(timeout=3.0)
            assert req89

            lock.acquire()
            try:
                # Concurrent MOVE (M0), RESIGN (M1), MOVE (M2), CREATE_GAME (8v9) under BUSY.
                # Server serializes DB writes on a single worker thread; under 5000ms busy_timeout,
                # 4 failing ops can take ~20s+ regardless of poll() arrival order.
                matches[0][1].send_raw(f"MOVE\t{matches[0][0]}\t3\t6\t7")
                matches[1][1].resign(matches[1][0])
                matches[2][1].send_raw(f"MOVE\t{matches[2][0]}\t3\t6\t7")
                clients[9].respond_challenge(req89[0], accept=True)

                e0 = None
                e2 = None
                e8 = None
                e1_err = None
                false_go1 = None
                deadline = time.time() + 28.0
                while time.time() < deadline and (e0 is None or e2 is None or e8 is None):
                    if e0 is None:
                        e0 = matches[0][1].wait_for_cmd_or_err("MOVE_ACK", req_id=matches[0][0], timeout=0.05)
                    if e2 is None:
                        e2 = matches[2][1].wait_for_cmd_or_err("MOVE_ACK", req_id=matches[2][0], timeout=0.05)
                    if e8 is None:
                        e8 = (
                            clients[8].wait_for_msg("ERR", timeout=0.05)
                            or clients[9].wait_for_msg("ERR", timeout=0.05)
                        )
                    if false_go1 is None:
                        false_go1 = (
                            matches[1][1].wait_for_game_over(matches[1][0], timeout=0.05)
                            or matches[1][2].wait_for_game_over(matches[1][0], timeout=0.05)
                        )
                    if e1_err is None:
                        e1_err = (
                            matches[1][1].wait_for_msg("ERR", timeout=0.05)
                            or matches[1][2].wait_for_msg("ERR", timeout=0.05)
                        )

                # If M1 RESIGN was queued 4th or uses deferred retry, ensure at least one full
                # busy_timeout window passes (and check no false GAME_OVER) before releasing lock.
                if e1_err is None and false_go1 is None:
                    m1_deadline = time.time() + 6.0
                    while time.time() < m1_deadline:
                        false_go1 = (
                            matches[1][1].wait_for_game_over(matches[1][0], timeout=0.1)
                            or matches[1][2].wait_for_game_over(matches[1][0], timeout=0.1)
                        )
                        e1_err = (
                            matches[1][1].wait_for_msg("ERR", timeout=0.05)
                            or matches[1][2].wait_for_msg("ERR", timeout=0.05)
                        )
                        if e1_err is not None or false_go1 is not None:
                            break

                assert not false_go1, f"False pre-commit GAME_OVER on M1: {false_go1}"
                assert G4TestClient.parse_err(e0 or [])[1] == 501, f"M0 expected ERR 501, got {e0}"
                assert G4TestClient.parse_err(e2 or [])[1] == 501, f"M2 expected ERR 501, got {e2}"
                assert G4TestClient.parse_err(e8 or [])[1] == 501, f"8v9 expected ERR 501, got {e8}"
            finally:
                lock.release()

            time.sleep(0.3)
            # Recover and finish all 4 matches + retry pair 8v9
            assert matches[0][1].send_move(matches[0][0], 3, 6, 7, timeout=4.0)[0]
            assert matches[0][2].wait_for_move_broadcast(matches[0][0], seq=3, timeout=4.0)
            matches[0][1].resign(matches[0][0])

            if self.db.get_game(matches[1][0])[3] == "ONGOING":
                matches[1][1].resign(matches[1][0])

            assert matches[2][1].send_move(matches[2][0], 3, 6, 7, timeout=4.0)[0]
            assert matches[2][2].wait_for_move_broadcast(matches[2][0], seq=3, timeout=4.0)
            matches[2][1].resign(matches[2][0])

            matches[3][1].resign(matches[3][0])

            for gid, pX, pO in matches:
                assert pX.wait_for_game_over(gid, timeout=5.0)
                assert pO.wait_for_game_over(gid, timeout=5.0)
                assert self.db.get_game(gid)[3] == "FINISHED"

            g5 = self.play_quick_win(clients[8], clients[9])
            assert self.db.get_game(g5)[3] == "FINISHED"
            res.passed = True
            res.details = "4 active matches + pending CREATE_GAME survived 5s+ SQLITE_BUSY and completed cleanly on retry"
        except Exception as e:
            lock.release()
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T4-05
        res = TestCaseResult("T4-05", "4", "Full interactive caro_client E2E workflow + rank & log")
        t0 = time.time()
        cli_a = CaroCLIDriver(self.client_bin, self.host, self.port)
        cli_b = CaroCLIDriver(self.client_bin, self.host, self.port)
        try:
            cli_a.start()
            cli_b.start()
            cli_a.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            cli_b.wait_for_regex(r"caro\s*\(guest\)>", timeout=3.0)
            for drv, u in ((cli_a, "t4_05_a"), (cli_b, "t4_05_b")):
                drv.send_line(f"register {u} Pass123!")
                drv.wait_for_regex(r"(registr|success|ok)", timeout=3.0)
                drv.send_line(f"login {u} Pass123!")
                drv.wait_for_regex(r"(login successful|@lobby)", timeout=3.0)
            p_on = cli_a.mark()
            cli_a.send_line("online")
            assert cli_a.wait_for_regex(r"t4_05_b", timeout=3.0, from_pos=p_on)[0]

            p_ch = cli_a.mark()
            cli_a.send_line("challenge t4_05_b")
            assert cli_b.wait_for_regex(r"INCOMING CHALLENGE", timeout=3.0)[0]
            cli_b.send_line("accept")
            assert cli_a.wait_for_regex(r"MATCH STARTED", timeout=4.0, from_pos=p_ch)[0]
            assert cli_b.wait_for_regex(r"MATCH STARTED", timeout=4.0)[0]
            m_gid = re.search(r"Match\s*#?(\d+)", cli_a.get_output(p_ch), re.IGNORECASE)
            assert m_gid
            gid = int(m_gid.group(1))

            # Play 9 moves via caro_client (mix numeric + Gomoku coords; A wins at (7,4) == E8)
            x_inputs = ["move 7 0", "move 7 1", "7 2", "7 3", "E8"]
            o_inputs = ["move 0 0", "0 1", "C1", "D1"]
            for i in range(5):
                assert cli_a.wait_for_regex(rf"TURN\s*#{2*i + 1}", timeout=4.0)[0]
                cli_a.send_line(x_inputs[i])
                if i < 4:
                    assert cli_b.wait_for_regex(rf"TURN\s*#{2*i + 2}", timeout=4.0)[0]
                    cli_b.send_line(o_inputs[i])

            assert cli_a.wait_for_regex(r"(you won|five_in_a_row)", timeout=5.0)[0]
            assert cli_b.wait_for_regex(r"(you lost|five_in_a_row)", timeout=5.0)[0]
            assert cli_a.wait_for_regex(r"@lobby", timeout=4.0)[0]
            assert cli_b.wait_for_regex(r"@lobby", timeout=4.0)[0]

            pa = cli_a.mark()
            cli_a.send_line("rank")
            assert cli_a.wait_for_regex(r"t4_05_a", timeout=4.0, from_pos=pa)[0]
            pl = cli_a.mark()
            cli_a.send_line(f"log {gid}")
            assert cli_a.wait_for_regex(r"(7\s*,\s*4|7\s+4|\(\s*7,\s*4\))", timeout=4.0, from_pos=pl)[0]

            cli_a.send_line("quit")
            cli_b.send_line("quit")
            rc_a = cli_a.wait_exit(timeout=3.0)
            rc_b = cli_b.wait_exit(timeout=3.0)
            db_mvs = self.db.get_moves(gid)
            ua = self.db.get_user("t4_05_a")
            ub = self.db.get_user("t4_05_b")
            if rc_a == 0 and rc_b == 0 and len(db_mvs) == 9 and ua[4:] == (3, 1, 0, 0) and ub[4:] == (0, 0, 0, 1):
                res.passed = True
                res.details = f"2 real caro_client processes completed gid={gid} (numeric+Gomoku), rank, log, and exited 0"
            else:
                res.details = f"rc=({rc_a},{rc_b}), mvs={len(db_mvs)}, ua={ua}, ub={ub}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            cli_a.terminate()
            cli_b.terminate()
        self.record(res, t0)

        # T4-06
        res = TestCaseResult("T4-06", "4", "20-client presence & 10-match concurrency workload + FD baseline")
        t0 = time.time()
        clients: List[G4TestClient] = []
        try:
            warm = self.make_client("T4_06_warm")
            warm.register("t4_06_warm", "Pass123!")
            warm.close()
            time.sleep(0.25)
            base_fds = get_open_fd_count(self.server_pid)

            clients = self.reg_and_login("t4_06", 20)
            time.sleep(0.2)
            ok_ol, cnt_ol, states, _ = clients[0].get_online(timeout=4.0)
            assert ok_ol and cnt_ol >= 20 and all(states.get(f"t4_06_{i:02d}") == "LOBBY" for i in range(1, 21))

            matches = [self.start_match(clients[2 * i], clients[2 * i + 1]) for i in range(10)]
            assert len({m[0] for m in matches}) == 10

            # 6 moves per match (60 moves total), then mix wins (0..3), draws (4..6), resigns (7..9)
            opening = [(6, 0), (0, 0), (6, 1), (0, 1), (6, 2), (0, 2)]
            for step, (r, c) in enumerate(opening):
                seq = step + 1
                for gid, pX, pO in matches:
                    mover = pX if seq % 2 == 1 else pO
                    other = pO if mover is pX else pX
                    assert mover.send_move(gid, seq, r, c, timeout=5.0)[0]
                    assert other.wait_for_move_broadcast(gid, seq=seq, timeout=5.0)

            for idx, (gid, pX, pO) in enumerate(matches):
                if idx < 4:
                    self.play_moves(gid, pX, pO, [(6, 3), (0, 3), (6, 4)], start_seq=7, timeout=5.0)
                elif idx < 7:
                    pX.offer_draw(gid)
                    assert pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=4.0)
                    pO.respond_draw(gid, accept=True)
                else:
                    pX.resign(gid)
                assert pX.wait_for_game_over(gid, timeout=6.0)
                assert pO.wait_for_game_over(gid, timeout=6.0)

            ok_lb, _, rows, _ = clients[0].get_leaderboard(limit=500, offset=0, timeout=5.0)
            assert ok_lb
            t46_names = {f"t4_06_{i:02d}" for i in range(1, 21)}
            t46_rows = [r for r in rows if r["username"] in t46_names]
            # 7 wins * 3 + 3 draws * 2 = 27 pts
            assert len(t46_rows) == 20 and sum(r["points"] for r in t46_rows) == 27

            for cl in clients:
                cl.close()
            clients = []
            time.sleep(0.4)
            end_fds = get_open_fd_count(self.server_pid)
            if base_fds is None or end_fds == base_fds:
                res.passed = True
                res.details = f"20 clients / 10 concurrent matches settled (27pts); FDs returned to baseline={base_fds}"
            else:
                res.details = f"FD leak detected: base={base_fds}, end={end_fds}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
        self.record(res, t0)

        # T4-07
        res = TestCaseResult("T4-07", "4", "Long-match (>4096B log) chunked delivery & post-restart cross-ref")
        t0 = time.time()
        proc = None
        clients = []
        try:
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=True, log_suffix="t4_07")
            clients = self.reg_and_login("t4_07", 2, port=self.crash_port)
            gid, pX, pO = self.start_match(clients[0], clients[1])
            moves = build_225_draw_moves()[:120]
            self.play_moves(gid, pX, pO, moves, timeout=5.0)
            pX.resign(gid)
            assert pX.wait_for_game_over(gid, timeout=6.0)
            assert pO.wait_for_game_over(gid, timeout=6.0)

            pX.clear_received_msgs()
            pO.clear_received_msgs()
            ok_px, sx, mx, _ = pX.collect_game_log(0, gid, timeout=10.0)
            ok_po, so, mo, _ = pO.collect_game_log(0, gid, timeout=10.0)
            # Note clear_received_msgs above cleared buffer before collect_game_log only if push wasn't already queued;
            # collect_game_log reads from rx_queue, so check get_game_log explicitly for frame-size measurement too!
            pX.clear_received_msgs()
            ok_q1, sq1, mq1, _ = pX.get_game_log(gid, timeout=10.0)
            sizes_before = pX.get_frame_sizes()
            assert ok_px and ok_po and ok_q1 and sx and so and sq1
            assert len(mx) == len(mo) == len(mq1) == 120
            assert sum(sizes_before) > PROTO_MAX_PAYLOAD_SIZE
            assert all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes_before)

            for cl in clients:
                cl.close()
            clients = []
            self.stop_isolated_server(proc, sigkill=False)
            proc = self.start_isolated_server(self.crash_port, self.crash_db, clean_db=False, log_suffix="t4_07")

            q = self.make_client("T4_07_q", port=self.crash_port)
            clients = [q]
            assert q.login("t4_07_01", "Pass123!")[0]
            ok_q2, sq2, mq2, _ = q.get_game_log(gid, timeout=10.0)
            sizes_after = q.get_frame_sizes()
            cdb = DBVerifier(self.crash_db)
            db_mvs = cdb.get_moves(gid)
            _, disk_mvs = self.parse_disk_game_log(gid)
            wire_mvs = [(m["seq"], m["stone"], m["username"], m["row"], m["col"]) for m in mq2]
            db_cmp = [(m[0], m[2], m[5], m[3], m[4]) for m in db_mvs]
            if (
                ok_q2 and sq2 and sq2["total_moves"] == 120
                and wire_mvs == db_cmp == disk_mvs
                and all(sz <= PROTO_MAX_PAYLOAD_SIZE for sz in sizes_after)
            ):
                res.passed = True
                res.details = f"120-move match ({sum(sizes_before)}B wire) matched 100% pre/post-restart across wire, DB, and disk"
            else:
                res.details = f"ok_q2={ok_q2}, len(wire)={len(wire_mvs)}, len(db)={len(db_cmp)}, len(disk)={len(disk_mvs)}"
        except Exception as e:
            res.details = f"Exception: {e}"
        finally:
            for cl in clients:
                cl.close()
            self.stop_isolated_server(proc)
        self.record(res, t0)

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
