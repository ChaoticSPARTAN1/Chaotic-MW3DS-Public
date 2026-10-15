# Tribunal collapsed rocks: object animation blocks the weather machine route

Status: **repaired and verified in native and the actual CIA**. The later
connected weather-machine route now passes 54/54 in both runtimes; see
`tribunal-walked-showpower.md`.

## Repair

Scripted placeables with NIF text-key animation groups now export an animation
library. Rigid visible shapes and authored collision parts bind to the same NIF
nodes, including animated parents. The runtime poses their collision with the
visible mesh, retains object root motion and authored playback speed, and holds
the final pose of a one-shot object animation. Object animation does not consume
creature idle/blink random rolls or use a creature's walking-speed adjustment.

The requested group, time, mode and remaining loops are saved with the reference
and restored when its cell loads. Disabled or detached objects stop colliding.
Collision queries include each object's small posed mesh while keeping the
cell's existing static grid. The runtime accounts for the new CPU buffers.
Existing decorative particle quads retain their ordinary cell rendering.

The synthetic converter check passes, and the actual-Session fixture passes
**27 checks** covering root motion, ray/sphere/floor collision, saved state,
switching back to an untouched save, waiting without an Idle group, disable,
detach and SkipAnim. Lock/Unlock console checks also cover the ARM
build's internal enum rename required by newlib's `F_LOCK` macro. The native
main route passes **193/193 strictly**. Existing object/model selection and
mesh-source regression suites pass.

The public `goty-tribunal-collapsed-rocks` case passes **13/13 strictly in native
and the final matching CIA in Azahar**.
It places the real charge, enters Passage of the Walker, saves/loads, returns
through the scripted crawl prompt, checks the retained Death1 pose and crosses
the passage again. It then switches to the untouched pre-blast save (Idle,
script state 0), reloads the completed save and checks Death1/state 4 again.
Captured native and CIA frames show the changed rock geometry
and its retained pose after loading. Both runs have zero driver failures,
monitor warnings, load/save errors, navigation warps or crosshair misses. The CIA
finishes its final frame/save with zero emulator faults.

The final private CIA is `build/object-animation-preview.cia`, SHA-256
`d46297820bd75899bd39baccb3da94b3485281d32ccb41d56163e8f1c884f19e`.
Its extracted program is `build/object-animation-preview.cxi`, SHA-256
`3792cea2a04b898370bc331d6ae2b2a5cc437fda14f98861d002b1e91c97ae9d`.

This needs **both the new program and reconverted object data**. The isolated
probe pack rebuilds Radac's Forge through the production converter, preserving
all 189 reference identities and the existing 92 skeleton indices, and adds
one object skeleton. It retains the incomplete-release marker. The owner's SD
card still has the preceding preview; it has not received this program or data.

The original following route failed at disconnected path-grid junctions near
ordinary doors. Explicit authored corridor points now guide the walked route
through Walker and King's Walk in both directions; a carried levitation potion
reaches Hearthfire Hall's upper entrance. The connected weather-machine quest
now passes 54/54 strictly in native and the CIA. Broad profile reconversion,
additional controller types/animation queue semantics and physical hardware
verification remain open.

## Original reproduction

The walked weather machine investigation reaches Radac's Forge from the
connected Plaza/Bamz ending. The initial chest attempt omitted the room key
and approached across disconnected path-grid pieces. Collecting the actual
`key_trib_dwe02`, leaving the key room through the corridor and approaching the
lower room through its door resolves the satchel acquisition. The corrected
route uses authored corridor points `(0, 6400, 13920)`, `(0, 7936, 13920)` and
`(-768, 7936, 13600)`, then loots the two satchels from their existing chest.
This is route preparation, not an engine repair.

## Confirmed obstruction

The player activates the collapsed rocks, chooses to place a satchel and
retreats beyond the blast radius. The authored countdown completes and the
activator's local `state` reaches 4. However, the rocks remain drawn and solid,
so the player cannot reach the dark-hole door to Passage of the Walker.

The narrow case `scratch/tribunal-walked-forge-corridor` passes the key, satchel
and completed-charge checks, then fails the passage cell check and its two
associated driver actions. Both native and the current CIA in Azahar report
**3 expectations passed, 1 failed, 2 driver failures, zero monitor warnings or
load/save errors**. Both reach input end; the CIA final frame/save finish with
zero emulator faults. Its final frame still labels the blocking Collapsed Rocks.

The focused case loads a native Forge-entry checkpoint whose starting character
is the preceding actual CIA Plaza/Bamz ending. It is not proof of a successful
connected CIA weather-machine playthrough. The checkpoint preserves the normal
quest state and the earlier test boosts; actions after `LEGIT` use no position
changes, grants or direct-activation fallback.

## Original mechanism

The source activator NIF has a `Death1` group lasting about 3.67 seconds, with
keyframe controllers on its root bone and six rock nodes. Its authored script
calls `PlayGroup Death1` after the countdown. The current `F_PLAYGROUP` handler
in `source/script.cpp` only calls `actorPlay` when `World::actorOf` exists.
The converter exports this activator as baked cell geometry/collision, with no
actor animation instance, so that instruction has no effect on these rocks.

The implemented repair exports object animation and moves matching collision,
including restored state after loading. It does not remove references by ID
or advance the quest. OpenMW's corresponding object physics updates animated child
collision transforms from their scene nodes:
[object.cpp](https://github.com/OpenMW/openmw/blob/master/apps/openmw/mwphysics/object.cpp).

## Local evidence

- `build/object-animation-unit.log`: 27 synthetic runtime checks.
- `tools/test/test_object_animation.py`: synthetic NIF/export/library checks.
- `build/object-animation-object-geometry-regression.log` and
  `build/object-animation-mesh-geometry-regression.log`.
- `build/object-animation-full-main-native.log` and `-native-game.log`:
  193-expectation native regression.
- `build/object-animation-convert-probe.log`: isolated production conversion.
- `build/object-animation-forge-final-native.log` and `-native-game.log`:
  final public case with frame captures.
- `build/object-animation-forge-final-azahar.log`, `-game.log` and `-engine.log`:
  final matching CIA replay, 13/13 strictly.
- `build/object-animation-forge-before.bmp`, `-after.bmp`, `-reloaded.bmp`
  and `build/object-animation-forge-cia-final.sav`: inspected CIA frames and save.
- `build/object-animation-forge-roundtrip-azahar.log`, `-game.log` and
  `-engine.log`: preceding 8/8 CIA replay before the final root-speed guard and
  retained decorative particle rendering.
- `build/tribunal-walked-showpower-probe-native.log` and `-native-game.log`:
  preceding full route, ending at the unresolved chest approach.
- `build/tribunal-walked-showpower-approach-native.log` and `-native-game.log`:
  preserved second unsuccessful approach and Forge-entry save.
- `build/tribunal-walked-forge-key-native.log` and `-native-game.log`:
  key collection succeeds; direct route from that room still fails.
- `build/tribunal-walked-forge-corridor-native.log` and `-native-game.log`:
  corrected key/chest route, completed charge, blocked passage.
- `build/tribunal-walked-forge-corridor-azahar.log`, `-game.log`, `-engine.log`,
  `-final.bmp` and `-cia-still-blocked.sav`: actual CIA reproduction.

The original reproducing CIA program was `build/idle-flyer-preview.cxi`, SHA-256
`4403d028e1e1f38f5b7d472b57c2a02e5a6b00a26260e71e16650a53b8d4146e`.
The preceding flyer program's full Morrowind replay completed 193 story checks
with one separate retained-memory warning; the current full CIA replay is
running. These probes do not modify the SD card or release data.
