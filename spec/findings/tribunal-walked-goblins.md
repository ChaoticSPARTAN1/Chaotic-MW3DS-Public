# Walked Tribunal goblin quest on the connected character

## Route and dialogue

`goty-main-tribunal-walked-goblins` loads the existing main-story character's
Mournhold arrival checkpoint. It walks through the palace courtyard and Temple
courtyard to Fedris Hler, follows the service / matters to discuss / new recruits
conversation, and obtains the goblin assignment without a `KNOW` command.

The route uses actual doors through Godsreach, Residential Sewers, West Sewers,
Battlefield, City Gate and Armory Ruins to reach Tears of Amun-Shae. It fights
the durzog and both warchiefs, walks to Teran Hall to fight both trainers, then
returns to Fedris through the connected doors. Exact cell checks verify every
transition. Names containing colons use the harness's `|` escape and `$` exact
match, avoiding ambiguous destination prefixes.

The character has the inherited main-route test boosts and the case enables
the player survival aid before `LEGIT`. This is a walking, interaction and quest
regression, not evidence of unboosted combat balance. After `LEGIT` it uses no
position changes, item grants, topic injection, direct activation or navigation
warps. It snapshots gold immediately before the report and verifies the exact
15,000-gold reward, rather than accepting gold already carried into the quest.

## Battlefield ledge

The initial direct exit approach met all quest expectations but reported the
player below every walkable floor at -620, -4264, -2412. At that XY position the
converted collision surface is approximately Z -2446 with a 60.8-degree slope,
above the floor query's unchanged 60-degree limit. Briefly jumping over this
face produced the warning. Merely changing probe timing could hide it; that
was not used as the route correction.

An audit of the original 27-check native log found automatic `uber_fly` casts
while approaching point 41. The original runner verdict therefore establishes
the quest results, but does not establish ordinary walking/jumping throughout.

The corrected public route approaches point 39 and uses normal jumps at points
40 and 41, with explicit height checks, before following points 71, 72 and 73
toward the City Gate door. It snapshots the flight-item charge before travel
and requires that charge to remain unchanged. No collision mesh, player
physics, monitor threshold or warning exemption changed.

## Verification

The corrected native case passes **30/30** with system fonts disabled, zero driver
failures, monitor warnings, load/save errors, navigation warps or crosshair
misses. Its log contains no flight-item casts or automatic floating fallback;
the initial and final charge is 997121. The input completes and saves
`tribunal-walked-goblins-end`. Current evidence:

- `build/tribunal-goblins-two-hops-native.log`
- `build/tribunal-goblins-two-hops-native-game.log`

Historical 27-check evidence, superseded for the traversal claim:

- `build/tribunal-walked-goblins-native.log`
- `build/tribunal-walked-goblins-native-game.log`
- `build/tribunal-walked-goblins-escaped-probe.log` (earlier warning)
- `build/tribunal-battlefield-collision-probe.npz` (private decoded collision)

The historical actual airtime-corrected CIA program passes **27/27** strictly, with
zero driver failures, monitor warnings, load/save errors, navigation warps,
crosshair misses or emulator faults. Its final frame and save complete. Both
historical replays use the former case's 127 executable inputs. Only a trailing blank line
was removed after the emulator loaded its input; the saved native input matches
the public instructions exactly. The emulator runner removes its temporary
input file when it finishes. Evidence:
`build/tribunal-walked-goblins-azahar.log`,
`build/tribunal-walked-goblins-game.log` and
`build/tribunal-walked-goblins-engine.log`. This case
does not establish a clean CIA replay of the corrected 30-check case, the rest of Tribunal, the whole trilogy, natural difficulty,
general Lua support or physical New 3DS verification.

The corrected goblin segment also passes inside the later continuous CIA
attempt, but that attempt fails later in Passage of the Walker and matchmaking.
It does not count as a clean complete Tribunal replay. See
`tribunal-walked-continuous.md`.
