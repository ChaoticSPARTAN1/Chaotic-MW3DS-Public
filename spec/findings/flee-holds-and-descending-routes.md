# Flee holds and descending test routes

## Flee movement and intentional holds

OpenMW's combat flee logic stops at its distance limit only when the target is also out of sight. MW3DS stopped at the distance limit regardless of sight. The runtime now uses three-dimensional separation and visibility together. A reached retreat goal or a safe out-of-sight position is an intentional hold, recorded separately from an attempted movement; the movement monitor no longer reports that hold as a stuck actor. Actual attempted movement retains the existing monitor.

The reference is [OpenMW AiCombat::updateFleeing](https://github.com/OpenMW/openmw/blob/master/apps/openmw/mwmechanics/aicombat.cpp). This is independently written port code.

- `goty-flee-visible-distance`: six checks pass natively and in Azahar. Real console commands place a uniquely identified flying creature with Flee 100 beyond the flee distance and with unobstructed visibility. It continues moving away. The archived pre-change executable fails the outward-movement assertion. The check samples before the separate 5,000-unit combat give-up boundary.
- `goty-flee-hidden-distance`: six checks pass natively and in Azahar. A frost atronach beyond the flee distance, behind the Nabith Waterway wall, remains in combat/flee state and holds within one body width for eight seconds. That position allowance covers collision nudges, not travel. The archived executable meets the position/state checks but emits stuck monitors; the current build emits none.
- The original connected Kogoruhn native replay previously emitted a frost atronach movement monitor and now completes without it. Its Azahar replay still fails navigation at the locked waterway entrance, so that complete route is not emulator verified. The focused cases above establish the flee behavior on the actual 3DS binary.

## Descending path-grid routes

The boosted test driver's fortified sprint cut the corners of Arkngthand's descending ramps and caused an approximately 900-unit fall. When the next grid point descends, it now uses the ordinary walk input. Player physics and fall damage are unchanged. `goty-arkngthand-entrance-descent` reproduces the old fall and reaches the puzzle-box chamber without warnings in the new native and Azahar builds. It uses the actual upper entrance and authored ramp route, without a rescue or position correction after setup.

Ten focused native regression cases pass, including ordinary flee behavior, script AI, levitating stairs, NPC stat effects, both Corprus cures and the console reference regression.

## Memory and full-route limits

A controlled twelve-visit Ald'ruhn/Guild loop showed falling raw free memory while voice clips warmed the bounded sound cache. The free-plus-sound total remained exactly 18,757 KiB across all eight measured visits after warm-up. `goty-aldruhn-memory-repeat` checks that combined value with a 64 KiB decline budget, using the new diagnostic `linearwithsound` quantity. This does not explain or dismiss every earlier full-route memory warning; resident-cell workloads can differ and those reports remain under investigation. The runtime memory monitor was not changed.

The connected full native Morrowind route continues to meet 193/193 story/item expectations. The latest run after the walk change has zero driver/load/save failures but four monitor reports: one recurring Vivec ordinator floor report appearing twice, Falura Llervu's escort movement in Tel Aruhn, and a blighted rat's combat movement in the Grazelands. Earlier Arkngthand, frost atronach and Ald'ruhn reports do not occur in that run. This remains a strict failure. Full emulator/unassisted traversal, current-code later-story checks and physical New 3DS verification remain open.

Evidence is in `build/flee-visible-final-azahar.log`, `build/flee-hidden-final-azahar.log`, `build/arkngthand-descent-final-azahar.log`, `build/flee-descent-regressions.log`, `build/aldruhn-memory-repeat-normalized.log`, and `build/current-descent-full-main.log`. The modular development pack's incomplete marker remains in place.
