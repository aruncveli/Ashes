# Target apps

This directory organizes local application-specific testing of Ashes' OpenGL
renderer. The current targets are Zed and OpenCode Desktop on NVIDIA 390; see
the [root README](../README.md) for the tested configuration and limitations.

## Local layout

```
apps/
  ACTIVE                  # local current target name (ignored)
  _template/              # tracked skeleton for a new target
  <target>/               # local application-specific work
    AGENTS.md             # instructions and lifecycle scripts
    summary.md            # status, fixes and dead ends
    next.md               # remaining work
    *ui-tests.md          # UI checklist
    scripts/              # launch, stop, screenshot and comparison helpers
    artifacts/            # local screenshots and logs; may contain private data
reference/
  wgpu-trunk/             # local wgpu / naga source, when available
```

The target-specific notes, scripts, checklists, artifacts and downloaded source
trees are local and ignored by Git. They are not provided in a fresh checkout.
Rune regression test changes are preserved separately in
[`test/regressions/rune/`](../test/regressions/rune/README.md).

## Starting a new target

1. Copy `apps/_template/` to `apps/<name>/`.
2. Fill in the instructions, notes and UI checklist, and adapt the scripts for
   the application and display setup. Review them before use: process-killing
   helpers can close existing application instances.
3. Set the local `apps/ACTIVE` file to the target name.
4. Compare the Ashes rendering with native Vulkan where possible. Keep
   screenshots, logs and other potentially private data out of commits.

Changes in `source/` affect all targets. Prefer broadly correct fixes and
document any application-specific shader heuristics or driver workarounds.
