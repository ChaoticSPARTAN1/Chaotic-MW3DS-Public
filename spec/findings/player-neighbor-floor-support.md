# Player floor support owned by a neighboring cell

## Failure and cause

The modular CIA main-route replay gets beyond the former Ahemmusa allocation
failure, then falls off the Redoran-to-Hlaalu walkway before entering Curio
Manor. The first missing support occurs before the player crosses the grid
boundary. The existing crossing guard therefore runs too late.

Queries of the actual converted collision meshes establish ownership:

| XY | Floor in `ext_3_m11` | Floor in `ext_2_m11` |
| --- | --- | --- |
| 25717, -85885 | 2037.30 | absent |
| 25152, -85885 | absent | 2040.44 |
| 24596, -85899 | absent | 1921.43 |
| 24302, -86565 | absent | 1792.00 |

The shared grid edge is X 24576. Thus the west cell supplies the bridge more than
500 units before that edge. In the failing replay it finishes loading after the
player has already fallen below the upper walkway. The player ends under it at
approximately `(24422, -85892, 1336)`. Six subsequent walks and the plaza door
fail; three Hlaalu journal/item checks then fail. This is not evidence of a quest
dialogue defect. Evidence: `build/hlaalu-walkway-before-20261015/`,
`build/hlaalu-floor-probe.log` and `build/skeleton-scratch-full-main-azahar.log`.

The focused checkpoint/8 MiB pressure replay also reproduces the fall. Its first
version lacked the driver's `LEGIT` flag, so it records a fall warning and a
navigation warp, then completes nine story checks. That result is a strict
failure, not a successful route:
`build/hlaalu-walkway-pressure-before-azahar.log`.

## Correction

When an ordinary grounded step loses support near missing exterior geometry,
the world finishes its current stream job and loads neighboring support cells
within the existing 2048-unit actor-support reach. Candidates stay within the
current 3x3 neighborhood. The session retries the same input and time step from
its original player state against the complete collision scene.

Jumping, flying, levitating and swimming do not use this retry. The retry does
not exempt the player from gravity: a genuine drop still falls. It adds no warp,
floor-height correction, monitor exemption or cell-specific coordinate rule.

## Verification and remaining scope

`tools/test/test-player-support.ps1` builds eight checks without game data. Its
synthetic neighboring floor extends across a grid boundary. The real session
update loads it before accepting the step; loaded-world cliff and jump controls
retain gravity and upward jump velocity. All eight checks pass. The archived
session source fails the floor-contact assertion. Evidence:
`build/player-support-public-runner.log` and `build/player-support-before.log`.

The updated actual CIA passes the focused Hlaalu pressure route with `LEGIT`
explicitly enabled: **9/9**, zero driver failures, warnings, load/save errors,
navigation warps, crosshair misses or emulator faults. It loads `ext_2_m11`
at the support retry and completes the Curio journal, belt and final save/frame.
Evidence: `build/player-support-hlaalu-pressure-azahar.log`,
`build/player-support-hlaalu-pressure-game.log` and
`build/player-support-hlaalu-pressure-engine.log`.

The exact updated CIA's full modular main-route replay finishes **193/193**
story expectations and its final save/frame, with zero driver, load/save errors
or emulator faults. It remains a **strict failure** on four monitors: an
intermittent Ilunibi descent report and three exterior memory reports. The
Hlaalu route completes. Evidence: `build/player-support-full-main-azahar.log`,
`build/player-support-full-main-game.log`, `build/player-support-full-main-engine.log`
and `build/player-support-full-main-final.bmp`. The updated native route passes
**193/193** with system fonts disabled and zero driver, monitor, load or save
errors: `build/player-support-full-main-native.log`.
Two memory warnings remain in the preceding
cache-accounting replay; direct skeleton ownership alone does not explain all
entry-workload changes. Full GOTY, general Lua/mod and physical-device gates
remain open. The SD preview has not been updated in this work.
