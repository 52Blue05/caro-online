import os
import re
import subprocess
import threading
import time
from typing import Optional, Tuple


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
