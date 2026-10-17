# Camera turn stutter and C-stick response — 2026-10-17

Holding the C-stick left or right caused recurring visual hitches indoors and
outdoors. A first radial dead zone also made fast turning require more force.

## Fix

- Restore the original sensitivity at stick radii 40–150 while keeping a smooth
  radial center ramp. Releasing the stick stops immediately.
- Keep the once-a-second profiling log writes out of normal gameplay. Each log
  line synchronously flushes to SD. In 102 earlier hardware log bursts, the
  first-to-third line timestamp span was 49 ms median (47–62 ms), excluding the
  final flush and texture checks.
- Establish font/frame texture checksums during loading; scan at most 16 KiB
  total per frame for runtime corruption monitoring. Explicit full validation
  through `uiThemeIntact()` is preserved.

FPS calculation, remote telemetry, errors, watchdog and crash logging remain.
Scripted tests retain disk profiling; developers can also enable it at startup
with `3ds/mw3ds/profile-frames`.

## Verification

- Circular input sweep: 14,400 samples in both layouts, zero failures.
- Sensitivity regression: the prior radial build fails 220 pressure-response
  checks; the corrected response passes.
- Incremental checksum tests cover read budgets, partial final blocks,
  repeated scans, corruption at block boundaries and theme replacement.
- ARM compilation/linking and installer metadata/HOME audio checks pass.
- On October 17, the owner tested the revised build on their 3DS and reported
  that it fixed the observed stutter. This is user confirmation, not a recorded
  frame-time benchmark or certification of every scene.

This commit contains source and regression tests. Game assets, local hardware
logs, save files, network configuration and installers are excluded.
