# Chaotic MW3DS Converter

**Prototype / work in progress.** Successful conversion does not guarantee that
every mod script, quest, asset or engine feature works on the device. The GUI
copies an existing trusted CIA; it does not build engine support for new mods.

Run `Chaotic-MW3DS-Converter.cmd` from the checkout. Requires Python with Tk;
install `requirements.txt` into your local virtual environment for
game conversion. Pillow improves the optional artwork preview.

Choose your own Morrowind GOTY installation, optional unpacked mods, a trusted
main-build CIA, and a **new output folder outside Git**. The converter uses our
existing GOTY pipeline (Morrowind, Tribunal and Bloodmoon), resolves plugin
masters, and creates `3ds/mw3ds/data` plus `cias/MW3DS-Latest.cia`. Enter optional
plugin filenames separated by semicolons, in load order. Lua compatibility must
be reviewed separately; this frontend does not enable Lua sources automatically.

## Default mod catalog and preset

**Default mod catalog & compatibility limits** is available from the setup page,
including in preview mode. The source-only `default_mods.json` lists the reviewed
development profile: 17 enabled plugins, 13 Lua-related integrations and two
disabled entries. It contains portable filenames and descriptions, not mod files
or private installation paths. Each row shows transfer status, whether its source
was supplied, and whether it was enabled in the reference profile. Selecting a row
shows targeted coverage and remaining limits. There is no blanket "fully supported"
or "clean transfer" certification.

By default, choosing a mods folder selects only the reference ESP/ESM files found
uniquely in that folder. **Use available defaults** reapplies this preset in its
listed order; the GOTY converter resolves masters. Missing files, duplicate copies,
disabled reference entries, unknown mods and Lua descriptors are not automatically
selected. The checkbox can disable this behavior before choosing a folder. Manual
plugin choices remain editable. Unknown discovered mods are labeled unreviewed.

Converted baseline data and custom native implementations are labeled separately.
Native features require a matching engine and sometimes separately prepared
catalogs, sounds or icons. The GUI does not stage these Lua-specific resources or
enable original OpenMW Lua callbacks. Existing installed mods are not automatically
carried forward; supply their source files and review the selected list.

The **Compatibility & limitations** tab explains missing dependency errors,
partial scripting/API support, unknown runtime failures, new output folders,
save-copy testing and the unchanged CIA packaging behavior. This is a reference
catalog, not a comprehensive automatic mod compatibility scanner.

## Packaging and privacy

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
