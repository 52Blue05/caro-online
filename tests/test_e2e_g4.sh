#!/bin/bash
# ==============================================================================
# tests/test_e2e_g4.sh - Automated Opaque-Box E2E Runner for Week 4 (G4)
# Caro Online C11/Linux - 4-Tier Automated E2E Test Suite (81 Tests)
# ==============================================================================

set -eo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
PORT=9410
INVITE_TIMEOUT="1.0"
TIER="all"
NO_BUILD=0

usage() {
    cat <<EOF
Usage: $0 [OPTIONS]
  --invite-timeout <val>   Invite expiration timeout in seconds (default: 1.0)
  --tier <1|2|3|4|all>     Run specific tier or all tiers (default: all)
  --port <port>            Primary server port (default: 9410; crash port = port+1)
  --no-build               Accepted for parity; script never runs make clean/all
  -h, --help               Show this help message
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --invite-timeout)
            if [ $# -lt 2 ]; then
                echo "[-] Error: --invite-timeout requires a value" >&2
                exit 2
            fi
            INVITE_TIMEOUT="$2"
            shift 2
            ;;
        --tier)
            if [ $# -lt 2 ]; then
                echo "[-] Error: --tier requires a value (1|2|3|4|all)" >&2
                exit 2
            fi
            TIER="$2"
            shift 2
            ;;
        --port)
            if [ $# -lt 2 ]; then
                echo "[-] Error: --port requires a value" >&2
                exit 2
            fi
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

case "$TIER" in
    1|2|3|4|all) ;;
    *)
        echo "[-] Error: Invalid --tier '$TIER' (must be 1, 2, 3, 4, or all)" >&2
        exit 2
        ;;
esac

CRASH_PORT=$((PORT + 1))
DB_FILE="$BASE_DIR/tests/test_e2e_g4.db"
CRASH_DB="$BASE_DIR/tests/test_e2e_g4_crash.db"
CRASH_PID_FILE="$BASE_DIR/tests/test_e2e_g4_crash.pid"
LOG_FILE="$BASE_DIR/tests/test_e2e_g4_results.log"
SERVER_LOG="$BASE_DIR/tests/test_e2e_g4_server.log"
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
        local max_wait=30
        while kill -0 "$pid" 2>/dev/null && [ "$wait_count" -lt "$max_wait" ]; do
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
            echo "[!] Port $port/tcp still busy after 2s; sending SIGKILL via fuser..."
            fuser -k -s "${port}/tcp" 2>/dev/null || true
            sleep 0.2
        fi
    fi
}

cleanup() {
    trap - EXIT
    echo "-----------------------------------------------------------------"
    echo "[*] Cleaning up G4 E2E servers and temporary databases..."
    stop_pid_gracefully "${SERVER_PID:-}" "main caro_server"
    if [ -f "$CRASH_PID_FILE" ]; then
        CRASH_PID="$(cat "$CRASH_PID_FILE" 2>/dev/null || true)"
        stop_pid_gracefully "${CRASH_PID:-}" "crash-test caro_server"
    fi
    rm -f "$DB_FILE" "$DB_FILE-wal" "$DB_FILE-shm"
    rm -f "$CRASH_DB" "$CRASH_DB-wal" "$CRASH_DB-shm" "$CRASH_PID_FILE"
    echo "[+] G4 E2E cleanup completed."
}
trap cleanup EXIT

echo "================================================================="
echo "   CARO ONLINE C11/LINUX - WEEK 4 (G4) E2E TEST SUITE RUNNER     "
echo "================================================================="
echo "Working directory : $BASE_DIR"
echo "Server target     : 127.0.0.1:$PORT (crash sub-port: $CRASH_PORT)"
echo "Database file     : $DB_FILE"
echo "Crash DB file     : $CRASH_DB"
echo "Results log       : $LOG_FILE"
echo "Server log        : $SERVER_LOG"
echo "Invite timeout    : ${INVITE_TIMEOUT}s"
echo "Tier filter       : $TIER"
echo "Timestamp         : $(date -u '+%Y-%m-%dT%H:%M:%SZ')"
echo "================================================================="

# 1. Verify pre-built binaries exist (never run make clean/all)
if [ ! -x "$SERVER_BIN" ] || [ ! -x "$CLIENT_BIN" ]; then
    echo "[-] Error: Pre-built binaries not found or not executable:" >&2
    echo "    Expected: $SERVER_BIN and $CLIENT_BIN" >&2
    echo "    Please build them first with: make dirs && make server && make client" >&2
    exit 1
fi

if ! command -v python3 >/dev/null 2>&1; then
    echo "[-] Error: python3 is required to run tests/test_e2e_g4_suite.py" >&2
    exit 1
fi

# 2. Clear stale ports, DBs, crash PID file, and server log; ensure logs/ exists
echo "[*] Step 1: Clearing ports ($PORT, $CRASH_PORT) and cleaning stale E2E DB/log state..."
clear_port_if_busy "$PORT"
clear_port_if_busy "$CRASH_PORT"
rm -f "$DB_FILE" "$DB_FILE-wal" "$DB_FILE-shm"
rm -f "$CRASH_DB" "$CRASH_DB-wal" "$CRASH_DB-shm" "$CRASH_PID_FILE"
rm -f "$SERVER_LOG"
mkdir -p "$BASE_DIR/logs"

# 3. Launch primary G4 E2E caro_server instance
echo "[*] Step 2: Launching caro_server on 127.0.0.1:$PORT..."
CARO_INVITE_TIMEOUT="$INVITE_TIMEOUT" "$SERVER_BIN" -h 127.0.0.1 -p "$PORT" -d "$DB_FILE" > "$SERVER_LOG" 2>&1 &
SERVER_PID=$!

# Poll TCP readiness (up to 5s) while verifying process stays alive
READY=0
for _ in $(seq 1 50); do
    if ! kill -0 "$SERVER_PID" 2>/dev/null; then
        echo "[-] Error: caro_server (PID $SERVER_PID) died during startup." >&2
        if [ -s "$SERVER_LOG" ]; then
            echo "[-] Server log output ($SERVER_LOG):" >&2
            cat "$SERVER_LOG" >&2
        fi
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
    if [ -s "$SERVER_LOG" ]; then
        echo "[-] Server log output ($SERVER_LOG):" >&2
        cat "$SERVER_LOG" >&2
    fi
    exit 1
fi
echo "[+] caro_server ready with PID: $SERVER_PID (logging to $SERVER_LOG)"

# 4. Execute Python 4-tier E2E test suite
echo "-----------------------------------------------------------------"
echo "[*] Step 3: Running tests/test_e2e_g4_suite.py (--tier $TIER)..."
TEST_STATUS=0
python3 "$BASE_DIR/tests/test_e2e_g4_suite.py" \
    --host 127.0.0.1 \
    --port "$PORT" \
    --db "$DB_FILE" \
    --pid "$SERVER_PID" \
    --server-bin "$SERVER_BIN" \
    --client-bin "$CLIENT_BIN" \
    --log "$LOG_FILE" \
    --invite-timeout "$INVITE_TIMEOUT" \
    --tier "$TIER" \
    --crash-port "$CRASH_PORT" \
    --crash-db "$CRASH_DB" \
    --crash-pid-file "$CRASH_PID_FILE" || TEST_STATUS=$?

echo "-----------------------------------------------------------------"
if [ "$TEST_STATUS" -eq 0 ]; then
    echo "[+] SUCCESS: Week 4 (G4) E2E tests passed cleanly (Exit Code: 0)!"
    echo "[+] Results log : $LOG_FILE"
    echo "[+] Server log  : $SERVER_LOG"
else
    echo "[-] FAILURE: Week 4 (G4) E2E suite failed (Exit Code: $TEST_STATUS)."
    echo "[-] Results log : $LOG_FILE"
    echo "[-] Server log  : $SERVER_LOG"
    if [ -s "$SERVER_LOG" ]; then
        echo "[-] Last 30 lines of server log ($SERVER_LOG):"
        tail -n 30 "$SERVER_LOG" 2>/dev/null || true
    fi
fi
echo "================================================================="

exit "$TEST_STATUS"
