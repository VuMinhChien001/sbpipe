#!/bin/bash
set -euo pipefail

GUEST="student@localhost"
PORT="2222"
REMOTE_DIR="/home/student"

echo "===== SBPIPE STRESS TEST ====="

echo "[1/2] Copying test to QEMU..."
scp -P "$PORT" tests/stress_sbpipe.py \
    "$GUEST:$REMOTE_DIR/stress_sbpipe.py"

echo "[2/2] Running stress test on QEMU..."
ssh -t -p "$PORT" "$GUEST" \
    "sudo python3 $REMOTE_DIR/stress_sbpipe.py"

echo "===== STRESS TEST COMPLETED ====="
