# Underwater sky, creature audio, and heavy-load movement

## Rendering

The supplied handheld photo shows a faceted circular boundary. The same shape was reproduced in the actual ARM program in Azahar while submerged and looking upward. The underwater fog scale shortened the world far plane through the unfogged 3000-unit sky dome.

The submerged camera now uses the murky background instead of drawing the sky. Above water the sky has its own projection far plane, independent of short weather/performance fog; world projection, fog, and visibility distance are restored for scene geometry. Four matching before/after views cover level, two upward pitches, and above water. The corrected images were inspected: `build/underwater-sky-after-shots/shot_step_00.png` through `shot_step_03.png`. The curved sky boundary is gone and the above-water sky remains visible. `goty-underwater-sky.txt` preserves the capture route. Actual-device/stereo confirmation remains a hardware check.

## Creature and drowning audio

Both `Slaughterfish_Small` and `slaughterfish_hr_sfavd` were assigned werewolf moan/roar/scream sounds. Conversion ignored CREA CNAM (the original sound identity), and unnamed Bloodmoon SNDG records overwrote the named DEFAULT fallbacks. The shared resolver now honors the original identity, then same-model sound families, then the named defaults. Explicit creature generators remain supported. [OpenMW's creature sound selection](https://github.com/OpenMW/openmw/blob/master/apps/openmw/mwclass/creature.cpp) also uses the original identity and model fallback. MW3DS retains its existing one sound per event representation; randomized selection among multiple authored alternatives is outside this fix.

The isolated compatible data candidate audits all 400 creature definitions: 386 mappings change, including 329 voice families. Both fish variants resolve to the slaughterfish source files. All 230 distinct required sound files, including the original `drown` cue, match fresh source encodes byte for byte. This also refreshes 80 older odd-length creature clips that lacked their final encoded sample. Sources and decoded game assets remain in ignored local build folders. Reports: `build/creature-audio-audit-20261015.json` and `build/creature-audio-source-check-20261015/result.json`.

Creature deaths use their landing sound rather than an unconditional medium body impact; submerged pure swimmers omit that solid-floor sound. Drowning now plays the original cue as suffocation damage starts, repeating at the clip's duration with a 0.75-second minimum interval. Surfacing or Water Breathing resets the repeat timer. Normal breath duration and damage are unchanged. Fresh conversion includes `drown`; the refresh utility updates existing creature clips, takes additional source plugins in load order, and adds that cue to older data.

## Heavy-load option

Options exposes **Heavy load: Crawl / Stop**. Crawl defaults on when the settings file lacks the new key, allowing movement at 8% of normal speed above carrying capacity. Stop restores immobility. Overloaded jumping remains disabled; normal load slowdown and recovery remain intact. The setting persists as `movement.overloaded_crawl`. The Options layout fits the extra row at the normal 320 x 240 resolution; the actual CIA screenshot was inspected (`build/overencumbered-crawl-cia-shots/shot_step_00.png`).

## Verification

| Check | Native | ARM CXI in Azahar |
| --- | ---: | ---: |
| Crawl default, touch/keyboard toggle, movement, normal-load recovery | 12/12 | 12/12 |
| Water Breathing, suffocation, repeated cue, surfacing | 9/9 | 9/9 |
| Fish roar/death, underwater impact suppression, absence of werewolf cues | 7/7 | 7/7 |
| Underwater visual route | Images from actual ARM build | 1/1 plus four inspected views |

Completed scripted runs reach their end with zero failed expectations, driver failures, monitor warnings, load/save errors, or emulator faults. The crawl setting also passes a separate three-assertion native restart test with an existing settings file. Five converter regression tests pass. The existing rat audio case passes four native checks, DSP decoding passes 24 checks, and the retained stalled-path fixture passes ten checks. Native and ARM builds succeed, with the existing GNU-stack linker warning.

The compatible candidate preserves every non-audio game field and every actor's index, identity, stats and other non-sound fields. The deployment overlay also includes the preceding compatible Clockwork geometry assets. Existing installed-title identity and HOME artwork are retained. This remains a partial preview: the full continuous Tribunal route and physical hardware checks are not certified by these focused tests. No owner save is included in the deployment overlay.

The copied owner-save round trip passes 18/18 actual ARM/Azahar checks. All 25 stats fields, the journal, and all 28 inventory IDs/counts/equipped states are preserved. Two constant-effect items acquire the normal serialized effect cache on load; no inventory item is lost or added. The original owner save remains untouched.

## Latest local package

`build/MW3DS-Latest-SD-Update.zip` contains `cias/MW3DS-Latest.cia` plus 175 compatible data files (15,432,139 bytes before ZIP compression), including the preceding Clockwork overlay and the sound corrections. No settings or save files are shipped. Copying only the CIA would omit the audio data update. The archive was checked for CRC errors, and every overlay asset was hashed against the exact tested candidate. The embedded CIA program is byte-identical to the tested CXI; the title is still `000400000F3D5000`, and HOME icon/banner hashes match the preceding UI program.

- CIA SHA256: `B34D7BC51AC266336669E81E7DB36091F637586F3DB4E1C7B06FFDD11FAFB6DA`.
- Tested CXI SHA256: `A7D68B59CAD9AAD2E468434218C82C9F512E20ED55E11B9D94B57A88C508B3C5`.
- Receipt: `build/underwater-creature-latest-result.json`.

The 3DS SD was not mounted when this package was prepared. It subsequently
appeared as FAT32 volume `3DS` on J:. The card's original game/profile and mod
catalog hashes match the expected compatible baseline. Comparing decoded data
confirms that only the sounds field changes in game metadata and the 386 actor
records; actor order, indices and all other fields remain compatible.

The tested CIA and all 175 overlay files are now copied to the physical card
and hash verified. Existing replaced data and runtime files are backed up on
PC under `build/underwater-sd-deploy-20261015/`. The active save, metadata,
settings, log, watchdog and crash file hashes remain unchanged. The installer
cleanup helper archives and verifies the older same-title combat-rocks CIA on
PC, then removes that individual SD file. The card now has one MW3DS installer:
`J:/cias/MW3DS-Latest.cia`. Other games remain untouched. The receipt in that
deployment folder records all 175 hashes and the completed cleanup.

The card is ready for safe OS ejection and installation through FBI. The
existing HOME title ID is retained, so this updates that installed title;
physical installation and play testing are still pending. The separate
canonical preview markers remain associated with their original artifacts.
The SC64 card was not modified. The later continuous Tribunal replay also
passes 369/369 strictly in both runtimes; see `tribunal-walked-continuous.md`.
