# Optional ready-then-cast controls

Vanilla Morrowind separates Ready Magic from Use: select a spell, ready the
hands, then press Use to cast. The PC defaults are R and left mouse button.
[Bethesda describes those steps here](https://help.bethesda.net/app/answers/detail/a_id/17443/~/how-do-i-cast-a-spell-or-use-my-magic).

Options now includes **Quick casting: On/Off**, next to Heavy load. On preserves
the existing direct casting shortcut and is the default for existing settings
without the new key. Off makes the magic button toggle the hands; Use casts
the selected magic while the hands are raised. Classic controls use Y then X;
Xbox layout uses L then R. The Controls page and tutorial wording follow the
setting. Spell selection and quick keys continue to ready the selected magic.

In the separate readiness mode the hands do not automatically lower after
20 seconds. Casting consumes the same resources and uses the same animation
release as before. Holding Use does not repeatedly cast or draw a weapon.
The setting is saved as `controls.quick_casting` in settings.txt.

`player-magic-casting-setting` passes 19 strict checks in native and the actual
CIA program: touch and D-pad toggles, readiness without a cast, Use, a held Use,
retained ready hands, putting hands away, and direct casting restored.
`player-magic-casting-persistence` passes two checks after restarting each
runtime with its existing private settings file. The existing ready transition
case passes all 16 native checks. Options captures from both runtimes were
inspected. These tests do not replace the broader GOTY gates or physical tests.

Private evidence uses `build/quick-casting-*`. The candidate includes the same
214 data overlay files, 60 robe bindings, 35 sleeve models, three refreshed
human animation rigs and corrected HOME audio as the prior player-ready build.

- CIA SHA256: `b086df0b33296fe520afa8113bdf33584ce5eddddd5488dc8a93af93bdc07350`
- Embedded CXI SHA256: `eb7a1de0161fdb81d779ec9a151a2f8a9870e83ffd8c7a5b3afc2f8110d2b95a`
- Same title ID `000400000F3D5000`, version 2.

Deployment is recorded in `build/quick-casting-package-20261015/result.json`.
No owner save or settings file is packaged or replaced.
