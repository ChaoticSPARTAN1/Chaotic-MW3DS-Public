# Artwork behind loading information

Startup, saved-game loading and area changes now share one loading-screen
renderer. The top screen uses the owner's converted Morrowind splash artwork.
The bottom screen uses only the blank middle of the existing scroll texture,
cropped to omit its rolled ends and stretched as a paper background.

The information is drawn after the backgrounds: the loading title stays on a
dark strip on the top screen, while the bottom retains elapsed seconds, the
current stage, its progress bar, step count and wrapped status detail. Bottom
text uses dark ink against the paper. Missing artwork falls back to plain
contrasting backgrounds with the same information still visible.
The paper heading is now **Chaotic MW3DS**, centered horizontally; the loading
details retain their positions beneath it. Preview: `build/chaotic-loading-preview.png`.

## Initial loading

Previously the splash catalog and artwork directory were assigned only after
the main game load. `loadingArtPrepare` reads the converted splash directory
before the first loading frame, without parsing all game records. The parsed
catalog replaces that initial list later. Pictures remain stable while a load
progresses and rotate between loading titles without consuming gameplay random
numbers. It reuses assets already present in the current private PC pack. The
SD update explicitly includes all eleven splash textures and the scroll texture,
since the earlier 214-file overlay did not contain these loading pictures.

The shared renderer is used by both the device program and native test host.
The host now uses readable built-in loading glyphs instead of gray placeholder
blocks for the unavailable system font. These are a substitute for the actual
3DS system typeface. The game's Magic Cards font remains in use after its theme
loads. Small built-in fallback glyphs retain at least one pixel per dot.

## Verification

- The visual probe draws before game/theme loading, after the theme loads, at a
  later progress stage and with artwork absent. It checks that both pictures
  are available in the normal pack and that presentation leaves gameplay RNG
  unchanged. All checks pass. The four captured frames were inspected for
  readable foreground information and unobstructed layout.
- The initial loading-art native program passes all 193 main-quest expectations strictly.
- The initial loading-art ARM program passes 18 owner-save reload checks strictly. Full
  stats, inventory and journal equality are checked separately in its receipt.
- The focused ARM compass-art check passes all five expectations strictly,
  verifying ordinary artwork drawing after the new region-drawing helper.
- Physical device confirmation remains open. This is a private test preview,
  not complete GOTY/mod certification.

Evidence: `build/loading-art-{visual-probe,main193-native,owner18-cia}.log`,
matching game/engine logs, and `build/loading-art-{startup,area,final-stage,fallback}.bmp`.
Preview: `build/loading-art-preview.png`.

Frozen CIA SHA256:
`7205e8bb7cdf753dda48045db6a2d82adc19598096724437609b4fe916e4f3f7`.
Frozen CXI SHA256:
`9a9dbcf992c2ec32b70bd30db312c5eb8a52e815dcf1711a38ed9372cb868249`.
The title ID remains `000400000F3D5000`, version 2, and the HOME theme clip is
retained. The earlier deployed card receipt remains separate from this build.

The PC-only update is
`build/loading-art-next-package-20261015/MW3DS-Next-SD-Update.zip`, SHA256
`38735a9123264ba7bb7d9507d9f3acca70647eb27d4614aff5e80a29f8c8cd17`.
Its 229 entries (226 data files, installer and two receipts) pass CRC and byte
comparisons. It contains no owner saves or settings. All original stat fields,
complete inventory entries and journals equal the ARM round trip. The SD was
not mounted when this package was prepared; it has not been deployed.

## Heading revision

The subsequent heading-only revision changes `MW3DS` to `Chaotic MW3DS` at the
same centered heading position. Its startup, area, later-stage and missing-art
previews pass the visual probe; the gameplay/save checks above remain scoped
to the pre-heading program. The new private package retains all 226 data files.
Receipt: `build/chaotic-loading-result.json`.

CIA SHA256: `e408663dd12b95f764a409aaa363605fcb56f5fb297cacef2b734a3f2375471b`.
CXI SHA256: `b8106d7720e69636e45fb7768b49135a2b671af7833e09e51047045a0e4a6110`.
Package: `build/chaotic-loading-next-package-20261015/MW3DS-Next-SD-Update.zip`,
SHA256 `5bfed31e0149d39b203f19dcd9201542cb7376b0f1197c444548951d47059e7c`.
This revision is ready on the PC and has not been copied to SD.
