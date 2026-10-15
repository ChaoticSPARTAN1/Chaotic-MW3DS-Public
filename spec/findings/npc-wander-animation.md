# Blocked wandering must stop the walk cycle

The compass preview's complete native Tribunal run reached the ending and
passed all 369 assertions, but a surviving `Guard_Helseth_attack` produced a
walking-in-place warning after the fabricant fight in Plaza Brindisi Dorom.
That run is not a strict pass.

## Reproduction and cause

An instrumented copy of the same program follows the first 421 steps of the
same seed-3 route from the original Tribunal entry checkpoint. It reproduces
the warning with all 96 assertions passing. The traces live under ignored
`build/guard-wander-trace-20261015/`; production sources have no trace hooks.

The guard stops at approximately (284.032, 588.443, 206.220). Its collision
position stays fixed while the walk group loops. After the duel, the guard
resumes a wander route. The wander loop starts `WalkForward` before asking
collision to move it; a blocked path with remaining grid points retains that
animation until the existing progress window abandons the route. The monitor
observes four seconds without movement across that transition. A retained
progress anchor from the previous activity can extend the first wander check.

## Correction

`npcWander` chooses its movement animation after `npcStep` returns. A failed
step uses Idle; a successful step resumes WalkForward. Starting a new walk
first uses Idle while turning. Path retries, progress checks, collision and
monitor thresholds retain their existing behavior.

`tools/test/test_npc_wander_animation.cpp` exercises the real wander and
collision code with a floor and blocking wall at 60, 30 and 10 updates per
second. It checks the blocked pose, retained retry, repeated blocked frames,
resuming when the wall is removed, turning and resuming after turning. Baseline:
six failures among 18 checks. Corrected: all 18 pass.

The identical 96-assertion route prefix also passes strictly after the fix,
with zero monitor warnings. Logs:

- `build/npc-wander-animation-{before,after}.log`
- `build/guard-plaza-prefix-trace{,-game}.log`
- `build/guard-plaza-prefix-fixed-native{,-game}.log`

Full native and ARM gates, exact program hashes and any deployment scope are
recorded separately in `build/npc-wander-animation-result.json`. The diagnostic
copies and prefix retain the original setup and do not replace full-route
verification. Physical device testing remains open.

The corrected native main quest passes all 193 expectations strictly. Its ARM
owner-save check passes all 18 expectations; the full stats object, complete
inventory and journal equal the original owner's save. A complete Tribunal
attempt with initial seed 3 reaches the authored failed-date outcome after
226 passing assertions and no monitor warnings. Initial seed 4 gets the
successful date, then fails the retained flight-charge check (312 passing
assertions) because of the first plaza ladder approach. These failed full
attempts are preserved and are not certified as complete. The walking-route
correction and its independent full replay are described in
`tribunal-plaza-ladder-approach.md`.

With the west-side approach and initial seed 4, the corrected full native
Tribunal run passes all 369 expectations strictly: no failed assertions,
driver failures, monitor warnings, load/save errors or flight charge loss.
All original assertions remain. Evidence:
`build/npc-wander-west-seed4-tribunal369-native{,-game}.log`.

## Private preview package

Source commit: `3592f780d2008abaa30d0a68aa3cf550d68a5b64`.
CIA SHA256: `81b6f4e48d7e4da1c4e94a3990b04f5164421857a1e7879897111d9485d3e905`.
CXI SHA256: `e863673f183d17cfbd4a493f29db57cc645bf2694d3845fa859bf482024e4136`.

The PC-only update is
`build/npc-wander-next-package-20261015/MW3DS-Next-SD-Update.zip`, SHA256
`4eff85b39b36c0f31a3f2dab4a84a02f736e3a0083af6f168a50796c8bad1151`.
All 229 entries pass CRC and byte comparison. Its 226 data files retain the
loading splashes, paper and prior private overlay; it includes no saves or
settings. The title ID remains `000400000F3D5000`, version 2, and the packaged
HOME audio matches the verified non-silent 2.9-second clip. The owner-save
round trip preserves the complete stats, inventory and journal objects.

The receipt distinguishes this program's unit, native main/Tribunal/prefix and
ARM owner-save checks from the preceding compass program's appearance checks.
The corrected ARM guard-prefix replay passes all 96 expectations strictly,
without driver failures, monitor warnings, load/save errors or emulator
faults. Evidence: `build/npc-wander-plaza96-cia{,-game,-engine}.log`.
The package receipt includes this final check; the earlier package prepared
before it finished is retained locally as `MW3DS-Next-SD-Update-before-arm96.zip`.
The matching current-program full ARM Tribunal replay has now passed all 369
expectations strictly, with zero driver failures, monitor warnings, load/save
errors or emulator faults. Flight charge remains 997121. Its 36 logged
checkpoints are archived in
`build/npc-wander-west-tribunal369-cia-saves-20261015/`; receipt:
`build/npc-wander-west-tribunal369-cia-result.json`. This uses the inherited
boosted character and survival aid; physical and ordinary-balance testing
remain open. The current-program ARM main194 replay is still running.

The real FAT32 3DS card returned as J: and this candidate was copied to
`cias/MW3DS-Latest.cia`. All 226 overlay files were verified, all 82 existing
owner files were backed up and unchanged, and unrelated installers were
verified unchanged. Only the latest Morrowind installer remains. The card
was flushed successfully. Deployment receipt:
`build/wander-sd-deployment-20261015-225551/result.json`.
Physical testing, continuous Bloodmoon and broad mod certification remain open.
