# Goal

Make `<APP>` (a Vulkan-only app) function flawlessly over OpenGL on this machine
via the Ashes compatibility layer.

Ashes lives at the repo root; everything specific to this app lives in
`apps/<target>/`.

# Iteration

1. Read `apps/<target>/summary.md` (cumulative status / fixes / dead ends) and
   `apps/<target>/next.md` (next goal).
2. Investigate, patch Ashes, rebuild, launch via `apps/<target>/scripts/`,
   operate the app per `apps/<target>/ui-tests.md`, and validate with a
   screenshot in `apps/<target>/artifacts/`.
3. On pause, update `summary.md` and `next.md` with enough detail to resume,
   then ask the user whether to continue.

# Lifecycle scripts

Use `apps/<target>/scripts/` exclusively (no raw pkill/xdotool/import):

- `bash apps/<target>/scripts/kill_<target>.sh`
- `bash apps/<target>/scripts/launch_<target>.sh` (Ashes GL)
- `bash apps/<target>/scripts/launch_<target>_native.sh` (llvmpipe, for comparison)
- `bash apps/<target>/scripts/screenshot_<target>.sh` → `apps/<target>/artifacts/out.png`
- `bash apps/<target>/scripts/test_<target>.sh` (full build → launch → screenshot)

# Reference

See the root `README.md` for tested applications and known limitations. Local
target notes and the shared wgpu source at `reference/wgpu-trunk/` may be
available, but are not included in a fresh checkout.
