# Minimal aim and charge HUD; compact inventory touch scrollbars

## Scope

The 2026-10-15 UI change replaces the 7 px crosshair with a tiny circular white dot and dark rim. It uses geometry at its final size and retains the existing stereo aim offset. The wind-up meter is a 44 x 2 px line at the lower-left of the top screen, with a small dark backing. It moves above active subtitles and remains separate from the central enemy-health bar.

Both inventory panes now have gold themed side rails, arrow controls, and proportional draggable thumbs. The rail is 6 px wide with an 8 px thumb and a 16 px touch region. Compact 32 px cells preserve five bag columns and three Worn columns inside the existing 320 x 240 layout. The other item grids retain their original cell size.

Touching the track seeks to that position; grabbing the thumb preserves its offset. A captured drag clamps at either end even outside the track. The arrows move one row. Short/empty lists clamp to zero and show an inactive rail. Filter changes reset the bag scroll and pending item drag. A rail gesture cannot start item dragging or trigger item use on release. Existing icon swipes, D-pad navigation, tap-to-use, and bag/Worn drag equip remain available. Partially clipped rows now use a hit rectangle that matches their visible portion.

## Verification

Native build and ARM/3DS build succeeded. The ARM linker reports the pre-existing GNU-stack warning.

| Case | Native | ARM CXI in Azahar |
| --- | ---: | ---: |
| `ui-inventory-scrollbar` | 11 / 11 | 11 / 11 |
| `ui-inventory-worn-scroll` | 8 / 8 | 8 / 8 |
| `ui-aim-charge-minimal` | 2 / 2 | 2 / 2 |
| Existing `ui-inventory-touch` | 6 / 6 | Not repeated |

All completed runs reached their end with zero failed expectations, driver failures, monitor warnings, load/save errors, or emulator faults. Bag tests cover seeking, row buttons, filter clamping, rail drag release over Worn, and item tap alignment. Worn tests cover ordinary swipes, rail movement outside track bounds, and correct drag-to-unequip after scrolling. Aim tests hold and release the real attack input; screenshot inspection checks the dot and lower charge-line placement.

Actual ARM screenshots were inspected at native resolution: `build/ui-scrollbar-cia-shots/shot_step_01.png`, `build/ui-worn-cia-shots/shot_step_02.png`, and `build/ui-aim-cia-shots/shot_step_01.png`. Native screenshots were also inspected. These captures use 2D mode; physical stereo comfort and handheld touch feel remain hardware checks.

Private evidence stays under ignored `build/`:

- `ui-crisp-native-build.log`, `ui-crisp-3ds-build.log`
- `ui-scrollbar-final-native.log`, `ui-worn-final-native.log`, `ui-touch-native.log`, `ui-aim-native.log`
- `ui-{scrollbar,worn,aim}-cia.log`, corresponding `-game.log` and `-engine.log`, and screenshot directories
- `ui-crisp-preview.cxi`: SHA-256 `96E52096EFCB7ED7A9FA648AF0DF2D68C623CB999D79AEDCAEB524BF438B7A81`

The CXI includes the committed grounded-ramp fix `cd586a9` plus these UI changes and uses the existing verified SD-compatible data candidate. No data conversion or SD writes were performed. This UI verification does not establish completion of the broader GOTY, mod-compatibility, remote-link, or physical-hardware work.

## Installable local candidate

`build/MW3DS-Latest.cia` packages the exact tested CXI as content index/id 0,
with title version 1. Its embedded NCCH bytes match the tested CXI exactly.
The CIA SHA-256 is
`558af2098db49385a0adfbfd2277c4b82480e645bc59ccf0bb722ba1106e207d`.
Title ID remains `000400000F3D5000`; the icon and banner bytes match the
previous deployed private HOME program, preserving its artwork and title music.
Packaging evidence is `build/ui-crisp-latest-cia-result.json` and
`build/ui-crisp-latest-cia-build.log`.

The new installer is local only: Windows does not currently detect the 3DS SD
card. The canonical deployed-preview installer and marker are retained. The
prepared Clockwork data overlay is also still local. This package is a partial
preview for further hardware testing, not a complete GOTY/mod certification.
