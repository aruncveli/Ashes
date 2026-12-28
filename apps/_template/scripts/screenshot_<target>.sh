#!/bin/bash
# screenshot_<target>.sh - Screenshot the <APP> window
set -euo pipefail

APP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TARGET="$(basename "$APP_DIR")"
OUT="$APP_DIR/artifacts/out.png"
mkdir -p "$APP_DIR/artifacts"

WID="$(cat /tmp/"${TARGET}"_wid 2>/dev/null)" || true
if [ -z "$WID" ]; then
    echo "ERROR: No window ID. Run launch_${TARGET}.sh first."
    exit 1
fi

if ! xdotool getwindowname "$WID" >/dev/null 2>&1; then
    echo "ERROR: Window $WID no longer exists."
    exit 1
fi

xdotool windowactivate "$WID" 2>/dev/null || true
sleep 0.5
rm -f "$OUT"
import -window root -crop 960x1050+2326+30 "$OUT"
echo "Screenshot saved: $OUT ($(stat -c%s "$OUT") bytes)"
