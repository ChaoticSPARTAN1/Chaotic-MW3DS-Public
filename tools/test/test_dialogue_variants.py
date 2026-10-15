"""An optional ESP override must retain the earlier INFO for a later toggle."""

import sys
import struct
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from mwfiles import Record, load_db, select_dialogue  # noqa: E402
from prepare_plugins import encode_record, tag_record  # noqa: E402
from build_game import (build_dialogue, build_dialogue_variants, build_script_variants,
                        race_entry, object_entry, class_entry, birthsign_entry, faction_entry,
                        sound_entry, leveled_item_entry, leveled_creature_entry,
                        magic_effect_entry)  # noqa: E402


def dial(name):
    return Record("DIAL", 0, [("NAME", name.encode() + b"\0"), ("DATA", b"\0")])


def info(ident, text, source=""):
    data = bytearray(12)
    data[8:11] = b"\xff\xff\xff"  # no rank, gender or player-rank restriction
    record = Record("INFO", 0, [("INAM", ident.encode() + b"\0"), ("NAME", text.encode() + b"\0"),
                                ("DATA", bytes(data))])
    return tag_record(record, source)


def script(text, source=""):
    record = Record("SCPT", 0, [("SCHD", b"switch".ljust(32, b"\0") + bytes(20)),
                                ("SCTX", text.encode() + b"\0")])
    return tag_record(record, source)


def global_(value, source=""):
    record = Record("GLOB", 0, [("NAME", b"flag\0"), ("FNAM", b"s"),
                                ("FLTV", struct.pack("<f", value))])
    return tag_record(record, source)


def gmst(value, source=""):
    record = Record("GMST", 0, [("NAME", b"setting\0"), ("STRV", value.encode() + b"\0")])
    return tag_record(record, source)


def race(name, spell, source=""):
    record = Record("RACE", 0, [("NAME", b"test_race\0"), ("FNAM", name.encode() + b"\0"),
                                ("RADT", bytes(140)), ("NPCS", spell.encode() + b"\0")])
    return tag_record(record, source)


def item(name, value, source=""):
    record = Record("MISC", 0, [("NAME", b"test_item\0"), ("FNAM", name.encode() + b"\0"),
                                ("MCDT", struct.pack("<fi", 1.0, value))])
    return tag_record(record, source)


def catalog_record(tag, name, source=""):
    subs = [("NAME", f"test_{tag.lower()}".encode() + b"\0"),
            ("FNAM", name.encode() + b"\0")]
    if tag == "CLAS":
        subs.append(("CLDT", struct.pack("<15i", *range(15))))
    elif tag == "BSGN":
        subs.append(("NPCS", f"{name.lower()}_ability".encode() + b"\0"))
    return tag_record(Record(tag, 0, subs), source)


def sound(filename, source=""):
    record = Record("SOUN", 0, [("NAME", b"test_sound\0"),
                               ("FNAM", filename.encode() + b"\0"),
                               ("DATA", bytes((255, 20, 100)))])
    return tag_record(record, source)


def leveled_item(item, flags=0, none=0, source=""):
    record = Record("LEVI", 0, [("NAME", b"test_list\0"),
                               ("DATA", struct.pack("<i", flags)), ("NNAM", bytes((none,))),
                               ("INAM", item.encode() + b"\0"),
                               ("INTV", struct.pack("<H", 2))])
    return tag_record(record, source)


def leveled_creature(creature, flags=0, none=0, source=""):
    record = Record("LEVC", 0, [("NAME", b"test_creature_list\0"),
                               ("DATA", struct.pack("<i", flags)), ("NNAM", bytes((none,))),
                               ("CNAM", creature.encode() + b"\0"),
                               ("INTV", struct.pack("<H", 3))])
    return tag_record(record, source)


def magic_effect(flags=0, source=""):
    record = Record("MGEF", 0, [("INDX", struct.pack("<i", 76)),
                               ("MEDT", struct.pack("<ifi3i", 5, 5.0, flags, 213, 234, 249)),
                               ("CVFX", b"VFX_RestorationCast\0")])
    return tag_record(record, source)


class DialogueVariantTests(unittest.TestCase):
    def test_keeps_magic_effect_flags_from_earlier_version(self):
        records = [magic_effect(), magic_effect(0x600, "esp_restore")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        chain = db["magic_effect_variants"][76]
        self.assertEqual([source for source, _ in chain], ["", "esp_restore"])
        self.assertEqual([magic_effect_entry(76, record, db)["flags"] & 0x600
                          for _, record in chain], [0, 0x600])
        self.assertEqual(magic_effect_entry(76, chain[-1][1], db)["cvfx"],
                         "vfx_restorationcast")

    def test_keeps_leveled_creature_versions_and_members(self):
        records = [leveled_creature("core_rat"),
                   leveled_creature("first_rat", 1, 25, "esp_first"),
                   leveled_creature("second_rat", 0, 50, "esp_second")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        chain = db["leveled_creature_variants"]["test_creature_list"]
        self.assertEqual([(source, leveled_creature_entry(record)) for source, record in chain],
                         [("", {"all": 0, "none": 0, "e": [[3, "core_rat"]]}),
                          ("esp_first", {"all": 1, "none": 25, "e": [[3, "first_rat"]]}),
                          ("esp_second", {"all": 0, "none": 50, "e": [[3, "second_rat"]]})])

    def test_keeps_leveled_item_versions_and_members(self):
        records = [leveled_item("core_item"), leveled_item("first_item", 1, 25, "esp_first"),
                   leveled_item("second_item", 2, 50, "esp_second")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        chain = db["leveled_item_variants"]["test_list"]
        self.assertEqual([(source, leveled_item_entry(record)) for source, record in chain],
                         [("", {"all": 0, "each": 0, "none": 0, "e": [[2, "core_item"]]}),
                          ("esp_first", {"all": 1, "each": 0, "none": 25, "e": [[2, "first_item"]]}),
                          ("esp_second", {"all": 0, "each": 1, "none": 50, "e": [[2, "second_item"]]})])

    def test_keeps_sound_versions_and_their_source_files(self):
        records = [sound("core.wav"), sound("first.wav", "esp_first"),
                   sound("second.wav", "esp_second")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        chain = db["sound_variants"]["test_sound"]
        self.assertEqual([(source, sound_entry(record)["file"]) for source, record in chain],
                         [("", "core.wav"), ("esp_first", "first.wav"),
                          ("esp_second", "second.wav")])

    def test_keeps_core_and_both_esp_versions_of_an_overridden_info(self):
        records = [dial("topic"), info("line", "core"), dial("topic"),
                   info("line", "first", "esp_first"), info("added", "new", "esp_first"),
                   dial("topic"), info("line", "second", "esp_second")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        versions = db["dialogue_variants"][("topic", 0, "line")]
        self.assertEqual([(source, record.zstr("NAME")) for source, record in versions],
                         [("", "core"), ("esp_first", "first"), ("esp_second", "second")])
        self.assertEqual([(source, record.zstr("NAME")) for source, record
                          in db["dialogue_variants"][("topic", 0, "added")]],
                         [("esp_first", "new")])
        self.assertEqual(next(d for d in db["dialogue"] if d["name"] == "topic")["infos"][0].zstr("NAME"),
                         "second")
        expected = {
            frozenset(): ["core"],
            frozenset({"esp_first"}): ["first", "new"],
            frozenset({"esp_second"}): ["second"],
            frozenset({"esp_first", "esp_second"}): ["second", "new"],
        }
        for enabled, texts in expected.items():
            with self.subTest(enabled=enabled):
                chosen = select_dialogue(db, enabled)
                self.assertEqual([record.zstr("NAME") for record in chosen[0]["infos"]], texts)
        actors = [{"id": "speaker", "race": "", "class": "", "faction": "", "female": 0, "rank": 0}]
        compiled = build_dialogue(db, actors, {}, {}, [])
        variants = build_dialogue_variants(db, actors, {}, {}, [])
        line = next(row for row in variants if row["id"] == "line")
        self.assertEqual([item["info"]["text"] for item in line["versions"]],
                         ["core", "first", "second"])
        self.assertEqual(line["versions"][-1]["info"], compiled[0]["infos"][0])

    def test_keeps_and_compiles_script_versions(self):
        records = [script('Begin switch\nMessageBox "core"\nEnd'),
                   script('Begin switch\nMessageBox "first"\nEnd', "esp_first"),
                   script('Begin switch\nMessageBox "second"\nEnd', "esp_second")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        chain = db["script_variants"]["switch"]
        self.assertEqual([source for source, _ in chain], ["", "esp_first", "esp_second"])
        compiled = build_script_variants(db, {}, [])
        self.assertEqual([version["source"] for version in compiled[0]["versions"]],
                         ["", "esp_first", "esp_second"])
        self.assertTrue(all(version["script"] is not None for version in compiled[0]["versions"]))
        self.assertEqual(compiled[0]["versions"][-1]["script"]["name"], "switch")

    def test_keeps_global_and_setting_versions(self):
        records = [global_(1), gmst("core"), global_(2, "esp_first"), gmst("first", "esp_first"),
                   global_(3, "esp_second"), gmst("second", "esp_second")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        self.assertEqual(db["global_variants"]["flag"],
                         [("", ("s", 1.0)), ("esp_first", ("s", 2.0)), ("esp_second", ("s", 3.0))])
        self.assertEqual(db["gmst_variants"]["setting"],
                         [("", "core"), ("esp_first", "first"), ("esp_second", "second")])

    def test_keeps_race_versions_and_their_spells(self):
        records = [race("Core", "core_ability"), race("Modified", "mod_ability", "esp_first")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        chain = db["race_variants"]["test_race"]
        self.assertEqual([source for source, _ in chain], ["", "esp_first"])
        self.assertEqual([race_entry(record)["spells"] for _, record in chain],
                         [["core_ability"], ["mod_ability"]])

    def test_keeps_object_versions_and_their_values(self):
        records = [item("Core", 10), item("First", 20, "esp_first"),
                   item("Second", 30, "esp_second")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        chain = db["object_variants"]["test_item"]
        self.assertEqual([source for source, _ in chain], ["", "esp_first", "esp_second"])
        self.assertEqual([object_entry(record)["value"] for _, record in chain], [10, 20, 30])

    def test_keeps_class_birthsign_and_faction_versions(self):
        records = [catalog_record(tag, "Core") for tag in ("CLAS", "BSGN", "FACT")]
        records += [catalog_record(tag, "First", "esp_first") for tag in ("CLAS", "BSGN", "FACT")]
        records += [catalog_record(tag, "Second", "esp_second") for tag in ("CLAS", "BSGN", "FACT")]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.esm"
            path.write_bytes(b"".join(encode_record(record) for record in records))
            db = load_db(path)
        for section, tag, entry in (("class_variants", "CLAS", class_entry),
                                    ("birthsign_variants", "BSGN", birthsign_entry),
                                    ("faction_variants", "FACT", faction_entry)):
            chain = db[section][f"test_{tag.lower()}"]
            self.assertEqual([source for source, _ in chain], ["", "esp_first", "esp_second"])
            self.assertEqual([entry(record)["name"] for _, record in chain],
                             ["Core", "First", "Second"])


if __name__ == "__main__":
    unittest.main()
