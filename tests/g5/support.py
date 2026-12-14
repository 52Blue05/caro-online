import os
import sqlite3
import time
from typing import List, Optional, Tuple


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
