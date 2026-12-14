import queue
import socket
import struct
import threading
import time
from typing import Callable, Dict, List, Optional, Tuple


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
