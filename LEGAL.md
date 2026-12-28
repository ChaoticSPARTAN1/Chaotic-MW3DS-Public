# Game ownership, licenses and publication boundaries

Reviewed: 2026-10-28. This document records provenance and release requirements; it does not assert legal clearance.

## Owner's declaration

On 2026-10-28, the maintainer, **ChaoticSPARTAN1**, stated that the Morrowind game files used for local development and conversion are their own legally obtained backups. This is the maintainer's declaration, not an independent verification of a purchase, a legal opinion, or permission to redistribute the files.

Users must supply their own authorized installation of **The Elder Scrolls III: Morrowind**, including authorized Tribunal and Bloodmoon files when required. Retail files, personal backups, extracted textures/art/music, converted game data, save files and installers containing those materials remain outside this source repository. Keep personal game inputs and generated asset packs local.

## Applicable terms and official references

- [Xbox / Microsoft Game Content Usage Rules](https://www.xbox.com/en-US/developers/rules)
- [Microsoft: use of copyrighted content](https://www.microsoft.com/en-us/legal/intellectualproperty/copyright/permissions)
- [Microsoft Trademark and Brand Guidelines](https://www.microsoft.com/en-us/legal/intellectualproperty/trademarks)
- [Bethesda Terms of Service](https://bethesda.net/en/document/terms-of-service)
- [Morrowind GOTY manual distributed with the Steam edition](https://cdn.steamstatic.com/steam/apps/22320/manuals/mwgoty_pcmanual.pdf)
- [U.S. Copyright Office: software and backup-copy FAQ](https://www.copyright.gov/help/faq/faq-digital.html)

Read the EULA and any Construction Set/editor terms supplied with the particular licensed game edition as well as the applicable publisher terms. The Bethesda web page could not be retrieved during this review; it is linked for reference, not described as checked or approved. The manual link is a publisher-distributed reference, not a substitute for the user's applicable EULA.

The Xbox rules describe a conditional game-content license with limits concerning asset extraction, audio/music, trademarks and other uses. No determination is made here that those rules authorize this Morrowind engine/conversion project. Corporate ownership, a legal source backup and an attribution notice alone do not establish such permission. Do not state that this project was created under those rules or used with Microsoft permission unless that coverage has actually been established for the specific use.

The backup FAQ concerns limited archival-copy circumstances; it is not a blanket license to distribute a port, converted assets or game-content installers.

## Source and third-party rights

The source license remains [GNU GPL v3 or later](LICENSE), subject to the component notices in [NOTICE.md](NOTICE.md). Preserve upstream MW3DS provenance, cJSON's MIT notices, LuaJIT's notice, and all other required copyright/license notices. Original modifications do not transfer ownership of the underlying game, mod content or dependencies to the maintainer.

Mod-author permissions and documentation/image licenses are separate from ownership of Morrowind. Bundle only material whose exact license permits redistribution with the required notices; otherwise provide the original author's download link and let the user supply it locally. A private repository is not a substitute for those permissions. Each guidebook page, map, diagram and image also needs an applicable license/provenance review before distribution.

## Disclaimer of Non-Affiliation

Chaotic MW3DS is a fan-made creation. It is not officially developed, supported, or endorsed by Bethesda Softworks or ZeniMax Media, and is not affiliated with either company. Neither this project nor its maintainer is affiliated with, sponsored by, authorized by, endorsed by, or officially associated with Nintendo Co., Ltd., its subsidiaries, or its affiliates. It is also not endorsed by or affiliated with Microsoft or Xbox. Names are used to identify the game, compatibility and rights holders; no endorsement or trademark license is claimed.

## Before a future public release

1. Keep retail files, owner backups, generated content, saves, private mod bundles, device state, credentials and personal paths out of every published branch, tag, history, release asset and source archive.
2. Review code/dependency licenses, mod permissions, guidebook/image provenance and any proposed branding/media. Supply the required notices and any corresponding source required by software licenses.
3. Run the repository source/privacy checks and Gitleaks over the exact indexed source and full reachable history. Review generated release packages separately; a source scan does not inspect untracked game data or establish legal permission.
4. Confirm the owner's explicit approval for the specific repository's public release. The owner has authorized public source access for the repository named Public. The repository named Private is personal-use-only and must never be made public or shared with testers.

Passing automated checks establishes only their bounded technical results. It does not make every Morrowind-related file publishable or remove the need to resolve the applicable rights before release.
