# NPC AI Behaviour

Mirrors the OpenMW wiki page *Research:NPC AI Behaviour*. Rules read from OpenMW's `mwmechanics/actors.cpp`
(`engageCombat`, `updateGreetingState`, `playIdleDialogue`, the crime-on-sight check), `combat.cpp` (`getFightTerm`,
`isAggressive`, `isAggressionCapable`), `aicombat.cpp` / `aicombataction.cpp` (`vanillaRateFlee`,
`makeFleeDecision`), `aiwander.cpp`, `aifollow.cpp`, `aiescort.cpp`, `mechanicsmanagerimp.cpp` (`awarenessCheck`).
In our words.

## Perception

The awareness check (see `combat.md`): an observer notices the player when its roll (0..99, rerolled every 5 seconds)
is at least the player's sneak term minus the observer's. Not sneaking, only Chameleon or Invisibility can keep the
player unnoticed. Starting a fight, greeting and witnessing a crime also need line of sight.

## Attack on sight

    fight term = Fight + int(iFightDistanceBase - fFightDistanceMultiplier x distance + (50 - disposition) x fFightDispMult)

(creatures count disposition 50; distance ignores height for actors that fly or swim). The actor attacks when the
term reaches 100, it isn't calmed (Calm Humanoid / Creature active), and it sees and notices the player. Immobile
creatures are never aggressive. Guards also attack creatures that are fighting, within `fAlarmRadius`, when the
creature's own fight term against the player is 100.

## Fleeing

    Flee >= 100: always
    rating = (1 - health share) x fAIFleeHealthMult + Flee x fAIFleeFleeMult,
             plus iFightDistanceBase - fFightDistanceMultiplier x distance when the rating isn't 0

An actor flees when the rating reaches 100 and beats its best attack's rating; the choice is made again about every
second. A fleeing actor runs until it is `fFleeDistance` away out of sight. Demoralize raises Flee; Rally lowers it.

## Greetings and idle chatter

- An actor wandering, travelling or with no package, not in combat, swimming or paralyzed, greets once when the player
  is within `AI Hello x iGreetDistanceMultiplier`, in sight, and noticed (after two 0.25 s updates); it turns to face
  the player for `iGreetDuration`. It greets again only after the player has gone `fGreetDistanceReset` away.
- Idle voice lines: while not in combat or following, within 3000 units and in sight, a chance of `fVoiceIdleOdds` per
  1/10000 per frame-at-60-fps.
- Attack voice: `iVoiceAttackOdds` percent per attack; hit voice `iVoiceHitOdds`.

## Packages

- **Wander:** idles, and now and then (a roll of 92+ out of 100, when not walking) walks to a random point
  `(0.2 .. 1) x distance` from where it started, on the path grid when there is one. Idle animations by the
  package's idle chances and `fIdleChanceMultiplier`.
- **Travel:** walks to the point; done within a short distance.
- **Follow:** keeps within `64 + the leader's and its own size` (more with other followers); must first be in range
  and in sight to start.
- **Escort:** leads to the point while the escorted one is within `half extent + 450`; past that it stops and waits
  until they are within `half extent + 250`.
- **Activate:** walks to the object and activates it.
- Walking speed for packages is the walk speed; chasing, fleeing and catching up run (`movement.md`).
- **Getting unstuck** (`obstacle.cpp`): an actor that has stood in the same spot for a while (1.5 s) evades for a
  second, each time the next way round, as (right, forward): right and forward, right, right and back, back, left and
  back, left, left and forward. OpenMW finds its way round with a navigation mesh; we have the path grid only, and the
  wilds have none. So `npcMoveTo` (`combat.cpp`), stuck for half a second, first looks for an opening: the way nearest
  the goal, turned up to about 155 degrees, along which a body fits for 200 units (rays at its sides, knee and chest
  high), keeping to the side it took last; stuck again in the same place, it starts farther round and keeps to the
  way longer. Only with no opening does it use OpenMW's turn. `issue-20` (Drerel Indaren following the
  player down from the rock pillars west of Ald'ruhn) tests it.
- **Footsteps (follow, outdoors):** the player's position is noted every 120 units walked (48 kept, cleared by a
  jump over 700 units). A follower with no path grid route that has lost sight of the player for a second, or made no
  headway for a second, walks those footsteps for up to 10 s: the one nearest it first, then on in order, looking
  ahead to the next two it can see once it has reached one. Held up outdoors this way it may step down a ledge of up
  to 250 units (OpenMW's actors fall off a ledge they walk to; ours otherwise refuse a step down over 48). No
  OpenMW source rule: a stand-in for its navigation mesh. `bug-follow-rock-walk` tests it.

## Findings (2026-09-29)

1. **Attack on sight** rounded differently (OpenMW adds the biases as a whole number), ignored Calm effects from spells
   and abilities, and didn't need line of sight.
2. **Fleeing** used our own health thresholds (`0.1 + Flee / 250` of health, 8-12 seconds); now OpenMW's rating with
   the distance bias, checked again every second or two.
3. **Greetings** repeated every 25-40 seconds within at most 440 units, whether or not the NPC could see the player or
   was busy with a package; now once until the player leaves `fGreetDistanceReset`, with sight, awareness, and only
   wandering / travelling / idle actors.
4. **Escorts** stopped and started at one distance (500), so they stuttered at the edge; now OpenMW's 450 / 250 wait.

Test: `openmw-spec-ai` (generated from the actor data): the fight term and the flee rating at several distances and
dispositions (`Session::fightTermOf`, `fleeRatingOf`). Needs `python tools/test/openmw_specgen.py` on `out/world`.

## Tribunal combat and ambient sound fixes (2026-10-14)

- A caster with a usable target spell holds a clear firing position while waiting for its next cast. The movement
  monitor distinguishes this from an attempt to move. A failed melee pursuit can retreat to a reachable point on
  the actor's own path grid; the actor walks there with collision checks.
- Actor-versus-actor combat uses the path grid across different floors, checks sight and height before a melee
  hit, and changes from running to idle after a sustained blocked pursuit. Path attempts continue, and movement
  restarts the run animation. Losing the target also clears a remaining walk/run loop.
- Ambient loops are ranked by volume with a stable choice among ties, with at most 12 actual entries selected.
  The former volume cutoff admitted every tie, potentially occupying all 23 effects/voice channels. Old selections
  are released before replacements request channels. `test_loop_budget.py` verifies the real native DSP: all
  eight checks pass, including 30 equal-volume loops, 11 simultaneous one-shots and replacement at full capacity.
- `bug-npc-startcombat`, `goty-ebq-tohan-duel`, `goty-tribunal-entry-goblins`, `goty-constant-enchant-save` and
  `goty-voiced-text` all pass with strict navigation on the PC. Tohan's test now waits for Daris to recover from the
  authored knockout before speaking to him, and retains the key, helm and save/reload expectations (12 checks).
- The earlier `d297171` 3DS binary in Azahar passed all 78 Tribunal route expectations with zero monitor warnings,
  driver failures, navigation warps, crosshair assists, load errors or save errors. The preceding run passed the
  story checks but reported 11 sound-channel failures and 2 actors running in place. The same monitors remain
  enabled. This route uses a prepared character and inter-cell test travel; physical device verification remains open.
- The intermediate replay with protected speech, channel reuse and knockout recovery passed all 78 story checks,
  but reported four plaza guards in `WalkForward` without sufficient position change while their AI was idle.
  The guard pursuit fix below clears those warnings in the latest replay.

## Knockout recovery after scripted combat ends (2026-10-14)

Actor recovery now advances in the common actor update, once per frame, and remains paused in menus. It previously
advanced only inside combat handlers. Tohan's script can end a duel with a small positive timer still left: an actual
3DS run retained 0.233335 seconds for 30 seconds, leaving Daris unconscious and unable to hand over the key.

`test_npc_knock_recovery.py` reproduces that timing with the real Ajira actor, `knockDown` and `stopCombat`, then
checks the paused menu, natural recovery, released animation and normal conversation. The original runtime fails
the last three checks; the updated runtime passes all six. NPC combat and duel handlers share the same recovery
step. The actual 3DS Tohan route also passes all 12 expectations with zero monitors, load errors or save errors.

## Guard pursuit and ordinary wandering (2026-10-14)

A bounty previously consumed every idle guard's update, even beyond the 1500-unit arrest radius where
`guardCheck` immediately returned. An existing wander then kept its walk animation while its timer and movement
stopped. The 3DS plaza reproduction captured a guard 2432 units away with an unchanged wander timer and no path.

`guardCheck` now reports whether it used the update. Distant guards continue their ordinary package. Nearby
pursuit clears an old wander path and shows walking only when collision movement actually changes position;
a blocked guard remains idle and keeps attempting the path. Nearby arrest and resisted-arrest combat still work.
The actor monitor and its warning thresholds remain enabled; warnings now include additional AI diagnostics.

Evidence:

- `test_guard_pursuit.py`: six checks on a real Census Office guard pass. Before the fix, the distant-bounty
  wander and zero-movement animation checks failed. Ordinary wandering, arrest distance, arrest and resistance
  are also checked.
- Seven existing native crime, guard and full Tribunal cases pass with strict navigation.
- The actual 3DS executable in Azahar passes the short plaza battle (2 expectations) and full Tribunal route
  (78 expectations), with zero monitor warnings, driver failures, navigation warps, crosshair assists, load errors
  or save errors. The final frame and save finish. The character is prepared and inter-cell travel uses test GOTO.
- The first native run of the shortened `goty-tribunal-plaza-battle-repro` case timed out against one fabricant
  after friendly fire attracted moving guards (journal 25 rather than 30). The driver correction below resolves
  this failure and adds a zero-bounty check; the historical eight-case run remains recorded as seven passes.

Logs: `build/guard-pursuit-before.log`, `build/guard-pursuit-after.log`,
`build/native-results/20261014-221330`, `build/guard-prechange-plaza.log`,
`build/guard-fixed-repeat-plaza.log`, `build/plaza-battle-fixed-azahar.log`,
`build/tribunal-guard-fixed-azahar.log`. Physical device verification remains open.

## Driven combat and the melee cone (2026-10-14)

`KILL` previously checked for bystanders under the activation crosshair, while a real melee blow chooses the nearest
living actor inside a wider cone. A nearby guard beside the crosshair could receive the blow. The shortened
Tribunal battle then attracted guards and eventually murdered one while its intended fabricant survived.

The game now exposes its existing melee selection as `Session::playerMeleeTarget`, and `playerSwing` uses that
shared function without changing its reach, cone, height or sight rules. The driver checks the same selection,
steps around another actor and holds a raised blow until it can be released safely. Ranged attacks retain their
crosshair and protected-companion conditions. Hits still go through normal player input, animation and combat.

- Exact pre-change `724bde7` native build: the shortened battle fails its journal and zero-bounty checks, reports
  one combat timeout, and ends with bounty 1040. Updated native and actual 3DS runs pass all three expectations,
  including journal 30 and bounty zero, with zero monitor warnings, driver failures or navigation assists.
- Nine standalone native cases pass with strict navigation: crime pay/jail/resist, guard greeting, two console
  guard cases, the short plaza battle, full Tribunal route and Tohan's nonlethal duel. Six focused guard checks
  also pass. Results: `build/native-results/20261014-222157`, `build/melee-cone-guard-tests.log`.
- The companion `goty-bloodmoon-stones-beasts` case requires a `bloodmoon-sun-done` checkpoint. Its initial batch
  attempt without one is invalid setup. An older owned test checkpoint has negative legacy skill bonuses,
  including Restoration, and fails six later healing/quest expectations in both exact pre-change and updated
  builds. It is retained as historical diagnostic evidence.
- Starting fresh on the updated runtime, the connected eight-stage Bloodmoon chain passes all 83 expectations:
  Fort/Skaal, Wind, Earth, Trees, swimmer, Water, Sun and Beasts. All have zero monitor warnings, driver failures,
  navigation warps, crosshair assists, load errors and save errors. The Beasts stage passes all 14 expectations,
  including five Rieklings, extracting the arrow, healing the protected bear and completing all six stones.
  The fresh Sun checkpoint contains ordinary positive test skill bonuses and no skill damage; no save editing
  or new stat boost was added. Existing prepared-character and test travel steps remain in these route cases.
- The updated actual 3DS executable in Azahar also passes all 78 full Tribunal route checks, with zero monitor
  warnings, driver failures, navigation assists, load errors or save errors; the final frame and save finish.

Logs: `build/melee-baseline-plaza.log`, `build/melee-cone-plaza-3ds.log`,
`build/melee-cone-beast.log`, `build/melee-baseline-beast.log`, `build/melee-cone-tribunal-3ds.log`,
`build/melee-cone-fresh-goty-bloodmoon-*-game.log`. Physical device verification remains open.

## Remaining AI differences

- The flee decision doesn't weigh the best attack's rating (OpenMW's anti-flee), so an actor with a strong weapon flees
  sooner here.
- Combat action choice (which weapon or spell, `rateWeapon` / `rateSpell`) is our own: melee or ranged by the record's
  weapon, spells by a timer.
- Wander idle animations don't use the package's idle chances (the converter doesn't write them).
- Guards don't attack fighting creatures on their own.
- Followers don't use OpenMW's follow distance by size; they keep 180 units.
