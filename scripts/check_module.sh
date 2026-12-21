#!/bin/bash
set -euo pipefail

echo "===== SBPIPE MODULE CHECK ====="

if ! lsmod | grep -q '^sbpipe'; then
    echo "FAIL: sbpipe module is not loaded"
    exit 1
fi

echo "[PASS] Module is loaded"

for dev in /dev/sbpipe0 /dev/sbpipe1; do
    if [[ ! -c "$dev" ]]; then
        echo "FAIL: Missing device $dev"
        exit 1
    fi
    echo "[PASS] Device exists: $dev"
done

capacity=$(cat /sys/module/sbpipe/parameters/capacity)

echo "Capacity: $capacity"

if [[ "$capacity" -le 0 ]]; then
    echo "FAIL: Invalid capacity"
    exit 1
fi

if dmesg | grep -Ei 'BUG:|WARNING:|Oops:|kernel panic'; then
    echo "FAIL: Kernel error detected"
    exit 1
fi

echo "[PASS] No serious kernel errors detected"
echo "MODULE CHECK: PASS"
