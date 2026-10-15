# Grounded corpse looting in the storyline driver

The actual ARM Ristaag continuation used one charge of the carried flight item
while trying to loot the Spirit Bear. The quest stages completed, but both
flight-charge assertions failed. That ending is rejected.

The activation driver required the player to approach within 100 units of the
corpse's origin before aiming. The normal game can pick a body when its box is
within the existing 192-unit activation reach, including the normal Telekinesis
extension. Forcing another step toward the origin could lose a usable view and
trigger the bot's levitation fallback. The correction measures reach from the
player's eye to the body's box and lets the ordinary aiming/pressing code work
there. It does not change the game's picker or activation distance.

An experimental plant-triangle picker did not resolve the focused native case.
A living berserker could also intervene. Experimental ground-view and precise
waypoint changes likewise failed until the corpse reach condition was fixed.
Those experiments were removed. The retained correction is thirteen lines in
`source/testdrive.cpp`.

## Verification

`goty-main-bloodmoon-spirit-bear-ground-loot` continues from the actual ARM
pre-wave checkpoint through the three werewolves, bear combat, corpse looting,
heart receipt and Rolf's acknowledgement. It uses normal controls and the
carried inventory, with no new grants. The eight assertions include flight
charge unchanged and bounty zero. It is a focused diagnosis, not a full Ristaag
gate.

- Before: seven native expectations pass; the flight-charge assertion fails.
- After the isolated reach correction: all eight pass strictly in native.
- The ARM candidate with the same correction passes all eight strictly.
- Full native Ristaag reaches all 29 quest checks without flight. Its separate
  mounted-riekling warning requires the ground-retreat correction.
- With ground retreat corrected too, the full actual-lineage ARM Ristaag
  replay passes all 29 checks strictly, with flight charge unchanged and bounty
  zero. See [wilderness-combat-retreat.md](wilderness-combat-retreat.md).

Evidence uses `build/ristaag-bear-ground-loot-native`,
`build/corpse-activation-reach-bear-loot-native`,
`build/corpse-activation-reach-ristaag-full-native` and
`build/ground-retreat-current-bear-loot-cia` prefixes with matching game logs.
The ARM CXI SHA256 is
`76958a0115cc03ef8dedbde6a8710c69b038914409681f59064931e0d78678e9`.
This program is PC-only; the SD installer is unchanged.
