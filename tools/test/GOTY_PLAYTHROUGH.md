# GOTY playthrough test status

## October 15 Totem, hunt and verified SD follow-up

The scripted village attack and normal cure pass **11 + 8 strict ARM checks**,
with the cure starting from the actual ARM attack ending. The current SD now
contains that candidate, including the casting option and earlier UI/audio/
animation changes. Its copied owner save passes 18 ARM checks, casting modes
pass 19 plus two restart checks, and the single installer and all 214 data
assets are hash-verified. Save/settings are unchanged. Deployment receipt:
`build/scripted-combat-package-20261015/result.json`.

The Totem continuation passes **12 strict native checks from the actual ARM
cure ending**; its ARM replay is running. The uninterrupted Ristaag hunt through
returning the heart passes **29 strict native checks** without flight, grants,
position changes or intermediate loads/seeds. A border-save retention fix also
passes the formerly warning-bearing seven-check reload/return in native; its
ARM replay is running privately and the SD has not received that follow-up.
See `spec/findings/bloodmoon-walked-ceremony-and-ristaag.md` for evidence and
lineage limits. The older native-only and pending statuses below are history.

## October 15 scripted village battle follow-up

Strength now passes **31 strict native/ARM checks** from the native Trial
ending, with an inspected ARM final frame. The village battle exposes crime
classification and exterior relocation bugs; their correction passes **11
strict native checks**, followed by eight native checks for consuming a carried
cure potion and receiving the human-path invitation. The corrected program
also passes main **193**, continuous Tribunal **369**, Strength **31**, ordinary
NPC duel **5**, and civilian-crime **8** native checks. The ARM village battle
and current-program Good Beast replays are still running. The SD stays on the
verified quick-casting candidate pending those gates. See
`spec/findings/scripted-combat-crime-and-relocation.md`.

## October 15 walked strength trial

The continuous Test of Strength continuation passes **31 strict native checks**
from the native Wisdom trial ending, through Aesliip's alliance and ten fights,
the ring reward and swimming return to Korst. Flight charge is unchanged and
bounty is zero. The explicit dive driver now follows submerged waypoints rather
than the exterior ice path grid; the focused entry passes four strict native
and ARM checks. Full Strength and Good Beast ARM replays are running. The
following village attack currently fails crime/movement checks and is not
accepted. See `spec/findings/bloodmoon-walked-strength.md` for scope and evidence.

## October 15 optional magic controls and SD update

The current SD installer adds Options > Quick casting On/Off. Both modes pass
19 strict native/ARM checks, with two further settings-restart checks in each
runtime and 16 native ready-transition regression checks. The 214 data files
on the SD were verified; the single installer was replaced and all six app-root
files, including saves/settings, are unchanged. See
`spec/findings/magic-casting-option.md` and
`build/quick-casting-package-20261015/result.json` for this candidate's evidence.
The prior candidate's full-story checks below are separate evidence.

The compatible data now includes 60 robe bindings and 35 sleeve models across
vanilla, Tribunal and Bloodmoon; all 64 authored clothing attachments pass the
source regression, and the additional GOTY robe case passed 30 native/ARM
checks on the preceding player-ready program. The corrected explicit temple-to-
strider and dock return route also passed all 14 healing-purchase checks in
both runtimes. Full Beasts ARM continuation and broader GOTY gates remain open.

## October 15 player sleeves and ready animations

The reported first-person forearm gap reproduces with the copied owner robe and
Iron Sparksword. Authored first-person chest-slot sleeves now render correctly,
with five strict native/ARM checks and inspected swing frames. Third-person
weapon draw/sheathing and magic-ready/cast/put-away transitions pass 16 strict
checks in both runtimes. The new program passes 193 main and 369 continuous
Tribunal checks in native, plus the 18-check actual ARM owner round trip with
stats/inventory/journal preserved. This is a staged partial preview, with the
non-silent HOME theme fix and 208 data overlay files. The card was absent at
staging; see `spec/findings/player-ready-sleeves.md` and its deployment receipt.

Sun now also passes 13 strict native/ARM checks from the actual Water ARM ending
on the preceding private 75B5 program. The healing-purchase continuation passes
14 native checks from that Sun ending, but its ARM replay is rejected: the
return strider/boat actors were not loaded after leaving the temple (12 checks
passed, two failed expectations, four driver failures). Its route needs explicit
walking back to the travel actors; that ARM preparation and full Beasts remain
open. The new D42B full-main ARM replay also reports a `db_assassin3` movement
warning while still running; it cannot close the strict full-main gate.

## October 15 remaining Skaal rites and short-rise follow-up

The corrected Water route passes **13 strict checks in native and ARM from the actual CIA Trees
ending**, including the former stone-to-Swimmer setup teleport, the real dive,
submerged flask passage, normal guardian combat and swimming return. The
matching deployed-program ARM replay finishes its final save/frame. The first
four rites total **47 strict checks per runtime**. Sun passes **13 native checks**
from that native ending; normal paid travel and an actual temple shop purchase
of Heal Companion pass **14 more**. The revised Good Beast defense, arrow
removal, bought healing and ground escort pass **19 native checks**, completing
all six rites at `BM_Stones` 80 with the bear alive at health 900. Flight charge
stays 997115 throughout and bounty ends at zero. ARM continuations remain open.
See `spec/findings/bloodmoon-walked-rituals.md` for the 59-check source receipt.

The accompanying supported short-rise fix fails its new physical assertion
before the change and passes **23 fixture checks** after it. The new native
main and continuous Tribunal routes pass **193 + 369 checks strictly**. A
focused ARM escort replay is active on the new private 75B5 program. It is
not yet copied to SD; the verified D42B SD installer retains all requested
UI/audio/default-crawl changes. See `spec/findings/outdoor-actor-short-rises.md`.

The earlier underwater/audio main CIA replay actually ended at the 1,800-second
harness limit with **123 checks met and zero failed expectations, driver
failures or monitor/load/save errors**; it is an incomplete run. Its logged
checkpoints and exact inputs are archived under
`build/current-compatible-main193-cia-timeout-20261015/`. A fresh full replay
of the deployed D42B program is active with a 10,800-second allowance. Neither
the expired run nor the live replay is evidence of a completed 193-check CIA gate.

## October 15 small outdoor actor descents and walking rituals

The walked Wind Stone route exposes a reproducible native Riekling movement
warning at a 52-unit rock edge in wilderness without a path grid. The outdoor
step/evasion allowance now accepts supported descents up to 80 units, while
retaining the indoor, large-cliff and unsupported-ground refusals. The new
fixture fails before the fix and passes **17 checks** after it. The walked
Wind route then passes **12/12 strictly in native and the new ARM program**,
with final save/frame complete, unchanged charge and the Riekling alive.
The preceding ARM program also passes that route 12/12.
The fixed native main and continuous Tribunal routes pass **193 + 369 checks**
strictly. See `spec/findings/outdoor-actor-rock-step.md`.

The exact current owner save passes **18/18 ARM checks**, preserving all 25
stats fields, 28 inventory entries and journal. The matching CIA is copied to
`J:/cias/MW3DS-Latest.cia` and hash verified, with all 175 data files matching.
It includes the prior UI, audio, underwater and default-crawl features. SD
save/settings/runtime hashes remain unchanged, and one MW3DS installer remains.
Receipt: `build/outdoor-rock-step-sd-deploy-20261015/result.json`.

The walked Earth case now passes **11/11 strictly in native and ARM from the
actual current CIA Wind ending**. Ordinary doors connect both music caves and
all eight pipe notes complete the ritual. The inspected final frame/save
preserve charge 997115. Receipt: `build/bloodmoon-walked-earth-result.json`.
Trees also passes **11/11 strictly in native and ARM from that actual CIA Earth
ending**, recovering and planting the seeds through ordinary combat, looting,
walking and the planting choice. Neither uses position/topic/item injections or
the flight item. All three rituals total **34 strict checks per runtime**;
see `spec/findings/bloodmoon-walked-rituals.md` for exact source receipts.
The Water prototype reaches the
Swimmer and submerged Gorge door through ordinary travel, but its mountain
approach reports a fall and its interior flask approach fails; it is rejected.

## October 15 walked smuggling quest and Skaal Village

The current underwater/audio program and compatible data pass the complete
walked smuggling quest **27/27 in native and actual CIA**, then continue from
that actual CIA ending to Skaal Village **15/15 in both runtimes**. Saenus
survives, the smuggler deal completes, Gaea supplies the skull, and ordinary
overland travel and learned dialogue earn the Stone Map at `BM_Stones` 50.
Flight charge stays 997115 and bounty ends at zero, with no driver failures,
monitor warnings or load/save errors. Actual CIA final frames/saves complete.
These retain inherited boosts and GOD:2; later Bloodmoon quests remain open.
See `spec/findings/bloodmoon-walked-smugglers-and-skaal.md`.

The underwater/audio program and compatible data candidate pass the main Morrowind route
**193/193 strictly in native** (`build/current-compatible-main193-native.log`).
Its matching actual CIA replay is running on the preceding underwater/audio
program, independently of the newer outdoor-step program's native pass. This
does not close the latest-program full CIA gate.

## October 15 underwater rendering, creature audio and optional crawl

The supplied underwater sky-dome artifact is reproduced in the actual ARM
program and absent after the renderer fix in matching captures. The new
Options heavy-load crawl defaults on and persists across restarts. All 400
creatures are audited, correcting inherited sound identities and generic
werewolf fallbacks; 230 required audio files match fresh source encodes.
The original drowning cue now repeats during suffocation, and submerged fish
do not make a solid-floor body impact. Focused native and CIA checks pass
**12 crawl + 9 drowning + 7 fish audio**, and the copied owner save passes
**18 CIA checks**, preserving all 25 stats fields, 28 inventory identities,
counts/equipped states and journal. The package includes the earlier HUD work.
`build/MW3DS-Latest-SD-Update.zip` contains the current tested CIA and its
required 175-file data overlay. The 3DS card subsequently appeared as J:;
the CIA and all 175 data files are now copied and hash verified. The older
same-title installer is archived on PC and removed from SD, leaving only
`J:/cias/MW3DS-Latest.cia`. Active save/settings/runtime hashes are unchanged.
The card is ready for safe ejection; physical installation/play remain pending.
Receipt: `build/underwater-sd-deploy-20261015/result.json`. See
`spec/findings/underwater-sky-creature-audio-and-crawl.md`.

## October 15 current continuous Tribunal rerun

The corrected cave approach and full route now have **369 checks**. A current
native replay on the latest program/data with initial seed 1 passes all 369
strictly, ending at Azura's `TR_SothaSil` 110 with lit Trueflame and unchanged
flight charge 997121. It uses the original arrival save once and retains
every route check, without later seeds, loads, grants or position changes.
The authored matchmaking success branch is explicitly verified. Evidence:
`build/tribunal-current-full-seed1-native.log` and `-native-game.log`.
The first actual CIA attempt fails on the approach to the Plaza ladder.
Two ordinary southwest walking points fix that first approach in a focused
2-check native/CIA replay. Adding them on every visit is rejected because
it causes a later rubble approach failure. The current public case adds them
only to the first visit and passes **369/369 strictly in native** again
(`build/tribunal-current-full-southwest-first-native.log`). The matching
actual CIA replay now also passes **369/369 strictly**, with no navigation
warps, crosshair misses, monitor warnings, load/save errors or emulator faults.
The inspected final frame/save reach Azura's stage 110, lit Trueflame and
unchanged charge 997121. This closes the continuous Mournhold-arrival-to-Azura
emulator gate; the inherited boosted source and earlier arrival bridge remain
limitations. Receipt: `build/tribunal-current-full-southwest-first-result.json`. See
`spec/findings/tribunal-plaza-ladder-approach.md` for failed-attempt archives
and exact input snapshots.
The earlier seed-3 and floor/route failures remain historical failed evidence.

## October 15 physical PC reconnection

The user confirmed the PC link was available. Remote Pilot then verified the
physical Morrowind session as paired, received a fresh screenshot and runtime
report, completed a read-only `getcell`, and received a live video frame with
11,840 bytes of non-silent PCM (RMS 1329.39, peak 4056). The connection stayed
paired. No position or gameplay input was sent. Private receipt:
`RemotePilot/local/captures/physical-link-20261015-result.json`, capture 10.
Remote Pilot's portable ZIP was rebuilt with this evidence documented.
This confirms the installed build's connection; the newer local MW3DS update
and physical Halo tests still need separate verification.

## October 15 minimal HUD and inventory touch scrollbars

The requested tiny round aim dot, minimal bottom-left power-swing line, and
compact draggable inventory/Worn scroll controls are implemented. Native
interaction checks pass **27/27**; the actual ARM program passes **21/21** in
Azahar. Captured frames are inspected. `build/MW3DS-Latest.cia` contains the
exact tested program and retains the installed HOME title ID, icon, banner and
music. It remains local because the SD card is not detected. Physical stereo
comfort/touch feel and broader full-goal gates remain open. See
`spec/findings/ui-minimal-aim-inventory-scrollbar.md`.

## October 15 completed Bloodmoon morale investigation

The actual CIA morale opening now continues through normal paid travel, a
bought drink, naturally offered guard/Carius/priest dialogue, lockpicking the
real desk, paying the five-gold fine and reporting the culprit. The new public
case passes **33/33 strictly in native and CIA**, with the three-potion/blade
reward, `BM_Morale` 100 and naturally started `BM_Smugglers` 10. The CIA final
frame/save complete; flight-item charge remains unchanged and bounty ends at
zero. No new boosts/levels or topic/position/item injections are used. Later
Bloodmoon quests, physical and PC-link checks remain open; no SD files changed.
See `spec/findings/bloodmoon-walked-opening.md`.

## October 15 grounded ramp ascent

Grounded movement now follows rising floors during horizontal substeps, fixing
a reproduced under-floor ramp-crest case at 100 ms frame times. The synthetic
fixture passes **16 checks** and fails against the preceding implementation;
the existing support/airtime fixtures pass **8 + 9 checks**. The corrected
native main route passes **193/193 strictly**, and continuous Clockwork passes
**56/56 strictly in native and CIA** on the exact existing-profile SD candidate.
The complete Tribunal attempts still fail: native selects the authored date
failure, while CIA reports a separate stuck centurion and a later Norenen-dur
approach failure. No complete strict Tribunal pass is claimed. No SD files
changed. See `spec/findings/player-grounded-ramp-substeps.md`.

## October 15 continuous Tribunal and Bloodmoon opening

The new continuous Tribunal case passes **368/368 strictly in native** from
the accepted Mournhold arrival through Azura's stage 110 ending, with one
initial load/seed, inherited stat boosts and no flight-item use. The actual CIA
attempt **fails**: a Passage of the Walker floor warning/flight fallback and
the authored matchmaking failure precede downstream failures. It was stopped
and archived; full continuous CIA validation remains open. The goblin route's
earlier 27-check traversal claim is corrected: two normal jumps and an unchanged
flight-charge assertion now pass **30/30 in native**. See
`spec/findings/tribunal-walked-continuous.md` and `tribunal-walked-goblins.md`.

Separate cases continue the accepted actual CIA Clockwork ending via normal
transport and paid boats to Fort Frostmoth, then Carius' naturally offered
morale dialogue. They pass **11 + 7 = 18 checks strictly in native and CIA**,
with final frames/saves and no new stat boosts/levels or injected topics.
The morale reward and later Bloodmoon quests remain open. See
`spec/findings/bloodmoon-walked-opening.md`. No SD files changed.

## October 15 Clockwork update compatible with the existing SD profile

A separate candidate retains the existing SD game profile, actor record order,
script tables, artwork and music while adding the Clockwork animation assets.
Its cell placements remap the two different creature skeleton indices; existing
SD skeleton slots stay intact. The **89-file, 14 MB overlay** passes the complete
continuous Clockwork route **56/56 strictly in native and the actual CIA**.
The copied owner save passes **18/18 strictly in the CIA**, preserving all 25
original stat fields, all 28 inventory IDs/counts and the journal. All 12,123
actor references match. The overlay and exact tested candidate match by hash.
This remains a local partial preview: the card is no longer mounted and no SD
files are changed. Physical and broader mod/PC-link gates remain open. See
`spec/findings/tribunal-walked-clockwork.md` for receipts and the next sync marker.

## October 15 connected Clockwork City finale

The same actual CIA character continues from Hall of Delirium through Central
Gearworks, Kasia, the Serlyn machine, Udok bridge, Mileitho gate, the Imperfect
and Almalexia battles, earned-band return and Azura's stage 110 ending. Three
new public checkpoint cases pass **11 + 15 + 16 = 42 checks strictly in native
and the matching CIA**, or **56 including the entry**. No warnings/errors,
emulator faults, navigation warps, crosshair fallbacks or flight-item use occur;
final frames/saves complete. One carried Icarian Flight scroll supplies the
normal Gearworks jump. Lit Trueflame and the earned band remain in the ending,
and the flight-item charge stays 997115. Inherited combat/stat boosts remain.
The continuous single-session Clockwork replay also passes 56/56 strictly
in both runtimes, with one initial load/seed and no mid-route reloads. Broader
mod/physical/PC-link gates remain open. Clockwork data changes are local and are not on the owner's SD preview.
See `spec/findings/tribunal-walked-clockwork.md`.

## October 15 connected Clockwork City entrance

The actual CIA Almalexia/Trueflame ending continues through the natural dialogue
and readiness choice into Clockwork City, operates the outer/inner flooded-hall
levers and reaches Hall of Delirium. The public entry case passes **14/14
strictly in native and the matching CIA**, with no warnings/errors or emulator
faults and a completed final frame/save. The earlier pack has a solid gate
despite its completed lever state; reconversion through the existing object
animation exporter fixes its animation and matching collision. Thirteen
Clockwork cells preserve 1,515 reference identities, and all 12,123 pack actor
references match. Later rooms and the finale remain open. The new Clockwork
assets are local and have not been copied to the owner's SD preview. See
`spec/findings/tribunal-walked-clockwork.md`.

## October 15 connected Tar and completed Trueflame

The actual CIA Norenen-dur ending now continues through the Wailingdelve Tar,
returns to Radac for lit Trueflame, and walks back to Almalexia at `TR_Blade`
100. `goty-main-tribunal-walked-tar` passes **36/36 strictly in native and the
matching CIA in Azahar**, with zero warnings/errors or emulator faults and a
completed final frame/save. Two carried Quality Rising Force Potions and one
existing shelf potion provide the levitation; the inherited flight item's
charge is unchanged. Inherited combat/stat boosts remain. The actual CIA
Almalexia ending and frame/save are preserved. See
`spec/findings/tribunal-walked-trueflame.md`. Clockwork City, broader mod and
physical/PC-link verification remain open; the SD preview is unchanged.

## October 15 single installer and completed current main replay

The current CIA main replay finishes **193/193 strictly**, with zero driver,
monitor/load/save failures or emulator faults and a completed final frame/save.
Evidence: `build/stalled-path-full-main-azahar.log`, `-game.log`, `-engine.log`.
The owner requested one MW3DS installer on SD: eight older/duplicate installers
are backed up and removed, leaving only
`cias/MW3DS-Combat-Rocks-Preview-20261015.cia`. Future syncs retain one stable
`cias/MW3DS-Latest.cia`, archiving older matching title IDs on the PC.
The existing save and other applications are preserved. See
`spec/findings/combat-rocks-sd-preview.md`.

## October 15 updated combat and rock-animation SD preview

The current private HOME CIA was deployed to the existing SD card as
`cias/MW3DS-Combat-Rocks-Preview-20261015.cia`, SHA-256
`86e382199f19eb895653df4a870042f01cde33641dd12a574adaa5bb44b26bcb`.
The duplicate `MW3DS-GOTY-preview.cia` was subsequently archived and removed
in the single-installer cleanup described above.
Eight matching animation/cell assets are included. The exact CIA against the
isolated compatible SD candidate passes **18 owner-save + 13 Forge + 8 Walker
checks**, all strictly; 12,123 actor references match. The proper preview gate
verifies all 10 overlay files, and the existing save remains byte-identical.
Backups and the deployment receipt are in
`build/stalled-path-sd-deploy-20261015/`. This remains a partial preview;
installation, physical/PC-link checks and the broader goal remain open. See
`spec/findings/combat-rocks-sd-preview.md`.

## October 15 connected blade acquisition

The actual CIA weather-machine ending continues through the missing Hand,
Helseth's next-day champion duel, Sunel's matchmaking branch, museum
exchange/forging, Radac's conversation and the second rock barrier into
Norenen-dur. Six public cases pass **15 + 26 + 26 + 27 + 10 + 8 = 112 checks**
strictly in native and the matching CIA in Azahar. The second museum artifact
is an earned quest reward. Initial seed 1 selects the authored matchmaking
success branch; good advice alone does not guarantee that result. Inherited
test boosts remain. All CIA final frames/saves finish without emulator faults.
An actor-index error in the isolated Forge probe pack is corrected in a separate
copy; a new read-only checker verifies 12,123 actor references. The native
weather and object cases still pass 54 and 13 checks. The second barrier uses
the remaining carried satchel and the same object-animation export; the
corrected entrance uses normal walking and jumping, without the flight kit. See
`spec/findings/tribunal-walked-blade-acquisition.md`. The later lit-blade/finale,
full mod and physical gates remain open; the SD preview is unchanged.

## October 15 connected weather-machine quest

The actual CIA Plaza/Bamz ending continues through naturally offered dialogue,
the real coherer and satchels, the rock blast, weather-machine operation and
the connected return to Almalexia at journal stage 100. The public case passes
**54/54 strictly in native and the matching CIA in Azahar**. A carried levitation
potion reaches Hearthfire Hall's upper entrance; consumption and natural expiry
are checked. Inherited test boosts remain. A blocked spider chase found during
native completion now chooses physically reachable movement; its causal fixture
passes **7 checks**, existing movement cases pass **23**, and the current native
main route passes **193/193** strictly. The current full CIA main replay subsequently passes 193/193 strictly, as
recorded above. See `spec/findings/tribunal-walked-showpower.md`. The older CIA's Camp
memory warning, later Tribunal quests, broader mod and physical gates remain
open. The SD preview is unchanged.

## October 15 weather machine object-animation obstruction

The collapsed rocks now play their authored animation with matching moving
collision. The public passage/save/load case passes **13/13 strictly in native
and the final matching CIA in Azahar**; inspected frames show the changed rock
geometry and retained pose after loading. Synthetic export checks and **27
runtime checks** pass; the native main route regression passes **193/193**.
The preceding CIA reproduces the original completed-charge/blocked-passage bug.
This repair requires the new program and reconverted object data; the SD preview
is unchanged. The subsequent connected weather-machine quest now passes 54/54
in native and CIA; broader object animation coverage remains open. See
`spec/findings/tribunal-collapsed-rocks-animation.md` and
`spec/findings/tribunal-walked-showpower.md`.

## October 15 walked Mazed Band and Plaza investigation

The actual CIA Shrine ending character continues through Barilzar's Mazed Band
and the next-day Plaza attack/Bamz investigation. The two public cases pass
**19/19** and **23/23** strictly in native and the current CIA program in Azahar.
They use real doors, naturally offered dialogue, combat, looting and the ordinary
24-hour rest/wait action. No position changes, item grants, injected topics,
navigation warps or direct activation fallbacks occur after `LEGIT`. Both CIA
final frames and saves complete with zero warnings/errors or emulator faults.
Inherited test boosts remain. The weather-machine quest now passes 54/54; the
later connected Tribunal route remains open. See
`spec/findings/tribunal-walked-mazed-plaza.md`.

## October 15 idle flyer terrain overlap

Idle live flyers now resolve the same small terrain overlaps as moving flyers,
without losing normal flight altitude or receiving downward gravity. The
actual-Session fixture passes **12 checks**; the preceding implementation fails
its newly loaded support assertion. The Red Mountain geometry case reproduces
the preceding warning in native and the preceding CIA, while the corrected
native and CIA programs pass **4/4 strictly**. Existing netch, chase and grounded
overlap cases pass **20 expectations**, and the native main route passes
**193/193** strictly. The exact corrected CIA's full replay completes all 193
story checks without creature-floor/player-fall warnings but fails strictly on
one retained-memory warning at Urshilaku Camp. Final frame/save complete and
there are no driver/load/save errors or emulator faults. See
`spec/findings/idle-flyer-floor-overlap.md`. The earlier SD preview is unchanged.

## October 15 private SD gameplay preview

The exact airtime-corrected private HOME CIA is copied to the owner's existing
compatible SD profile as `cias/MW3DS-Gameplay-Preview-20261015.cia` and
`cias/MW3DS-GOTY-preview.cia`. Both read back with SHA-256
`7d82cf1f4767296c2854ed2f019215a41dfdf7ce94a4412292b96bf2c51362ed`.
The proper partial-preview sync gate verifies all 331 existing-profile overlay
files. The previous CIA, overlay files and application save/settings/log files
are backed up under `build/gameplay-preview-deploy-20261015/`.

The same CIA passes 18 copied-owner-save checks on the actual existing SD data;
the original character save remains byte-identical. The new full modular replay
meets 193 story expectations but fails strictly on one cliff-racer terrain
warning. The walked goblin and Shrine routes pass 27 and 38 checks strictly in
native and Azahar. The full modular pack stays behind its incomplete marker.
This is an installable partial preview; installation, physical play and PC-link
verification remain. Evidence: `build/gameplay-preview-compatible-sd-sync.log`,
`build/gameplay-preview-deploy-20261015/result.json` and
`build/gameplay-preview-card-save-result.json`.

## October 15 walked Shrine escort

The connected goblin-ending character continues through the Shrine assignment,
dungeon preparation, actual Urvel escort, ritual and return. Native and the
current CIA program in Azahar pass **38/38 strictly**, with Urvel alive and the
blessed spear earned. There are zero warnings/errors, navigation warps,
crosshair misses or emulator faults, and the CIA final frame/save complete.
Waiting for Urvel's voiced reply before leaving resolves the test's office
handoff without changing game code. Test boosts remain; separate creature chase
and rat combat observations are still under investigation. See
`spec/findings/tribunal-walked-shrine.md`.

## October 15 walked Tribunal goblin assignment

The new connected-character case walks from Mournhold arrival through the goblin
assignment, warchiefs, trainers and return, following the actual Fedris dialogue
and checking the exact 15,000-gold reward. Native and the current CIA program in
Azahar pass **27/27** with zero warnings/errors, navigation warps or crosshair
misses; the CIA also has zero emulator faults and completes its final save/frame.
The character retains test boosts and a survival aid; unboosted combat is not
verified. The same
public case's 127 instructions were used for both replays. See
`spec/findings/tribunal-walked-goblins.md`. The remaining Tribunal route still
needs its navigation shortcuts removed.

## October 15 continuous player airtime

Ground contacts between one-second actor probes now reset the player's fall
timer immediately. The public fixture passes **9 checks**, including genuine
continuous-fall and missing-floor warnings; the preceding implementation fails
the intermittent-contact case. The three-second threshold, floor checks and
physics are unchanged. Three of 30 old Ilunibi timing variants reproduce the
full CIA warning coordinates; all 30 corrected variants pass without warnings.
The aligned actual CIA comparison also reproduces the old warning, while the
corrected CIA passes **1/1** strictly with zero emulator faults.
The updated native main route passes **193/193**, strictly clean. The exact new
CIA also finishes all **193** story checks with zero driver/load/save failures
or emulator faults and no player-fall or memory reports. One cliff racer 37
units below the floor near Red Mountain keeps the full result non-strict.
See `spec/findings/player-continuous-airtime.md`. Full GOTY and physical
verification remain pending.

## October 15 real native Lua verification

The optional native Lua build executes the actual bounded host. Console mode,
selection, timer and reload cases pass **30 expectations**. The selected profile
probe still fails: only two data providers load from 58 considered entries, and
both fail on `self:sendEvent`; 35 other global/player startups fail and 21 scopes
are unsupported. The reload case also passes **3/3** in Azahar. Positive startup
and deliberate runtime-error controls verify the probe. This is not Lua mod
compatibility. See `spec/findings/native-lua-compatibility-probe.md`.

## October 15 resident memory ownership follow-up

Repeat-visit samples now account for the actual resident cell and actor buffers,
plus uniquely held scene, body, sky and map textures. Global cache and allocation
totals are excluded. The public resident/orphaned-cache fixture passes **43
checks**; the archived session fails its second resident sample. The existing
steady/loss controls pass 20 expectations each with the expected warning counts.
The updated native main route passes **193/193**, strictly clean. Its exact CIA
full replay finishes all 193 checks with zero driver/load/save failures or
emulator faults and one Ilunibi monitor; there are no memory monitors. See
`spec/findings/resident-resource-memory-sampling.md`.

The preceding player-support CIA finishes **193/193** with zero driver/load/save
errors and zero emulator faults, but fails strictly on four monitors. The new
resident-accounting CIA finishes without memory reports and reproduces the
intermittent Ilunibi descent warning. The airtime-corrected CIA's full run
continues; its focused aligned descent comparison passes strictly.
No clean full emulator result is claimed.
Full GOTY, general Lua/mod and physical gates remain open; the SD is unchanged.

The checked-in main routes now include the explicit classic `ZR` run holds on
their short manual navigation taps, following the shared run-button correction.
The first Fighters Guild entry uses the existing `LEGIT` door driver. No quest
expectation was removed. All 3095 inputs in the prison-ship case match the
completed 193-check native run and all three main-route emulator input copies;
`build/main-route-case-provenance.log` records the comparison. The companion
`uber-main-quest` case carries the same input corrections; this comparison does
not constitute a separate full replay of that start variant.

## October 15 first-person cache ownership follow-up

The visit monitor now includes first-person cached textures and CPU buffers,
deduplicating shared textures and avoiding aliased GPU buffers. A warmed CIA
entry measures 240 KB total versus the former 98 KB geometry subtotal. The six
ownership checks pass; the steady/loss controls still pass 20 expectations each,
with both deliberate-loss warnings preserved. The exact first-person CIA's full
modular route finishes **193/193** with zero driver/load/save errors and emulator
faults, but two Balmora memory monitors. See
`spec/findings/first-person-retained-memory.md`.

The preceding player-support replay finishes 193 expectations with three memory
warnings and one intermittent Ilunibi descent warning. The focused Ilunibi checkpoint replay passes in native
and Azahar without warnings; the new full replay also passes that descent.
The later resident-owner and airtime corrections are recorded above. Full GOTY, general Lua/mod and physical
gates remain open. No new preview has been copied to the SD card.

## October 15 player support across streamed cell edges

The first extended modular CIA replay gets beyond the former Ahemmusa allocation
failure, then loses the bridge floor before crossing into Hlaalu. The neighboring
cell owns that floor over 500 units before the grid edge. Ordinary grounded steps
now load nearby missing support and retry against the completed collision scene.

The public synthetic fixture passes **8 checks**, including ordinary cliff and
jump controls; the archived session fails the floor-contact check. The actual
updated CIA's checkpoint/8 MiB pressure route passes **9/9** with `LEGIT` enabled,
zero warnings/errors, zero navigation warps and zero emulator faults. The exact
updated CIA's full modular replay finishes **193/193**, strictly failing on four
monitor reports with zero driver/load/save errors and zero emulator faults.
The updated native main route
passes **193/193**, with system fonts disabled and zero warnings/errors.
See `spec/findings/player-neighbor-floor-support.md`.

Direct shared-skeleton ownership is now measured independently of the global
CPU allocation counter. The monitor retains its existing thresholds. Its steady
and deliberate-loss controls pass 20 checks each; deliberate loss still produces
both expected warnings. Two memory warnings remain in the preceding full
cache-accounting replay, so a clean full emulator pass is not claimed. Full
GOTY, general Lua/mod and physical gates remain open. The SD card is unchanged.

## October 15 skeleton cache and inflater scratch follow-up

The reference/font and exact atlas CIA replays both reach 106 passing assertions,
then exhaust regular memory at exterior step 1462, with zero emulator faults.
Cached skeleton arrays now share CPU storage, including medium arrays under
pressure. Inflater scratch can fall back to linear memory, with matching frees.
The runner also counts failed cell textures as load errors.

The current native main route passes **193/193**, strictly clean. The public
compressed-reader fixture passes **20 checks**, including allocation failures,
cleanup, empty input, corruption, truncation and size mismatch. The old reader
fails when its ordinary scratch allocation is disabled. An actual CIA pressure
replay from the B1 checkpoint, with an extra 8 MiB held on the regular heap,
finishes Ahemmusa, saves and captures its final frame. The previous build reached
the destination but exhausted memory in its final save. The current full modular
emulator replay later reaches 132 passing assertions before being stopped after
the Hlaalu fall invalidates three checks (12 driver failures and three monitors).
It has zero load/save errors and zero emulator faults. See
`spec/findings/modular-world-allocation-pressure.md`.
No new preview has been copied to the SD card. Full GOTY, general Lua/mod and
physical-device gates remain open.

## October 15 reference lifetime and startup-font follow-up

Released reference slots now shed their transient sound owners before reuse;
active-reference queries validate their indices. The synthetic lifetime fixture
passes 15 checks and the archived build fails its eviction-cleanup check.

Startup checks shared-font availability and uses an original loading-font atlas
when needed. The missing-data screen is readable and has zero emulator faults.
The latest native main route passes **193/193**, strictly clean, with system-font
availability explicitly disabled. Both full modular emulator replays later
reached 106 passing assertions before regular-memory exhaustion.

The emulator runner now recognizes Azahar's newer `unmapped Read...` messages.
Older results below predate this correction and do not establish fault-free
startup. Current scope and evidence:
`spec/findings/reference-sound-lifetime-and-startup-font.md`.
Full GOTY, general Lua/mod and physical-device gates remain open.

## October 15 shared CPU storage and retained-resource monitor

Collision and actor mesh CPU arrays, plus related temporary decoding buffers,
share a bounded regular/extended-linear allocator. Large arrays can move earlier
under pressure, retaining regular working space. The current native main route
passes **193/193**, strictly clean. All 54 codec fixtures and truncated-input
rejection pass.

The memory monitor now accounts for owned UI, distant-land and first-person
buffers. Its visit/count/decline thresholds remain the same. Two native controls
pass 20 cell checks each: steady memory has zero warnings; increasing unaccounted
memory produces the two expected warnings. The prior actor-array CIA reached 81
checks and passed the assassin spawn, then failed on distant-static scratch.
The balanced CIA later stopped at step 748 with unmapped reference accesses;
the subsequent reference lifetime correction is recorded above. The SD card
remains on the earlier preview; full emulator, full GOTY, general Lua/mod and
physical gates remain open. See `spec/findings/modular-world-allocation-pressure.md`.

## October 15 modular-world allocation follow-up

Segmented reference transfer, a bounded regular heap with the larger New 3DS CIA
grant, and chunked collision decoding move the full modular Azahar replay past
the initial Seyda Neen allocation failure. Native remains **193/193**, strictly
clean, with ten related regressions passing. Both decoders pass 54 identical
synthetic collision fixtures and truncated-input rejection.

The actual new CIA with collision-array fallback still fails the full emulator
route: 79 assertions met through the Corprus cure, zero load/driver/save errors,
then an allocation stop spawning the Dark Brotherhood assassin after rest.
Two repeat-visit memory warnings remain; workload diagnostics are being collected.
It has not been copied to the SD card. The earlier decoder-only run stopped at
Caldera after 65 assertions, with 19 background load errors.
See `spec/findings/modular-world-allocation-pressure.md`. Full emulator, full
GOTY, general Lua/mod and physical gates remain open.

## October 15 floor contact and strider-route follow-up

The latest connected prison-ship native main route passes **193/193** story/item
checks with zero driver failures, monitor warnings, load errors or save errors.
Gravity resolves the ordinator's small floor overlap, and the floor monitor
recognizes an actual physics hold for unloaded neighboring support. The two
Aldruhn strider waypoints now use the authored upper-deck height, 2775.

The actual private CIA's extracted program passes focused Azahar floor-overlap
and normal-fall checks (9/9), neighboring-support checks (6/6), and the intervention,
strider and Gnisis route (1/1), without warnings or navigation warps. A complete
modular-pack emulator replay still fails at initial reference loading: GDB confirms
an out-of-memory stop growing the temporary Ref vector. Full GOTY, generic Lua/mod
and physical gates remain open. See `spec/findings/floor-contact-and-strider-height.md`
and `build/floor-contact-full-main.log`.

## October 15 NPC obstacle recovery follow-up

NPC obstacle recovery now samples net travel over a half-second window, and
checks a candidate detour's floor as well as body clearance. Both Falura dock
failures have deterministic reproductions: the archived intermediate program
reports a stuck actor in each, while the final native program passes all five
checks in each without warnings. Twenty timing variations and eight related
movement/AI regressions also pass. The full bride escort reaches stage 60 cleanly.

The final connected native main route meets **193/193** story/item checks with
zero driver, load or save failures and no Falura or Grazelands rat warning.
It still fails strictly on four reports: Danso Indules above the floor, an
Ald'ruhn player fall, and the same Vivec ordinator below-floor report twice.
The exact private CIA's extracted program passes both five-check dock cases in Azahar. Modular intermediate emulator runs
hit streaming allocation failures or attachment stalls and remain incomplete.
See `spec/findings/npc-obstacle-forward-progress.md` and
`build/falura-net-floor-full-main.log`. Physical and release gates stay open.

## October 15 flee and descending-route follow-up

Fleeing now continues beyond the distance limit while the enemy remains visible;
an out-of-sight safe hold is recognized by the movement monitor. Both focused
cases pass six expectations in native and Azahar. The test driver now walks
instead of using its fortified sprint on descending grid ramps; the Arkngthand
entrance regression passes in both builds without the old fall.

The latest connected native main route still meets 193/193 story/item checks
with zero driver, load or save failures, but remains a strict failure with four
monitor reports: a Vivec ordinator below-floor warning appearing twice, Falura
Llervu's Tel Aruhn escort movement, and a blighted rat's movement in the
Grazelands. The previous Arkngthand, frost atronach and Ald'ruhn warnings do not
occur in this run. Earlier intermittent reports remain open until resolved or
explained with comparable workloads. See `spec/findings/flee-holds-and-descending-routes.md`
and `build/current-descent-full-main.log`. No release gate was removed.

## October 14 current NPC-stat and reference-lookup rerun

The current native build completed the connected prison-ship Morrowind route against
`build/modular-goty-world`: **193/193 story/item expectations**, zero driver, load
or save failures. It remains a strict failure with four monitor warnings: a fall
on the Hall of Centrifuge route, an unreachable frost atronach in Nabith Waterway,
a fall near the Ald'ruhn strider route, and decreasing free-plus-cached-audio linear
memory across repeat visits to Ald'ruhn exterior `ext_m2_6`. The full converted
voice pack produces no missing-voice monitor warnings in this run.

The original arrival save was copied into `build/current-npc-main-route-saves-20261014`;
that folder now holds this run's checkpoints through the Morrowind ending.
The report is `build/current-npc-full-main.log`, with the full runtime log under
`build/native-current-npc-full-main/3ds/mw3ds/log.txt`. This is a boosted scripted
native route, with local driving assistance. Full Azahar traversal, unassisted
traversal, later-story regression on the current code and physical play remain
open. This does not release the modular pack or remove its incomplete marker.

## October 14 streaming and capture follow-up

The original repository's exterior neighbourhood is a 3x3 square with a fixed
current/north/east/south/west/diagonal loading order. The local runtime now uses
that complete selection and retains admitted neighbours through camera turns
and temporary memory pressure. The former adaptive one-to-four-cell selection
has been removed. Admission now uses the selected cell's decoded geometry and
actor file sizes, with heap and linear reserves; it does not evict loaded
neighbours. A blocked large neighbour does not prevent smaller cells from
loading. Full residency of all nine cells is a target, subject to available
memory. No new frustum loading experiment is enabled.

The physical October 14 west Balmora capture showed missing scenery after an
idle period. The full SD session log pins it to southwest cell `(-4,-3)`:
the previous fixed 12 MiB cutoff stopped at eight cells with 11,424 KiB free.
A remote boundary test reproduced admission stopping at six cells with
11,361 KiB free. The new native regression uses the real Balmora pack with
9,009 KiB free and loads all nine cells, leaving 5,523 KiB. A blocked-cell
fixture, 100 camera turns, the three-minute idle case, border roam and repeated
Caldera returns pass. The new CIA is staged; physical verification after
installation remains pending.

The preserved session log confirms a reduction to two cells at 71,719 KiB
heap use and 14,194 KiB linear free, followed by repeated replacements of
`ext_m4_m2` and `ext_m3_m3`. The restored retention policy targets that observed
behaviour; its hardware result remains pending. The captured-position idle case
retains all nine cells through three simulated minutes on the native build.

The shared web touch API passes real bottom-LCD coordinates into the existing
in-game touch/tap/drag UI path. Coordinates are bounded to 320x240, samples
expire after 900 ms, and physical input immediately takes priority. Native
state tests and the 3DS build pass; physical remote touch remains unverified.

The new remote capture path writes a copied 400x480 framebuffer on a worker,
then transfers its file with nonblocking per-frame writes. Native slow-storage
and partial-transfer checks pass, and the 3DS build compiles. Existing runtime,
crash and watchdog log tails can accompany the capture. Remote console results
are retained even when the 32-line history rolls over. Multiple physical
Morrowind full captures and accompanying log reports transferred successfully
while preview/audio remained paired. Device timing samples are also verified.
The new log snapshot includes current position and loaded-cell count.

## October 13 historical trilogy baseline

The following lineage records describe the October 13 builds and data. Their
Morrowind warning counts and interrupted full-run results are superseded by the
October 15 sections above. The remaining Tribunal/Bloodmoon traversal shortcuts
and natural infection coverage gaps still apply.

As of 2026-10-13, one saved character reaches the Morrowind, Tribunal, and human Bloodmoon story endings in connected native and Azahar test cases. A separate character created through the prison ship and Census and Excise sequence has reached all three endings in connected native cases. These lineages meet their quest and item expectations, but **the whole trilogy is not strict or physically verified**: the latest prison-ship Morrowind route reports 24 monitor warnings and Tribunal's Trueflame route reports six missing external voice clips. The cases use test boosts, scripted driving, and some teleportation; a full unassisted traversal and physical New 3DS play remain separate gates.

| Story | Current connected coverage | Main gap |
| --- | --- | --- |
| Morrowind | `uber-main-quest.txt` drives the main story in one character, with numerous save checkpoints and checks through the Dagoth Ur ending. The latest native run directly against the staged SD card met 193/193 quest and item expectations with no driver, load or save failures. A second native route starts with `goty-chargen-arrival.txt` and continues through `goty-chargen-main-quest.txt`, using Sellus's actual package and journal; its latest native run also met 193/193 expectations. | The latest prison-ship route is not strict: 24 monitor warnings remain. Its full Azahar run reached 169/193 story checks, then stalled at a graphics frame boundary after Savile Imayn's Zainab Bride dialogue. The same stop occurred under OpenGL and Vulkan. A focused continuation from the stage-40 save met the remaining 24 story checks, but no single full Azahar run finished. Physical play is pending. The original `uber-main-quest.txt` script starts in Seyda Neen after character creation and supplies Sellus Gravius's starting journal, package, and directions. |
| Tribunal | Three cases load the Morrowind ending save and continue that character from Dark Brotherhood entry through Goblin Army, Shrine of the Dead, Barilzar's Mazed Band, the attack on Mournhold, Bamz-Amschend, Almalexia's ashstorm machine, her Missing Hand, Helseth's champion duel, the three Trueflame pieces, Radac's Pyroil Tar, Sotha Sil, Almalexia, and Azura. The same-character entry passes 66/66 strictly and the finale passes 15/15 strictly, both in native and Azahar. | The middle checkpoint meets 31/31 story expectations in native and Azahar but fails strict mode on six missing Radac voice files. The entry uses three navigation warps, and one museum artifact is supplied with `GIVE`; the Dagger of Symmachus is earned in the duel. These cases use test boosts, `GOTO` between distant cells, and local position corrections; no full traversal or physical playthrough is established. |
| Bloodmoon | `goty-main-bloodmoon-fort-skaal.txt` loads the Tribunal finale save, then the existing 19 `goty-bloodmoon-*` cases carry that same character through Carius's assignments, the six Stones, Skaal trial, Ristaag, Castle Karstaag and the human Hunt ending (`BM_WildHunt:100`). All 20 storyline checkpoints pass strictly in native and Azahar, including the 30/30 Hunt ending. A separate five-check case double reloads its final save strictly. The Beast rite follows a walking route around Lake Fjalding with the Good Beast alive at the stone (14/14 strict); the Swimmer escort passes 6/6. The separate infected werewolf fork reaches the alternate Hunt ending (17/17 strict in native and Azahar) on a character without the Nerevarine's disease immunity. | The bridge and some Ristaag and Castle cases use local position shortcuts. The Swimmer case teleports to the horker after activating the Water stone and uses god mode for the dive. The Hunt case sets unrelated `TR_DBAttack:50` to prevent repeat Tribunal assassins from preempting sleep. The alternate werewolf route places a disease carrier and advances the three day clock; a chance encounter and physical New 3DS play remain unverified. |

The older `goty-expansion-entry-continuity.txt` is a shorter expansion-entry smoke test. The same-character lineage above now reaches all three story endings; it supersedes that entry-only continuity evidence.

## Prison ship start

`goty-chargen-arrival.txt` begins on the Imperial Prison Ship, completes race, class and birthsign selection, collects the Census and Excise papers and the barrel ring, obtains Sellus Gravius's package and directions through dialogue, exits to Seyda Neen, and reloads its save. It passed 17/17 expectations strictly in both native and Azahar on the staged SD data, with no navigation warps. `goty-chargen-to-caius.txt` loads that save, rides to Balmora, asks about Caius, and delivers the real package; it passed 4/4 strictly in both runtimes with no navigation warps. Its short flight over Balmora avoids an Azahar stair collision seen on the walking route.

`goty-chargen-main-quest.txt` loads the same arrival save and continues through the Dagoth Ur ending. Its latest native run met 193/193 quest and item expectations with no driver, load, or save failures. It is not strict: 24 monitor warnings remain, including 21 missing external voice clips, a nix-hound chase in Urshilaku Camp, a player fall in Ald-ruhn, and Falura Llervu's escort in Tel Aruhn. The Ald Daedroth rat and Kogoruhn dreamer warnings are absent in this run. The case uses the original main-route test boosts and scripted movement. Its ending save then passed the Tribunal bridge (7/7), entry (66/66), and finale (15/15), plus all 20 Bloodmoon bridge and storyline checkpoints through the human Hunt ending. The Tribunal blade checkpoint met 31/31 expectations but remains non-strict because six Radac voice files are absent. The Tribunal entry used three navigation warps. This connected native lineage does not establish an unassisted start-to-finish playthrough. The latest full Azahar run reached 169/193 story checks without a driver, load or save failure, then stopped at step 2590 after Savile Imayn's Zainab Bride stage-40 dialogue; the game watchdog reported no frame for five minutes at `C3D_FrameEnd`. A replay under Vulkan stopped at the same step, so switching graphics APIs did not resolve it. After closing and restarting Azahar with the final build, a separate continuation loaded an earlier stage-40 checkpoint, met the remaining 24/24 story checks, and wrote `uber-main-quest-end`; it reported ten monitor warnings, no driver, load or save errors, and completed its final frame. This verifies the save/restart workaround for the later route, but the checkpoint was made in a shorter run and does not establish a completed single-run Azahar playthrough.

For the native lineage, run arrival first and pass the same `-Saves` directory to the main, Tribunal, and Bloodmoon cases. The runner clears each `-Sd` directory, so give each run its own `-Sd` path. The main case saves `uber-main-quest-end`, which `goty-main-tribunal-bridge` loads; the Tribunal finale saves `tribunal-main-character-finale`, which `goty-main-bloodmoon-fort-skaal` loads. Run the existing Tribunal entry, blade, and finale continuation cases in that order. After the Bloodmoon bridge, run the Bloodmoon cases starting at `goty-bloodmoon-stones-wind` in the order listed below; skip the standalone `goty-bloodmoon-fort-skaal` case because the bridge supplies its save.

The source compass pass stages 72 authored city and location bearings and 26 private textures.
Its top bar now shows the pack frame, cardinal and diagonal directions, intermediate notches,
nearby place icons, centered place labels and the tracked quest marker. The Balmora visual case
passes 5/5 strictly in native and Azahar; the wider bar is still awaiting physical New 3DS review.

The October 13 Balmora camera check showed one exterior cell on the physical New 3DS and
about 77 MB heap used. The indexed distant-static sidecar keeps roughly 9 MB of static meshes
on SD until a nearby cell needs them; the full 20-plugin Azahar preview started and rendered
with 0 KB of the raw static mesh blob resident in heap. The staged Balmora silhouettes add about 75 KB of
raw static geometry across its four named cells. The Balmora-Caldera round-trip with an 8 MB
test memory hold passed 5/5 strictly in Azahar, with no monitor warnings or load errors.
An actual exit through the Storage Home's Balmora door passed 4/4 in Azahar with
no monitor warnings, driver failures, or load errors. After twenty seconds,
two exterior cells remain loaded with over 18 MB linear memory free. The old
guard repeatedly loaded and discarded the closest neighbour near 18 MB;
the revised guard retains that second cell while keeping the one-cell limit
under the earlier Raven Rock heap pressure. The captured street view still
has simplified, sparse distant detail. The adjacent west-bank
cell is named West Gash despite containing two more Balmora buildings, so its
smaller static models are now in the staged distant pack too. The view still has
sparse detail at that angle, so the New 3DS capture remains the deciding check.
The same staged 20-plugin pack and revised memory guard passed the connected
Bloodmoon Hunt through Raven Rock and Hircine's ending in Azahar (30/30 strict,
no monitor warnings or load errors),
covering the earlier high-memory exterior route with indexed statics enabled.
The new code and data still need a physical New 3DS install and street-level retest.

Two Vivec canton structures are authored in exterior (5,-11), but their
walkable collision crosses into (5,-10) and (4,-11). Under an 8 MB linear
memory hold, Azahar loaded only one cell and reproduced a player fall and
three guard floor warnings at those borders. The converter now adds only 311
crossing collision faces to (5,-10) and 257 to (4,-11), leaving the visual
models and references in their authored cell. The two focused Azahar tests
pass 4/4 and 2/2 with zero warnings on the SD card's exact data; negative
controls with each previous cell file reproduce missing floors and fail.
The staged card contains only those two changed cell files, verified by hash.
An earlier connected native main story run on that card data met 193/193 expectations
and reported 28 warnings, down from 30. Physical New 3DS traversal
of both canton borders is still required.

The `goty-varvur-follow-repro` checkpoint reproduced Varvur stopping below an
upper landing in Venim Manor while the player was still a floor above. Follow
AI now requires both horizontal and vertical proximity before it stops and
uses the path grid across floors. The case now passes 1/1 without a movement
warning. `goty-arena-pit-travel-monitor` reproduced a false warning for
Tanusea Veloth: her authored destination is over 7,168 units away in another
cell, so the travel package intentionally does not move here. The monitor now
uses the same range condition as the runtime; that case passes 1/1 strictly.
A full native rerun on the mounted SD data, started correctly in Seyda Neen,
reached 193/193 with no driver, load or save failures and 26 monitor warnings:
21 missing source voice files and five combat movement reports. A skeleton
archer in Andrano Tomb was actively winding up and firing while the monitor
called it stuck; attack windup now resets that movement interval. The focused
`goty-alddaedroth-rat-nav` case exposed a 50-80 unit uphill rise: the rat's
body collided with the side of the step and oscillated under its next path
point. A bounded upward floor probe before collision lets actors follow an
uphill path-grid waypoint. The case now passes 2/2 strictly in native and
Azahar with the rat within 300 units of the player after 30 seconds. Native
strider-platform and rock-follow cases also pass strictly. The connected route
still needs a strict rerun, and the step change needs physical review.

`goty-kogoruhn-dreamer-chase` recreates a melee dreamer stranded more than
400 units above the player after a distant flight. It now gives up a failed
chase instead of walking in place, but can engage again when the player returns
nearby. The case passes 2/2 strictly in native and Azahar. The current connected
native run has no Kogoruhn dreamer warning; its three other movement reports
remain open.

Quest Markers Plus lead data now keeps up to five measurable requirements
shared by every path to a destination stage. The generated v3 TSV preserves
all 4,262 destination rows. Its latest revision adds global counter progress
to 30 rows, including Trueflame museum donations. The previous revision
changed 391 rows with kill, inventory, and journal progress metadata. The Lead Conditions
touch page shows each live count; the global counter case passes 6/6 strictly
in native and Azahar, and the three-piece regression passes 10/10 strictly
in native. Other requirement types and a full stage evaluator remain open.

The newer `goty-main-tribunal-bridge.txt` loads the Morrowind ending save, follows the authored Dark Brotherhood, Apelles Matius and Asciene Rane dialogue, and reaches Mournhold on that character (7/7 strict in native and Azahar). `goty-main-tribunal-save-roundtrip.txt` verifies that the large combined character save survives a second save/load (5/5 strict in both). Azahar had previously written a 16-byte compressed empty save after its JSON printer returned an empty string under heap pressure. Saving now streams the JSON tree through compression, with an existing readable plain JSON fallback if the compression workspace cannot be allocated. The runner treats save failures and unfinished final frames as failures. `goty-main-tribunal-crypt-roundtrip.txt` directly loads the same character in Old Mournhold: Abandoned Crypt and saves/reloads there (3/3 strict in Azahar). A native continuation of the same character meets 66/66 Tribunal entry story checks, but reports two monitor warnings and uses four navigation warps. The Azahar continuation remains unstable: one run stalled while loading Abandoned Crypt, another reached the Plaza Brindisi Dorom attack before stalling inside scripts, and a third stalled at a graphics frame boundary before the Plaza. A focused load of the same character's pre-Plaza checkpoint runs the attack for ten seconds (5/5 strict in Azahar). The checkpointed route reaches all 44 remaining story expectations in Azahar, yet freezes before its final frame and save; split attempts also freeze at a frame boundary. OpenGL and Vulkan both reproduce it. With the indexed-static 20-plugin preview pack, the same-character Tribunal entry continuation reached all 66 expectations in Azahar and finished without load or save errors, but it remained a strict failure because Urvel Dulni reported one pathing warning and the driver used three navigation warps. The full same-character Tribunal route has not passed strictly on Azahar.

## Reproduce the current checks

Use the converted GOTY data in `.tools/vanilla-profile-data`. Keep each native run's `-Sd` directory private to that run; the test runner clears it before starting. `-Saves` retains named test checkpoints between runs.

```powershell
tools/test/run-test.ps1 goty-expansion-entry-continuity -Native -Data .tools/vanilla-profile-data -Sd build/native-goty-continuity/sd-entry -Wait 120
tools/test/run-test.ps1 goty-expansion-entry-continuity -Data .tools/vanilla-profile-data -Fast -Wait 120
tools/test/run-test.ps1 bloodmoon-hunt-start -Native -Data .tools/vanilla-profile-data -Sd build/native-goty-continuity/sd-hunt -Wait 120
tools/test/run-test.ps1 goty-tribunal-entry-goblins -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-tribunal -Wait 300
tools/test/run-test.ps1 goty-tribunal-blade-continuation -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-tribunal -Wait 300
tools/test/run-test.ps1 goty-tribunal-finale-continuation -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-tribunal -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-fort-skaal -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-stones-wind -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-stones-earth -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-stones-trees -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-water-swimmer -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 400
tools/test/run-test.ps1 goty-bloodmoon-stones-water -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-stones-sun -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-stones-beasts -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-trial -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-ceremony -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-ristaag -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-ristaag-aftermath -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-ristaag-wolves -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-ristaag-bear -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-ristaag-finish -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-karstaag-start -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-karstaag-caverns -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-karstaag-grahl -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-karstaag-finish -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-hunt-connected -Native -Data .tools/vanilla-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-hunt-werewolf-entry -Native -Data .tools/voice-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-hunt-infected-entry -Native -Data .tools/voice-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-hunt-infected-entry -Fast -Data .tools/voice-profile-data -Wait 300
tools/test/run-test.ps1 goty-bloodmoon-hunt-werewolf-route -Native -Data .tools/voice-profile-data -Saves build/native-goty-continuity/saves-bloodmoon -Wait 900
tools/test/run-test.ps1 goty-bloodmoon-hunt-werewolf-route -Fast -Data .tools/voice-profile-data -Wait 900
tools/test/run-test.ps1 goty-bloodmoon-natural-werewolf -Native -Data .tools/vanilla-profile-data -Sd build/native-goty-continuity/sd-natural-wolf -Wait 120
tools/test/run-test.ps1 goty-bloodmoon-natural-werewolf -Fast -Data .tools/vanilla-profile-data -Sd build/azahar-goty-continuity/sd-natural-wolf -Wait 120
tools/test/run-test.ps1 goty-bloodmoon-werewolf-bite -Native -Data .tools/vanilla-profile-data -Sd build/native-goty-continuity/sd-wolf-bite -Wait 120
tools/test/run-test.ps1 goty-bloodmoon-werewolf-bite -Fast -Data .tools/vanilla-profile-data -Sd build/azahar-goty-continuity/sd-wolf-bite -Wait 120
tools/test/run-test.ps1 uber-main-quest -Native -Data .tools/vanilla-profile-data -Start 'Seyda Neen' -Sd build/native-goty-continuity/sd-base -Saves build/native-goty-continuity/saves -Wait 300
```

The latest isolated entry case passed natively and in Azahar with 21 expectations. The Inner Ring converter adds the visible maze floor triangles omitted by `In_maze02.NIF`'s simplified collision and raises one werewolf from inside the rendered floor. The exterior streamer now keeps only the player's cell when heap use exceeds 75 MB or linear free space drops below 18 MB: a Raven Rock neighbor began loading at 77 MB while the Hunt script spawned four werewolves, leading to a worker memory failure. With the revised limit and repaired cell staged in `.tools/voice-profile-data`, the connected human Hunt case passes strictly in Azahar with 30/30 expectations, 0 driver failures, 0 monitor warnings and 0 load errors. The separate explicitly transformed werewolf wake-up fork passes 9/9 strictly in native and Azahar, with journal stage 20 correctly skipped before Hircine advances it to stage 30. The newer `goty-bloodmoon-hunt-infected-entry` fork places a diseased Bloodmoon NPC at night; the NPC transforms, strikes the player, and transfers Sanies Lupinus. Its three day clock and night script transform the player before Hircine moves them to the glacier (11/11 strict on native and Azahar). The alternate Hunt continuation loads this infected checkpoint and earns stages 49, 66, 69, 82, 85, 87, 92 and 100 while remaining a werewolf; the form and ending survive save/reload. Werewolves cannot open the key chests, but the glacier gates opened after each fight in the test. The route passes 17/17 strictly in native and Azahar. The isolated `goty-bloodmoon-werewolf-bite` case verifies the attack transfer on both builds. Another isolated `goty-bloodmoon-natural-werewolf` case verifies night transformation, dawn reversal, and another night's transformation after save/load (11/11 strict on both). The test places the disease carrier and advances time, so a chance encounter and an ordinary calendar wait are not yet verified. Balmora–Caldera repeated streaming passes 5/5 in Azahar after the lower limit. Physical hardware has not yet been rerun with these repairs. The separate `bloodmoon-wolf-giver` case passes 18/18 native expectations but reports two missing `vo/aiv/creature/glenmoril_raven/*.mp3` files; those paths are absent from the available external voice pack.

The Holamayan route now lands on the lower hillside at `(158000, -32000, 2000)`, then walks to the entrance without a navigation warp. A checkpoint replay reached Gilvas Barelo and received the Lost Prophecies book. The connected run on the rebuilt voice profile reached the Dagoth Ur ending with 193/193 expectations and no driver failures, but 30 monitor warnings remain. Fighters trapped behind walls abandon a long, unseen chase once the player is far away; the infected werewolf Hunt route no longer leaves a maze wolf chasing in place. Flyers and pure swimmers pursue in three dimensions without needing a walkable floor; terrain clearance prevents them from sinking into rising ground. Focused cliff racer, slaughterfish, and water-spawn native and Azahar tests pass. The test driver repositions rather than swinging when an escort companion blocks the crosshair; the connected Sinnammu route and later main story stages passed after this change. Follower recovery tries the player's recent footsteps after a follower stops making progress, even when a path-grid route exists. The Huleeya and Falura scripts validate their escorts through their later quest stages rather than waiting for a stationary follow state before walking. Bounded spawn correction places untouched exterior leveled picks above buried or raised source markers, pure swimmers below the surface and above the seabed, and fixed flyers just above shallow terrain penetration. The ranched netch's 24 unit floor penetration is gone from the connected run; its frozen source placement passes focused native and Azahar checks. Already moved or saved creatures are not adjusted. The floor monitor waits for an exterior actor's destination collision cell to load, and the memory monitor compares repeated visits to the same grid cell rather than unrelated cells that share a region name. A previous run reported declining free linear memory on repeated Balmora visits; the cause remains open.

The optional Master Index quest has its own `goty-master-index.txt` check: 15/15 native expectations pass through all ten hand-ins, the reward, and Propylon travel. The case supplies the indices; natural collection and physical play remain unverified.

Two focused mod cases cover source items and toggles without editing the shipped data. `goty-accurate-attack-parity.txt` checks that the selected ESP's 1000-point Fortify Attack race ability affects the player and that the native Mods switch removes and restores it (6/6 strict in native and Azahar). `goty-chillrend-source.txt` picks up the ESP's placed sword in Castle Karstaag, equips and draws it, then verifies its on-strike paralysis against a guar (5/5 strict in native and Azahar). These verify the tested behavior in the emulator; physical controls and presentation are still pending.

The armor add-ons have source-stock checks too. `goty-adamantium-source.txt` buys all seven Adamantium pieces from Meldor's modified merchant stock, equips the suit, and checks it after save/load (6/6 strict in native and Azahar). `goty-lefemm-domina-source.txt` buys all eight Domina pieces from Dandera Selaro's modified stock in Ald-ruhn, equips them, and checks save/load (6/6 strict in both). The latter positions the test player beside her stall before buying so the nearby stock crate is loaded within the New 3DS one-cell exterior limit. The cases check availability and equipment state; body mesh appearance and physical hardware presentation are still open.

`goty-weapons-uncut-source.txt` picks up the added wooden crossbow and bolt from Arrille's Tradehouse, equips and fires the weapon, and checks that the bolt was consumed (6/6 strict in native and Azahar with no driver recovery). `goty-weapons-uncut-spears.txt` finds the added dwarven, daedric and ebony long spears in their source interiors, then checks equipment and save/load (5/5 expectations in both builds). The dwarven pickup is direct; the daedric route needs one navigation warp and the ebony placement needs a direct activation after the test driver's crosshair misses. Those two source interactions and the three spear models still need hands-on review.

Area Effect Arrows previously applied an enchanted arrow's effect only to the actor struck. The projectile now bursts its touch-range area enchantment at the impact point and affects other actors in radius, excluding the struck actor from a duplicate hit. `goty-area-effect-arrows-burst.txt` buys a source firestorm arrow from Aradraen, shoots it at two nearby creatures, and checks that both lose health (4/4 strict in native and Azahar). The general magic regression passes 104/104 natively when started in Seyda Neen. Physical ranged aiming, sound and performance remain open.

`goty-firemoth-quest.txt` accepts Sellus Gravius's Siege at Firemoth mission, takes Silm-Dar's scripted boat to the island, defeats Grurn in the Tomb, loots the Ward of Akavir, and returns it for the authored journal and 3000 gold reward (6/6 strict in native and Azahar). The case supplies the Firemoth topic, combat boosts and a direct Tomb position, so topic discovery, island traversal and physical combat remain open. The test travel helper now uses the converted safe cell entrance when the destination door is unloaded; its former arbitrary door placed the player below the Census office floor on Azahar.

`goty-entertainers-performance.txt` asks Dulnea Ralaal to let the player perform at the Eight Plates. Telling jokes earns gold, a second attempt on the same day is refused without payment, and the show reopens after two day changes (3/3 strict in native and Azahar). The additional dance case verifies that dancing without a bonemold shield earns nothing and consumes the day's show, then dancing with one earns 100 gold after the daily reset (3/3 strict in native and Azahar). The instrument case performs with four drums and later a lute (2/2 strict in both); the juggling case uses three small kwama eggs, four large eggs, and five ceramic bowls on successive show days (3/3 strict in both). These cases supply the topic, performance boosts and props. Source audio and physical presentation remain unverified.

Restore Magicka's source trader rat carries a constant Restore Magicka ring whose CTDT value is 52,501. The converter previously interpreted clothing values as signed 16-bit numbers, turning this one into a negative price and preventing barter. The unsigned conversion and corrected private pack let `goty-restore-magicka-rat.txt` buy the ring, equip it and receive its five-point Restore Magicka effect (3/3 strict in native and Azahar). `goty-restore-magicka-rat-stock.txt` also buys and equips the source spell-absorption amulet for its ten-point ability, then buys and casts the source Restore Magicka ring after spending magicka (4/4 strict in native and Azahar). The rat's other enchanted stock, spell merchant actions and physical presentation remain open.

The Helm of Tohan case `goty-ebq-tohan-duel.txt` speaks with the Norvayne brothers, starts their authored fistfight, waits for a winner, takes the winner's key, opens the source chest in Onnissiralis, then equips and saves the helm (11/11 strict in native and Azahar). Combat had kept using a weapon recorded on an NPC's definition after the add-on removed it from the current inventory; it now checks the current inventory. The duel also uses the brothers' scripted Hand-to-Hand skill changes. The case supplies the opening rumor journal and dialogue topics and jumps to the distant shrine and chest; natural rumor discovery, ruin traversal and physical New 3DS play remain open.

`goty-balmora-storage-home.txt` enters the imported home, places a daedric dagger in one source chest, then saves, reloads and retrieves it (4/4 expectations in native and Azahar, no monitor warnings). The test uses `GOTO` and a local position jump; the targeted chest is partly blocked by nearby furniture, so the driver activates it directly after two crosshair misses. Ordinary entry, furniture interaction and physical New 3DS storage use remain to be checked by hand.

`goty-pfmr-regeneration.txt` spends magicka on Fire Bite, then checks that the selected PFMR script restores some at 50 Willpower (2/2 strict in native and Azahar). The Atronach birthsign's Stunted Magicka effect prevents that recovery in `goty-pfmr-atronach.txt` (2/2 strict in both). `goty-pfmr-menu-time.txt` spends magicka, advances one in-game hour while the inventory menu is open, and confirms the menu script's catch-up recovery (1/1 strict in both). Native negative controls using `out/data`, which lacks PFMR, keep magicka fixed and fail only the recovery expectations. The cases use test casting, a test birthsign selector, and a direct time advance; physical presentation and ordinary menu waiting remain open.

`goty-pfmr-toggle.txt` opens Mods > More and switches PFMR Magicka Regen off, saves and reloads, confirms magicka stays fixed after a spell, then switches it on and confirms regeneration resumes (2/2 strict in native and Azahar). The switch is stored in device settings, while ESP/ESM content already merged into a converted pack still requires a new PC conversion to change its enabled state.

`impact-effects-toggle.txt` switches the native Impact Effects off, saves and reloads, confirms a weapon strike starts no mod sound, then switches it on and confirms the sound starts (2/2 strict in native and Azahar). The toggle controls the native replacement for the selected OpenMW Lua mod; it does not execute that Lua script.

The connected Tribunal entry saves and reloads after arriving in Mournhold, then earns successive Temple quests and their rewards. The Skybreak weather rotor has no solid rectangular collision; its original large bounds had pushed the player off the lever platform. The stationary surrounding machine already supplies authored collision. The champion branch visits Ra'Tesh before the duel, so Karrod's regeneration ability is removed by the quest, then stops a finite strike when Karrod surrenders and ForceGreeting opens. The actor monitor waits while a voiced line intentionally pauses AI travel. The older standalone entry passes 76/76 with two navigation warps; `goty-main-tribunal-entry-continuation.txt` now loads the Morrowind ending and passes 66/66 strictly in native and Azahar with three navigation warps. The source ESM has malformed floating bytes for some integer globals; converter and runtime bounds checks initialize or load those globals safely. The new same-character blade and finale cases pass 31/31 and 15/15 story checks on both engines, ending at Azura's stage 110. The available external voice pack lacks six Radac lines, so the blade case remains a strict failure despite all quest checks passing.

The connected Bloodmoon opening chooses Saenus Lusius, persuades Gualtierus Spurius to leave, receives the Skaal skull from Saenus, and hands it to Heart-Fang before Wind-Eye supplies the Stone Map. `goty-main-bloodmoon-fort-skaal.txt` loads the Tribunal finale save and reaches that map with 20/20 strict checks in native and Azahar. It visits the fort activator near the inland entrance, then returns to Saenus on the shoreline under Azahar's one-cell memory limit. No Bloodmoon journal or quest item is seeded. The Wind continuation opens the Greedy Man's Bag; Earth plays the eight pipe notes; Trees loots and plants the stolen seeds; Water follows the Swimmer to the submerged Gorge door, then retrieves the flask inside; Sun takes the Lightkeeper's eye and opens the ice wall. Beasts kills the five Rieklings, removes the arrow from the living bear, heals it, and walks around Lake Fjalding with the bear to the stone. The living Good Beast needed a runtime activation exception to open its inventory at quest stage 30, matching the authored arrow removal. `BM_Stones` reaches 80 and the authored `stones` global changes from five to minus one after all six rites. The cases use test boosts and distant teleports. Water teleports from the stone to the horker, then uses a strict player-action route for the escort and entrance. The snow barrier's own script disables it at journal stage 10; converted collision follows that change. Beasts supplies a warhammer and magicka refills for the repeated healing casts, and fights a mounted Riekling on the way back; the escort walk itself uses no test teleport. At the one-cell memory limit, crossing an exterior border loads the destination and carries a nearby follower across the seam, then places it on that cell's floor. The full Beast case passes 14/14 strictly in native and Azahar. Carius's separate morale investigation is started but not finished in this route.

That saved character restores the Stones with Heart-Fang, finds Rigmor's letter beneath her pillow, resolves the Skaal trial by exile, retrieves the Totem of Claw and Fang, and completes the Ristaag through both ambushes, three werewolves and the spirit bear. The tracker depends on `player->GetDistance "rolf long-tooth"`; the interpreter evaluates this from the player's position. Its first route keeps Rolf within 400 units, walks to the attack site, and passes 5/5 strictly in native and Azahar. Nearby scripted travelers advance while their exterior cell is not rendered, so the tracker can see all three arrive; loaded travelers still use normal collision. Placed wolf scripts now retain their actor and locals across saves instead of becoming global scripts that transform the player. The bear case checks that the player stays human and Rolf survives, then returns to the tracker cell to register the heart; it passes 6/6 strictly in both engines. The same character questions Krish in Castle Karstaag, kills the eight grahl, questions Dulk, and reports the horker deaths to Wind-Eye, receiving the ice longsword. The final case obtains Wind-Eye's Hunt dialogue, survives the scripted abduction and completes the human Hunt route through Hircine. It sets only unrelated `TR_DBAttack:50` to keep repeated Dark Brotherhood assaults from consuming the sleep event; all Bloodmoon quest stages and items come from authored actions. Optional exterior streaming now waits until a large save finishes loading; `goty-bloodmoon-finale-reload.txt` double-loads the final trilogy save with 5/5 strict checks in native and Azahar. Both engines pass the 30 Hunt expectations with zero driver failures, monitor warnings or load errors using the repaired profile. The Morrowind-ending character has Common Disease Immunity from the Corprus cure, so `goty-main-bloodmoon-disease-immunity.txt` confirms Sanies Lupinus does not transfer after werewolf contact (6/6 strict on both engines). The infected werewolf ending is therefore a separate-character branch, not a second natural ending on this lineage.

## Completion gates

1. Resolve the current full CIA replay's cliff-racer terrain warning and finish a strict replay. The native route passes 193/193 with zero warnings/errors. The exact current CIA finishes all 193 story checks with zero driver/load/save failures, emulator faults, memory reports or player-fall reports, but one cliff racer 37 units below terrain near Red Mountain. The preceding player-support and resident-accounting CIA runs also finish all 193 expectations with four and one monitors respectively. The October 13 counts and frame-end interruption above are historical results, not the current outstanding failure count.
2. The continuous Mournhold-arrival-to-Azura movement/museum gate is now closed by the 369-check strict native/ARM route on the preceding program; the outdoor-step program also passes 369 strictly in native. This does not certify missing voice assets from the selected external pack or physical playback. Keep voice completeness and physical verification separate from the completed quest/traversal evidence.
3. Finish the walked Sun, healing-purchase, Beasts and later Bloodmoon ARM continuations. The corrected Water stone-to-Swimmer, dive, flask recovery and swimming return pass 13 strict checks in native and ARM. Test a chance encounter and ordinary calendar wait for Sanies Lupinus on a character without Common Disease Immunity; the Nerevarine lineage cannot contract it naturally. Supply the missing raven voice files from a licensed pack before expecting the voice case to pass strictly.
4. Verify the trilogy run and both Bloodmoon branches on a physical New 3DS, including dialogue, combat, travel, saves, and endings. Record the exact build, data profile, save lineage, and final journal indices.
