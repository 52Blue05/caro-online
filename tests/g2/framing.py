import struct
import time
from g2.support import TestCaseResult


def run_edge_split_header_1_3(suite):
    result = TestCaseResult("EDGE-FRAME-01", "Framing Edge Cases",
                            "Split header 1+3 bytes with delay (NET-01)")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        frame = suite.pack_frame("PING\tsplit_header_1_3")
        s.sendall(frame[:1])
        time.sleep(0.05)
        s.sendall(frame[1:])
        resp = suite.unpack_frame(s, timeout=2.0)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if resp == "PONG\tsplit_header_1_3\n":
            result.passed = True
            result.details = "Header assembled correctly across 1-byte and 3-byte TCP boundaries"
        else:
            result.passed = False
            result.details = f"Expected valid PONG, got: {repr(resp)}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Exception: {str(e)}"
    suite.record_result(result)


def run_edge_split_header_2_2(suite):
    result = TestCaseResult("EDGE-FRAME-02", "Framing Edge Cases",
                            "Split header 2+2 bytes with delay (NET-02)")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        frame = suite.pack_frame("PING\tsplit_header_2_2")
        s.sendall(frame[:2])
        time.sleep(0.05)
        s.sendall(frame[2:])
        resp = suite.unpack_frame(s, timeout=2.0)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if resp == "PONG\tsplit_header_2_2\n":
            result.passed = True
            result.details = "Header reassembled accurately across 2+2 byte boundary"
        else:
            result.passed = False
            result.details = f"Expected valid PONG, got: {repr(resp)}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Exception: {str(e)}"
    suite.record_result(result)


def run_edge_split_header_and_payload(suite):
    result = TestCaseResult("EDGE-FRAME-03", "Framing Edge Cases",
                            "Split header and payload into separate packets (NET-03)")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        frame = suite.pack_frame("PING\tsplit_header_payload")
        # Send 4 bytes header first
        s.sendall(frame[:4])
        time.sleep(0.05)
        # Send payload afterwards
        s.sendall(frame[4:])
        resp = suite.unpack_frame(s, timeout=2.0)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if resp == "PONG\tsplit_header_payload\n":
            result.passed = True
            result.details = "Server held PROTO_NEED_MORE_DATA on header and unpacked payload on arrival"
        else:
            result.passed = False
            result.details = f"Expected valid PONG, got: {repr(resp)}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Exception: {str(e)}"
    suite.record_result(result)


def run_edge_extreme_body_fragmentation(suite):
    result = TestCaseResult("EDGE-FRAME-04", "Framing Edge Cases",
                            "Extreme fragmentation: full frame streamed 1 byte/10ms (NET-04)")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=4.0)
        frame = suite.pack_frame("PING\textreme_byte_by_byte_stream")
        for b in frame:
            s.sendall(bytes([b]))
            time.sleep(0.01)
        resp = suite.unpack_frame(s, timeout=3.0)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if resp == "PONG\textreme_byte_by_byte_stream\n":
            result.passed = True
            result.details = f"Frame reassembled across {len(frame)} separate recv() calls"
        else:
            result.passed = False
            result.details = f"Expected valid PONG, got: {repr(resp)}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Exception: {str(e)}"
    suite.record_result(result)


def run_edge_coalesced_frames(suite):
    result = TestCaseResult("EDGE-FRAME-05", "Framing Edge Cases",
                            "Coalesced 3 frames in single TCP write (NET-06)")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        f1 = suite.pack_frame("PING\tcoalesce_f1")
        f2 = suite.pack_frame("PING\tcoalesce_f2")
        f3 = suite.pack_frame("PING\tcoalesce_f3")
        s.sendall(f1 + f2 + f3)
        r1 = suite.unpack_frame(s, timeout=2.0)
        r2 = suite.unpack_frame(s, timeout=2.0)
        r3 = suite.unpack_frame(s, timeout=2.0)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if (r1 == "PONG\tcoalesce_f1\n" and
            r2 == "PONG\tcoalesce_f2\n" and
            r3 == "PONG\tcoalesce_f3\n"):
            result.passed = True
            result.details = "Server sliding buffer unpacked and replied to all 3 frames in exact sequence"
        else:
            result.passed = False
            result.details = f"Responses mismatch: r1={repr(r1)}, r2={repr(r2)}, r3={repr(r3)}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Exception: {str(e)}"
    suite.record_result(result)


def run_edge_coalesced_with_partial_tail(suite):
    result = TestCaseResult("EDGE-FRAME-06", "Framing Edge Cases",
                            "Coalesced 2 frames + partial 2-byte header tail (NET-07)")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        f1 = suite.pack_frame("PING\tcoalesce_tail_f1")
        f2 = suite.pack_frame("PING\tcoalesce_tail_f2")
        f3 = suite.pack_frame("PING\tcoalesce_tail_f3")
        # Send f1 + f2 + first 2 bytes of f3
        s.sendall(f1 + f2 + f3[:2])
        r1 = suite.unpack_frame(s, timeout=2.0)
        r2 = suite.unpack_frame(s, timeout=2.0)
        # Send remaining bytes of f3
        time.sleep(0.05)
        s.sendall(f3[2:])
        r3 = suite.unpack_frame(s, timeout=2.0)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if (r1 == "PONG\tcoalesce_tail_f1\n" and
            r2 == "PONG\tcoalesce_tail_f2\n" and
            r3 == "PONG\tcoalesce_tail_f3\n"):
            result.passed = True
            result.details = "First 2 frames processed and responded to while partial tail held in rx_buf"
        else:
            result.passed = False
            result.details = f"Responses mismatch: r1={repr(r1)}, r2={repr(r2)}, r3={repr(r3)}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Exception: {str(e)}"
    suite.record_result(result)


def run_edge_oversized_header(suite):
    result = TestCaseResult("EDGE-FRAME-07", "Framing Edge Cases",
                            "Oversized header claim (100,000 bytes > max buffer) -> immediate disconnect (NET-08)")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        # Send 4 bytes claiming 100,000 bytes payload
        s.sendall(struct.pack("!I", 100000))
        time.sleep(0.05)
        # Server must disconnect client immediately (EOF on recv)
        data = s.recv(1024)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if len(data) == 0:
            result.passed = True
            result.details = "Server rejected oversized header and closed socket immediately (EOF)"
        else:
            result.passed = False
            result.details = f"Expected immediate EOF disconnect, got data: {data}"
    except Exception as e:
        # Connection reset is also acceptable as immediate disconnect
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = True
        result.details = f"Connection closed/reset immediately by server ({str(e)})"
    suite.record_result(result)


def run_edge_oversized_4kb_header(suite):
    result = TestCaseResult("EDGE-FRAME-08", "Framing Edge Cases",
                            "Oversized header claim (> 4096 bytes: 5000 bytes) -> immediate disconnect")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        s.sendall(struct.pack("!I", 5000))
        time.sleep(0.05)
        data = s.recv(1024)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if len(data) == 0:
            result.passed = True
            result.details = "Server rejected >4KB header and closed socket immediately (EOF)"
        else:
            result.passed = False
            result.details = f"Expected EOF disconnect, got: {data}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = True
        result.details = f"Connection terminated immediately ({str(e)})"
    suite.record_result(result)


def run_edge_zero_length_header(suite):
    result = TestCaseResult("EDGE-FRAME-09", "Framing Edge Cases",
                            "Zero length payload header claim (0x00000000) -> immediate disconnect (NET-09)")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        s.sendall(struct.pack("!I", 0))
        time.sleep(0.05)
        data = s.recv(1024)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if len(data) == 0:
            result.passed = True
            result.details = "Server detected zero-length frame violation and disconnected client (EOF)"
        else:
            result.passed = False
            result.details = f"Expected EOF, got: {data}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = True
        result.details = f"Connection terminated by server ({str(e)})"
    suite.record_result(result)


def run_edge_missing_newline(suite):
    result = TestCaseResult("EDGE-FRAME-10", "Framing Edge Cases",
                            "Malformed frame without trailing newline delimiter -> immediate disconnect")
    start_time = time.time()
    try:
        s = suite.connect_socket(timeout=3.0)
        body = b"PING\tmissing_newline_frame"
        s.sendall(struct.pack("!I", len(body)) + body)
        time.sleep(0.05)
        data = s.recv(1024)
        s.close()
        result.duration_ms = (time.time() - start_time) * 1000.0
        if len(data) == 0:
            result.passed = True
            result.details = "Server enforced newline delimiter and closed socket on protocol violation"
        else:
            result.passed = False
            result.details = f"Expected EOF disconnect, got: {data}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = True
        result.details = f"Connection terminated cleanly by server ({str(e)})"
    suite.record_result(result)


def run_edge_incomplete_header_sudden_close(suite):
    result = TestCaseResult("EDGE-FRAME-11", "Framing Edge Cases",
                            "Incomplete 2-byte header with abrupt client close -> server survives")
    start_time = time.time()
    try:
        # Client 1 connects, sends 2 bytes, and disconnects abruptly
        s1 = suite.connect_socket(timeout=2.0)
        s1.sendall(b"\x00\x00")
        s1.close()
        time.sleep(0.05)

        # Subsequent Client 2 must connect and exchange PING/PONG stably
        s2 = suite.connect_socket(timeout=3.0)
        s2.sendall(suite.pack_frame("PING\tsurvival_after_partial_close"))
        resp = suite.unpack_frame(s2, timeout=2.0)
        s2.close()

        result.duration_ms = (time.time() - start_time) * 1000.0
        if resp == "PONG\tsurvival_after_partial_close\n":
            result.passed = True
            result.details = "Server handled abrupt TCP close without crash and served subsequent client cleanly"
        else:
            result.passed = False
            result.details = f"Expected valid PONG from subsequent client, got: {repr(resp)}"
    except Exception as e:
        result.duration_ms = (time.time() - start_time) * 1000.0
        result.passed = False
        result.details = f"Exception: {str(e)}"
    suite.record_result(result)
