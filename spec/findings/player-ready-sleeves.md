# First-person sleeves, third-person transitions and magic readiness

Current follow-up: the SD now has all **214** overlay files, including the
Tribunal/Bloodmoon additions (60 robe bindings, 35 sleeve models). The complete
source regression covers 64 authored clothing attachments; the additional GOTY
robe case passed 30 native/ARM checks. Options now offers direct casting or
separate ready-then-cast controls. See `magic-casting-option.md` for the current
installer and its checks. The hashes and 208-file staging notes below describe
the preceding player-ready candidate.

## Reported forearm gap

The copied owner save reproduces the Iron Sparksword gap while wearing
`extravagant_robe_01_t`. That robe reserves both forearms and upper arms. Its
authored first-person sleeves are in the **chest slot**, in
`c_m_robe_extrav_1t.1st`; the old converter accepted arm slots only and the
view model drew only its fixed arm/weapon list. It therefore hid the underlying
arms without drawing the four sleeve meshes.

The converter now accepts explicit `.1st` models in other body slots, and the
view model draws those slots. Ordinary third-person torso models remain
excluded. The staged profile adds 29 authored first-person models to 50 existing
item definitions; all other definition fields are preserved. This uses the
actual clothing mesh, not altered camera clipping or substitute bare arms.
The independent source regression checks 53 authored clothing attachments.

The same case against the deployed code/data fails its mesh completeness
assertion (14 meshes). With the correction it passes **5 checks** in native and
the actual ARM program (18 meshes, correct equipped robe, ordinary charged
swing and no untextured parts). Native and ARM swing captures were inspected.
Because clothing assembly applies to every first-person action, the sleeve
model also remains available during other weapon actions and spellcasting.

## Weapon and spell states

The third-person controller previously mapped only attacks and casts from the
first-person action. It now maps equip and unequip actions too. The converter
exports the corresponding original text-key groups for one-handed, two-handed,
bow, crossbow, thrown, fist and spell families. Three shared human rigs are
refreshed with their original bone orders intact. The held weapon remains
present while the sheathing animation plays.

Selecting magic through the menu, spell cycling or a quick key raises the
hands with `SpellEq`. `IdleSpell` keeps the hands ready between casts in both
views. Casting still uses one press and its original release timing, cost and
chance. Drawing a weapon leaves the magic stance; putting it away plays
`SpellUneq`. Magic shares the existing 20-second idle put-away behavior.
First-person magic hands retain their ready pose while moving; the third-person
controller uses its existing whole-body movement groups while moving.

This follows the authored `.1st` clothing convention also implemented in
[OpenMW's body-part selection](https://raw.githubusercontent.com/OpenMW/openmw/master/apps/openmw/mwrender/npcanimation.cpp).

## Evidence

`player-ready-transitions` passes **16 strict checks in native and ARM**, with
actual controller input for weapon draw/sheathing, spell selection, magic
readiness, casting twice with one press each, and putting the hands away.
Native/ARM frames showing readiness were inspected. Existing native spell-cycle,
third-person attack/cast and weapon-state cases pass **5 + 6 + 4 checks**.
BODY/race/item source-selection and actor-media source-selection regressions
also pass. The new native main route passes **193** strict checks and continuous
Tribunal passes **369**.

The current copied owner's save passes **18 strict ARM checks** through repeated
save/load. All 25 stats fields, 28 inventory identity/count/equipped rows and
the journal compare equal to its source. No owner save is included in the update.

Private evidence uses the `build/player-ready-*` and
`build/owner-forearm-*` prefixes. The staged build is:

- CXI SHA256: `1477e3e7d8fe7b5d209810d0cadab0680caaa7c6033882488b8297b37463c92f`
- CIA SHA256: `dfb01b7bdd28d7ec29df76df61e8e69810d3a4c7c5a7785bf6e8eefc7434d7d1`
- Title `000400000F3D5000`, version 2, original icon artwork and corrected
  non-silent 2.9-second HOME theme clip.
- Compatible update overlay: **208 files**, including the previous 175 UI/audio/
  Clockwork data updates. Core `game.json` is unchanged from the verified audio
  candidate; first-person definitions, sleeve models and three animation rigs
  supply this correction.

`build/MW3DS-Latest.cia` and `build/MW3DS-Latest-SD-Update.zip` contain this
combined candidate; receipt: `build/player-ready-latest-result.json`. ZIP CRC,
CIA bytes and every overlay asset are checked. SD copy was pending at staging
because the card was absent. Physical animation/audio verification and the
full current-program ARM GOTY/mod gates remain open.
