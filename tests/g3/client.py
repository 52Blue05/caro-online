import queue
import socket
import struct
import threading
import time
from typing import Callable, List, Optional, Tuple


class G3TestClient:
    """
    Asynchronous TCP Client for Caro Wire Protocol.
    - 4-byte Big-Endian length header framing.
    - TAB-delimited UTF-8 payload terminated by newline '\n'.
    - Background reader thread feeding a thread-safe Queue for unsolicited server pushes.
    - Message filtering and predicate matching.
    """
    def __init__(self, host: str, port: int, name: str = "Client"):
        self.host = host
        self.port = port
        self.name = name
        self.sock: Optional[socket.socket] = None
        self.rx_queue: queue.Queue = queue.Queue()
        self.running: bool = False
        self.reader_thread: Optional[threading.Thread] = None
        self.req_counter: int = 1000
        self.user_id: int = 0
        self.username: str = ""
        self.current_game_id: int = 0
        self.my_piece: str = ""
        self.all_received_msgs: List[str] = []
        self.lock = threading.Lock()

    def connect(self, timeout: float = 3.0):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.settimeout(timeout)
        self.sock.connect((self.host, self.port))
        self.running = True
        self.reader_thread = threading.Thread(target=self._reader_loop, daemon=True)
        self.reader_thread.start()

    def _reader_loop(self):
        """Continuously unpacks 4-byte BE framed messages and pushes to rx_queue."""
        buf = bytearray()
        while self.running:
            sock = self.sock
            if not sock or not self.running:
                break
            try:
                sock.settimeout(0.3)
                chunk = sock.recv(4096)
                if not chunk:
                    break
                buf.extend(chunk)

                while len(buf) >= 4:
                    payload_len = struct.unpack("!I", buf[:4])[0]
                    if len(buf) < 4 + payload_len:
                        break

                    payload_bytes = buf[4:4 + payload_len]
                    del buf[:4 + payload_len]

                    payload_str = payload_bytes.decode("utf-8", errors="replace")
                    with self.lock:
                        self.all_received_msgs.append(payload_str)
                    self.rx_queue.put(payload_str)
            except socket.timeout:
                continue
            except (ConnectionResetError, BrokenPipeError, OSError, AttributeError):
                break
        self.running = False

    @staticmethod
    def pack_frame(payload_str: str) -> bytes:
        if not payload_str.endswith("\n"):
            payload_str += "\n"
        b_pay = payload_str.encode("utf-8")
        header = struct.pack("!I", len(b_pay))
        return header + b_pay

    def send_raw(self, payload_str: str):
        if not self.sock:
            raise RuntimeError(f"[{self.name}] Socket not connected")
        wire = self.pack_frame(payload_str)
        self.sock.sendall(wire)

    def next_req_id(self) -> int:
        self.req_counter += 1
        return self.req_counter

    def drain_queue(self) -> List[str]:
        drained = []
        while not self.rx_queue.empty():
            try:
                drained.append(self.rx_queue.get_nowait())
            except queue.Empty:
                break
        return drained

    def get_received_msgs(self) -> List[str]:
        """Thread-safe snapshot copy of all received messages."""
        with self.lock:
            return list(self.all_received_msgs)

    def clear_received_msgs(self):
        """Thread-safe reset of received messages history."""
        with self.lock:
            self.all_received_msgs.clear()

    def wait_for_msg(
        self,
        cmd: Optional[str] = None,
        ref_id: Optional[int] = None,
        timeout: float = 3.0,
        predicate: Optional[Callable[[List[str]], bool]] = None
    ) -> Optional[List[str]]:
        """Scans queue for a message matching command, ref_id, and/or predicate."""
        deadline = time.time() + timeout
        unmatched = []
        result = None

        while time.time() < deadline:
            remaining = max(0.02, deadline - time.time())
            try:
                raw_msg = self.rx_queue.get(timeout=remaining)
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
                else:
                    if len(tokens) > 1:
                        try:
                            ref_match = (int(tokens[1]) == ref_id)
                        except ValueError:
                            ref_match = False
                if not ref_match:
                    match = False

            if match and predicate is not None:
                if not predicate(tokens):
                    match = False

            if match:
                result = tokens
                break
            else:
                unmatched.append(raw_msg)

        for m in unmatched:
            self.rx_queue.put(m)

        return result

    def wait_for_cmd_or_err(self, expected_cmd: str, req_id: Optional[int] = None, timeout: float = 3.0) -> Optional[List[str]]:
        """Wait for either expected command or an ERR packet."""
        deadline = time.time() + timeout
        unmatched = []
        result = None

        while time.time() < deadline:
            remaining = max(0.02, deadline - time.time())
            try:
                raw_msg = self.rx_queue.get(timeout=remaining)
            except queue.Empty:
                continue

            tokens = raw_msg.strip("\r\n").split("\t")
            msg_cmd = tokens[0] if tokens else ""

            if msg_cmd == expected_cmd:
                if req_id is not None and len(tokens) > 1:
                    try:
                        if int(tokens[1]) != req_id:
                            unmatched.append(raw_msg)
                            continue
                    except ValueError:
                        pass
                result = tokens
                break
            elif msg_cmd == "ERR":
                if req_id is not None and len(tokens) >= 4:
                    try:
                        if int(tokens[1]) != req_id:
                            unmatched.append(raw_msg)
                            continue
                    except ValueError:
                        pass
                result = tokens
                break
            else:
                unmatched.append(raw_msg)

        for m in unmatched:
            self.rx_queue.put(m)
        return result

    @staticmethod
    def parse_err(tokens: List[str]) -> Tuple[Optional[int], Optional[int], str]:
        """Returns (ref_id, err_code, err_msg) from ERR tokens."""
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
            err_msg = tokens[3] if len(tokens) > 3 else ""
            return ref_id, err_code, err_msg
        elif len(tokens) == 3:
            try:
                err_code = int(tokens[1])
            except ValueError:
                err_code = None
            return None, err_code, tokens[2]
        elif len(tokens) == 2:
            try:
                err_code = int(tokens[1])
            except ValueError:
                err_code = None
            return None, err_code, ""
        return None, None, ""

    def register(self, username: str, password: str, timeout: float = 3.0) -> Tuple[bool, List[str]]:
        req_id = self.next_req_id()
        self.send_raw(f"REGISTER\t{req_id}\t{username}\t{password}")
        resp = self.wait_for_cmd_or_err("OK", req_id=req_id, timeout=timeout)
        if resp and resp[0] == "OK":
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

    def challenge(self, target_user: str, timeout: float = 3.0) -> Tuple[bool, List[str]]:
        req_id = self.next_req_id()
        self.send_raw(f"CHALLENGE\t{req_id}\t{target_user}")
        resp = self.wait_for_cmd_or_err("OK", req_id=req_id, timeout=timeout)
        if resp and resp[0] == "OK":
            return True, resp
        return False, resp if resp else []

    def wait_for_challenge_req(self, timeout: float = 3.0) -> Optional[Tuple[int, str]]:
        msg = self.wait_for_msg("CHALLENGE_REQ", timeout=timeout)
        if msg and len(msg) >= 3:
            try:
                invite_id = int(msg[1])
                # Protocol: CHALLENGE_REQ\t<invite_id>\t<challenger_id>\t<challenger_name>
                # or:       CHALLENGE_REQ\t<invite_id>\t<challenger_name>
                if len(msg) >= 4 and msg[2].isdigit():
                    challenger = msg[3]
                else:
                    challenger = msg[2]
                return invite_id, challenger
            except ValueError:
                return None
        return None

    def respond_challenge(self, invite_id: int, accept: bool):
        resp_token = "1" if accept else "0"
        self.send_raw(f"CHALLENGE_RESP\t{invite_id}\t{resp_token}")

    def wait_for_game_start(self, timeout: float = 5.0) -> Optional[Tuple[int, str, str]]:
        msg = self.wait_for_msg("GAME_START", timeout=timeout)
        if msg and len(msg) >= 4:
            try:
                game_id = int(msg[1])
                role = msg[2]
                opp = msg[3]
                self.current_game_id = game_id
                self.my_piece = role
                return game_id, role, opp
            except ValueError:
                return None
        return None

    def send_move(self, game_id: int, seq: int, row: int, col: int, timeout: float = 3.0) -> Tuple[bool, List[str]]:
        self.send_raw(f"MOVE\t{game_id}\t{seq}\t{row}\t{col}")
        resp = self.wait_for_cmd_or_err("MOVE_ACK", req_id=game_id, timeout=timeout)
        if resp and resp[0] == "MOVE_ACK":
            return True, resp
        return False, resp if resp else []

    def wait_for_move_broadcast(self, game_id: Optional[int] = None, seq: Optional[int] = None, timeout: float = 3.0) -> Optional[List[str]]:
        def pred(tokens: List[str]) -> bool:
            if game_id is not None and len(tokens) > 1:
                try:
                    if int(tokens[1]) != game_id:
                        return False
                except ValueError:
                    return False
            if seq is not None and len(tokens) > 2:
                try:
                    if int(tokens[2]) != seq:
                        return False
                except ValueError:
                    return False
            return True
        return self.wait_for_msg("MOVE_BROADCAST", timeout=timeout, predicate=pred)

    def resign(self, game_id: int):
        self.send_raw(f"RESIGN\t{game_id}")

    def offer_draw(self, game_id: int):
        self.send_raw(f"OFFER_DRAW\t{game_id}")

    def respond_draw(self, game_id: int, accept: bool):
        resp_token = "1" if accept else "0"
        self.send_raw(f"DRAW_RESP\t{game_id}\t{resp_token}")

    def wait_for_game_over(self, game_id: Optional[int] = None, timeout: float = 5.0) -> Optional[List[str]]:
        def pred(tokens: List[str]) -> bool:
            if game_id is not None and len(tokens) > 1:
                try:
                    if int(tokens[1]) != game_id:
                        return False
                except ValueError:
                    return False
            return True
        return self.wait_for_msg("GAME_OVER", timeout=timeout, predicate=pred)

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
