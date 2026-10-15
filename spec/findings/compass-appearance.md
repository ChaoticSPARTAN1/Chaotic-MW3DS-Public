# Native compass appearance controls

The selected compass settings now have a bottom-screen editor at **Map >
Tools > Layers > Quest compass > Edit**. The existing compass On/Off control
remains on the Layers page. No Lua files were added or changed.

## Controls and rendering

- Display: upper/lower edge, size 50–200%, bar and marker opacity 0–100%,
  and centered place names.
- Labels: brief location and discovery notices. Location means the current
  cell's displayed name; discovery means the first visit to a named outdoor
  cell recorded by the existing map discovery system.
- Colors: separate hue (0–360), saturation and brightness (0–100%) for quest
  markers and place icons.
- Touch sliders and +/- buttons, D-pad row selection and adjustment, L/R
  page changes, Defaults, Guide and Back. Touching a toggle selects that row
  for subsequent controller input.

Values save in `sdmc:/3ds/mw3ds/settings.txt` with `compass.` keys. A slider
gesture writes on release, rather than every held frame. Missing keys retain
defaults, out-of-range numbers clamp, malformed values leave the previous
valid value intact, and unknown keys are ignored.

The bar stays centered; width is capped at 380 pixels. At maximum size the
lower bar starts at y=179.36 and ends at 218, above the swing meter. Menus,
dialogue and active notification text hide it. A marker opacity of zero hides
place and quest markers while preserving cardinal bearings. Tint is passed
through the shared artwork renderer; white/full opacity preserves existing
artwork calls. Native fallbacks receive the same color and opacity.

This supplies the selected compass's visible appearance controls through
native code. Its welcome reminder is an explicit Guide button. Discovery is
based on the existing native map, rather than certification of every source
mod event. Quest condition types and routes beyond the loaded world remain
separate work in `spec/native-mod-parity.md`.

## Verification

`tools/test/test_compass_appearance.py` runs five separate real native runtime
processes: touch/controller changes, fresh restart, Defaults through the UI,
another restart, and malformed/out-of-range settings. All 86 expectations
pass. Evidence is in `build/compass-appearance-restart-20261015/`.

The focused visual case has 28 expectations and screenshots of Display,
Labels, Colors, the complete Guide and the lower-edge HUD. Native screenshots
are in `build/compass-appearance-final-shots/`. The map Layers regression
passes 23 expectations. The existing source-art case passes five with
continuous native rendering. Its first fast headless attempt is preserved:
the notification had not expired in wall-clock time, so the HUD was correctly
hidden and its two appearance assertions failed. Continuous rendering lets
that same notification expire before the assertions; no production timing
or assertion was changed.

ARM evidence and exact program/package hashes are recorded in
`build/compass-appearance-result.json`.
Physical controls, readability and performance still need on-device testing.
This is a private preview, not full mod or storyline certification.

The final ARM program passes all 28 input, 29 restart/default, five artwork and
18 owner-save expectations strictly. The full original stat object, complete
inventory and journal equal the owner-save round trip. ARM screenshots are
in `build/compass-appearance-final-cia-shots/`; logs use
`build/compass-appearance-{final,reload,art,owner18}-cia` prefixes.

CIA SHA256: `522f08125472212fe9d0c40a224a240397aa0b134ded371946e55f4b39c79cef`.
CXI SHA256: `3b1df1bfef1e5cfdad33cac772efc65f78e8242bfe4f68961e8b0fdd98c3a452`.

The private update ZIP is
`build/compass-appearance-next-package-20261015/MW3DS-Next-SD-Update.zip`,
SHA256 `4b7b7eeb2d5ea7e42efa12ca0d849008733849d2ae8c06707d2dbae0540cc78a`.
All 229 entries pass CRC and byte comparison: 226 data files, one installer,
README and verification receipt. The existing 11 loading splashes and paper
texture are retained, along with the centered Chaotic MW3DS heading. No owner
saves or settings are included. The SD card was not mounted; this package has
not been deployed. Title ID `000400000F3D5000` and version 2 are retained, and
the embedded HOME clip matches the verified non-silent 2.9-second source clip.

A separate full native Tribunal attempt with initial seed 3 reaches the ending
and all 369 story/inventory assertions pass, but one guard walking-in-place
monitor prevents a strict pass. Initial seed 2 stops at the first Goblin
chapter flight-charge assertion. These diagnostic attempts keep the full
assertions and do not certify the complete route. Their logs use
`build/compass-tribunal369-seed{2,3}-native` prefixes.

The corresponding actual ARM seed-3 full Tribunal replay of this compass
program subsequently passes all 369 expectations strictly, including the
ending and unchanged flight charge, with no monitor or driver failures.
Its 36 logged checkpoints are archived under
`build/compass-tribunal369-seed3-cia-saves-20261015/`; receipt:
`build/compass-tribunal369-seed3-cia-result.json`. This result remains scoped
to CXI `3b1df1bf`; the newer NPC-wander program has separate replay gates.
