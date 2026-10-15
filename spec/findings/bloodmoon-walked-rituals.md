# Connected walking routes for the Skaal rituals

The public Wind, Earth and Trees cases continue the actual CIA Skaal ending.
Each subsequent case uses the preceding actual CIA ending as its single source
load. All three pass strictly in native and the current ARM program: **12 + 11
+ 11 = 34 checks per runtime**. Their executable inputs match the recorded ARM
inputs. Every final frame/save completes and is inspected. Flight charge stays
997115 and bounty stays zero, with no driver failures, monitor warnings,
navigation warps, crosshair fallbacks, load/save errors or emulator faults.

Each retains the test character's inherited boosts and GOD:2, with seed 11 set
before LEGIT. There are no new levels, boosts, grants, topic injections or
position changes after the source load. These establish emulator traversal and
quest behavior with that character, rather than physical or unboosted play.

## Wind: 12 checks

Ordinary travel leads from the Shaman's Hut to the Wind Stone, then to the real
Glenschul's Tomb door. The character opens the Greedy Man's Bag, leaves the
container screen and tomb through normal controls/doors, and walks back to
complete `BM_Wind` 100 and the first restored stone. The small outdoor actor
descent fix is independently reproduced in `outdoor-actor-rock-step.md`.

Evidence: `build/bloodmoon-walked-wind-rock-step-{native,cia}.log`, game/engine
logs, final frame/save, `-result.json`, and `-cia-saves-20261015/`.

## Earth: 11 checks

The character walks to the Earth Stone and the Cave of Hidden Music. Its real
door connects to the Chamber of Song. Eight ordinary activations play the two
authored pipe sequences, followed by the scripted completion wait. Both cave
doors and the overland return complete `BM_Earth` 100 and the second stone.

Evidence: `build/bloodmoon-walked-earth-cia-source-native.log`, its game log,
`build/bloodmoon-walked-earth-cia.log` and game/engine logs, final frame/save,
`build/bloodmoon-walked-earth-result.json`, and `-cia-saves-20261015/`.

## Trees: 11 checks

The character walks from the Earth ending to the Tree Stone, then follows its
eastward lead to the unique Riekling. Ordinary combat and corpse looting recover
the seeds. Walking to fertile soil triggers the authored planting choice. The
case accepts it and allows its script callback to run before checking the
consumed seeds and journal. Returning to the stone completes `BM_Trees` 100
and the third restored stone. No creature is removed through a test command.

Evidence: `build/bloodmoon-walked-trees-cia-source-native.log`, its game log,
`build/bloodmoon-walked-trees-cia.log` and game/engine logs, final frame/save,
`build/bloodmoon-walked-trees-result.json`, and `-cia-saves-20261015/`.

Receipts record case, program, data and actual CIA source/ending save hashes.
The rejected first Water prototype reaches
the Swimmer and the submerged Gorge door without the former setup teleport,
but its mountain approach reports a fall and the interior flask approach fails.
That attempt is rejected; the corrected route below closes the Water gate. Existing legacy
teleport cases retain their narrower story-test scope.

## Native continuation through the remaining three rites

The corrected Water case now passes **13/13 strictly in both native and ARM from
the actual CIA Trees ending** on the deployed D42B program. It walks the longer coastal approach, follows the Swimmer,
dives through the real submerged door, and uses the flooded passage beneath the
interior wall. Ordinary combat defeats the flask's guardian. The same submerged
passage and a diagonal swimming ascent return to the surface; no flight is used.
The ARM ending and final frame complete; the frame is inspected. Receipt:
`build/bloodmoon-walked-water-result.json`; exact inputs and native/ARM logs
are retained under the `bloodmoon-walked-water` build prefixes. The actual ARM
ending is archived in `build/bloodmoon-walked-water-cia-saves-20261015/`.
The first four rites therefore total **47 strict checks per runtime**.

From that native ending, Sun passes **13 checks**, entering Penumbra through
its actual door, defeating the Lightkeeper, using its eye on the ice wall and
walking back. The character initially lacks a healing spell. A separate
**14-check** preparation walks to Fort Frostmoth, pays for the established boat
and strider services, and uses Folvys Andalor's normal temple spell shop to buy
Heal Companion. It checks that the spell changes from unknown to known and
gold decreases, then pays to return to the fort.

Beasts then passes **19 checks** with ordinary defense against all five quest
Rieklings, arrow removal, casts of the bought spell and a ground escort around
Lake Fjalding. No warhammer, spell or magicka refill is granted. The inherited
magicka is sufficient. The healed bear survives at health 900; all six rites
are complete at `BM_Stones` 80 and the authored `stones` global becomes -1.
This uses the private short-rise build described in
`outdoor-actor-short-rises.md` and the corrected route around a rock.

These **59 native checks** have no failed expectations, driver failures,
monitor warnings, load/save errors, navigation warps or crosshair fallbacks.
Every ending preserves flight charge 997115 and bounty zero. This does not
certify the pending ARM continuations or a continuous single-session Bloodmoon
replay. Case/input, program and source/ending save hashes are recorded in
`build/bloodmoon-walked-native-last-three-rituals-result.json`.

Sun subsequently passes **13/13 strictly in native and ARM from the actual
ARM Water ending** on private short-rise program 75B5. Its ending save and
final frame complete, and the frame is inspected. Receipt:
`build/bloodmoon-walked-sun-step-up-result.json`; ARM saves:
`build/bloodmoon-walked-sun-step-up-cia-saves-20261015/`. The healing purchase
also passes 14 native checks from this actual Sun ending; its matching ARM
replay is active. Five walked rituals therefore pass **60 checks per runtime**
across the recorded D42B/75B5 programs. Beasts and the later ARM routes remain
open.

## Wisdom trial: native continuation

`goty-main-bloodmoon-walked-trial` continues the native Beasts ending and passes
**16 strict native checks** on the short-rise program. It walks back to the
Greathall, learns the crime through Heart-Fang, visits both huts through their
real doors, retrieves the pillow and concealed letter, and returns for the
exile verdict and helmet. The route skirts a tree beside the rejected first
waypoint; that first attempt spends flight charge and is not accepted. The
accepted case preserves charge 997115 and bounty zero, with no monitor,
driver, load/save, navigation-warp or crosshair-fallback reports.

Evidence: `build/bloodmoon-walked-trial-public-native{,-game}.log`, exact inputs
and `build/bloodmoon-walked-trial-native-result.json`. ARM continuation is open.
The original ceremony shortcut is insufficient for natural progression:
Korst does not yet offer Ristaag. Heart-Fang's next greeting starts the strength
test (`BM_Draugr`); Aesliip and the Skaal attack must precede the ceremony.
