import os
import sqlite3
import sys
import time
from typing import List, Optional, Tuple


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
