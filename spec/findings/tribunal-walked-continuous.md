# Continuous Tribunal replay from Mournhold arrival

## Current October 15 result: 369 strict checks in both runtimes

The revised public case uses initial seed 1, ordinary jumps at the goblin
ledge, corridor points in Norenen-dur, and the southwest Plaza ladder
approach only on the first visit. It passes **369/369 strictly in native and
actual CIA** on the current underwater/audio program and compatible data.
There are no driver failures, navigation warps, crosshair misses, monitor
warnings, load/save errors or emulator faults. The actual CIA final frame and
save complete and are inspected: Temple Courtyard, Azura's `TR_SothaSil` 110,
lit Trueflame, flight charge 997121 unchanged.

Evidence: `build/tribunal-current-full-southwest-first-{native,cia}.log`,
their game/engine logs, `-inputs.txt`, `-result.json`, `-final.bmp`,
`-final-save.json`, and `-cia-saves-20261015/`. The receipt verifies executable
inputs against the public case and records program/data/save hashes. This
closes the continuous arrival-to-Azura emulator gate. The inherited boosted
character, survival aid and earlier arrival bridge remain the scope limits;
physical play and broader mod certification remain open.

## Historical 368-check route and rejected CIA attempt

`goty-main-tribunal-walked-full` joins the sixteen connected quest routes into
one session with 368 expectations. It loads the accepted Mournhold arrival
checkpoint once, sets seed 3 and the survival aid before `LEGIT`, and performs
no later loads, seeds, position changes, grants or topic injections. The
character retains the earlier main-route test stat boosts. Earlier travel into
Mournhold used a separate bridge, so this case covers Mournhold arrival through
Azura's Tribunal ending; it does not prove unassisted full-trilogy travel.

The goblin approach now uses two normal jumps with height checks. Later travel
uses the real doors, services, carried levitation potions and Icarian Flight
scroll, normal waits, earned artifacts and authored quest interactions.

## Native result

The exact existing-profile Clockwork SD candidate passes **368/368 strictly**
in native, with zero driver failures, monitor warnings or load/save errors.
The log contains no automatic flight-item casts/floating fallback. Its charge
remains 997121, and the ending reaches `TR_SothaSil` 110 with lit Trueflame.

Evidence: `build/tribunal-walked-full-hops-native.log`, `-native-game.log`,
`build/tribunal-full-hops-saves-20261015/` and
`build/tribunal-walked-continuous-native-result.json`.

## CIA attempt fails; complete validation remains open

The actual CIA attempt is rejected. The first monitor warning occurs during
step 658, approaching Radac's Forge from Passage of the Walker: the player
falls under the floors near 4992,5927,12288 and the driver uses its flight item.
Later, seed 3 selects the authored matchmaking failure (`MatchMakeSunel` 8),
unlike the native run. Downstream failures accumulate. The attempt was stopped
and preserved after **289 expectations met, 45 failed, 34 driver failures and
one monitor warning**; there were no load/save errors, and it did not finish.

Evidence: `build/tribunal-walked-full-hops-azahar.log`, `-game.log`,
`-engine.log` and `build/tribunal-walked-full-hops-cia-failed-20261015/`.
That archive contains older checkpoints as well as this attempt's checkpoints;
only files whose timestamps and logged saves match this attempt are evidence.
The older 365-check seed-3 native pass also used the flight item at the goblin
ledge and is rejected as evidence of natural traversal.

No physical SD files or owner saves changed. Existing individual quest and
Clockwork passes retain their narrower scope. The continuous CIA replay,
physical play, broader mod compatibility and PC-link gates remain open.
