# Scripted battles, crime victims and exterior relocation

The walked Skaal attack exposed three separate problems after the Test of
Strength. This was a new investigation, not an accepted quest ending.

## Crime reports against werewolves

The original attempt used Trueflame and caused collateral damage. Repeating
with the already carried plain Daedric longsword isolates the underlying bug:
attacking transformed NPC werewolves in their scripted fights still reports
assault and murder. The before run reaches seven dead attackers and quest
stage 20, but bounty becomes 2120 and four movement warnings are emitted.

The shared crime-victim rule now excludes transformed werewolves and actors
engaged in an NPC duel. Physical hits, misses, harmful magic, resisted magic
and player-caused death use this rule. It retains the aggressor distinction so
an ordinary player's assault can still become murder on a later hit.
This follows the relevant exemptions in OpenMW's
[canCommitCrimeAgainst](https://raw.githubusercontent.com/OpenMW/openmw/master/apps/openmw/mwmechanics/mechanicsmanagerimp.cpp).
This change does not claim complete crime-system parity, including every
vampire, pursuit or faction rule.

## Movement intent during NPC combat

These NPCs retain their authored follow package while `duelFoe` controls their
fight with a guard. The movement monitor was measuring distance to the old
follow leader while the NPC was standing in melee range of its actual foe.
It now measures the foe during an active duel and recognizes a pending blow
as combat progress. Position, animation, floor and movement checks remain
enabled. Ordinary NPC-vs-NPC combat still passes its five-check regression.

## Korst's Position command

After the two Greathall attackers die, the original quest script uses Position
to move Korst from Lake Fjalding to Skaal Village. His coordinates changed,
but the engine kept him assigned to the distant lake's exterior cell. The
subsequent ordinary activation could not find him in the loaded village.

NPC Position now follows the destination grid when the NPC is already in an
exterior. Interior NPCs retain their interior, and existing yaw compatibility
is preserved. After loading destination references, the actor is read again by
index rather than through a potentially invalidated reference pointer.
OpenMW's [Position implementation](https://raw.githubusercontent.com/OpenMW/openmw/master/apps/openmw/mwscript/transformationextensions.cpp)
passes exterior movement through the world's movement operation. The normal
quest script now places Korst in the village, where he can be approached and
spoken to through the crosshair.

## Verification scope

`goty-main-bloodmoon-walked-attack` passes **11 strict native checks** from the
accepted native Strength ending. It returns on foot, learns of the attack
from Heart-Fang and the guard, fights the seven outside attackers and two
inside, checks Korst's new cell, follows the ordinary dialogue links and ends
at `BM_SkaalAttack` 50. Bounty remains zero and flight charge remains 997115.
There are no driver failures, monitor warnings, load/save errors or navigation
fallbacks. `goty-main-bloodmoon-walked-cure` then passes **8 native checks**:
one of the 13 carried cure potions is consumed, the disease disappears, and
Korst grants the human-path invitation at stage 100. No potion is granted.

The civilian-murder negative control `hw-writ` passes eight checks and still
reports 40 assault plus 1000 murder bounty for killing Arrille in front of
witnesses. Main quest **193**, continuous Tribunal **369**, Strength **31** and
NPC duel **5** also pass strictly on the corrected native program.

The private ARM program is
`build/scripted-combat-relocation-preview.cxi` (SHA256
`ff7865d9f88f30575e37cbde49f3688b291db736d4a615cac624ac72766a2382`).
Its full attack replay subsequently passes **11 strict ARM checks** from the
native Strength ending, and the cure passes **8 strict ARM checks from that
actual ARM ending**. The final attack frame was inspected. The native program hash is
`39c1344923b9f4486e546a4c5a1351ea556b327e20ae0260b998420b3b77897a`.
Evidence uses `build/bloodmoon-walked-skaal-*`,
`build/bloodmoon-walked-cure-count-*` and `build/scripted-combat-*` prefixes;
receipt: `build/scripted-combat-relocation-result.json`.

The owner save passes 18 strict ARM checks; all 25 stats fields, 28 inventory
rows and journal compare equal. Casting modes pass 19 ARM checks plus two
restart checks. This candidate is copied and hash-verified on the SD as the
single `cias/MW3DS-Latest.cia` (SHA256
`7fd59194c00eae0d2aaf7f359a8807fdbe5244a74a8d983c72f3fbf69eb472a7`).
All 214 data files are verified, and the six existing app-root files, including
save/settings, remain unchanged. Deployment and ZIP receipt:
`build/scripted-combat-package-20261015/result.json`.
