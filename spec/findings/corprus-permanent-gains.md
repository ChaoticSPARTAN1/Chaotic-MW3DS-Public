# Corprus daily gains and cure preservation

The initial port capped Corprus at twenty stages and placed its attribute effects inside the normal 100-point training clamp. Removing Corprus through Divayth Fyr's authored cure discarded its daily gains. Both behaviors contradicted the requested original-game exploit.

The daily clock now has no gameplay day cap. Strength and Endurance fortification are applied outside the training cap; the full harmful modifier continues below a displayed zero. On cure, daily beneficial worsenings are retained separately from training, and harmful worsenings end. The initial one-point fortification belongs to the disease spell and leaves with it; after N complete days, N daily beneficial points remain. The optional `corprus_gains` save field preserves that state. Older saves without the field still load. An old save already cured by the broken implementation has no retained history to recover.

Both the player RemoveSpell path used by Fyr and the Cure Corprus magic effect preserve gains. Repeating the latter does not duplicate them. Common/blight cures continue to exclude Corprus. No automatic rescue, relocation, movement-rule change or forced cure was added. Level-up health continues to exclude Corprus Endurance.

## Evidence

- `goty-corprus-permanent-gains`: native and Azahar, 21/21 expectations. Base Strength/Endurance 60 become 81 after 20 days, 261 after 200 days, and 461 after 400 days. Speed/Intelligence reach zero. The ill save reloads correctly; Fyr's real potion choices advance the quest to stage 50, retain Strength/Endurance 460 and restore Speed/Intelligence 60. Cured save/reload and twenty more days preserve those values.
- `goty-corprus-cure-effect`: native and Azahar, 12/12 expectations. One hundred days produce 161 Strength/Endurance; effect 71 retains 160, restores Speed, does not pay twice and survives reload.
- Existing worn constant-enchantment damage/save checks pass; the existing post-main-quest disease-immunity checkpoint passes 6/6 when supplied its required save.

Expected behavior was checked against [UESP's Corprus exploit description](https://en.uesp.net/wiki/Morrowind:Glitches#Corprus_Exploit) and the official OpenMW Corprus removal/worsening implementation. The tests prove uncapped daily growth and cure persistence; they do not claim that zero Speed alone necessarily makes every character immobile. Original movement/encumbrance rules remain.

The fix and the complete mod menu are packaged in the private preview installer staged on the user's SD card on 2026-10-14. The compatible metadata/source update verified 331 files and preserved the character save's SHA-256 exactly. The existing merged pack passed 17 focused native cases; its catalog and Fyr cure also passed in Azahar. The modular development pack's release gate remains in place. Installing the CIA and validating this build on the physical New 3DS remain user/device steps.
