# Totem and uninterrupted Ristaag

The normal quest order now reaches the Totem quest after the strength trial,
village attack and actual cure. `goty-main-bloodmoon-walked-ceremony` passes
**12 strict native checks from the actual ARM cure ending**. Korst's dialogue
teaches the topics, the player walks to Skaalara, follows its interior passage,
uses the carried lockpick on the real chest, retrieves the Totem, returns it
to Korst outside the village and receives the hunt invitation. A normal jump
handles a climb on the return. No flight charge is spent and bounty is zero.
The original ARM continuation reached seven checks, then failed against a
placed snow mesh on the return to Skaal. Its rejected log is retained under
`build/bloodmoon-walked-ceremony-cia`. The revised return passes north of
`Terrain_BM_snow_02` and `Terrain_BM_snow_04` instead of walking below their
collision surfaces. The complete case now passes **12 strict ARM checks**
from the actual ARM cure ending on the private script-context cache program.
Evidence: `build/bloodmoon-walked-ceremony-snow-bypass-cia{,-game,-engine}.log`,
exact inputs and ending saves. No grants, flight or monitor waivers were added.

`goty-main-bloodmoon-walked-ristaag` passes **29 strict native checks** in one
continuous run from that native ceremony ending through the heart handoff and
summon-bear reward at `BM_BearHunt1` 100. It uses the normal rest menu to wait
until nightfall, walks to Rolf, follows the hunt, searches for both companions
on foot, defeats the three werewolves and spirit bear with carried weapons,
loots the heart and walks back. Rolf remains alive at health 346. Flight charge
stays 997115 and bounty stays zero. One initial LOAD/seed/survival setup is used;
there are no later loads, seeds, position changes, grants or magicka refills.
Inherited test boosts and GOD:2 remain.

The outbound route skirts two large placed snow hills whose collision surface
is hundreds of units above LAND. The rejected route aimed underneath one.
An inherited wait-for-Rolf step also stopped while Rolf was leading the hunt;
following the scripted route removes that incorrect wait. A further normal
jump handles the final route's short rise. Attempts that spent levitation
charge are rejected, and no monitor check is waived. Evidence:
`build/bloodmoon-walked-ristaag-return-hop-{native,native-game}.log` and exact
inputs; receipt: `build/bloodmoon-walked-ristaag-result.json`.

## Border save streaming

Separately reloading the hunt's border checkpoint exposed a real redundant
geometry load. Save restoration deferred optional neighbours by shrinking the
retained set to one cell. When the saved feet were just over a grid boundary,
the current cell changed and its still-needed neighbour was freed, then loaded
again on the first frame. The before run reaches all seven return checks but
fails strictly with a 0.1-second reload warning.

Deferral now blocks new optional-cell admission while retaining the ordinary
3x3 neighbourhood. Existing geometry stays available; current-cell loading and
memory admission guards remain in force. The identical seven-check native
return now passes strictly. `goty-main-bloodmoon-walked-ristaag-return` keeps
those inputs as a regression. Its actual ARM replay now passes all seven
checks strictly, with no driver failures or monitor warnings, on the private
border-retention program. Evidence: `build/border-save-retention-cia.log`,
its game/engine logs and exact inputs; the ending save and hash are recorded
in the Ristaag receipt. This change is not yet copied to SD.

Private border program CXI SHA256:
`0ddc277661d805d8e9e720334f4180c45b3d0988bf651509e84d2904c10ccf44`.
Native SHA256:
`44b5295fd3febdafbe4dc7c5aa993fd1b345e5985ad7afb0531c940f7393560d`.
A complete ARM lineage through the preceding rituals/trial, later Bloodmoon
stages, physical tests and broader mod certification remain open.


## Current ARM lineage and cache fix

The native main quest (193), Tribunal (369), revised Totem (12), and Ristaag
from the historical native Totem ending (29) all pass strictly on the private
script-context cache program. The seven-check border restore also passes
strictly on ARM on its preceding border program.

Continuing Ristaag from the **new actual ARM Totem ending** reaches all 29
native quest checks but emits a mounted-riekling movement warning during
the return at `-157362,201671,1277`. That run is rejected strictly; its ending
is not an accepted next-quest source. Evidence:
`build/bloodmoon-walked-ristaag-actual-ceremony-native{,-game}.log`.
The matching uninterrupted ARM hunt now passes **all 29 checks strictly**
from the actual ARM Totem ending, with no driver failures, monitor warnings,
load errors or save errors. The summon-bear reward is known, flight charge
remains 997115 and bounty is zero. Evidence:
`build/bloodmoon-walked-ristaag-full-cia{,-game,-engine}.log`, exact inputs,
ending save and hashes in the receipts. This ARM pass does not clear the
separate native mounted-riekling warning. The main-quest ARM regression is running. The full Beasts replay on the
cache program is rejected: its mounted-riekling fight times out on ARM
while the identical native case passes all 19 checks. The preceding actual
ARM stone/arrow/healed checkpoints and the failed log are retained under
`build/bloodmoon-walked-beasts-context-cache-rejected-20261015`.
No player swings were logged in the mounted fight. The focused diagnostic
identifies the cause: the settings files stored Quick casting On, but the
reader's one-character offset error loaded Off. The runtime therefore kept
magic hands raised, and automated held attack input did not switch to melee.
The corrected reader preserves both settings, and the driver uses the normal
Ready control to request melee in manual mode. Both modes now pass nine
focused native and ARM checks. See
[quick-casting-reload.md](quick-casting-reload.md). The full Beasts replay now passes **all 19 checks strictly on ARM** on that
fixed program from the actual ARM healing ending. Its actual stone ending
continues into **16 strict native and ARM wisdom-trial checks**. The original
failed runs remain rejected. The new cache program and route changes
remain on the PC; the SD installer is unchanged.

The cache fix and measured ARM comparison are documented in
[script-reference-cache.md](script-reference-cache.md).


## Karstaag briefing and sea entrance

`goty-main-bloodmoon-walked-karstaag-start` passes seven strict native checks
from the actual ARM Ristaag ending. Korst naturally teaches `death of the
horkers` through `ominous signs`, then `Castle Karstaag` through that horker
topic. The original legacy case skipped the middle topic using `KNOW`.
No forced topic learning is needed. The horker response leaves the journal
at 10; the castle response raises it to 30. An incorrect stage-20 assertion
is retained as a rejected attempt, not treated as a missing game update.

`goty-main-bloodmoon-walked-karstaag-entry` joins that briefing to the overland
trip and sea-cave entry in one continuous run: **14 strict native checks** from
the actual ARM Ristaag ending through Krish's agreement at `BM_FrostGiant1` 70.
It walks 77 exterior legs, dives through the real underwater door, follows
the submerged entrance passage and normal path grid, then speaks to Krish.
Flight charge remains 997115 and bounty zero. There is one initial LOAD/seed/
survival setup, with no grants, forced topics, later loads, position changes
or magicka refills. Inherited boosts and GOD:2 remain.

The first dive target incorrectly aimed below the sea floor (-500 instead
of -400 there), and straight activation after entering tried to rise into
the submerged passage's ceiling. Both rejected logs are kept. The accepted
route uses reachable underwater heights and explicit dive inputs before
joining the interior path grid. No collision or monitor checks were waived.
Evidence: `build/bloodmoon-walked-karstaag-entry-full-{native,native-game}.log`,
exact inputs, source/ending saves and
`build/bloodmoon-walked-karstaag-entry-result.json`. The identical case now
passes **all 14 checks strictly on ARM** from the actual ARM Ristaag ending,
with no driver failures, monitor warnings, load errors or save errors.
ARM logs use `build/bloodmoon-walked-karstaag-entry-cia`; the actual ending
and hash are in the receipt. The eight grahl, Dulk's report, Korst's reward
and the final Hunt remain open.


## Complete Karstaag continuation

`goty-main-bloodmoon-walked-karstaag` joins the complete quest in one run from
the accepted ARM Ristaag ending: **33 strict native checks** through Korst's
reward at `BM_FrostGiant1` 100. It follows the briefing, walks to the sea cave,
dives through the real entrance, speaks to Krish, kills all eight grahl with
carried weapons, escorts Krish through the guarded door, fights the six
hostile banquet-hall rieklings, hears Dulk's report, exits normally and walks
74 exterior legs back to Korst. Krish remains alive at 200 health. The actual
ice longsword reward is received, flight charge stays 997115 and bounty zero.

The cave door requires Krish's `openDoor` local and his distance within 512.
Escorting within 300 keeps him near it. His vanilla local script resets
Wander to Follow two seconds after the post-grahl conversation; waiting five
seconds there lets that reset finish before travel. Without that wait, the
uninterrupted run leaves him behind and fails. The separate saved segment
passed, so it did not establish a continuous pass. Those rejected logs remain
retained. Fighting the six hostile guards is part of this route; no AI or
monitor condition is waived.

There is one initial LOAD/seed/survival setup, with no grants, forced topics,
position changes, later loads or magicka refills. Inherited boosts and GOD:2
remain. Evidence: `build/bloodmoon-walked-karstaag-full-follow-wait-native`,
its game log, exact inputs and ending save. Receipt:
`build/bloodmoon-walked-karstaag-full-result.json`. The identical full ARM
case now passes **all 33 checks strictly** from the actual ARM Ristaag ending
on the casting-reload program. Its ending save continues into the native
Hunt case, documented in [bloodmoon-walked-final-hunt.md](bloodmoon-walked-final-hunt.md).


## Restoring the earlier ARM lineage

The repaired full Beasts case passes 19 strict ARM checks from the actual ARM
healing ending, with the bear alive at 900 health, all ritual journals complete,
flight charge unchanged and bounty zero. Evidence uses
`build/bloodmoon-walked-beasts-reload-fixed-cia`.

The actual ending starts the wisdom trial: 16 strict native and ARM checks on
`goty-main-bloodmoon-walked-trial`. Its source has health 2.92 and a hostile
mounted riekling nearby. A two-second pause before enabling the inherited
survival fixture let the character die during reload, invalidating the first
attempt. The test now applies its existing GOD:2 fixture on the same initial
LOAD step, before simulation resumes. No player or quest state is granted.
The known short snow rise uses a normal jump. Evidence:
`build/bloodmoon-walked-trial-actual-beasts-{guard-native,cia}` and game logs.

Strength from that actual ARM wisdom ending now passes **31 strict native
and 31 strict ARM checks**. Evidence uses
`build/bloodmoon-walked-strength-actual-trial-{native,cia}` prefixes. This closes more of the lineage but does not
yet replace the earlier native Strength checkpoint in the later accepted
ARM attack/cure/Totem/Ristaag/Karstaag sequence.


Continuing the attack from this new actual ARM Strength ending exposes an
additional automation issue. Native reaches the first five quest checks,
then fails bounty zero: a guard kills werewolf A while the player has a blow
raised. The driver reports KILL complete and supplies no attack input that
frame; combat releases the charged blow into `skaal_guard_A1`, causing 9.3
damage and a legitimate assault bounty of 40. The crime rules must not be
relaxed to pass this case. The melee driver needs to handle a target dying
before its pending strike safely. Evidence:
`build/bloodmoon-walked-attack-actual-strength-native{,-game}.log`.
Its existing initial GOD:2 fixture is now applied atomically with LOAD to
protect the low-health source before simulation resumes, as in the trial.
The replay is rejected and its ending is not used as the next accepted
story source. The older accepted attack/cure/later line remains separate.

## Charged cancellation, streaming retention and actual-lineage replay

After explicit sheath cancellation and streaming-job reference retention, the
new actual ARM Strength ending continues through the attack with eleven strict
ARM checks, cure with eight, and Totem with twelve. See
[charged-attack-cancellation.md](charged-attack-cancellation.md) and
[streaming-reference-retention.md](streaming-reference-retention.md).
The existing survival fixture is now applied on the initial LOAD in these later
cases too; low-health saves must not simulate unprotected before that setup.

Ristaag from this new Totem ending is not accepted. Native reaches all 29 quest
checks but reports a mounted riekling stuck at (-157362, 201668, 1275), path
empty, player 4841 away. ARM reaches 27 passing expectations, two failed flight
charge assertions and the same mounted-riekling warning. Its quest and reward
checks complete, but the driver used the carried flight item to see the dead
Spirit Bear past holly foliage. Charge falls from 997115 to 997114. A walking
approach from the west passes eight focused ARM checks without consuming flight,
but the same focused native replay still uses flight and fails its charge check.
It has not been promoted into the full public route. No monitor or charge
assertion has been waived. A focused pass is not a full Ristaag pass.

The sequence stopped before Karstaag. No failed Ristaag ending is used as an
accepted later source. Logs use
`build/bloodmoon-walked-ristaag-actual-ceremony-{native,cia}` and
`build/ristaag-bear-ground-loot-{native,cia}` prefixes. The focused source is a
pre-wave checkpoint from before either later failure; it is diagnostic only.

## Accepted actual ARM continuation after both corrections

The corpse activation-range correction and validated wilderness retreat resolve
the two Ristaag failures. Full Ristaag now passes all 29 ARM checks strictly
from the actual new Totem ending. Flight charge remains 997115 and bounty zero;
the observed riekling physically retreats. The accepted ending continues into
Karstaag, which passes all 33 ARM checks strictly. That ending starts the final
Hunt on program `41b6d6b2`, passing all 35 checks strictly in native and ARM.

This replaces the later branch that inherited a historical native Strength
checkpoint: the accepted ARM Beasts, wisdom, Strength, attack, cure, Totem,
Ristaag and Karstaag endings now connect to the accepted ARM human Hunt ending.
Inherited boosts and the documented survival fixture remain; this is not
physical-console certification or a claim that every mod and branch is done.
Evidence uses `build/bloodmoon-walked-{ristaag,karstaag,hunt}-ground-retreat-cia`
prefixes and their source/ending receipts.
