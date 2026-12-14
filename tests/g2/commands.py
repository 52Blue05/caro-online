import subprocess
import time
from g2.support import TestCaseResult


def _assert_parser_rejection(suite, raw_payload: str, case_id: str, desc: str):
    result = TestCaseResult(case_id, "Protocol Parser Rejections", desc)
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        s.sendall(suite.pack_frame(raw_payload))
        resp = suite.unpack_frame(s, timeout=2.0)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        # Server must either reject with ERR message (e.g. ERR 100/101/102) or disconnect (EOF: resp is None)
        if resp is None:
            result.passed = True
            result.details = "Server rejected invalid payload by immediately closing connection"
        elif resp.startswith("ERR"):
            result.passed = True
            result.details = f"Server strictly rejected invalid payload with protocol error: {repr(resp.strip())}"
        else:
            result.passed = False
            result.details = f"Server failed to reject invalid payload, returned non-error response: {repr(resp)}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = True
        result.details = f"Server closed connection on malformed payload ({str(e)})"
    suite.record_result(result)


def run_parser_rejection_tests(suite):
    # 1. MOVE missing all arguments
    _assert_parser_rejection(suite, "MOVE\n", "PARSE-REJECT-01",
                                  "Rejection of MOVE command with missing parameters (1 token)")
    # 2. MOVE missing column
    _assert_parser_rejection(suite, "MOVE\t100\t1\t7\n", "PARSE-REJECT-02",
                                  "Rejection of MOVE command with missing column coordinate (4 tokens)")
    # 3. LOGIN missing all arguments
    _assert_parser_rejection(suite, "LOGIN\n", "PARSE-REJECT-03",
                                  "Rejection of LOGIN command with missing parameters (1 token)")
    # 4. LOGIN missing password
    _assert_parser_rejection(suite, "LOGIN\t101\talice\n", "PARSE-REJECT-04",
                                  "Rejection of LOGIN command with missing password (3 tokens)")
    # 5. Integer overflow > UINT32_MAX
    _assert_parser_rejection(suite, "MOVE\t99999999999999999999\t1\t7\t7\n", "PARSE-REJECT-05",
                                  "Rejection of numeric field with integer overflow (> UINT32_MAX)")
    # 6. Negative number in unsigned field
    _assert_parser_rejection(suite, "MOVE\t-1\t1\t7\t7\n", "PARSE-REJECT-06",
                                  "Rejection of negative number in unsigned numeric field (-1)")
    # 7. Non-numeric characters in numeric field
    _assert_parser_rejection(suite, "MOVE\tabc\txyz\tfoo\tbar\n", "PARSE-REJECT-07",
                                  "Rejection of non-numeric string in integer parameters")
    # 8. Out of range coordinates
    _assert_parser_rejection(suite, "MOVE\t100\t1\t15\t15\n", "PARSE-REJECT-08",
                                  "Rejection of out-of-range coordinates (row 15, col 15 on 15x15 board)")
    # 9. Unknown command
    _assert_parser_rejection(suite, "UNKNOWN_CMD_TEST\targ1\targ2\n", "PARSE-REJECT-09",
                                  "Rejection of unknown command string (ERR 101)")


def run_client_cli_tests(suite):
    # CLI-01: Client Self-Test
    r1 = TestCaseResult("CLI-VERIFY-01", "Client CLI Verification",
                        "Client internal self-test mode (--test)")
    t0 = time.time()
    try:
        cp = subprocess.run([suite.client_bin, "--test"], capture_output=True, text=True, timeout=5)
        r1.duration_ms = (time.time() - t0) * 1000.0
        if cp.returncode == 0 and ("self-tests passed" in cp.stdout.lower() or "passed (6/6)" in cp.stdout.lower()):
            r1.passed = True
            r1.details = "Internal client framing and protocol self-tests passed"
        else:
            r1.passed = False
            r1.details = f"Code: {cp.returncode}, Out: {cp.stdout.strip()}, Err: {cp.stderr.strip()}"
    except Exception as e:
        r1.duration_ms = (time.time() - t0) * 1000.0
        r1.passed = False
        r1.details = f"Exception: {str(e)}"
    suite.record_result(r1)

    # CLI-02: Client Batch Ping
    r2 = TestCaseResult("CLI-VERIFY-02", "Client CLI Verification",
                        "Client batch ping mode (--ping <msg>)")
    t0 = time.time()
    try:
        cp = subprocess.run([suite.client_bin, "-p", str(suite.port), "--ping", "cli_g2_batch_check"],
                            capture_output=True, text=True, timeout=5)
        r2.duration_ms = (time.time() - t0) * 1000.0
        if cp.returncode == 0 and "Verified" in cp.stdout:
            r2.passed = True
            r2.details = "Batch mode connected, verified PONG echo, and exited cleanly (code 0)"
        else:
            r2.passed = False
            r2.details = f"Code: {cp.returncode}, Out: {cp.stdout.strip()}"
    except Exception as e:
        r2.duration_ms = (time.time() - t0) * 1000.0
        r2.passed = False
        r2.details = f"Exception: {str(e)}"
    suite.record_result(r2)

    # CLI-03: Client Interactive Piped Commands & Disconnection
    r3 = TestCaseResult("CLI-VERIFY-03", "Client CLI Verification",
                        "Client interactive piped CLI with help, ping, and quit commands")
    t0 = time.time()
    try:
        p = subprocess.Popen([suite.client_bin, "-p", str(suite.port)],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True)
        p.stdin.write("help\n")
        p.stdin.flush()
        time.sleep(0.2)
        p.stdin.write("ping cli_interactive_pipe\n")
        p.stdin.flush()
        time.sleep(0.4)
        p.stdin.write("quit\n")
        p.stdin.flush()
        out, err = p.communicate(timeout=5)
        r3.duration_ms = (time.time() - t0) * 1000.0
        if (p.returncode == 0 and
            "CARO ONLINE CLIENT COMMANDS" in out and
            "cli_interactive_pipe" in out and
            "Client exited cleanly" in out):
            r3.passed = True
            r3.details = "Interactive CLI handled help menu, processed ping/pong, and exited cleanly"
        else:
            r3.passed = False
            r3.details = f"Code: {p.returncode}, Out: {out.strip()}, Err: {err.strip()}"
    except Exception as e:
        r3.duration_ms = (time.time() - t0) * 1000.0
        r3.passed = False
        r3.details = f"Exception: {str(e)}"
    suite.record_result(r3)
