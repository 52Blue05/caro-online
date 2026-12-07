#!/bin/bash
# ==============================================================================
# tests/test_g5.sh - Automated Week 5 (G5) Load, Contention & CLI E2E Runner
# Caro Online C11/Linux - T5H1 (20-client/10-match), T5H2 (Contention), T5H3 (CLI+ss)
# ==============================================================================

set -eo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
PORT=9510
INVITE_TIMEOUT="1.0"
DURATION="15"
SECTION="all"
NO_BUILD=0

usage() {
    cat <<EOF
Usage: $0 [OPTIONS]
  --duration <sec>         T5H1 load test duration in seconds (default: 15; e.g. 1800 for 30m soak)
  --invite-timeout <val>   Invite expiration timeout in seconds (default: 1.0)
  --section <all|t5h1|t5h2|t5h3>  Run specific section or all (default: all)
  --port <port>            Server port (default: 9510)
  --no-build               Accepted for parity; script uses pre-built binaries
  -h, --help               Show this help message
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --duration)
            [ $# -ge 2 ] || { echo "[-] Error: --duration requires a value" >&2; exit 2; }
            DURATION="$2"
            shift 2
            ;;
        --invite-timeout)
            [ $# -ge 2 ] || { echo "[-] Error: --invite-timeout requires a value" >&2; exit 2; }
            INVITE_TIMEOUT="$2"
            shift 2
            ;;
        --section)
            [ $# -ge 2 ] || { echo "[-] Error: --section requires a value" >&2; exit 2; }
            SECTION="$2"
            shift 2
            ;;
        --port)
            [ $# -ge 2 ] || { echo "[-] Error: --port requires a value" >&2; exit 2; }
            PORT="$2"
            shift 2
            ;;
        --no-build)
            NO_BUILD=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "[-] Error: Unknown argument '$1'" >&2
            usage >&2
            exit 2
            ;;
    esac
done

DB_FILE="$BASE_DIR/tests/test_g5.db"
LOG_FILE="$BASE_DIR/tests/g5_results.log"
SS_LOG="$BASE_DIR/tests/g5_ss.log"
SERVER_LOG="$BASE_DIR/tests/test_g5_server.log"
SERVER_BIN="$BASE_DIR/bin/caro_server"
CLIENT_BIN="$BASE_DIR/bin/caro_client"
SERVER_PID=""

cd "$BASE_DIR"

stop_pid_gracefully() {
    local pid="$1"
    local label="$2"
    if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
        echo "[*] Sending SIGTERM to $label (PID: $pid)..."
        kill -TERM "$pid" 2>/dev/null || true
        local wait_count=0
        while kill -0 "$pid" 2>/dev/null && [ "$wait_count" -lt 30 ]; do
            sleep 0.1
            wait_count=$((wait_count + 1))
        done
        if kill -0 "$pid" 2>/dev/null; then
            echo "[!] Warning: $label (PID: $pid) did not stop within 3s; sending SIGKILL..."
            kill -KILL "$pid" 2>/dev/null || true
            sleep 0.1
        fi
        wait "$pid" 2>/dev/null || true
    fi
}

clear_port_if_busy() {
    local port="$1"
    if ! command -v fuser >/dev/null 2>&1; then
        return 0
    fi
    if fuser -s "${port}/tcp" 2>/dev/null; then
        echo "[*] Port $port/tcp is in use; sending SIGTERM via fuser..."
        fuser -k -s -TERM "${port}/tcp" 2>/dev/null || true
        local wait_count=0
        while fuser -s "${port}/tcp" 2>/dev/null && [ "$wait_count" -lt 20 ]; do
            sleep 0.1
            wait_count=$((wait_count + 1))
        done
        if fuser -s "${port}/tcp" 2>/dev/null; then
            fuser -k -s -KILL "${port}/tcp" 2>/dev/null || true
            sleep 0.2
        fi
    fi
}

cleanup() {
    trap - EXIT
    echo "-----------------------------------------------------------------"
    echo "[*] Cleaning up G5 caro_server and temporary DB..."
    stop_pid_gracefully "${SERVER_PID:-}" "g5 caro_server"
    rm -f "$DB_FILE" "$DB_FILE-wal" "$DB_FILE-shm"
    echo "[+] G5 cleanup completed."
}
trap cleanup EXIT

echo "================================================================="
echo "   CARO ONLINE C11/LINUX - WEEK 5 (G5) LOAD & E2E TEST RUNNER    "
echo "================================================================="
echo "Working directory : $BASE_DIR"
echo "Server target     : 127.0.0.1:$PORT"
echo "Database file     : $DB_FILE"
echo "Results log       : $LOG_FILE"
echo "Socket log        : $SS_LOG"
echo "Server log        : $SERVER_LOG"
echo "Load duration     : ${DURATION}s"
echo "Invite timeout    : ${INVITE_TIMEOUT}s"
echo "Section filter    : $SECTION"
echo "================================================================="

if [ ! -x "$SERVER_BIN" ] || [ ! -x "$CLIENT_BIN" ]; then
    echo "[-] Error: Pre-built binaries not found ($SERVER_BIN, $CLIENT_BIN)." >&2
    exit 1
fi

clear_port_if_busy "$PORT"
rm -f "$DB_FILE" "$DB_FILE-wal" "$DB_FILE-shm" "$SERVER_LOG"
mkdir -p "$BASE_DIR/logs"

echo "[*] Launching caro_server on 127.0.0.1:$PORT..."
CARO_INVITE_TIMEOUT="$INVITE_TIMEOUT" "$SERVER_BIN" -h 127.0.0.1 -p "$PORT" -d "$DB_FILE" > "$SERVER_LOG" 2>&1 &
SERVER_PID=$!

READY=0
for _ in $(seq 1 50); do
    if ! kill -0 "$SERVER_PID" 2>/dev/null; then
        echo "[-] Error: caro_server died during startup." >&2
        cat "$SERVER_LOG" >&2 || true
        exit 1
    fi
    if python3 -c "import socket; s = socket.create_connection(('127.0.0.1', $PORT), timeout=0.2); s.close()" 2>/dev/null; then
        READY=1
        break
    fi
    sleep 0.1
done

if [ "$READY" -ne 1 ]; then
    echo "[-] Error: caro_server did not become ready on 127.0.0.1:$PORT within 5s." >&2
    cat "$SERVER_LOG" >&2 || true
    exit 1
fi
echo "[+] caro_server ready (PID: $SERVER_PID)"

TEST_STATUS=0
python3 "$BASE_DIR/tests/test_g5_suite.py" \
    --host 127.0.0.1 \
    --port "$PORT" \
    --db "$DB_FILE" \
    --pid "$SERVER_PID" \
    --client-bin "$CLIENT_BIN" \
    --log "$LOG_FILE" \
    --ss-log "$SS_LOG" \
    --invite-timeout "$INVITE_TIMEOUT" \
    --duration "$DURATION" \
    --section "$SECTION" || TEST_STATUS=$?

echo "-----------------------------------------------------------------"
if [ "$TEST_STATUS" -eq 0 ]; then
    echo "[+] SUCCESS: Week 5 (G5) suite passed cleanly (Exit Code: 0)!"
else
    echo "[-] FAILURE: Week 5 (G5) suite failed (Exit Code: $TEST_STATUS)."
    tail -n 30 "$SERVER_LOG" 2>/dev/null || true
fi
echo "================================================================="

exit "$TEST_STATUS"
