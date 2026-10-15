# Tribunal: connected blade acquisition

The preceding actual CIA weather-machine ending continues through six public
cases, each passing strictly in native and the matching CIA program in Azahar:

| Case | Checks | Ending |
| --- | ---: | --- |
| `goty-main-tribunal-walked-missinghand` | 15 | Salas Valor defeated, blessing accepted, Almalexia's blade piece received |
| `goty-main-tribunal-walked-champion` | 26 | Next-day duel won, dagger rewarded, Karrod's blade piece received |
| `goty-main-tribunal-walked-matchmaker` | 26 | Sunel and Marena matched; BiPolar Blade rewarded |
| `goty-main-tribunal-walked-forgedblade` | 27 | Two earned donations exchanged; three pieces forged into the unlit blade |
| `goty-main-tribunal-walked-radac` | 10 | Radac explains the required Tar; journal stage 77 |
| `goty-main-tribunal-walked-norenen-entry` | 8 | Second rock barrier blasted, ordinary entrance into Norenen-dur |

These **112 checks in each runtime** cover connected walking, actual doors,
naturally learned dialogue, ordinary combat, item consumption, quest rewards
and normal rest/wait menus. There are zero driver failures, monitor warnings,
navigation warps, crosshair fallbacks or load/save errors. Each CIA run finishes
its final frame/save with zero emulator faults. The cases retain the earlier
character's test boosts and set survival aid before `LEGIT`; they do not
establish unboosted combat balance. They use no grants or injected topics after
`LEGIT`.

## Dialogue and duel

Almalexia's natural chain is `you are the one`, `reclaim your station`,
`twin blades`, then `Trueflame`. The earlier shortcut omitted the second topic.
Barenziah's response about the blade pieces introduces Karrod. Helseth's
response introduces the duel, and the character leaves through the actual
palace doors, waits 24 hours in Godsreach, and returns the next day. A finite
strike stops when Karrod yields and forces his greeting. The character does
not kill him or use a position change to enter the arena. Helseth's later
chain is `plans for you`, `recent events`, then `learn more about the attacks`.
That completes stage 100 and allows Karrod's blade-piece response.

The duel logs include an assault notice of 40 with nobody to report it. A
strict pass does not mean the log contains no crime events.

## Earned museum donation

The character initially owns only one eligible museum artifact: Helseth's
Dagger of Symmachus. The second is earned through Sunel's branch of the
matchmaking quest. Marena's greeting introduces `Meet someone new`. Sunel's
`women` and `foolishness` responses establish the introduction; after arranging
the date, his further `women` response introduces the now-available Marena topic.
The character gives the optimistic advice, waits through the ordinary menus,
then visits the couple in the Trader after their successful date.

The authored date outcome is random. Even the best advice succeeds only when
the script's `Random 100` result exceeds 33. The first CIA run legitimately
took the failure branch. The final case sets **seed 1 before `LEGIT`**, and
passes the success branch in both runtimes. It checks that branch explicitly;
the test does not claim the advice guarantees success. Intermediate attempts
to seed during the route were rejected by `LEGIT` and are not accepted results.

The Museum's own script introduces eligible artifact topics from the actual
inventory. `pieces of the blade`, `one piece` and `compensation` establish the
exchange. Both the earned dagger and BiPolar Blade are donated; the case checks
their removal and the two donations before receiving the Dwemer Battle Shield.
Yagak separates its blade piece and consumes all three pieces. The character
waits 48 hours through the normal rest/wait menu, returns and receives the
unlit blade at journal stage 65, then learns to seek a Dwemer at stage 70.
No museum display is stolen and no second artifact is supplied by the harness.

## Isolated pack identity correction

The isolated Forge conversion had preserved reference identity and skeleton
indices but had written its fresh actor indices into the existing pack's cell
metadata. Its five actor references pointed at the first five unrelated actor
records. This made Radac give a generic NPC greeting. The production full-pack
converter's table was consistent; the error was in private cell preparation.

`tools/test/check_cell_actor_identities.py` now checks this invariant against
the pack's actual actor table. It reports five mismatches in the original probe
and zero after restoring the existing indices. The corrected separate pack
passes **12,123 actor references with zero identity errors**. It leaves the
older full replay's frozen data untouched. On the corrected pack, the native
weather-machine case still passes 54/54, the object passage/save/load case passes
13/13, and the connected Radac conversation reaches stages 75 and 77 in 10
checks.

The corrected CIA Radac route now also passes **10/10 strictly**, using a
northern Plaza approach waypoint to reach the ladder through the actual hole.
It starts from the accepted actual CIA forged-blade ending and reaches journal
stages 75 and 77 through the naturally offered conversation.

The additional second rock barrier in Passage of the Walker is exported through
the same production object-animation path into a separate private pack. The
conversion preserves 151 reference identities and its three actor indices.
The first walked blast/entrance probe reaches Norenen-dur but has a retreat
waypoint failure and uses the inherited flight kit. It is not an accepted route.
The corrected authored approach uses a higher retreat point and a normal hop
along the cave entrance's actual center line. It passes **8/8 strictly in
native and the actual CIA**, without any flight-kit activation. Both runs have
zero warnings/errors, navigation warps or crosshair fallbacks, and the CIA
finishes its final frame/save without emulator faults. No potion is needed
for this entrance.
The same case on the preceding unconverted Walker metadata fails its Death1
check and falls back to the inherited flight kit. That preceding run is not
accepted as natural traversal even though it eventually enters Norenen-dur.

## Local evidence

- `build/tribunal-walked-missinghand-reclaim-native.log` and `-native-game.log`;
  `build/tribunal-walked-missinghand-azahar.log`, `-game.log`, `-engine.log`.
- `build/tribunal-walked-champion-final-native.log` and `-native-game.log`;
  `build/tribunal-walked-champion-azahar.log`, `-game.log`, `-engine.log`.
- `build/tribunal-walked-matchmaker-seed1-native.log` and `-native-game.log`;
  `build/tribunal-walked-matchmaker-seed1-azahar.log`, `-game.log`, `-engine.log`.
- `build/tribunal-walked-forgedblade-native.log` and `-native-game.log`;
  `build/tribunal-walked-forgedblade-azahar.log`, `-game.log`, `-engine.log`.
- Named `*-cia-saves-20261015/` folders and `*-final.bmp`/`*-final-save.json`
  preserve the accepted actual CIA endings before emulator reuse.
- `build/object-animation-actor-identity-before.log`, `-after.log`, `-full.log`;
  `build/identity-showpower-native.log` and `build/identity-forge-native.log`.
- `build/tribunal-walked-radac-identity-native.log`: corrected speaker, 10/10.
- `build/tribunal-walked-radac-identity-azahar.log`: first CIA approach blocked
  on Plaza rubble, with a wrong-cell cascade. A northern approach waypoint
  passes a focused native check. The complete corrected route passes 10/10 in
  `build/tribunal-walked-radac-plaza-native.log` and `-azahar.log`, with their
  archived game/engine logs and final CIA frame/save.
- `build/object-animation-walker-convert.log`,
  `build/object-animation-walker-actor-identity.log` and
  `build/tribunal-walked-norenen-blast-native.log`: second-barrier investigation.
- `build/tribunal-walked-norenen-before-native.log`: unconverted metadata,
  7 expectations met, one animation failure and flight-kit fallback.
- `build/tribunal-walked-norenen-approach-native.log`: corrected normal walking
  and jumping, 8/8 strictly, with no flight-kit use.
- `build/tribunal-walked-norenen-entry-azahar.log`, `-game.log`, `-engine.log`,
  `-final.bmp`, `-final-save.json` and `build/tribunal-walked-norenen-cia-saves-20261015/`:
  corrected actual CIA passage, 8/8 strictly, preserving the blasted Walker and
  Norenen-dur entry saves before emulator reuse.

The program remains the private `stalled-combat-path-preview.cxi` described in
`tribunal-walked-showpower.md`. The connected Tar return and lit Trueflame now
pass 36/36 strictly in native and the matching CIA, including the return to
Almalexia at stage 100; see `tribunal-walked-trueflame.md`. The subsequent
Clockwork City finale passes 56 checks in each runtime across four checkpoint
cases; see `tribunal-walked-clockwork.md`. Full mod compatibility and physical
verification remain open. The owner's SD preview has not been changed by these
probes.
