# A visible target can still have an unusable melee route

## Failure

The continuous human Bloodmoon replay reported a Riekling stuck at
`(-157428, 199937, 1235)` in Felsaad Coast. It had no path, seven seconds of
failed chase progress, a visible player 3113 units away, and only 111 units
of vertical separation. Evidence:
`build/bloodmoon-continuous-water-two-hops-native-game.log`.

The existing unreachable-path recovery required either blocked sight or more
than 180 units of vertical separation. Low obstacles and short ledges can
block the body while leaving the eye ray clear. In that situation sustained
failed movement never reached the recovery planner.

## Correction

`Session::npcCombat` now considers a sustained failed melee chase sufficient
to try the existing reachable-retreat planner, regardless of eye visibility
or the player's relative height. The one-second sampling, two-second grace,
four-second unusable-path threshold, usable ranged-spell exception, physical
route checks, collision, actor speed and stuck monitor are retained. This
changes the actor's attempted movement; it does not exempt it from warnings.

## Evidence and limits

`tools/test/test_stalled_combat_path.cpp` adds a low solid wall with a clear
eye ray. The previous program fails its retreat assertion; the correction
selects the reachable side and physically moves there without damage or a
position reset. Two caster checks retain normal pursuit/firing behavior
when a usable target spell can attack across that same obstruction.
All **29** combat-path checks pass. Logs:
`build/stalled-combat-visible-{before,after}.log`.

A subsequent continuous runtime replay records a Riekling retreat over
reachable ground, with 147.3 units of measured movement toward its goal.
`tools/test/verify_ground_retreat.py` verifies coordinates in
`build/bloodmoon-visible-retreat-native-game.log`; a frost boar also moves
157.8 units. The replay reaches the Bloodmoon ending with no monitor or
driver failures, but has four charge-assertion failures caused by Aesliip's
redundant corpse activation and a tomb return ledge. It is **not** accepted
as a strict storyline pass. The route is being corrected with all original
assertions retained.

The new program remains a PC candidate. This correction is not in the E863
build deployed to the SD card. Current-program complete story regressions,
ARM replay and physical testing are tracked separately. The native tests use
the existing boosted character and survival aid; they do not establish
ordinary-balance play or broad mod compatibility.
