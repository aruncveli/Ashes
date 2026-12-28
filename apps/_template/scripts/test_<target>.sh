#!/bin/bash
# test_<target>.sh - Full cycle: build -> launch <APP> -> screenshot
set -euo pipefail

APP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO_ROOT="$(cd "$APP_DIR/../.." && pwd)"
TARGET="$(basename "$APP_DIR")"

bash "$APP_DIR/scripts/kill_${TARGET}.sh"
echo "=== Building ==="
cmake --build "$REPO_ROOT/build/release" --target ashesGlRenderer
bash "$APP_DIR/scripts/launch_${TARGET}.sh"
bash "$APP_DIR/scripts/screenshot_${TARGET}.sh"
