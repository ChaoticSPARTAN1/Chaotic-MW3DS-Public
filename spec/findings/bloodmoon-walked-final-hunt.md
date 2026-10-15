# Natural human Hunt continuation

`goty-main-bloodmoon-walked-hunt` passes **35 strict native checks** from the
actual ARM ending of the complete Karstaag quest. It reaches `BM_WildHunt`
100 and exits Mortrag Glacier with Hircine's ring and strength amulet.
Flight charge remains 997115 and bounty zero. The character remains human.

Korst's dialogue chain is learned normally: `Bloodmoon Prophecy` teaches
`three signs`; `Hunter's Game` then teaches `Hunter's plan`. The first attempt
skipped the prophecy topic and was rejected because three signs was unknown.
The route walks out of Skaal Village and uses ordinary eight-hour sleep.
Hircine's scripted transport and introduction then start the Hunt. No forced
rest encounter or Dark Brotherhood journal edit is used; this character
already has the actual `TR_DBAttack` 60 state.

The player uses real glacier doors, fights with the carried sword, handles
Carius's and Tharsten's dialogue, takes the keys and ring, defeats Karstaag
and Hircine's strength aspect, loots the amulet and activates the escape gate.
There are no new items, spells, boosts, forced topics, position changes,
intermediate loads, quest edits or magicka refills. One initial LOAD/seed/
survival setup is used. Inherited test boosts and GOD:2 remain.

## ARM result remains a strict failure

The identical ARM case reaches **all 35 quest/reward checks** and the exterior
ending, but emits one movement warning. It is not an accepted strict pass:

```
BM_werewolf_maze1 at -1128 1209 -265, Outer Ring
fighting, path 14 points, player 2398 away, chase still 5 seconds
```

The warning occurs while leaving the outer maze. The actor cannot reach the
player around the placed walls. A geometry probe at that position finds no
line of sight to any of the tested nearest 100 authored path points. Adjusting
the ray targets to the actual supporting floor also finds none, so the
floor-height hypothesis does not resolve it. The path selector falls back to
the nearest blocked point. No navigation or monitor behavior has been changed
on the strength of that probe. The navigation issue remains open.

Evidence:

- `build/bloodmoon-walked-hunt-actual-karstaag-native{,-game}.log`: 35 strict
  native checks and the actual ending save.
- `build/bloodmoon-walked-hunt-full-cia{,-game,-engine}.log`: 35 ARM checks,
  one movement warning; its ending is retained as failure evidence.
- `build/mortrag-pathpoint-floor{,-extended}-probe-native.log` and the retained
  probe source: geometry investigation.
- `build/bloodmoon-walked-hunt-result.json`: hashes and verification scope.

Both runtimes used the private casting-reload program. Its ARM CXI SHA256 is
`90a2bc6ccd1579508ad03f773f2f49147d6b54d20c6e9652411ab13d2af563ff`.
Earlier ARM lineage through Strength and the main-quest regressions also remain
open. These results do not establish complete GOTY or mod certification.

## Saved-scene investigation

A corrected forensic probe loads the failed ending before entering Outer Ring.
The affected actor is at (-1153.088, 1192.929, -263.960). Its foot support is
valid; its position cycles up the surrounding slopes and returns while chasing.
The earlier scratch probe passed a start cell to `Session::start`, which starts
a new game instead of applying the supplied save. That probe's apparent complete
immobility was not evidence about the saved scene.

In the actual saved scene, 22 of 32 rays at length 25 and 13 at length 50 are
clear at all four sampled body heights. No 200-unit ray is clear. This narrows
the diagnosis to a confined pocket rather than a total absence of local space.
An exploratory search using ordinary `npcStep` movement reaches 53 quantized
states, but none connects to a nearby authored path point. It does not establish
a usable escape route. A separate authored-spawn simulation detects body-segment
crossings elsewhere in the maze, but has not reproduced entry into this exact
pocket. No production navigation change is justified by these probes yet.

Evidence: `build/mortrag-saved-nav-correct-load-probe-native.log`,
`build/mortrag-clearance-probe-native.log`,
`build/mortrag-local-route-probe-native.log`,
`build/mortrag-motion-probe-native.log` and their retained source snapshots.
Temporary probe code has been removed from the tracked runtime.

## Current actual-lineage final Hunt passes

The newer `41b6d6b2` program completes the full human Hunt with all 35 checks
strictly in native and ARM, starting from the new actual ARM Karstaag ending.
The current accepted lineage now includes ARM Strength, attack, cure, Totem,
Ristaag and Karstaag predecessors. The final save is human, outside the glacier,
with Hircine's ring and strength amulet, unchanged flight charge and zero bounty.
Logs use `build/bloodmoon-walked-hunt-ground-retreat-cia` and
`build/ground-retreat-land-hunt35-native` prefixes. The ARM ending is under
`build/bloodmoon-walked-hunt-ground-retreat-cia-saves-20261015`.

This route does not emit the earlier pocket's warning, which does not invalidate
the saved-scene reproduction or establish broader navigation certification.
The later [wall-crossing investigation](npc-wall-crossing.md) reproduces entry
into that pocket and adds a red/green physical regression and a candidate fix.
Its verification is recorded separately. Full Morrowind ARM replay and
physical/mod verification remain separate open gates.
