# Resident resources in repeat-visit memory samples

## Workload difference

The first-person ownership correction leaves exterior Balmora memory warnings
in its full CIA replay. Entry diagnostics show different resident workloads:
geometry varies from 1993 to 5161 KiB, actor GPU buffers also change, and a
background decoded file can be present. Sampling the same grid cell does not
make those workloads equal.

The monitor now adds the actual loaded cell geometry, actor GPU buffers,
collision CPU buffers and actor CPU buffers to its retained-resource sample.
CPU arrays contribute their actual linear allocation size, or zero when they
use ordinary memory. Only completed cells in `World::loaded` are inspected.

Texture ownership follows pointers held by the loaded cells, first-person
pieces, player body, sky cache and session map. A texture contributes once
across those owners. The monitor does not add the entire texture cache, global
CPU allocations or global decoded buffers. An orphaned cache entry therefore
still reduces residual memory. Human body GPU meshes alias cached pieces;
werewolf body meshes belong to the actor set.

Existing entry diagnostics are retained, with a separate `memory owners:` line
for scene CPU, scene textures, sky, body and map. The actual updated CIA's first
Balmora entry reports 3628 KiB of scene textures, 63 KiB of sky textures and a
512 KiB map. Those owner categories were absent from the preceding sample.
The visit count and decline thresholds are unchanged. Active loader scratch and
pending GPU retirement are still diagnostic counters, not allowances; remaining
asynchronous workload effects require evidence from the running replay.

## Verification

`tools/test/test-resident-memory.ps1` builds a fixture without converted data.
Its **43 checks pass**. Ten samples increase real resident geometry, actor GPU
buffers and one texture shared by several owners; residual memory stays equal
to its original value. Ten further samples add texture cache entries without
live scene owners; residual memory falls by 128 KiB each time and the real
monitor emits exactly one warning. All fixture allocations are freed. The
archived preceding session fails the invariant on the second resident sample.

Evidence: `build/resident-memory-public-runner.log`,
`build/native/resident-memory-unit/sd/3ds/mw3ds/log.txt` and
`build/resident-memory-before.log`.

The existing converted-world controls also pass: 20 steady expectations with
zero warnings and 20 deliberate-loss expectations with both expected warnings.
The updated native prison-ship main route passes **193/193**, with system fonts
disabled and zero driver, monitor, load or save errors. Evidence:
`build/resident-owner-memory-controls.log` and
`build/resident-owner-full-main-native.log`.

The CIA and native builds pass. The immutable CIA program in the new full
modular replay is `build/resident-owner-preview.cxi`, SHA-256
`9212950e6f44bb19848d5363941fb56b6be0fc42918bd826e7e88fa52d843ae1`.
Its full replay finishes **193/193**, with zero driver failures, memory reports,
load/save errors or emulator faults. One Ilunibi descent monitor keeps the strict
result failed. The final input sequence, save and frame complete. Evidence:
`build/resident-owner-full-main-azahar.log`,
`build/resident-owner-full-main-game.log` and
`build/resident-owner-full-main-engine.log`.
The preceding player-support replay finishes **193/193**, including Hlaalu,
with zero driver/load/save errors and zero emulator faults. It fails strictly
on four monitors: an intermittent Ilunibi fall and three exterior memory reports.
The first-person-only replay also finishes **193/193**, with two Balmora memory
reports and no driver/load/save failures or emulator faults. Neither is a clean
full emulator pass. The subsequent continuous-airtime correction reproduces the
resident replay's exact Ilunibi warning and passes the aligned actual CIA case
strictly. Its full replay finishes all 193 story checks with no memory or
player-fall reports, but one separate cliff-racer terrain warning; see
`player-continuous-airtime.md`.

Full emulator completion, full GOTY, general Lua/mod compatibility and physical
New 3DS verification remain open. The later private SD preview and its exact
scope are recorded in `player-continuous-airtime.md`.
