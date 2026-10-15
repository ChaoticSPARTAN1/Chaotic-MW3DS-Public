# Source snapshot audit - 2026-10-15

Both repositories remain private. The Private repository is personal-use-only
and must never be made public. Public is private staging for possible review.

- Fresh source snapshot; original history and binary/media assets excluded.
- Gitleaks v8.30.1: zero findings on staged source, followed by history scan.
- Bandit: zero high-severity Python findings after marking five existing
  converter SHA1 cache hashes usedforsecurity=False; hash outputs unchanged.
- pip-audit: eight resolved dependencies, zero known vulnerabilities.
  The audited resolution is requirements-audit.lock.txt; installing the
  unpinned requirements.txt later can select a different resolution.
- GPLv3 LICENSE, cJSON MIT headers, LuaJIT copyright notice and technical
  Nintendo/Bethesda/OpenMW references retained.
- Source policy rejects game files, binaries, media, secrets/config directories
  and non-text/oversized files. Git hooks verify destination and private
  visibility, and require a full-history Gitleaks check before pushing.

Limits: these checks do not certify C/C++ memory safety, all Python severities,
third-party asset rights, or legal clearance for public distribution. No
commercial game/mod assets, ROMs, ISOs, installers or build artifacts are
included. Neutral banner generation replaces bundled banner media in the
default source-only build; this packaging adjustment still needs its own
full toolchain build verification before release. Existing runtime tests
remain scoped as documented under spec/findings.

RemotePilot: 52 unit tests and pointer/touch/chord checks pass. Full source
features are retained; only presentation and source packaging differ. The
source-hygiene CI template is opt-in, so initial uploads incur no Actions
runs and request no extra workflow permissions. Required licenses remain.
