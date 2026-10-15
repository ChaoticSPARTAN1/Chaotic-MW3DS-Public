# Tribunal: connected Tar and Trueflame

The accepted actual CIA Norenen-dur entry now continues through the Teeth that
Gnash, Citadel of Myn Dhrur and Wailingdelve, collects real Pyroil Tar, and
returns through the same doors to Radac. His naturally offered `Pyroil Tar`
response removes the unlit blade and awards lit Trueflame at `TR_Blade` 80.

The first connected route passes **23/23 strictly in native and the matching
CIA program in Azahar**. There are zero driver failures, monitor warnings,
load/save errors, navigation warps, crosshair fallbacks or emulator faults;
the CIA completes its final frame/save. Both carried Quality Rising Force
potions are consumed. The inherited flight item's charge is unchanged at
997115 between the actual CIA starting and ending saves, and the logs contain
no flight-item activation. Inherited combat/stat boosts remain; this does not
establish unboosted balance or physical performance.

## Navigation investigation

Direct approaches to the Tar stop on the upper entrance ledge. An attempted
eastern descent also meets the wall. These failed probes are retained and are
not accepted as traversal evidence. Cross-sections and an offline candidate
path through the decoded collision mesh identify the western winding shaft.
The accepted waypoints are executed through ordinary movement and vertical
input under the carried potions, with no position changes or collision bypass.
Explicit return waypoints also bridge the split Norenen-dur path grid.

## Return to Almalexia

An extended route collects an existing Common Rising Force Potion on a shelf
during the descent. It consumes that potion to reach Hearthfire Hall's high
exit, checks its natural expiry, then walks through the Plaza, palace courtyard,
Temple Courtyard and temple doors to Almalexia. The naturally offered
`forge the blade` response reaches `TR_Blade` 100 with lit Trueflame retained.
This **36-check route passes strictly in native and the matching CIA replay**,
with zero driver failures, monitor warnings, load/save errors, navigation warps,
crosshair fallbacks or emulator faults and a completed CIA final frame/save.
The final actual CIA save has stage 100, lit Trueflame, no remaining Rising
Force potions and the flight item's unchanged charge of 997115.
The public `goty-main-tribunal-walked-tar` case now contains this
extended route. The earlier accepted 23-check input is preserved separately
with its local evidence.

An exploratory Almsivi Intervention scroll sends this character to Vivec,
Temple, rather than Mournhold; that probe is not the accepted return route.

## Local evidence

- `build/tribunal-walked-tar-connected-native.log` and `-native-game.log`.
- `build/tribunal-walked-tar-connected-azahar.log`, `-game.log`, `-engine.log`,
  `-final.bmp`, `-final-save.json` and `-case.txt`: accepted 23-check route.
- `build/tribunal-walked-tar-cia-saves-20261015/`: accepted actual CIA saves,
  including `test_tribunal-walked-trueflame-radac.sav`.
- `build/tribunal-wailingdelve-west-shaft-native.log` and
  `build/tribunal-wailingdelve-west-return-native.log`: focused descent/return.
- `build/tribunal-wailingdelve-extra-potion-fixed-native.log`: actual shelf
  potion collection, 3/3 strictly.
- `build/tribunal-walked-trueflame-full-native.log` and `-native-game.log`:
  extended connected route, 36/36 strictly.
- `build/tribunal-walked-trueflame-full-azahar.log`, `-game.log`, `-engine.log`,
  `-final.bmp`, `-final-save.json`, `-case.txt` and
  `build/tribunal-walked-trueflame-cia-saves-20261015/`: extended CIA replay,
  36/36 strictly, with the accepted Almalexia ending preserved before reuse.

The program remains `build/stalled-combat-path-preview.cxi`, SHA-256
`a6c7387d0d110a2be4d7819e5f757410e1eaffb823887a7cc92d59a547b98c9b`,
against the separate immutable `build/object-animation-walker-world` pack.
This work changes tests and host diagnostics; it does not change the owner's
SD preview. The connected Clockwork City finale now passes 56 checks in each
runtime across four checkpoint cases using additional private Clockwork assets;
see `tribunal-walked-clockwork.md`. Broader mod compatibility, physical device
checks and Morrowind/Halo PC-link verification remain open.
