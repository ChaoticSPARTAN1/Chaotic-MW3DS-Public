# Idle flying creatures and newly loaded terrain

The preceding full CIA replay meets all 193 story checks but reports one cliff
racer 37 units below terrain near Red Mountain, at 40659, 59154, 7743. Moving
flyers already correct small floor overlaps in `npcStep`. Idle flyers instead
return from `actorGravity` before querying newly available support geometry.

Live flyers now use the existing periodic floor query to resolve only a small
upward overlap, bounded to 40 units per correction and using the same footprint
and two-unit clearance as moving flyers. Their ordinary altitude is retained;
they receive no downward gravity. Position, aim box, drawn placement and actor
blocker are synchronized. Grounded actors and dead flyers retain their existing
gravity path. Monitor limits and exemptions are unchanged.

## Before and after

`tools/test/test-idle-flyer-floor.ps1` exercises the actual Session without game
data. The preceding combat implementation fails when terrain becomes available
under an idle flyer with a 37-unit overlap. The corrected fixture passes **12
checks**: absent geometry does not move it, a small overlap resolves with box
and blocker updates, normal flight altitude and health persist, a distant
surface does not cause a snap, dead flyers fall and land, and grounded actor
overlap recovery is preserved. Evidence: `build/idle-flyer-before.log`,
`build/idle-flyer-after.log` and the unit run under
`build/native/idle-flyer-floor-unit/`.

`goty-idle-flyer-floor-overlap` recreates the overlap against the actual Red
Mountain geometry with AI movement disabled. The preceding native program and
preceding CIA both reproduce the terrain warning at the recorded XY position.
Their height is 38.2476 units below the centre floor. The corrected native and
CIA programs pass **4/4 strictly**, with the actor alive, its reference Z at
7799.19 and its centre-floor clearance at 17.9419. The larger clearance comes
from the highest floor under its footprint on the slope. There are zero driver,
monitor, load/save failures or emulator faults; the final CIA save/frame finish.

Evidence: `build/red-mountain-flyer-before.log` / `-after.log`,
`build/idle-flyer-before-azahar.log` / `-before-game.log`, and
`build/idle-flyer-after-azahar.log`, `-after-game.log` and `-after-engine.log`.

The runner now explicitly exits zero on a successful case. A preceding failed
native case otherwise left PowerShell's exit code at one for the following
successful case. The same before/after pair now returns **1 then 0**; the
preceding game's expected failing assertions and warning remain unchanged.

## Regression and verification scope

Existing converted-world netch placement, flyer chase and grounded overlap/fall
checks pass **6 + 5 + 9** expectations, all strictly clean. The updated native
main route passes **193/193**, with system fonts disabled and zero driver,
monitor, load or save errors. Evidence: `build/idle-flyer-regressions.json`,
the matching `build/idle-flyer-regression-*.log` files and
`build/idle-flyer-full-main-native.log`.

The immutable private CIA is `build/idle-flyer-preview.cia`, SHA-256
`cf721d671c05562575c6b1d3f4812e1b0356e8b0db1a00e6d153c65ca271c017`.
Its actual program is `build/idle-flyer-preview.cxi`, SHA-256
`4403d028e1e1f38f5b7d472b57c2a02e5a6b00a26260e71e16650a53b8d4146e`.
Its full CIA replay has completed all **193 story expectations**, with zero
driver, load/save errors or emulator faults and a completed final frame/save.
There are no creature-floor or player-fall warnings. The strict result still
fails on one retained-memory warning at Urshilaku Camp: 76364, 75167, 74876,
74651 KB free plus retained owner bytes across visits. That separate ownership
or allocation issue remains unresolved. Evidence:
`build/idle-flyer-full-main-azahar.log`, `-game.log`, `-engine.log`,
`-final.bmp` and `-final-save.json`.
The focused reproduction does not establish a clean full route or every
possible flying-creature placement. Full GOTY and physical gates remain open.
The previously copied SD preview remains unchanged while the owner installs it.
