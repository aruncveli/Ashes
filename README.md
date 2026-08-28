# Ashes — fork for running Zed over OpenGL

This is a good faith fork of **[Ashes](https://github.com/DragonJoker/Ashes)** by
[@DragonJoker](https://github.com/DragonJoker) and contributors.

For everything about the project itself — what Ashes is, the full renderer/API
documentation, the build presets, the test and sample applications, and the
validation setup — please read the **[upstream README](https://github.com/DragonJoker/Ashes/blob/master/README.md)**.

All credit for Ashes goes to its original authors and maintainers. Ashes is a
genuinely impressive piece of work. This fork would not exist
without their effort, and the fixes here are small, targeted patches on top of
that foundation. Thank you.

## AI Disclosure
All the non-upstream contributions to this branch are 100% AI generated. The only part with *some* human stupidity is this README. I do not possess
the skill or knowledge to review or write graphics code, or maintain the changes made by AI in this project, without AI's help. I haven't handwritten any C++ in the last 8 years.

## High level feedback loop
Along with the Ashes source, the agent was provided with:
1. [Zed](https://github.com/zed-industries/zed) and [`wgpu`](https://github.com/gfx-rs/wgpu) sources
2. Some scripts to kill, launch and screenshot a Zed window
3. A set of tests to execute on the Zed UI, via xdotool

Given a problem, the agent made changes, built, launched Zed, inspected logs/screenshot, interacted if necessary. Until I stopped complaining.

---

## Why this fork exists

I wanted to run the [Zed](https://zed.dev) editor on my potato laptop Dell Inspiron 3542,
whose GPU (GeForce 820M) is stuck on the legacy **NVIDIA 390** driver, which never got a
usable Vulkan implementation. Zed's Linux renderer (GPUI, on top of `wgpu`) has an OpenGL
backend, but I never could even get it to detect 820M as a supported card, nay run the app.

Later, I accidentally stumbled upon Ashes from [Vulkan porting page](https://vulkan.org/porting), which struck me as a the last resort to try. Google helped me understand how to build the project, resulting in a library which segfaulted `vkcube`.

According to AI, out of the box, Zed exercised several code paths in the Ashes GL
renderer that hadn't been hit before (GPUI's SDF-based quad/path shaders, its R8
icon atlases, multi-window popups). Each surfaced a rendering bug or a
driver-specific quirk. This fork collects the fixes needed to make Zed not just
launch, render and more or less** behave correctly on Ashes 

** I am not a good manual tester.

## Test machine

| | |
|---|---|
| **GPU** | NVIDIA GeForce 820M |
| **Driver** | NVIDIA 390.157 (legacy), OpenGL 4.6 |
| **OS** | Arch Linux, kernel 7.1.x |
| **Display server** | Xorg (GLX path) |
| **Compiler** | GCC 16.2.1 |
| **Vulkan loader** | 1.4.357 |
| **Zed** | 1.17.2 |
| **glslang** | 15.0.0 (`vulkan-sdk-1.3.296.0`) |

> These fixes were developed and verified only on the configuration above.
> The rendering-convention fixes (Y-origin, pixel-store alignment, per-surface
> present) are general and should help other OpenGL targets; the items marked
> *"NVIDIA 390"* are workarounds for that specific legacy driver and may be
> unnecessary — or need adjusting — elsewhere.

## What works

Zed 1.17.2 runs through Ashes' GL renderer on the machine above, GPU-accelerated
(confirmed not `llvmpipe` / not software-emulated). Verified working:

- Window rendering, title bar, tabs
- Text editing, cursor tracking, multi-cursor
- **Text selection highlight** (correct position/orientation)
- Syntax highlighting, gutter, line numbers, indent guides
- **Rounded corners** on popups, menus, command palette
- Command palette, file finder, project file tree
- Terminal panel
- **Gutter icons** (e.g. breakpoint dot) rendered cleanly
- Git blame annotations, LSP diagnostics, scrollbar markers
- **Settings window** (`Ctrl+,`) and other secondary windows — each presents to
  its own drawable (no flashing / bleed into the main window)

## Fixes in this fork

On top of upstream, on the `zed` branch (newest first):

1. **Per-surface swapchain present** — each swapchain now does its final
   blit-to-window and buffer swap on the context that owns *its* surface,
   instead of the single shared device context. Fixes secondary windows (e.g.
   the settings window) flashing in/out and bleeding into the main window.
2. **Text-selection highlight orientation** — GPUI draws filled paths through an
   offscreen intermediate texture that Ashes stores bottom-origin (GL) while the
   composite pass samples it top-origin; the sampled V is flipped for the path
   composite so selections aren't mirrored/invisible. Detected structurally so
   glyph/sprite/SDF shaders are untouched.
3. **R8 icon-atlas upload shear** — `GL_UNPACK_ALIGNMENT` is forced to 1 (plus
   row-length forwarding) around buffer→image copies, fixing odd-width monochrome
   tiles (icons/glyphs) shearing diagonally.
4. **Rounded corners** — removed an old "force output alpha = 1.0" workaround that
   was clobbering the quad shader's SDF coverage (which draws rounded corners and
   edge AA).
5. **`gl_FragCoord` origin** — inject `layout(origin_upper_left)` into fragment
   shaders so SDF border math matches Vulkan's top-origin convention on GL's
   bottom-origin framebuffers.
6. **NVIDIA 390 workarounds + build** — base-instance uniform path, SSBO member
   reordering to match SPIR-V offsets, duplicate-block-name fixes,
   `vkCmdBeginRenderPass2`/`EndRenderPass2` stubs, and a glslang bump to build
   under GCC 16.

See the individual commit messages for the full root-cause analysis of each.

## Building

Follow the upstream build instructions. On my machine, I/AI used:

```bash
cmake --preset dev-ninja-release -B build/release \
  -DPROJECTS_WARNINGS_AS_ERRORS=OFF -DASHES_BUILD_TEMPLATES=OFF
cmake --build build/release --target ashesGlRenderer
```

The GL renderer and its ICD manifest land in `binaries/amd64/Release/lib/`.

## Running a Vulkan app through Ashes

Point the Vulkan loader at the Ashes GL ICD. Two notes for this setup:

- Use the absolute path to the ICD JSON; the loader resolves the driver's
  relative `library_path` against the JSON's own directory.
- Disable `VK_LAYER_MESA_device_select` — it intercepts device enumeration and
  crashes with non-native (translation) ICDs.

```bash
VK_ICD_FILENAMES=/path/to/Ashes/binaries/amd64/Release/lib/ashesGlRenderer_icd.json \
VK_LOADER_LAYERS_DISABLE="VK_LAYER_MESA_device_select" \
zeditor --foreground
```

To confirm an app is actually going through Ashes, check that the enumerated
device name carries the `(gl)` suffix, e.g.
`GeForce 820M/PCIe/SSE2 (gl)` from `vulkaninfo`.

## License

Same as upstream Ashes. See the [LICENSE](LICENSE) file.
