# Plaza rubble and the first Bamz-Amschend ladder approach

The current seed-1 continuous native replay passes 369 checks on the latest
compatible audio/Clockwork candidate. Its first actual CIA replay fails while
approaching `Ex_MH_Pav_Ladder_01`: the player stands on statue rubble near
(135, -124, 500), above the reachable part of the ladder. The target origin is
(28, -62, 227), with its bounding box ending at Z 410.9. The captured failure
shows rubble filling the view (`build/tribunal-seed1-ladder-fail.png`). This
is a failed test-driver approach, with no floor monitor or load/save error.

A replay of the actual failed run's later checkpoint uses ordinary walking
points (-320, -320, 384) and (-64, -220, 384) before the ladder. It enters
Hearthfire Hall and preserves flight charge 997121 in both native and CIA,
2/2 strictly. The checkpoint is investigative evidence from a failed run,
not proof that the earlier full route succeeded. Logs are
`build/tribunal-ladder-southwest-{native,cia}.log` and their game/engine logs.

Applying that approach indiscriminately to all five visits is rejected:
the second visit reaches different rubble at (-33, -286, 768). Native stops
after 154 passes; the corresponding CIA attempt is stopped with 213 passes,
one driver failure, no failed expectations or monitor/load/save errors.
`build/tribunal-current-full-southwest-running-inputs.txt` preserves that
attempt's actual five-visit inputs; its saved state and screenshots are under
`build/tribunal-southwest-all-entries-cia-failed-20261015/`.

The public full case therefore uses the southwest approach only on the first
visit. Later visits retain their original routes. Initial seed 1 is set once
before LEGIT; no mid-route seeds, loads, grants, topic injections, or position
changes are added. The revised public case passes 369/369 strictly in native
(`build/tribunal-current-full-southwest-first-native.log` and game log).
The matching actual CIA replay also passes **369/369 strictly**, with no
navigation warps, crosshair misses, monitor warnings, load/save errors or
emulator faults. It ends at Azura's stage 110 with lit Trueflame and flight
charge 997121 unchanged; the final frame and save complete and are inspected.
Its input snapshot is `build/tribunal-current-full-southwest-first-inputs.txt`.
The receipt `build/tribunal-current-full-southwest-first-result.json` records
matching executable inputs and case/program/data/source/ending hashes.
Actual CIA checkpoints are archived under
`build/tribunal-current-full-southwest-first-cia-saves-20261015/`. No engine
collision, activation distance, or player physics changes are made for this
route correction. This closes the continuous Mournhold-arrival-to-Azura
emulator gate. The source is the existing boosted test character; its earlier
arrival bridge used position changes. Physical play remains unverified.

## West-side approach regression

On the later NPC-wander candidate, an initial-seed-4 diagnostic reaches the
successful matchmaking branch but fails the unchanged flight-charge assertion.
The earlier first ladder approach, from the north plaza entrance toward
(-320, -320), hits rubble and invokes the driver's levitation fallback. The
saved charge falls from 997121 to 997114. This is not a strict full-route pass.

A prefix of the same run saves immediately before that approach and reproduces
the failure: 104 assertions pass, one charge assertion fails, no driver or
monitor errors. The checkpoint is `test_plaza-approach-seed4.sav` under
`build/plaza-seed4-approach-fixture-20261015/`. It is diagnostic evidence from a
failed route, not an accepted complete lineage.

Ordinary walking through (-1280, 1280, 178), (-1280, -768, 178) and
(-768, -768, 384) first reaches the southwest side without crossing the central
rubble. Continuing through the existing two points and activating the ladder
enters Hearthfire Hall with the original flight charge and no levitation.
All three focused native assertions pass strictly, without navigation warps.
Evidence: `build/plaza-west-approach-native{,-game}.log`.

The full and connected Plaza cases now include those three points only on the
first visit. All original 369 and 23 assertion lines respectively are unchanged.
The first revised full native attempt with initial seed 1 reaches the authored
failed-date outcome after 226 passing assertions, without a monitor warning.
The success-branch scenario now starts with seed 4 before LEGIT; it never
reseeds, grants items, warps or reloads mid-route. This complete corrected
native run passes all 369 expectations strictly, with flight charge 997121
unchanged at the ending. Evidence:
`build/npc-wander-west-seed4-tribunal369-native{,-game}.log` and its recorded
inputs. The matching current-program ARM replay also passes all 369
expectations strictly, with zero driver/monitor/load/save errors or emulator
faults. Its ending retains flight charge 997121 and executable inputs match
the native replay. The 36 logged checkpoints are archived under
`build/npc-wander-west-tribunal369-cia-saves-20261015/`, including the accepted
ending `test_tribunal-walked-finale-end.sav`. Receipt:
`build/npc-wander-west-tribunal369-cia-result.json`. This closes the updated
program's full Tribunal emulator gate; inherited boosts, survival aid and
physical testing retain their stated limits.
