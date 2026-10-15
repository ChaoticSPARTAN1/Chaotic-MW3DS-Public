# Continuous human Bloodmoon verification

The 20 walked human-route modules now form one case through
`tools/test/build-bloodmoon-continuous.py`. There is one initial accepted
Tribunal save load, survival setting and seed. No per-quest reloads, reseeds,
stat/item grants or position changes occur after LEGIT. The inherited test
character is boosted; this is not ordinary-balance or physical certification.

All 361 original assertion lines remain unchanged. A 362nd assertion checks
the original flight charge, 997121, at the ending independently of the
modules' local snapshots. The generator's `--check` validates composition.

## Corrections exposed by continuous execution

- Two Water Stone shore legs use direct HOPTO player inputs rather than a
  split path-grid approach below the flat shoreline.
- The Skaal attack approach uses the same HOPTO leg already used by the
  wisdom and Ristaag modules at `(-155008,208128,2488)`.
- After the last daedra, Aesliip's authored force-greeting awards his ring
  and ends his life. The route waits for journal stage 85 rather than
  activating his obstructed corpse again. The focused continuation passes
  all 11 expectations with unchanged charge.
- The tomb's short rising return leg at `(1,-5655,-121)` uses a normal jump.
- A genuinely stuck Riekling required an engine recovery correction,
  documented in `visible-blocked-combat-retreat.md`.

## Accepted native result

The complete corrected case passes **362/362** expectations with zero driver
failures, monitor warnings, load/save errors and no flight-charge loss.
It starts from the accepted actual E863 ARM Tribunal ending:
`build/npc-wander-west-tribunal369-cia-saves-20261015/test_tribunal-walked-finale-end.sav`.

Evidence: `build/bloodmoon-continuous-human-route-native{,-game}.log`,
the recorded inputs, generated checkpoints, and
`build/visible-blocked-chase-native-result.json`. That receipt also records
the same engine's strict native main193 and Tribunal369 gates and 29 combat
path checks. Its production source is commit
`9fe3a15217619a44b77d08b2b11a44c8601a1527`.

Earlier complete attempts with charge or driver failures are retained as
failed diagnostics. Their ending saves do not establish successful lineage.
The latest interrupted E863 main194 ARM replay stopped after 158 passing
checks, with no observed failed checks or monitors and no terminal end. Its
28 logged checkpoints and logs are archived in
`build/npc-wander-main194-interrupted-20261015/`; it is not a full pass.

At the user's request to wrap development and set up private GitHub repos,
no new long ARM replay was started. Continuous Bloodmoon ARM, latest-program
ARM regressions, other branches, physical testing and broad mod parity remain
open. The later combat correction remains PC-only; the SD retains E863.
