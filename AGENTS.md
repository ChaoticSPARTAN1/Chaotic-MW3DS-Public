# Repository instructions



**PRIVATE STAGING REPOSITORY — NOT A PUBLIC RELEASE.**



Keep this repository private until the owner separately authorizes public

visibility after source, dependency, security, license and asset review.

The word Public in the name describes its possible future purpose.



Read REPOSITORY_POLICY.json before GitHub operations. Preserve Nintendo,

Bethesda, OpenMW and all other technical references, authorship and license

notices. Never commit game/mod assets, source archives, generated data, device

configs, credentials, save files, installers or build outputs. Run

`python tools/repository/check_source.py` before committing or pushing.

Use only this repository's configured origin; never push to upstream.

Install hooks using `git config core.hooksPath .githooks`.


The complete source-only web tool is in web-tool/. Keep its local/, dist/,
private network settings, tokens, captures and generated assets out of Git.
Do not publish the prepared project page while this repository is private.
