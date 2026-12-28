# Rune GPU regressions

`591bc516-regressions.patch` preserves every local test change made against
[Rune](https://github.com/anomalyco/rune) revision
`591bc516d500b169855c176a50eab40f38c11dec`. It contains no Rune production
changes. The patch covers:

- Vertex-buffer recreation across multiple pipelines, including signal-slot
  reuse; texture sampling after a different sampler; and a nearest-filter control.
- Whole-image and partial array-layer clears, including remaining mips/layers.
- Partial-damage versus full redraw, glyph atlas rest and growth (with and
  without texture copies), repeated glyph/rectangle scenes, and successive and
  in-flight instance updates.

The buffer-recreation test checks and prints whether the driver reused the
handle and allocation; it cannot force reuse, so a pass alone does not prove
the stale-VAO path was exercised. Some renderer tests return early when a GPU
feature or device is unavailable, sometimes without reporting a skip. The
compact-glyph test explicitly reports whether its pipeline was active.
The tests do not replace application UI testing.

## Prepare a fresh Rune checkout

From the Ashes repository root, with `curl`, `tar`, `git`, Cargo and a suitable
Rust toolchain installed:

```bash
RUNE_DIR=$(mktemp -d)
curl -fL https://codeload.github.com/anomalyco/rune/tar.gz/591bc516d500b169855c176a50eab40f38c11dec \
  | tar -xz --strip-components=1 -C "$RUNE_DIR"
git -C "$RUNE_DIR" apply --check "$PWD/test/regressions/rune/591bc516-regressions.patch"
git -C "$RUNE_DIR" apply "$PWD/test/regressions/rune/591bc516-regressions.patch"
```

Rune pins Rust 1.99.1; these tests were also built with system Rust 1.101.0.
Cargo may need to download Rune's dependencies on first use. The checkout and
its Cargo build artifacts are external to Ashes and are not committed.

## Run

The runner checks that every named test exists, then runs the 13 cases
serially. Select the Vulkan ICD explicitly and inspect the output; a passing
result alone does not establish that every feature-dependent path ran.

For native software Vulkan, for example:

```bash
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json \
  bash test/regressions/rune/run.sh "$RUNE_DIR"
```

For Ashes on the active GL display:

```bash
VK_ICD_FILENAMES="$PWD/binaries/amd64/Release/lib/ashesGlRenderer_icd.json" \
VK_LOADER_LAYERS_DISABLE=VK_LAYER_MESA_device_select \
  bash test/regressions/rune/run.sh "$RUNE_DIR"
```

Build `ashesGlRenderer` first. The native ICD path is distribution-specific;
an X/GL display is needed for Ashes. A software-GL Ashes run can be made with
an isolated Xvfb display and Mesa, rather than the NVIDIA desktop. GPU driver
and renderer limitations can change the results.

The patched snapshot and runner were checked with all 13 cases on native
lavapipe and Ashes with Mesa/llvmpipe under Xvfb. The compact pipeline was
active in both runs. The buffer handle was reused on lavapipe but not in the
Mesa/Ashes run, so the latter did not exercise the handle-reuse condition.
