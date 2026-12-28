#!/bin/bash
# kill_<target>.sh - Kill all <APP> instances and clean up
set -euo pipefail

APP_PROCESS_PATTERN="${APP_PROCESS_PATTERN:-<app-binary>}"

echo "=== Killing <APP> ==="
pkill -9 -f "$APP_PROCESS_PATTERN" 2>/dev/null || true
sleep 2
echo "=== <APP> killed ==="
