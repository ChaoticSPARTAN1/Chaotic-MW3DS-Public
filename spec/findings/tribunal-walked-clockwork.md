# Tribunal: connected Clockwork City and finale

`goty-main-tribunal-walked-clockwork-entry` starts from the accepted actual CIA
Trueflame/Almalexia ending. It follows the naturally learned dialogue chain
`unstable`, `Clockwork City`, `his madness`, `man he once was`, then
`must be stopped`. The normal readiness choice runs Almalexia's teleport script
and advances `TR_SothaSil` through stages 10 and 20. No topics or journal stages
are injected after `LEGIT`.

The route opens the actual Outer Flooded Halls gates with levers 1a and 8a,
crosses into Inner Flooded Halls, operates lever 4a and enters Hall of Delirium.
Script state and the played `Idle2` group are checked along with physical
passage. It passes **14/14 strictly in native and the matching CIA in Azahar**,
with zero driver failures, monitor warnings, load/save errors, navigation warps,
crosshair fallbacks or emulator faults. The CIA completes its final frame/save.
Inherited combat/stat boosts remain; physical timing and balance are unverified.

## Route through the finale

The same actual CIA character now continues through three further public cases,
each strictly passing in native and the matching CIA:

| Case suffix | Checks | Ending |
| --- | ---: | --- |
| `clockwork-serlyn` | 11 | Delirium gate, Central Gearworks, Theuda and Kasia to Serlyn |
| `clockwork-machinery` | 15 | Machine doors, Udok bridge and Mileitho gate to the Imperfect |
| `clockwork-finale` | 16 | Imperfect defeated, Almalexia defeated, band return and Azura at stage 110 |

Together with the entry, these four connected checkpoint cases pass **56
checks in each runtime**. All have zero driver failures, monitor warnings,
load/save errors, navigation warps, crosshair fallbacks or emulator faults;
each CIA final frame/save finishes. The ending retains lit Trueflame and the
earned Mazed Band, with the inherited flight item's charge unchanged at 997115.

Central Gearworks needs a jump from the open lower pit onto the upper walkway.
The route consumes one carried Scroll of Icarian Flight and uses normal jump
and stick inputs. A jump beneath the walkway hits its underside. Explicit
points pass through the Bashed Door's actual opening, and the Kasia ramp is
walked through its authored turns. The original driver shortcuts attempt the
flight item; they are rejected even when their story checks eventually pass.

The Serlyn route operates the first lever, enters the machine, closes the first
door, then opens the second. Udok's strength-gated lever plays the bridge's
`Death1`; the character returns around the rim to the bridge entrance before
crossing. The earlier direct diagonal approach falls short and invokes the
flight fallback; the unchanged-charge expectation correctly fails that probe.

The finale waits for the Imperfect's authored wake-up, defeats it through combat,
opens the conditional door, activates Sotha Sil's body, approaches Almalexia
and waits for her scripted speech and restored controls before fighting.
Looting and equipping the earned band returns to the High Chapel. Actual doors
lead to Temple Courtyard, where approaching Azura earns the final stage 110.
No quest stages, topics, items or positions are injected after `LEGIT`.

This proves the connected route with checkpoints. The continuous single-session
`goty-main-tribunal-walked-clockwork-full` also passes **56/56 strictly in native and the matching CIA**,
with one initial load, seed and survival setup and no mid-route reloads or RNG
resets. Both have zero warnings/errors, and the CIA completes its final frame/save
without emulator faults. The continuous ending is preserved independently.
The broader mod and physical-device requirements remain open.

## Missing gate animation data

The preceding pack's first lever changes `act_sotha_pre_door1.state` to 1, but
the gate has no animation group and remains solid. The focused native case
passes that script-state check, fails the `Idle2` and physical passage checks,
and reports a navigation failure at the closed gate. This is the same missing
object animation export already repaired for the Bamz-Amschend cave-ins.

All 13 Clockwork interior cells are reconverted in a separate private pack
through the existing production converter. The conversion preserves all 1,515
reference identities and restores each existing actor table index. It retains
the cave-in object skeleton at index 92 and adds eight object skeletons without
overwriting it. The pack-wide actor identity check passes **12,123 references,
zero errors**. No proprietary converted assets are committed to Git.

On the corrected pack, the same first-gate native case passes **3/3 strictly**:
the authored group plays and the character walks beyond the gate. The connected
14-check case verifies three gates and both flooded halls in the actual CIA.
Conversion of the remaining Clockwork cells does not establish their gameplay
or puzzle completion.

## Local evidence

- `build/tribunal-walked-clockwork-gate1-native.log` and `-native-game.log`:
  preceding data, solid gate despite completed lever script.
- `build/object-animation-clockwork-convert-fixed.log` and
  `build/cell_cache/object-animation-clockwork-world/result.json`: conversion.
- `build/object-animation-clockwork-actor-identities.log`: 12,123 references.
- `build/tribunal-walked-clockwork-gate1-converted-native.log` and
  `-native-game.log`: same first gate, 3/3 strictly.
- `build/tribunal-walked-clockwork-entry-connected-native.log` and
  `-native-game.log`: connected route, 14/14 strictly.
- `build/tribunal-walked-clockwork-entry-connected-azahar.log`, `-game.log`,
  `-engine.log`, `-final.bmp`, `-final-save.json` and
  `build/tribunal-walked-clockwork-cia-saves-20261015/`: connected actual CIA
  route and preserved Hall of Delirium ending, 14/14 strictly.
- `build/tribunal-walked-clockwork-serlyn-charge-native.log` and
  `build/tribunal-walked-clockwork-serlyn-connected-azahar.log`, with game/engine
  logs, final frame/save and `build/tribunal-walked-serlyn-cia-saves-20261015/`:
  11/11 strictly.
- `build/tribunal-walked-clockwork-machinery-connected-native.log` and
  `-azahar.log`, game/engine logs, final frame/save and
  `build/tribunal-walked-machinery-cia-saves-20261015/`: 15/15 strictly.
- `build/tribunal-walked-clockwork-finale-connected-native.log` and
  `-azahar.log`, game/engine logs, final frame/save and
  `build/tribunal-walked-finale-cia-saves-20261015/`: 16/16 strictly.
- `build/tribunal-walked-clockwork-finale-result.json`: checked results, input
  hashes, program identity, stage 110 and unchanged flight-item charge.
- `build/tribunal-walked-clockwork-full-native.log` and `-native-game.log`:
  continuous 56/56 native pass. `build/tribunal-walked-clockwork-full-azahar.log`,
  `-game.log`, `-engine.log`, `-final.bmp`, `-final-save.json`, `-result.json` and
  `build/tribunal-walked-clockwork-full-cia-saves-20261015/` preserve the separate
  continuous 56/56 strict CIA replay.

## Compatible SD candidate

The SD's existing profile differs from the development pack, so its complete
profile is retained in a separate local candidate. Actor record order and all
1,225 runtime scripts match; the 13 Clockwork cell headers and 1,515 reference
identities match. Existing creature rigs have identical decoded contents but
use different indices: development slots 36 and 37 map to SD slots 35 and 36.
The candidate remaps the cell placements, preserves every existing rig slot,
and adds the eight new object rigs at slots 93 through 100.

The local overlay contains **89 files, 14,172,055 bytes**: the corrected cells,
required changed libraries/new rigs, and the identical original SD game profile
and title music. It checks 47 libraries, 12 rigs and 100 textures. Four existing
SD textures differ from the development bytes and are retained as they are;
the candidate does not replace them. The existing SD game hash remains
`b2fca746feb007568ff55a30725166eb359380f0d48038837c9814b6daa8abc8`.

The pack-wide check passes 12,123 actor references. The complete continuous
Clockwork route on this exact candidate passes **56/56 strictly in native and
the actual CIA**, with zero warnings/errors or emulator faults and a completed
final frame/save. Its ending reaches stage 110 with the flight-item charge
unchanged. The copied owner's save also passes **18/18 strictly in the CIA**:
all 25 original stat fields, all 28 inventory IDs/counts and the journal match
after the round-trip. The source backup remains unchanged.

The 89 overlay files are verified by hash against the exact tested candidate.
The completed local candidate is ready for a partial-preview sync, with a new
`preview-verification.json` beside the overlay. The default deployed-preview
marker is retained; switch to the new marker only for the matching future sync.
The card is no longer mounted at verification's end, so **no physical SD files
are changed**. The installer program and HOME title ID do not change.

Local evidence: `build/clockwork-compatible-sd-overlay-20261015-v2/result.json`,
`build/clockwork-compatible-sd-candidate-20261015/`,
`build/clockwork-compatible-sd-actor-identities.log`,
`build/clockwork-compatible-sd-full-native.log` and `-native-game.log`,
`build/clockwork-compatible-sd-full-azahar.log`, its game/engine logs and final
frame/save, `build/clockwork-compatible-sd-full-cia-saves-20261015/`,
`build/clockwork-compatible-sd-owner-save-azahar.log`, its game/engine logs,
`build/clockwork-compatible-sd-owner-save-result.json` and
`build/clockwork-compatible-sd-owner-save-20261015/`.

The program remains the current `stalled-combat-path-preview.cxi`; only the
private data pack changes to `build/object-animation-clockwork-world`.
The owner's SD preview has not received these Clockwork assets. The optional
Chamber of Sohleh is converted but not traversed by this main-story route.
Broader mod compatibility and physical/PC-link
verification remain open. The rejected flight-fallback probes are retained
separately and do not count toward the accepted route.
