# <APP> UI Automation Tests (Xorg)

## Tools
- `xdotool` — find window, send keys, focus
- `xwininfo` / `xprop` — window properties
- `import` (ImageMagick) — screenshots (via `scripts/screenshot_<target>.sh`)

## Checklist
1. Launch via Ashes GL; confirm the window renders and is not blank/black.
2. Compare a baseline screenshot against the native (llvmpipe) launch.
3. Exercise core UI flows (menus, dialogs, scroll, text/input, panels).
4. Check for artifacts: missing/garbled icons, flipped content, rounded corners,
   transparency/blending errors, multi-window present issues.
5. Check app/GL logs for `GL_INVALID`, `FRAMEBUFFER_INCOMPLETE`, panics, segfaults.
6. Return to a clean state and save comparison screenshots under `artifacts/`.
