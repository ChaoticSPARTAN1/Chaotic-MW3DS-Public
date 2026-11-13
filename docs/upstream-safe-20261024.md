# Selective upstream integration — 24 October 2026

Local candidate branch: `integration/upstream-safe-20261024`.
Base: `b709c95f3c718ef7277f9f589954b8f022952da0`.
Reviewed upstream: `f67f28648389750029242cedf7fe0a0e48614d9c`.
No remote branch, pull request, release or repository visibility change is part of this work.

## Adapted changes

| Upstream | Adaptation |
| --- | --- |
| `88ac98a` | Stop the physical hit when its on-strike enchantment has already killed the target; prevent a shield Block from replacing death. |
| `8a6a8df` | Separate cosmetic rain/ash/thunder randomness from gameplay random numbers, retaining the existing weather renderer. |
| `256a7e4` | Keep the maximum save order and update the just-written row in memory. Retain 64-bit ordering and chronological autosaves. |
| `f67f286` (partial) | Cache the live save list, update deletions, invalidate on pack changes and refresh on real menu entry. External copies are found on refresh. A persistent on-card index is deferred. |
| `5d93cb7` | Stop carried-item scripts on all existing inventory exit routes; retain locals, partial-stack behavior and reactivation on reacquisition. |
| `1b9b19d` (appearance cache only) | Skip repeated body-part resolution for unchanged equipment. Invalidate after data changes, runtime enchantment changes, save application and werewolf/sex/race changes. Retain low-memory texture retries and restored sleeves. |
| `ecf0c54` | Return an inventory-read book to its previous inventory selection, filter and scroll position. Clear touch capture on return. |
| `6b4162e` | Companions and summons forgive friendly spell hits; a spell cast by someone else does not provoke retaliation against the player. |

These are adaptations to our existing source layout, not a full upstream merge. The two save commits form one save-menu improvement area.

## Preserved behavior

- Default-on overencumbered crawl, its existing speed, and its Options toggle.
- Corprus strength/endurance growth above 100 and permanent gains after the authored cure.
- C-stick full-speed outer response, release behavior, camera I/O fixes and current control choices.
- Existing streaming arrival barrier, stream-job eviction pin, asset budgets and validated Unstuck.
- Small reticle/charge HUD, compact compass, touch inventory rail, casting choices, animations and restored forearms.
- GOTY/mod data selection and per-pack save paths.
- Complete bundled Mobile Guidebook, including small images, maps, quest item locations and editable command links.
- Main HOME title `000400000F3D5000`, exact icon, and existing `/3ds/mw3ds` storage.

## Deliberately deferred

The persistent save index requires file identity and corruption recovery before it can safely replace metadata reads after external save copies. This candidate refreshes metadata at menu entry and avoids the expensive repeated scan immediately after saving.

DSP-ADPCM conversion, VRAM/collision layout changes, stereo replay, broad AI/door/floor changes, precipitation/lighting rewrites and source-layout refactors remain separate experiments. Transparent sky trimming is deferred with the renderer experiment. Journal completion flags and date/order behavior already present in our engine are retained. The reverted upstream merchant-restock consumption change is not adopted.

Steam Deck save conversion is last, awaiting a copied save and its mod/master list. The upstream PC converter is for original `.ess`, not OpenMW `.omwsave`, and its master/reference limitations require validation for GOTY/mod saves. No owner save was opened or converted.

## Verification and rollback

Native and packaged ARM/CIA tests use fresh private fixtures with read-only game data. See the local machine-readable integration receipt for exact case names, assertion counts, binary hashes and log paths. Native tests exercise MWScript; ARM tests additionally use the real ARM LuaJIT and packaged RomFS. Emulator timing is not an on-device performance benchmark.

Source rollback: `rollback/main-guidebook-v5-20261024` at the base revision. Exact pre-integration v5 CIA, manifest and hashes are preserved separately, alongside the earlier main v4 installer. No live saves, settings, SD files or installed title are changed by these tests.

The updater rejects version downgrades. For a later rollback, preserve live saves and rebuild the rollback source with a title version greater than the version currently installed; do not reset this checkout or automatically restore old saves. The save JSON schema is unchanged by this integration.

The candidate is for later hardware testing. Physical installation, performance feel, stereo weather, real SD latency and the actual Steam Deck save remain untested until the owner is available.
