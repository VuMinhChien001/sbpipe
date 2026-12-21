#!/bin/bash
set -euo pipefail

GUEST="student@localhost"
PORT="2222"
REMOTE_DIR="/home/student"

echo "=================================="
echo "       SBPIPE TEST SUITE"
echo "=================================="

echo "[1/3] Copying test scripts to QEMU..."

scp -P "$PORT" tests/stress_sbpipe.py \
    "$GUEST:$REMOTE_DIR/stress_sbpipe.py"

scp -P "$PORT" scripts/check_module.sh \
    "$GUEST:$REMOTE_DIR/check_module.sh"

echo "[2/3] Checking module and devices..."

ssh -t -p "$PORT" "$GUEST" \
    "sudo bash $REMOTE_DIR/check_module.sh"

echo "[3/3] Running stress test..."

ssh -t -p "$PORT" "$GUEST" \
    "sudo python3 $REMOTE_DIR/stress_sbpipe.py"

echo "=================================="
echo "       ALL TESTS: PASS"
echo "=================================="
