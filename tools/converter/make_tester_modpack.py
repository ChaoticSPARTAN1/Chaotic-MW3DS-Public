"""Build only the reviewed, permitted subset; never export a personal mod folder wholesale."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import zipfile

from build_job import validate_destination
from catalog_model import load_catalog

# Explicit scopes from the authors' packages. Never glob the combined Data Files root.
RULES = [
    ("Balmora Storage Home", "a1x mg94", 45566, ["a1x_BalmoraStorageHome.ESP"]),
    ("Weapons UnCut and Chillrend addon", "Yeest McFouster", 56979,
     ["Weapons UnCut.ESP", "Chillrend.ESP", "Icons/cweap", "Icons/crend", "Meshes/crend"]),
    ("Impact Effects", "taitechnic; Impact Sounds assets by Archimag; water texture from OAAB_Data", 55508,
     ["Impact Effects.omwscripts", "scripts/ImpactEffects", "Sound/Fx/impact", "Meshes/e/impact",
      "Textures/e/spark_orange.dds", "Textures/e/spark_yellow.dds", "Textures/e/waterfall_mist_01.dds"]),
    ("OpenMW Lua helper utility", "taitechnic", 54629,
     ["OpenMW_luahelper.esp", "OpenMW_luahelper_dialog.esp", "OpenMW_luahelper.omwscripts", "scripts/OpenMW_luahelper"]),
]


def collect(source):
    files = {}
    for title, author, ident, scopes in RULES:
        for scope in scopes:
            path = source / scope
            if not path.exists():
                raise ValueError(f"Missing reviewed source scope: {scope}")
            candidates = [path] if path.is_file() else list(path.rglob("*"))
            for item in candidates:
                if item.is_symlink() or any((source / parent).is_symlink() for parent in item.relative_to(source).parents if parent != Path('.')):
                    raise ValueError("Symlinks are not permitted in a tester pack")
                if item.is_file():
                    relative = item.relative_to(source).as_posix()
                    if item.suffix.casefold() not in {".esp", ".omwscripts", ".lua", ".wav", ".nif", ".dds", ".tga", ".png"}:
                        raise ValueError("Unexpected file type in reviewed scope")
                    files[relative] = item
    return files


def build(source, output, storage_readme=None):
    output = validate_destination(output)
    files = collect(source.resolve())
    output.mkdir(parents=True)
    (output / "INCOMPLETE.txt").write_text("Tester pack is unfinished.\n", encoding="utf-8")
    data = output / "bundled-mods/Data Files"
    checksums = {}
    for relative, source_file in sorted(files.items()):
        target = data / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source_file, target)
        with target.open("rb") as handle:
            checksums[relative] = hashlib.file_digest(handle, "sha256").hexdigest()
    if storage_readme:
        shutil.copyfile(storage_readme, output / "Storage-Home-original-readme.txt")
    (data / "native-ports.json").write_text(json.dumps({"version": 1, "ports": ["impact-effects"]}) + "\n", encoding="utf-8")
    credits = ["Chaotic MW3DS permitted tester modpack — PROTOTYPE / WIP", "",
               "Free, noncommercial testing only. Preserve these credits and source links.",
               "No commercial GOTY masters, archives, original game audio/music, saves or pairing configs are included.", ""]
    for title, author, ident, scopes in RULES:
        credits += [title + " — " + author, f"https://www.nexusmods.com/morrowind/mods/{ident}",
                    "Published permissions allow reuploads/modification/conversion with credit. Do not sell these assets.", ""]
    (output / "CREDITS-AND-PERMISSIONS.txt").write_text("\n".join(credits), encoding="utf-8")
    rows = load_catalog()
    (output / "MOD-DOWNLOAD-LINKS.json").write_text(json.dumps(rows, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    (output / "bundle-manifest.json").write_text(json.dumps({"prototype": True, "personalBundle": False,
        "scope": "Reviewed subset only; not the complete private development profile", "files": checksums}, indent=2) + "\n", encoding="utf-8")
    (output / "README.txt").write_text(
        "PROTOTYPE / WORK IN PROGRESS\n\n"
        "Extract this folder beside Chaotic-MW3DS-Converter.cmd. The converter finds bundled-mods/Data Files.\n"
        "Supply your own GOTY installation and trusted matching main CIA. Choose a NEW output folder.\n"
        "Available default plugins are selected. Native Impact Effects assets are prepared without enabling OpenMW Lua.\n"
        "This subset contains Storage Home, Weapons UnCut + its Chillrend addon, Impact Effects and Lua helper sources.\n"
        "Original OpenMW Lua scripts are reference sources; full Lua compatibility is not provided.\n"
        "Other default mods require separate downloads. Open the converter's catalog for Mod page / Get files / Permissions.\n"
        "This is not the full private profile. Test a new character or a separate save copy.\n"
        "Do not replace missing mods in an existing character's setup without reviewing that save's dependencies.\n",
        encoding="utf-8")
    (output / "INCOMPLETE.txt").unlink()
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-data", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--storage-readme", type=Path)
    args = parser.parse_args()
    folder = build(args.source_data, args.out, args.storage_readme)
    archive = folder.with_suffix(".zip")
    if archive.exists():
        raise ValueError("Archive already exists")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as handle:
        for path in sorted(folder.rglob("*")):
            if path.is_file():
                handle.write(path, path.relative_to(folder).as_posix())
    print("Permitted tester modpack prepared:", archive.name)
