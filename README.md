# Chaotic MW3DS Public

## Disclaimer of Non-Affiliation

Chaotic MW3DS is a fan-made creation. It is not officially developed, supported, or endorsed by Bethesda Softworks or ZeniMax Media, and is not affiliated with either company. Neither this project nor its maintainer is affiliated with, sponsored by, authorized by, endorsed by, or officially associated with Nintendo Co., Ltd., its subsidiaries, or its affiliates. See [LEGAL.md](LEGAL.md) for ownership and licensing information.



**PRIVATE STAGING REPOSITORY — NOT A PUBLIC RELEASE.**



Keep this repository private until the owner separately authorizes public

visibility after source, dependency, security, license and asset review.

The word Public in the name describes its possible future purpose.



Source only. No game assets, ROMs, ISOs, copyrighted game/mod media, saves,

credentials or compiled installers are included. Existing licensed source code

and its required copyright/license notices are retained.



# MW3DS: Morrowind for the New 3DS



Play *The Elder Scrolls III: Morrowind* on a **New 3DS**. MW3DS is a from-scratch engine written in C++ for the

3DS. It runs the base game on real hardware and in the [Azahar](https://azahar-emu.org/) emulator.



> [!IMPORTANT]

> **For testing and research only. You need your own legally obtained copy of Morrowind.**

> This repository contains no Morrowind content. The tools convert the game files from your own install, on your own

> machine. The converted data and any build made from it contain copyrighted material: keep them to yourself and never

> share or upload them. Chaotic MW3DS is an independent fan project.



## Quick start



### 1. Install the prerequisites



You need a Windows PC with:



- **Your own Morrowind installation.** The guided data-pack builder requires the Game of the Year files

  `Morrowind.esm`, `Tribunal.esm`, and `Bloodmoon.esm` in its `Data Files` folder.

- **[Python](https://www.python.org/downloads/) 3.11 or newer.** Tick "Add Python to PATH" in the installer.

- **[MSYS2](https://www.msys2.org/)**, with devkitPro's pacman repository added to it. Follow

  [devkitPro's instructions](https://devkitpro.org/wiki/devkitPro_pacman); you only need the part that sets up the

  repository, the setup script below installs the packages.

- **[Azahar](https://azahar-emu.org/)** (optional), the portable version, only to run the automated tests.

- Several GB of free disk space. A GOTY profile with mods can produce more than 2 GB of converted data;

  staging and a data-filled CIA need additional room.



### 2. Tell the tools where things are



Copy `.env.example` to `.env` in the repository folder and fill in your paths:



```ini

MW3DS_MORROWIND_DIR=C:\Games\Morrowind

MW3DS_MSYS2_DIR=C:\msys64

MW3DS_CTR_TOOLS_DIR=

MW3DS_EMU_DIR=C:\Tools\azahar

```



| Setting | What to put |

|---|---|

| `MW3DS_MORROWIND_DIR` | Your Morrowind folder: the one with `Morrowind.ini` and `Data Files` in it |

| `MW3DS_MSYS2_DIR` | Your MSYS2 folder |

| `MW3DS_CTR_TOOLS_DIR` | Leave blank: the setup script downloads `makerom` and fills this in |

| `MW3DS_EMU_DIR` | Your Azahar folder (only needed for the emulator and tests) |



`.env` stays on your machine; git ignores it.



### 3. Install the rest



```powershell

powershell -File tools\build\setup.ps1

```



This installs the Python packages into a local `.venv`, the 3DS toolchain, LuaJIT's ARM library, and `makerom`, then checks everything. If something is missing

it says what and where to get it. Run it again with `-Check` any time to see the state without installing anything.



### 4. Build



```powershell

powershell -File tools\build\build-cia.ps1

```



This converts the game data from your Morrowind install, builds the engine and packs both into **`build\mw3ds.cia`**

(about 1.1 GB). The first run takes around 30 minutes; later runs are faster.



After changing only the engine code, skip the conversion:



```powershell

powershell -File tools\build\build-cia.ps1 -SkipConvert

```



## Create a private GOTY/mod SD data pack



With Python installed, double-click [`Create-MW3DS-Pack.cmd`](Create-MW3DS-Pack.cmd). It creates a local

Python environment and installs its converter packages on first use; you need the 3DS toolchain only if

you also want to build the game program. Choose your own GOTY

installation and a folder of unpacked mods. Select ESP/ESM files by the displayed numbers, in your intended

order. The tool checks their masters, adds required masters, and converts them into a named folder under

`.tools\user-packs\<name>\data`. You do not need to edit JSON or rebuild the game program for each pack.

On a later run, choose an earlier pack to reuse its GOTY/mod folders and plugin selection, then change the

numbered list to add or reorder mods. The updated pack gets a new folder so the earlier one stays usable.

The converter uses your local files; the resulting pack is private and must not be shared.



You can also run the tool from a terminal. `--manifest-only` checks selection and load order without doing

the long conversion:



```powershell

python tools\convert\create_pack.py --game-dir C:\Games\Morrowind --mods-dir C:\Mods\Installed --name my-pack --plugins all --lua none --manifest-only --yes

```



On macOS or Linux, install `requirements.txt` into a Python 3.11+ environment and run the same

`tools/convert/create_pack.py` command with paths on that computer. The conversion code is Python,

but the guided workflow has been tested on Windows so far;

the Windows `.cmd` file is just a launcher. A completed pack has `READY.txt` beside its `data` folder.

If conversion is interrupted, `INCOMPLETE.txt` remains and the SD copy tool rejects that pack.



OpenMW `.omwscripts` files can be selected and staged. A sandboxed Lua interpreter is available for

development testing, but it is disabled by default while the OpenMW engine API is incomplete. The

selected OpenMW mods do not run yet. LuaJIT's license notice is in `third_party/LuaJIT-COPYRIGHT.txt`.

The 3DS-native map has touch panning, zoom, layers, notes, manual quest pins and a quest compass.

Its optional Transport routes layer draws converted silt strider, boat, gondola and guild-guide

connections between discovered places; the private pack holds `transport-routes.tsv`.

On the world map, tap a discovered place, then **Tools > Route** to see the fewest known

transport legs from the nearest discovered stop. The planned legs are highlighted on the map;

walking distances to and from the stops are straight-line estimates.

From a tracked quest's Journal page, **Leads** opens possible next-stage and alternate-route locations from Quest Markers

Plus's generated `questData`; selecting one centres the world map or the current cell's local map.

Interior leads in other cells name their destination and centre its known surrounding area where

possible. Tapping a lead selects it for the compass and keeps that choice in the save; enter an

interior to get its local direction. The map search can center on a visible lead for the tracked

quest by its object or cell name. These are hints, not a guaranteed route or a full port of the

mod's quest logic. Without an explicit choice, the HUD compass finds a nearby lead in the current cell;

an explicit player quest pin takes priority. The Map > Tools > Layers touch page controls the compass.

When the selected private compass pack is staged, the top screen uses its frame, direction ticks,

cardinal and diagonal labels, nearby city and landmark icons, centered place names, and quest marker.

The original artwork stays in converted SD data; packs without it use a native frame and symbols.

`tools/convert/quest_targets.py` makes the compact `quest-targets.tsv` file from the mod's YAML;

`create_pack.py` and `build-sd-pack.ps1` include it when those assets are present. The **Mods > Markers**

touch pages provide spell-detection overlays and optional nearby actor, door, loose item,

plant, ingredient and ore rock labels. The optional nearby scan displays at most two labels

and hides the duplicate label when the crosshair already names the same object.

**Mods > Voice** provides the native VoV dialogue controls. These features use 3DS code and converted

assets; they do not execute the OpenMW Lua dependencies.

The native Impact Effects path uses the selected mod's converted private sounds for melee,

blocks, arrows, thrown weapons and potion breakage; its material identification is approximate.

**Mods > More > Completionist** reads the mod's curated quest catalog from

`completionist.tsv`, compares its AND/OR quest IDs with the save's journal, and stores manual

checkmarks with that save. A started quest in a catalog entry can be tracked and opened directly

in Quest Leads by touch. **Mods > More > Perfectionist** shows current level progress and

skill gains by governing attribute, identifying major, minor, and misc skill contributions.

Its History touch page preserves the last 128 earned levels' skill gains and chosen attribute

bonuses in the character save; older saves begin recording with their next level up.

Both are touch menus. `tools/convert/completionist_catalog.py`

builds the private catalog when the mod is present; its source is not included in the code-only CIA.

The code-only CIA reads converted data packs from the SD card; it does not parse raw ESP/ESM files there.

The 3DS **Mods > Plugins** menu shows loaded and next-start choices in newly converted modular packs.

Use `create_pack.py --modular-esps` (or `build-sd-pack.ps1 -ModularEsps`) when building that private preview;

the guided builder also offers this choice. Select plugins, choose **Save for restart**, then restart MW3DS.

Dependency conflicts name the required master. Plugin order is chosen on the PC. An older merged pack

must be rebuilt before its plugins can be switched individually on the 3DS.

Native feature options such as Impact Effects still apply during play. The older Accurate Attack,

Storage Home, Restore Magicka Rat and PFMR controls use plugin choices in modular packs and retain

their immediate behavior in older packs. The Packs menu selects a converted pack for the next launch.

Full release SD transfer remains gated until the release checks and missing runtime features are complete.

The October 15 native Morrowind main route passes all 193 checks strictly, and continuous

Tribunal passes 369. The full ARM main-story gate and broader GOTY/mod coverage remain open.

See `tools/test/GOTY_PLAYTHROUGH.md` for the program-specific evidence and remaining gates.

A separately verified `-Preview` transfer can put a clearly labeled partial build on the owner's

SD card for hardware testing. The code-only CIA goes in `cias/MW3DS-Latest.cia`; its

converted data goes in `3ds/mw3ds/data`. Install that CIA with FBI on the New 3DS. Keep the

card inserted while playing, since the CIA does not contain game data. A preview does not

claim full GOTY quest coverage or OpenMW Lua mod parity. Install over the existing MW3DS

HOME entry with FBI; the title ID is unchanged. Keep one MW3DS installer on the card.



Options > Quick casting is On by default: the magic button casts directly. Off separates

readying from casting: classic Y raises/lowers the hands and X casts while ready; the Xbox

layout uses L and R. The choice survives restarting. The ready hands use their authored

animations, and the optional heavy-load crawl is also enabled by default.



For the owner's HOME Menu artwork, build with `powershell -File tools\build\make-cia.ps1 -NoData -HomeArtwork`.

This writes `build\mw3ds-home-preview.cia` with the illustrated icon, banner and a short excerpt from

the owner's installed title music. `sync-sd.ps1 -Preview` selects this CIA by default. It is a private

card build; use `build\mw3ds.cia` from `-NoData` for a shareable code-only build.



Before sharing source or a code-only CIA, run `powershell -File tools\build\check-shareable.ps1` (add

`-Cia build\mw3ds.cia` for a CIA built with `make-cia.ps1 -NoData`). The check rejects tracked game/mod

files and verifies that a CIA matches the local code-only build stamp. A regular `build-cia.ps1` output

contains your converted game files and must never be shared.



## Running the tests



The tests play the game automatically in Azahar and check the results. Each test is a text file in `tools\test\cases\`

listing inputs and checks (go to a place, talk about a topic, expect a journal entry, ...).



```powershell

powershell -File tools\test\run-test.ps1 mq-ch1 -Start "Seyda Neen"   # one test; prints RESULT: PASS or FAIL

powershell -File tools\test\run-suite.ps1 -Data out\data              # the 15 main quest chapters, one after another

```



They cover the main quest, mechanics such as escorts, strongholds and vampirism, quest and dialogue sweeps, and

formula tests generated from OpenMW's rules. The game's log is at `<Azahar folder>\user\sdmc\3ds\mw3ds\log.txt`.



## Troubleshooting



- **"... is not set"**: a path is missing from `.env`. Fill it in and run again.

- **Something else missing**: run `powershell -File tools\build\setup.ps1 -Check` to see what.

- **"missing sounds" during the build**: a few sound files the game refers to were not found. The build carries on

  without them; those sounds are silent.

- **Need to start the data over**: delete the `out` folder and run `tools\build\build-cia.ps1` again.



## How it works



```

Your Morrowind install â”€â”€â–¶ tools\convert (converters) â”€â”€â–¶ out\data â”€â”€â–¶ packed into the CIA â”€â”€â–¶ MW3DS engine on the 3DS

```



| Folder | What is in it |

|---|---|

| `source\`, `include\` | The engine: world and rendering, combat, magic, dialogue, the MWScript interpreter, UI, saves, and the test harness |

| `tools\convert\` | The converters (Python): Morrowind's files to the engine's data; `level.py` runs them all |

| `tools\build\` | Setup, build and packaging scripts (PowerShell), the CIA's banner and RSF |

| `tools\test\` | The test runners, quest sweeps, spec test generators and data checks |

| `tools\test\cases\` | The automated tests |

| `spec\` | The game's formulas (spell cost, damage, persuasion, alchemy, ...) as documented by OpenMW |



## Status



Under development. Builds are played on a real New 3DS and fixed from what is seen there. The main quest's 15 chapters

pass their automated tests. The engine follows OpenMW's rules where they are known.



## Contributing



Bug reports and suggestions are welcome as [GitHub issues](../../issues). **Pull requests are not accepted** and will

be closed. See [`CONTRIBUTING.md`](CONTRIBUTING.md) for what to include. Never attach Morrowind files, converted data or

builds.



## License



The code is licensed under the GNU General Public License v3.0 or later ([`LICENSE`](LICENSE)). `source/cJSON.c` and

`include/cJSON.h` are [cJSON](https://github.com/DaveGamble/cJSON), MIT licensed. The specs in `spec/` describe

mechanics as documented by the [OpenMW](https://openmw.org/) project and the community.



The license covers source code only and grants no rights to commercial game or mod content.


## RemotePilot

Created and maintained by **Kevin Boggs**.

[Project landing page](docs/index.html) · [Web tool and setup](web-tool/README.md) · [Portable bundle](web-tool/README_PORTABLE.md)

The full viewer runs locally with fresh device pairing. Personal network
configuration, credentials and captures are excluded from Git.

### Source-only banner build

No icon/banner/media files are bundled. The normal source build uses the SDK
default icon. CIA packaging generates plain Chaotic MW3DS banner art and
silence locally; install `bannertool.exe` in
`.tools/bannertool/windows-x86_64/` or `MW3DS_CTR_TOOLS_DIR`. Custom private
HOME art/music require your own local inputs and must stay out of Git.


## November integration

The verified November engine includes Mobile Guidebook, OpenMW save import, targeting and travel fixes, and bottom HUD caching. The main title uses the existing MW3DS save directory. Both repositories remain private. Build artifacts, game data and local Guidebook content stay outside Git.

See [integration proposal and build steps](docs/integration-proposal-20261017.md),
[test report](docs/integration-report-20261017.html) and
[upstream request draft](docs/upstream-feature-request-draft.txt).

## Ownership and publication

See [game ownership, licenses and publication boundaries](LEGAL.md) for the maintainer's legal-backup declaration, Xbox/Microsoft and Bethesda references, and the remaining release requirements. Both repositories remain private; game files are not authorized for upload by this declaration.
