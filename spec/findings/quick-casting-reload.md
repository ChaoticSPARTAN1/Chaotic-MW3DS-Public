# Casting preference reload and automated melee

The saved key `controls.quick_casting=` has 23 characters. The reader compared
and skipped 22, passing `=1` or `=0` to `atoi`. Consequently both saved values
loaded as Off. Fresh native test folders had no settings file and used the
intended On default, hiding the defect in the earlier casting coverage.

The reader now derives both offsets from the key's size. Existing settings
files work without migration; both values retain their meaning. The user-facing
default remains On, and Off still means ready magic, then Use to cast.

This explains the mounted-riekling ritual failure: the emulator's file stored
On, but the runtime was Off. After healing the bear, magic hands stayed raised
as intended in Off mode. The melee test driver supplied held attack input,
which could neither draw a weapon in that mode nor provide a casting press
edge. Its six-second diagnostic showed weapon drawn 0, magic ready 1, cast lock
0, no knockdown, combat enabled and `IdleSpell` advancing normally. This was
not a stalled sword animation.

The driver now presses the normal Ready control before requesting melee when
manual magic hands are raised. This changes automated weapon intent only;
ordinary player Use continues to cast in manual magic mode.

## Verification

- The new restart test fails against the previous executable: saved On loads
  as 0. `test_quick_casting_persistence.py` then passes **8 runtime checks**
  over four new processes, each reading the previous Options save.
- The same On/Off/On/Off restart sequence passes **8 strict ARM checks**.
- Existing casting controls pass **19 strict native and 19 strict ARM checks**.
- `goty-main-bloodmoon-mounted-magic-ready` and its manual variant each pass
  **9 native and 9 strict ARM checks** from the actual pre-patrol ARM save.
  Each asserts its casting mode, raised magic hands, actual swings, drawn
  weapon, lowered magic hands, the dead target, unchanged flight charge and
  zero bounty. The ARM On fight lands two sword hits and ends in 1.9 seconds.

The original failed full ritual runs and the focused diagnostic remain
retained. The full Beasts (**19**) and complete Karstaag (**33**) cases now
pass strictly on ARM on the fixed program. The owner-save roundtrip passes
**18 strict ARM checks**, preserving all 25 stats fields, all 28 inventory
rows and the journals exactly. Native main quest (**193**) and Tribunal
(**369**) also pass strictly. Full current-program ARM main-quest and broader
GOTY/mod verification remain open.

Private fixed ARM CXI SHA256:
`90a2bc6ccd1579508ad03f773f2f49147d6b54d20c6e9652411ab13d2af563ff`.
Evidence prefixes: `build/quick-casting-reload-`,
`build/mounted-magic-ready-{on9,off9}-` and
`build/beasts-mounted-combat-state-`. Receipt:
`build/quick-casting-reload-result.json`. The SD installer is unchanged.
