# Ashes for NVIDIA 390

This fork of [Ashes](https://github.com/DragonJoker/Ashes) aims to run
[Zed](https://zed.dev/) and [OpenCode Desktop](https://opencode.ai/) on a Dell
Inspiron 3542 with a GeForce 820M and the legacy NVIDIA 390 driver. Applications
use Vulkan through Ashes' OpenGL renderer instead of a native Vulkan driver:

```
application -> Vulkan loader -> Ashes GL ICD -> NVIDIA OpenGL driver
```

This is an experimental, machine-specific compatibility effort, not a general
Vulkan implementation or a guarantee that every feature works. For Ashes'
documentation, build options, samples and validation setup, see the
[upstream README](https://github.com/DragonJoker/Ashes/blob/master/README.md).
All credit for Ashes goes to DragonJoker and its contributors; this fork builds
on their work.

## AI disclosure

The non-upstream code contributions to this branch are AI-generated. I do not
have the graphics expertise to independently review or maintain these changes
without AI assistance. Use and review them accordingly.

## Test machine

| Component | Configuration |
|---|---|
| Laptop | Dell Inspiron 3542 |
| GPU | NVIDIA GeForce 820M |
| Driver | NVIDIA 390.157 (legacy), OpenGL 4.6 |
| OS and display | Arch Linux, Xorg (GLX) |
| Applications | Zed 1.17.2; OpenCode Desktop 2.6.7 |

These are the configurations used for the app checks below. Other hardware,
drivers, display servers and application versions may behave differently.

## Status

- **Zed:** editing, selections, syntax highlighting, popups, file navigation,
  terminal and other UI features have been exercised through Ashes. A later
  regression pass after the OpenCode fixes covered selections, the command
  palette, gutter, file finder, scrolling, split panes, sidebar and terminal;
  selections and palette were also compared visually with native Vulkan.
- **OpenCode Desktop:** the reported navigation-related text corruption was
  traced to stale cached vertex arrays when buffer handles were reused. After
  fixing buffer-lifetime invalidation, five automated navigation cycles and an
  additional session-navigation cycle were readable without the reported
  corruption. This is not a full UI or long-duration test.

Known limitations include samplerless textures in pipeline layouts that also
contain separate sampler descriptors, and an unresolved swapchain-copy
orientation inconsistency observed in a diagnostic configuration. Other UI
paths and driver combinations need more testing.

## Changes in this fork

The fork includes NVIDIA 390 shader and base-instance workarounds, fixes for
buffer/image uploads and descriptor state, per-surface presentation, and
rendering-origin adjustments used by Zed's UI. More recent changes invalidate
cached vertex arrays when their Vulkan buffers are destroyed and fix signal
connection-slot reuse. Some shader transformations are targeted heuristics,
not general solutions for every Vulkan application.

The buffer-recreation and sampler regressions were also tested against native
lavapipe, NVIDIA/Ashes and isolated Mesa/Ashes. The Rune-based regression
changes are preserved as a [patch and test runner](test/regressions/rune/README.md)
against a pinned upstream revision; Rune itself is not included.

## Building

Follow upstream's prerequisites and submodule setup. On the test machine:

```bash
cmake --preset dev-ninja-release -B build/release \
  -DPROJECTS_WARNINGS_AS_ERRORS=OFF -DASHES_BUILD_TEMPLATES=OFF
cmake --build build/release --target ashesGlRenderer
```

The renderer and ICD manifest are produced under `binaries/amd64/Release/lib/`.

## Running

From the repository root, point the Vulkan loader at the Ashes GL ICD and
disable Mesa's device-selection layer, which caused crashes in this setup:

```bash
export VK_ICD_FILENAMES="$PWD/binaries/amd64/Release/lib/ashesGlRenderer_icd.json"
export VK_LOADER_LAYERS_DISABLE=VK_LAYER_MESA_device_select

zeditor
# Or, with the settings used for OpenCode Desktop:
RUNE_CPU_FIRST=off WGPU_BACKEND=vk OPENCODE_DISABLE_AUTOUPDATE=1 opencode-desktop
```

Start a fresh application process: an existing instance may receive the launch
request without inheriting these settings. `WGPU_BACKEND=vk` selects Vulkan so
that Ashes can translate it to OpenGL; a direct wgpu GL backend would bypass
Ashes and has not been tested for OpenCode Desktop. Confirm the renderer in
application logs or process mappings rather than assuming it was selected.

## Repository layout and workflow

Ashes core lives at the repository root. [`apps/`](apps/README.md) contains a
template for target-specific work. Local app checklists, scripts, screenshots,
logs, downloaded source trees and session notes are ignored by Git and are not
part of a fresh checkout. The development feedback loop has been to build
Ashes, run each app, inspect logs and screenshots, exercise UI paths, and
compare with native software Vulkan where useful.

## License

Same as upstream Ashes. See [LICENSE](LICENSE).
