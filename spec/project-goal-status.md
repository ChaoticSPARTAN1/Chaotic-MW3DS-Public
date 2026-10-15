# Project goal: evidence and remaining work

Updated 2026-10-15. The full goal remains active:

> Complete the MW3DS task list and selected-mod compatibility, restore the
> New 3DS-to-PC link, and deliver portable multi-game RemotePilot with
> Morrowind/Halo3DS presets, telemetry, logs, control, streaming, themes,
> documentation and local-only Git. No pushes are authorized.

The approximate 80% overall / 70% selected native-mod feature estimates given
in chat are engineering estimates, not measured checklist completion. There
is no established weighted denominator for all engine rules, quests, assets,
mod features and hardware gates. Passing assertion counts are evidence for
their cases; they are not percentages of game or mod compatibility.

## Goal requirements

| Requirement | Current evidence | Remaining work |
| --- | --- | --- |
| Requested UI, movement, sound, animation and loading changes | Implementations and focused checks under `spec/findings/`; E863 SD deployment verified in `build/wander-sd-deployment-20261015-225551/result.json` | Physical confirmation of loading layout, HOME music, compass, forearms/ready poses and settings |
| Full main quest | Prior-program ARM194 strict receipts; current E863 native193 strict; ARM194 interrupted after 158 checks | A fresh current-program full ARM gate remains; retain ordinary-play and hardware scope limits |
| Full Tribunal | E863 native369 and ARM369 strict; `build/npc-wander-west-tribunal369-cia-result.json`, 36 logged checkpoints | Regress subsequent engine changes; ordinary-balance and hardware checks |
| Continuous human Bloodmoon | 20 modules joined without per-quest reload/reseed/grants; 361 unchanged original assertions plus one final charge invariant | Strict native362 now passes; ARM replay remains from accepted actual Tribunal ending; other branches and hardware scope remain |
| Complete original MW3DS task list | Rules, findings and tests under `spec/` and `tools/test/` | Reconcile the older rule audit with current implementations; finish all remaining requirements instead of treating story passes as full completion |
| Selected ESP content | 17 selected plugins converted and cataloged; focused quest/item/service checks documented in `native-mod-parity.md` | Complete feature/quest/asset coverage and physical profiling; presence is not certification |
| Selected Lua-profile visible behavior | 13 descriptors cataloged; independent native replacements and individual gaps documented in `native-mod-parity.md` | Remaining tracking predicates/routes, unloaded-area navigation/search scope, artwork/material fidelity and hardware checks |
| Source-script compatibility | Optional host probe records missing APIs/scopes; not full compatibility | Generic Lua APIs remain unavailable. User priority is native equivalents and no new Lua work; do not represent these as source-script compatibility |
| VoV audio completeness | Native playback/settings checks; source inventory recorded | Source pack lacks 875 referenced sounds; full source audio and physical playback verification remain |
| Restore real Morrowind PC link | `RemotePilot/local/captures/physical-link-20261015-result.json`: connected, screens/logs, `getcell`, stream and audible sample | Repeat on current on-device build and verify physical input/touch actions |
| Multi-game RemotePilot | Separate local repository contains shared viewer, Example/Morrowind/Halo presets, receiver and adapter APIs | Physical Halo end-to-end certification and reliable reconnect/failure behavior |
| Telemetry, logs, control, streaming and themes | Implementations, tests and `RemotePilot/README.md` / `ADAPTER_API.md` | Hardware checks for both game presets, including frame timings and controls |
| Portable deliverable and documentation | `RemotePilot/README_PORTABLE.md`, launchers, bundle builder and manifest | Fresh-machine/device verification of the final bundle; update docs with final supported scope |
| Local Git integration | Separate MW3DS and RemotePilot repositories; changes committed locally | Continue recording tested changes and keep private data out of Git. No push authorized |

## Current deployment and candidates

- SD installer: `cias/MW3DS-Latest.cia`, title `000400000F3D5000`, version 2.
- Deployed CIA SHA256:
  `81b6f4e48d7e4da1c4e94a3990b04f5164421857a1e7879897111d9485d3e905`.
- E863 contains the requested centered **Chaotic MW3DS** loading heading,
  loading artwork/paper and earlier UI, encumbrance, audio and animation work.
- The later visible-but-blocked melee retreat correction is a PC candidate;
  see `findings/visible-blocked-combat-retreat.md`. It is not on that SD build.
- Preserve all owner saves/settings and keep only the newest Morrowind
  installer when a verified update is deployed. Unrelated games remain.

Physical waits do not block the independent engine and native-mod work.
No requirement above is complete solely because its code exists or its
assets appear in the catalog.
