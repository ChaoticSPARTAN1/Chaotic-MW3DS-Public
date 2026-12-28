# Security and source-release policy

Do not post credentials, save files, private paths, network pairing configs,
game data or exploit details in public issues. Report vulnerabilities privately
to the repository owner through GitHub's available private reporting controls.
Never attach ROMs, ISOs, game/mod archives, converted content or installers.

Before any public release: review changes and license provenance, audit resolved
dependencies, scan the complete Git history for secrets, inspect all assets,
verify source-only packaging and rerun applicable tests. Automated scans are
limited evidence, not a security certification or legal clearance.

No compiled releases, packages or game-data artifacts are automatically uploaded.
Visibility and owner policy are in VISIBILITY_POLICY.md and REPOSITORY_POLICY.json.

## Converter privacy and upload gates

Chaotic MW3DS Converter keeps folder choices, manifests, staging files and logs
in OS local application storage outside Git. Artwork previews and engine CIAs
are local inputs. The installation output contains owned assets and must never
be uploaded. Preview mode uses generic folder placeholders for screenshots.

Pre-commit scans staged bytes, including forced additions, for forbidden assets,
private state, personal home paths, network share paths and recognizable secrets.
Pre-push additionally audits reachable historical blob contents, runs Gitleaks,
and verifies the authorized origin, configured visibility and owner policy. Run
`python tools/repository/check_source.py --history` for the offline source/path
audit. Scanners are a gate, not a guarantee: review release contents and do not
bypass failed hooks. A leak in history must be resolved before uploading.
