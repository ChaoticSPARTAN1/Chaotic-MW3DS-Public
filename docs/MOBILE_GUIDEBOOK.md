# Mobile Guidebook — implementation and verification notes

## Current delivery: update the installed main dev title

The user requested RemotePilot 3DS Homebrew Companion deployment directly to
their installed main Morrowind dev build. The target is **MW3DS**, title
`000400000F3D5000`, version **5** after the known version 4. The original HOME
icon is reused byte-for-byte. App state, saves, settings and selected packs
retain `sdmc:/3ds/mw3ds`. The complete audited Guidebook is bundled read-only
at `romfs:/guidebook`, so the existing verified-CIA updater can transfer the
app and all documentation in one operation. The regular user-owned game data
still comes from the existing SD installation and is not embedded.

The user is away and not ready for hardware testing. No console install,
network transfer, pairing change or SD deployment has occurred. The next
hardware session should verify the installed main version before deployment,
retain a backup of the existing saves/settings, and use the companion's exact
title/hash approval and post-install version check.

Build command:

```powershell
python tools/build/build-guidebook-preview.py --target main --embed-guidebook --title-version 5 --main-icon C:/path/to/existing-main-icon --artwork-root C:/path/to/owner/MW3DS --luajit C:/path/to/ARM/LuaJIT/src
```

Output: `build/MW3DS-Latest-Guidebook.cia`; identity/content receipt:
`build/guidebook-main-package.json`. The source checkout and original known-good
installers remain separate from this new update candidate.

The actual main v5 CIA passed ARM `guidebook-quest-locations` (11 assertions,
`20261024-091548-885494`) and `guidebook-picture-memory` (15 assertions,
`20261024-091606-921844`) with no external Guidebook supplied. Both loaded the
bundled RomFS, saved/exited, initialized DSP and had zero assertion, emulator,
monitor or I/O failures. The updater's own CIA parser independently confirmed
title `000400000f3d5000`, raw TMD version 5 and size **276,861,888 bytes**
(264.04 MiB), within its 512 MiB limit. Main CIA SHA-256:
`4fb36c53411aac76940da86c0b71cc9a04c40fc384e013ce146cc95e8a05879e`.
See ignored `build/Morrowind-Guidebook-Updater-Ready.json` and
`build/guidebook-main-release-receipt.json` for exact inputs and evidence.

### Superseded separate preview

The earlier separate Guidebook v4 used `000400000F3D5200`, colliding with the
new RemotePilot companion. It was never deployed, and its CIA/ZIP are now
archived under ignored `build/superseded-guidebook-5200` with a do-not-install
notice. Optional future separate Guidebook builds now reserve `000400000F3D5300`.
The companion keeps `000400000F3D5200`. Do not install the old v4 artifact.

## Requested feature

An offline, touch-friendly UESP guide for vanilla Morrowind, Tribunal, Bloodmoon,
official plugins and scripting documentation, opened through the pause menu's
**Mobile Guidebook** entry. Full article detail, images, linked navigation,
Back/Forward/Home, title search, bookmarks and editable console-command actions.

This is a native reader hook plus an optional external data pack. It does not
load a desktop browser or execute HTML/JavaScript. The existing Lua UI API is
not a general-purpose browser widget, so a data-only Lua mod cannot supply the
requested reader without this small native integration.

## Work isolation

- Branch: `feature/mobile-guidebook-20261023`, starting at tested integration
  `ec4f93b1c6c7c25f5762665e648d6a0186383a3c`.
- Working tree: `work/mw3ds-mobile-guidebook-20261023` under the original task.
- Original MW3DS checkout, regular Latest installer and existing Test installer
  are untouched. No GitHub push or PR is authorized by this feature request.
- Downloaded UESP text/images, caches, binaries and personal test data belong
  only in ignored `build/` folders, never in source exports.

## Source and reuse terms

The public MediaWiki API reports **CC BY-SA 2.5** for UESP article text.
The Copyright and Ownership page explicitly requests original-article and
author-history links. The converter adds these with the exact source revision
and adaptation notice to every article fragment. Image rights are separate;
each image keeps its source file page and available author/license metadata.
This personal offline pack is not a declaration that all images can be publicly
redistributed. Preserve the upstream text attribution and licenses.

Sources:

- <https://en.uesp.net/wiki/UESPWiki:Copyright_and_Ownership>
- <https://en.uesp.net/w/api.php?action=query&meta=siteinfo&siprop=rightsinfo&format=json>
- <https://creativecommons.org/licenses/by-sa/2.5/>

## Content pipeline

1. `tools/guidebook/acquire.py`: inventory namespaces 110, 112, 114 and 122,
   then cache expanded HTML and revision metadata. Serial requests, maxlag,
   pacing, backoff, atomic cache files, no access-control bypass.
2. `resolve_redirects.py`: batch-resolve item/topic aliases and section anchors.
   Initial inventory: **11,826 names**, including **6,462 redirects**. Twenty-seven
   shared canonical dependencies were discovered outside those namespaces. One
   mod-project redirect has a deleted target on UESP: its actual redirect text
   and a source notice are preserved rather than inventing a missing article.
3. `build_pack.py`: strip edit controls, reflow paragraphs/tables/lists/code,
   retain hyperlink byte ranges, headings, source credit and image references.
   Fragments have a hard native-reader size budget. Tables become readable rows
   rather than wide desktop tables. Alias destinations share canonical files.
4. `acquire_images.py`: source image metadata, local resizing/SVG rasterization,
   compact textures: ordinary pictures at most 256 pixels on the long edge
   (ETC1), maps/diagrams at most 512 pixels (RGB565 for label detail). One
   retained reader texture at a time. Both use high-quality encoding and LZ11.
5. `audit_pack.py`: check UTF-8 hyperlink ranges, fragment limits, aliases,
   article destinations, original HTML section IDs, image bounds and rights.
   The manifest reports article and image coverage separately; incomplete media
   can never produce a complete-pack flag.

Pack location: `build/mobile-guidebook-pack/guidebook/`.
Cache: `build/guidebook-cache/` and `build/guidebook-image-cache/`.
Native reader prefers a bundled `romfs:/guidebook` snapshot, then checks
`<dataDir>/guidebook`, then falls back to
`sdmc:/3ds/mw3ds/guidebook`. Bookmarks/font size are stored next to the active
app's own autosave, separately from game saves and shared article data.

Install Python dependencies locally if needed:

```powershell
python -m pip install --target .tools/guidebook-deps -r tools/guidebook/requirements.txt
```

The initial inventory should be captured before resolving aliases. Existing
cache files are revision-pinned snapshots, not automatically refreshed pages.
Use a new cache directory for a genuinely new documentation snapshot until a
revision-delta refresh command is implemented.

For a fresh snapshot, run in this order:

```powershell
python tools/guidebook/acquire.py --inventory-only
python tools/guidebook/resolve_redirects.py
python tools/guidebook/acquire.py
python tools/guidebook/build_pack.py
# When the image host denies requests, supply an authorized archive instead.
python tools/guidebook/acquire_images.py --archive C:/path/to/authorized-images.zip
python tools/guidebook/audit_pack.py
```

The archive importer accepts original image basenames or the generated
`<image-key>.image` names, in a directory or ZIP. It never extracts ZIP paths.
The observed denial is persisted so future runs keep image downloads disabled.

## Native implementation

- `include/guidebook.h`, `source/guidebook.cpp`: bounded document loader,
  alias/anchor lookup, browsing history, search, bookmarks and command preview.
- `source/screens_guidebook.cpp`: touch reading pane, scroll rail, toolbar,
  section index, reading-size controls, command editor/results and top-screen
  image viewer with zoom/pan.
- `Session` screen/text enums and keyboard routes integrate the pause option.
- `uiTransientArt` is independent of game artwork and retains at most one image;
  it is included in the existing UI texture-memory accounting and freed on exit.
- `UiLinkWord::offset` permits heading jumps while preserving text byte offsets.
- Commands are editable data until the player explicitly presses **Run**.
  MWScript execution uses the existing console and temporarily leaves any Lua
  console context without changing the user's saved console mode. Unsupported
  commands report the engine's real result; documentation coverage does not
  mean the engine implements every documented script function.
- Quest tables with an Index/Journal Entry header add prefilled `Journal`
  actions with the real quest ID and stage. For example, Master Index stage 50
  opens `Journal "MS_Master_Index" 50` for review; viewing never executes it.
- Home links to a compact quest-item location hub, all ten Propylon Indices,
  their full map/directions, the Master Index quest and DLC quest-item guides.
- Menu layout keeps Save and quit in its bottom slot (touch y≈212), preserving
  the existing automated exit behavior. START returns from the reader to pause.
- The opaque reader skips world rendering and adaptive-view measurements. The
  previous implementation warmed world geometry behind it, confusing memory
  checks and wasting CPU/GPU time. Normal rendering resumes on returning to pause.
- System text is used when available, with the existing game font as fallback.
  Script indentation and long identifiers remain readable; font mode is scoped
  to the reader and restored afterward.

## Direct image download issue and browser recovery

On October 23, UESP's image host returned HTTP 403 with a Cloudflare challenge
for a source image request. Automated image downloads were stopped. Do not
change identity, borrow cookies, use challenge solvers or alternate endpoints
to evade that response. Existing successfully downloaded images remain cached.

Evidence: `build/guidebook-image-access-block.json`. This was too broad a reason
to treat browser access as unavailable. The user suggested screen captures;
ordinary in-app browsing then successfully displayed a previously missing image,
`File:MW-book-ABCs for Barbarians A.jpg`. The browser's pageAssets export saved
the original 128×256 JPEG without solving a challenge, changing identity or
using cookies outside the browser. It is now encoded and included in the pack.

`import_browser_assets.py <pageAssets-manifest.json>` imports matching observed
browser image exports using the existing texture encoder, retains image source
credits, prefers originals over thumbnail duplicates, ignores unrelated assets,
and preserves existing textures. Explicit supplied exports supersede stale raw
cache files; this recovered a damaged prior Addamasartus cache entry without
relaxing image decoding checks. It does not request files from the image host.
Screenshots of normally displayed images remain another fallback where export
is unavailable. Neither one successful browser recovery nor a screenshot proves
that every remaining image is accessible. An authorized archive is now optional
rather than the only recovery path. Keep the full-image requirement and honest
coverage counts; no reduced-media SD deployment has been approved.

## Content audit

- All **11,853 names** are available: 11,826 namespace entries plus 27 shared
  dependencies. This is a deliberately broad superset of the vanilla guides;
  modding references do not imply support for MWSE, other games or total conversions.
- **5,392 canonical records** and **6,461 working aliases**. The canonical count
  includes the source's broken mod-project redirect, preserved as documented above.
- **8,121 command actions**; no command executes merely by following a link.
- No missing article destinations or converter-omitted section IDs.
- **312 source section links** point to IDs absent from the original UESP HTML.
  They open the appropriate complete article with an explicit missing-section
  notice. They are separately listed in the coverage audit, not hidden as passes.
- **8,159 of 8,159 images are present**, including all **617 maps/diagrams**.
  All use `compact-3ds-v1`. Encoded textures total **211,592,179 bytes**
  (201.79 MiB). No image conversion errors or missing image references remain.
  No public redistribution clearance is inferred from this personal snapshot
  or the article-text license.
- The strict `complete` flag retains upstream broken-section warnings. The
  separate `readyWithSourceFallbacks` flag requires all text and images, all
  internal article destinations and zero converter-omitted headings. It accepts
  only source-section failures for which the reader shows an explicit fallback.

## Verification

Native successful fixtures under `work/it-runs/` at the task root:

| Case | Assertions | Fixture |
| --- | ---: | --- |
| Reader, touch search/bookmarks, read-only console, return to pause | 15 | `20261024-070948-tafesf4r` |
| Editable AddItem fields, no execution during preview, Lua mode restored | 12 | `20261024-070949-g5n9dfhv` |
| Compact 256-pixel ETC1 photo, zoom, intact UI, release, original 128 KiB memory gate | 15 | `20261024-065925-f4usnoqw` |
| Pause entry, quest-item hub, Propylon page/map, zoom and release | 11 | `20261024-070007-845odc9y` |
| Text-only memory control | 13 | `20261023-223325-j8g9gqvq` |
| Existing sustained-circle indoor/outdoor camera and streaming regression | 12 | `20261023-223322-hrpemmau` |

All listed fixtures ended with zero failed assertions, monitor failures, script
errors or load/save errors. The camera case exercises streaming boundaries; it
does not establish physical-device frame timing or prove every possible stream path.

Standalone `test_guidebook.cpp` additionally passes actual item aliases (Iron
Sparksword and Haakon's Lucky Break), legacy escaped headings, section index,
source-section fallback, image credits, history, bookmark/font restoration,
bounded history, command preview and target reset. The October 24 standalone
run also verifies prefilled Master Index stage 50 from the generated real page.

The packaged ARM title v2 passed reader touch (15 assertions) and command fields
(12 assertions), using DSP initialization, actual captured frames, save/quit and
an unchanged primary-app sentinel. Fixtures: `work/ie-runs/20261023-223237-987714`
and `20261023-223332-486531`. Both recorded CIA SHA-256
`3e3d0d6890b159d2f55c5b2945b8dd6c32e677a0f5885daacb71a18798f5ac1f`.
Final v3 includes the independent command-target reset. It passed media/memory
(13 assertions) and command fields (12 assertions), with save/quit, DSP,
unchanged primary-app sentinels, and zero emulator/monitor/I/O failures.
Fixtures: `work/ie-runs/20261023-223612-319774` and
`20261023-223719-088416`. Both record final CIA SHA-256
`73d04a47cd1de3020376182082c29539f53235478a8297e56f0fc64e17805c92`.
The native final field/reader/image checks and standalone target-reset check pass
as listed above. Per-version evidence remains explicit in the local release receipt.

The current ARM v4 adds the quest-item location hub. Its actual packaged title
passed `guidebook-quest-locations` (11 assertions, `20261024-070008-684959`)
and `guidebook-picture-memory` (15 assertions, `20261024-070247-102730`).
Both had DSP, saved/exited, preserved the primary-app sentinel and reported no
emulator, monitor or I/O failures. CIA SHA-256:
`43862a7355a238f39e954e3759a235ecdeb553eb008814166fbe463f34882c22`.

Home, article, bookmark, command preview and decoded image captures were visually
inspected. Emulator fonts may fall back to the game's font; physical 3DS reading
comfort and actual system-font rendering remain untested. A fixture tap that
landed at a label's edge was moved inside the label; the real touch action remains.

The original checkout's **129 protected baseline files still match** their
recorded SHA-256 hashes. No game saves, SD files, working Latest/Test installers,
GitHub branches or public repositories were changed by this feature task.

## Separate private test installer

Build command, with local owner resources supplied read-only:

```powershell
python tools/build/build-guidebook-preview.py --artwork-root C:/path/to/owner/MW3DS --luajit C:/path/to/ARM/LuaJIT/src
```

- Installer: `build/Chaotic-MW3DS-Guidebook-Preview.cia`.
- HOME name: **Chaotic MW3DS Guide**; current separate-preview title ID `000400000F3D5300`.
- App state: `sdmc:/3ds/chaotic-mw3ds-guidebook` (separate from Latest and Test).
- Read-only existing game data: `sdmc:/3ds/mw3ds/data`.
- Guidebook pack destination, once an approved test pack is ready:
  `sdmc:/3ds/mw3ds/guidebook`.
- Source fingerprints, version, banner audio checks and CIA SHA-256:
  `build/guidebook-package.json`. Version increases when source fingerprints change.
- The installer embeds neither game data nor the UESP pack. The owner's existing
  local HOME artwork/audio is used for this private installer only.
- No physical installation or SD copy has been performed. The complete image
  pack passes its audit. The expected 3DS card was not mounted at the last check;
  the separately labeled SD2SNES card is not a deployment target.
- `package_preview.py` refuses incomplete runtime coverage or stale CIA source
  fingerprints. Its ZIP excludes game data/saves/caches, includes credits and
  checksums, then verifies ZIP CRCs and every packaged file hash.
- Build a transfer archive after the full audit passes:
  `python tools/guidebook/package_preview.py`. Output:
  `build/Chaotic-MW3DS-Guidebook-Preview.zip`.

## Second user task, already delegated

The user explicitly requested a new pinned thread for their own downloader,
HOME Menu navigation companion and a **3DS Homebrew** RemotePilot API/UI section.
Created and pinned **RemotePilot 3DS Homebrew Companion**, thread
`01a16b98-a7eb-7b83-b19b-7648479ff82e`.

That task received the previous timestamped handoff, complete 3dsDL v0.8.1
reference source, updater scripts/receipts, install/launch module locations,
existing title IDs and privacy rules. It was told to preserve current dirty
RemotePilot work and not edit Morrowind source. The user explicitly authorized
passing that information. Keep this task focused on Mobile Guidebook.

## Upstream engine review held for approval

The separately authorized October 24 review evaluated upstream `f67f286`
(73 commits since the previous reviewed revision). No engine integration was
performed. The report recommends a dead-target guard and separate weather RNG
first, with save-list caching, appearance caching and carried-script cleanup
requiring adapted changes. Preserve the tested streaming/ref-pin and C-stick
behavior; defer wholesale audio/VRAM/render/AI refactors. Local HTML report:
`outputs/upstream-review-20261024/review.html` at the task root.
