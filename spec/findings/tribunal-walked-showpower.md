# Tribunal: a walked weather-machine return

Status: **54/54 strictly in native and the actual CIA program in Azahar**.
The character starts at the preceding actual CIA Plaza/Bamz ending and finishes
Almalexia's weather-machine assignment at journal stage 100.

## Connected quest

`tools/test/cases/goty-main-tribunal-walked-showpower.txt` follows naturally
offered dialogue with Almalexia, Meralyn Othan and Eno Romari. Almalexia supplies
the Dwemer coherer. The character walks through the connected Temple, city and
Bamz-Amschend doors, collects the existing room key and satchels, blasts the
collapsed rocks and enters Skybreak Gallery through Passage of the Walker and
King's Walk. Installing the coherer consumes it; operating the lever sets the
power box and weather crank, `mournweather` to 7 and journal stage 95.

The return follows the same connected doors. Hearthfire Hall's entrance is on
the upper balcony. The character uses one carried Quality Rising Force potion,
rises from the open room to the balcony, lets the ordinary 45-second effect
expire and leaves through the actual entrance. The case checks consumption,
height and effect expiry, then reports to Almalexia and saves at stage 100.

Explicit authored corridor points guide normal movement past the disconnected
path-grid pieces around ordinary swing doors in Walker and King's Walk. These
are test route instructions. They do not change game collision or teleport the
player. The case uses no grants, injected topics, position changes, navigation
warps, crosshair fallbacks or forced flight after `LEGIT`. It inherits earlier
test boosts and sets survival aid before `LEGIT`; unboosted combat balance is
not established. The carried potion is part of that inherited inventory.

## Blocked combat route

The initial native completion met all 54 expectations but raised one monitor
warning for a stationary hostile spider on the Hearthfire return. It retained
a nonempty path despite over 17 seconds of failed chase movement. The existing
unreachable-path retreat only handled an empty path.

`Session::npcCombat` now also treats four seconds of failed movement on a
nonempty path as unusable, under the existing visibility, height and usable
ranged-spell guards. It selects a reachable retreat on the actor's own grid
and checks that its body fits the first movement leg. It then moves through
the normal flee action. No actor is repositioned or disabled, and no monitor
threshold or filter changes.

The synthetic actual-Session fixture fails against the preceding code at the
missing retreat assertion. The corrected fixture passes seven checks: reachable
retreat, physical movement, floor and health preservation, chase grace and
normal movement on a clear route. Existing hidden/visible flee, flyer chase and
swimmer chase cases pass 23 expectations strictly. The full native main route
passes all 193 expectations strictly.

The preceding CIA weather-machine run already passed 54/54 without the spider
warning, so it does not reproduce that native timing failure. The corrected
CIA also passes 54/54 strictly, finishes its final frame/save and has no emulator
faults. The new full main-story CIA replay is still running. The older flyer
program's full replay completed 193 story checks but raised a separate
retained-memory warning at Urshilaku Camp; that issue remains open.

## Evidence and scope

- `build/tribunal-walked-showpower-native.log` and `-native-game.log`: original
  native 54 checks with the spider warning.
- `build/stalled-combat-path-before.log`: causal fixture failure.
- `build/stalled-combat-path-after.log`: seven corrected runtime checks.
- `build/stalled-path-regression-goty-*.log`: 23 movement regression checks.
- `build/tribunal-walked-showpower-after-native.log` and `-native-game.log`:
  corrected native 54/54 strictly.
- `build/stalled-path-full-main-native.log` and `-native-game.log`: corrected
  native main route, 193/193 strictly.
- `build/tribunal-walked-showpower-azahar.log`, `-game.log` and `-engine.log`:
  preceding CIA program, 54/54 strictly.
- `build/tribunal-walked-showpower-after-azahar.log`, `-game.log`, `-engine.log`,
  `-final.bmp` and `-final-save.json`: corrected CIA, 54/54 strictly.
- `build/stalled-path-showpower-cia-saves-20261015/`: preserved corrected CIA
  ending and Hearthfire return checkpoint.

The corrected private CIA is `build/stalled-combat-path-preview.cia`, SHA-256
`86e382199f19eb895653df4a870042f01cde33641dd12a574adaa5bb44b26bcb`;
its extracted program is `build/stalled-combat-path-preview.cxi`, SHA-256
`a6c7387d0d110a2be4d7819e5f757410e1eaffb823887a7cc92d59a547b98c9b`.
It uses the isolated object-animation pack, including the rebuilt Forge.
Later Radac investigation found five fresh actor indices in that private cell
probe's metadata. A separate corrected pack preserves the existing actor table;
all 12,123 actor references pass the new identity check, and its native weather
and object cases pass 54/54 and 13/13. See `tribunal-walked-blade-acquisition.md`
for this data-preparation correction and the subsequent connected CIA route.
The SD preview is unchanged. Later connected Tribunal quests, full mod
compatibility, the memory warning and physical hardware verification remain
open.
