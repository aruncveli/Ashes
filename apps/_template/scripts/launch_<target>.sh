#!/bin/bash
# launch_<target>.sh - Launch <APP> with the Ashes GL ICD
set -euo pipefail

APP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO_ROOT="$(cd "$APP_DIR/../.." && pwd)"
TARGET="$(basename "$APP_DIR")"

APP_BIN="${APP_BIN:-<app-binary>}"
APP_PROCESS_PATTERN="${APP_PROCESS_PATTERN:-$APP_BIN}"
APP_ARGS="${APP_ARGS:-}"
WINDOW_POS="${WINDOW_POS:-2326 30}"
WINDOW_SIZE="${WINDOW_SIZE:-960 1050}"

if pgrep -f "$APP_PROCESS_PATTERN" >/dev/null 2>&1; then
    echo "ERROR: <APP> already running. Run kill_${TARGET}.sh first."
    exit 1
fi

echo "=== Launching <APP> with Ashes GL ==="
VK_ICD_FILENAMES="$REPO_ROOT/binaries/amd64/Release/lib/ashesGlRenderer_icd.json" \
VK_LOADER_LAYERS_DISABLE="VK_LAYER_MESA_device_select" \
"$APP_BIN" $APP_ARGS &>"$APP_DIR/artifacts/${TARGET}_ashes.log" &
APP_PID=$!

echo "=== Waiting for window ==="
WID=""
for i in $(seq 1 20); do
    sleep 1
    WID=$(xdotool search --pid "$APP_PID" 2>/dev/null | head -1) || true
    if [ -n "$WID" ]; then
        echo "Window $WID found after ${i}s"
        break
    fi
done

if [ -z "$WID" ]; then
    echo "ERROR: No window found after 20s"
    cat "$APP_DIR/artifacts/${TARGET}_ashes.log"
    exit 1
fi

xdotool windowmove "$WID" $WINDOW_POS 2>/dev/null || true
xdotool windowsize "$WID" $WINDOW_SIZE 2>/dev/null || true
xdotool windowactivate "$WID"
sleep 2

echo "$APP_PID" > /tmp/"${TARGET}"_pid
echo "$WID" > /tmp/"${TARGET}"_wid
echo "=== <APP> launched (pid $APP_PID, window $WID) ==="
