import os
import sys
import time


COLOR_GREEN = "\033[92m"
COLOR_RED = "\033[91m"
COLOR_YELLOW = "\033[93m"
COLOR_BLUE = "\033[94m"
COLOR_CYAN = "\033[96m"
COLOR_RESET = "\033[0m"


class TestLogger:
    """Handles logging to both stdout and persistent log file."""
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


class TestCaseResult:
    """Data record for standardized test result tracking."""
    def __init__(self, case_id: str, group: str, description: str):
        self.case_id = case_id
        self.group = group
        self.description = description
        self.passed = False
        self.duration_ms = 0.0
        self.details = ""
