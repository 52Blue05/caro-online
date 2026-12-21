#!/bin/bash
set -e
PORT=9300
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
cd "$BASE_DIR"

if command -v fuser >/dev/null 2>&1 && fuser -s "${PORT}/tcp" 2>/dev/null; then
    echo "Port $PORT is busy. Stop the other server or choose another port." >&2
    exit 1
fi
sleep 0.2

./bin/caro_server -p "$PORT" -d :memory: > /tmp/caro_srv.log 2>&1 &
SRV_PID=$!
sleep 0.5

cleanup() {
    kill -TERM "$SRV_PID" 2>/dev/null || true
    wait "$SRV_PID" 2>/dev/null || true
}
trap cleanup EXIT

python3 tests/extra/test_challenger_network.py --port "$PORT" --pid "$SRV_PID"
