# Chaotic MW3DS Converter

Run `Chaotic-MW3DS-Converter.cmd` from the checkout. Requires Python with Tk;
install `requirements.txt` into your local virtual environment for
game conversion. Pillow improves the optional artwork preview.

Choose your own Morrowind GOTY installation, optional unpacked mods, a trusted
main-build CIA, and a **new output folder outside Git**. The converter uses our
existing GOTY pipeline (Morrowind, Tribunal and Bloodmoon), resolves plugin
masters, and creates `3ds/mw3ds/data` plus `cias/MW3DS-Latest.cia`. Enter optional
plugin filenames separated by semicolons, in load order. Lua compatibility must
be reviewed separately; this frontend does not enable Lua sources automatically.

The engine CIA is built separately using the project's build tools. The GUI
checks its readable code and artwork checksums and copies it unchanged. It does
not compile the engine, sign binaries, fetch releases, or replace embedded art.
The artwork picker is a local reference preview; the HOME icon preview is decoded
from the selected CIA. That CIA determines the installed icon, banner and audio.
Structural validation is not a trust or
signature guarantee.

Settings, manifests, staging files and logs live in the operating system's local
application-data folder under `Chaotic MW3DS Converter`, outside source control.
Displayed converter logs replace selected input paths with labels. The underlying
conversion manifest and diagnostic log remain private local files.

Use `python tools/converter/app.py --preview` for a screenshot with generic folder
placeholders. No conversion runs and no settings are saved in preview mode.
Optional local artwork can be supplied with `--artwork`, or placed at the ignored
`.tools/converter-local/banner.png`. No art, game data, installers, settings,
personal paths or secrets belong in a source release.

The source-only repositories enforce this through their pre-commit/pre-push
policy checks. Run the checks before every upload. Never bypass a failed check;
remove private material from both the proposed tree and history first.
