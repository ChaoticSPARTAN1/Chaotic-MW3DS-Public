"""Exercise streamed record override selection in the native loader."""

import json
import os
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def info(info_id, text):
    return {"id": info_id, "text": text}


def script(name):
    return {"name": name, "locals": [], "body": []}


def race(name, spells):
    return {"id": "test_race", "name": name, "attributes": [[40, 40]] * 8,
            "skill_bonus": [], "spells": spells}


def item(name, value, item_id="item"):
    return {"id": item_id, "type": "MISC", "name": name, "value": value}


def spell(name, cost, spell_id="spell"):
    return {"id": spell_id, "name": name, "type": 0, "cost": cost, "effects": []}


def class_(name, major=1, ident="test_class"):
    return {"id": ident, "name": name, "attributes": [0, 1], "major": [major] * 5,
            "minor": [2] * 5, "specialization": 0, "playable": 1}


def birthsign(name, spells, ident="test_sign"):
    return {"id": ident, "name": name, "spells": spells}


def faction(name, ranks):
    return {"name": name, "ranks": ranks}


def run_case(path, disabled):
    env = os.environ.copy()
    env["MW3DS_DIALOGUE_FIXTURE"] = path.as_posix()
    env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
    result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr + result.stdout
    infos = [(parts[1], parts[3], parts[4]) for line in result.stdout.splitlines()
             if (parts := line.split("\t"))[0] == "INFO"]
    scripts = sorted((parts[1], parts[2]) for line in result.stdout.splitlines()
                     if (parts := line.split("\t"))[0] == "SCRIPT")
    globals_ = sorted((parts[1], parts[2], parts[3]) for line in result.stdout.splitlines()
                      if (parts := line.split("\t"))[0] == "GLOBAL")
    gmst = sorted((parts[1], parts[2]) for line in result.stdout.splitlines()
                  if (parts := line.split("\t"))[0] == "GMST")
    races = sorted((parts[1], parts[2], parts[3]) for line in result.stdout.splitlines()
                   if (parts := line.split("\t"))[0] == "RACE")
    objects = sorted((parts[1], parts[2], parts[3]) for line in result.stdout.splitlines()
                     if (parts := line.split("\t"))[0] == "OBJECT")
    spells = sorted((parts[1], parts[2], parts[3]) for line in result.stdout.splitlines()
                    if (parts := line.split("\t"))[0] == "SPELL")
    return infos, scripts, globals_, gmst, races, objects, spells


def main():
    subprocess.run(["python", "tools/test/native/build.py"], cwd=ROOT, check=True)
    with tempfile.TemporaryDirectory(prefix="mw3ds-dialogue-") as tmp:
        data = Path(tmp)
        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "scripts": {"switch": script("B"), "extra": script("B extra")},
            "globals": {"flag": {"type": "s", "value": 3}, "added": {"type": "f", "value": 9}},
            "gmst": {"setting": "B", "numeric": 30, "extra": "B extra"},
            "races": [race("B", ["attack_bonus"]),
                      {**race("B extra", []), "id": "added_race"}],
            "objects": {"item": item("B", 30), "added_item": item("B extra", 9, "added_item")},
            "spells": {"spell": spell("B", 30), "added_spell": spell("B extra", 9, "added_spell")},
            "dialogue": [{"name": "Test", "type": 0,
                          "infos": [info("base", "base"), info("over", "B"), info("extra", "B extra")]}],
        }), encoding="utf-8")
        (data / "game_dialogue_variants_0.json").write_text(json.dumps({"dialogue_variants": [
            {"topic": "test", "type": 0, "id": "over", "versions": [
                {"source": "", "info": info("over", "original"), "prev": "base", "next": ""},
                {"source": "a", "info": info("over", "A"), "prev": "", "next": "base"},
                {"source": "b", "info": info("over", "B"), "prev": "base", "next": ""},
            ]},
        ]}), encoding="utf-8")
        (data / "game_dialogue_variants_1.json").write_text(json.dumps({"dialogue_variants": [
            {"topic": "test", "type": 0, "id": "extra", "versions": [
                {"source": "b", "info": info("extra", "B extra"), "prev": "over", "next": ""},
            ]},
            {"topic": "absent", "type": 0, "id": "restored", "versions": [
                {"source": "", "info": info("restored", "original topic"), "prev": "", "next": ""},
                {"source": "b", "info": None, "prev": "", "next": ""},
            ]},
        ]}), encoding="utf-8")
        (data / "game_script_variants_0.json").write_text(json.dumps({"script_variants": [
            {"id": "switch", "versions": [
                {"source": "", "script": script("core")},
                {"source": "a", "script": script("A")},
                {"source": "b", "script": script("B")},
            ]},
            {"id": "extra", "versions": [{"source": "b", "script": script("B extra")}]},
        ]}), encoding="utf-8")
        (data / "game_global_variants_0.json").write_text(json.dumps({"global_variants": [
            {"id": "flag", "versions": [
                {"source": "", "entry": {"type": "s", "value": 1}},
                {"source": "a", "entry": {"type": "s", "value": 2}},
                {"source": "b", "entry": {"type": "s", "value": 3}},
            ]},
            {"id": "added", "versions": [{"source": "b", "entry": {"type": "f", "value": 9}}]},
        ]}), encoding="utf-8")
        (data / "game_gmst_variants_0.json").write_text(json.dumps({"gmst_variants": [
            {"id": "setting", "versions": [
                {"source": "", "value": "core"}, {"source": "a", "value": "A"},
                {"source": "b", "value": "B"},
            ]},
            {"id": "numeric", "versions": [
                {"source": "", "value": 10}, {"source": "b", "value": 30},
            ]},
            {"id": "extra", "versions": [{"source": "b", "value": "B extra"}]},
        ]}), encoding="utf-8")
        (data / "game_race_variants_0.json").write_text(json.dumps({"race_variants": [
            {"id": "test_race", "versions": [
                {"source": "", "race": race("core", [])},
                {"source": "a", "race": race("A", ["first_bonus"])},
                {"source": "b", "race": race("B", ["attack_bonus"])},
            ]},
            {"id": "added_race", "versions": [
                {"source": "b", "race": {**race("B extra", []), "id": "added_race"}},
            ]},
        ]}), encoding="utf-8")
        (data / "game_object_variants_0.json").write_text(json.dumps({"object_variants": [
            {"id": "item", "versions": [
                {"source": "", "object": item("core", 10)},
                {"source": "a", "object": item("A", 20)},
                {"source": "b", "object": item("B", 30)},
            ]},
            {"id": "added_item", "versions": [
                {"source": "b", "object": item("B extra", 9, "added_item")},
            ]},
        ]}), encoding="utf-8")
        (data / "game_spell_variants_0.json").write_text(json.dumps({"spell_variants": [
            {"id": "spell", "versions": [
                {"source": "", "spell": spell("core", 10)},
                {"source": "a", "spell": spell("A", 20)},
                {"source": "b", "spell": spell("B", 30)},
            ]},
            {"id": "added_spell", "versions": [
                {"source": "b", "spell": spell("B extra", 9, "added_spell")},
            ]},
        ]}), encoding="utf-8")
        expected = {
            (): ([('test', 'base', 'base'), ('test', 'over', 'B'), ('test', 'extra', 'B extra')],
                 [('extra', 'B extra'), ('switch', 'B')],
                 [('added', 'f', '9'), ('flag', 's', '3')],
                 [('extra', 'B extra'), ('numeric', '30'), ('setting', 'B')],
                 [('added_race', 'B extra', '0'), ('test_race', 'B', '1')],
                 [('added_item', 'B extra', '9'), ('item', 'B', '30')],
                 [('added_spell', 'B extra', '9'), ('spell', 'B', '30')]),
            ("a",): ([('test', 'base', 'base'), ('test', 'over', 'B'), ('test', 'extra', 'B extra')],
                     [('extra', 'B extra'), ('switch', 'B')],
                     [('added', 'f', '9'), ('flag', 's', '3')],
                     [('extra', 'B extra'), ('numeric', '30'), ('setting', 'B')],
                     [('added_race', 'B extra', '0'), ('test_race', 'B', '1')],
                     [('added_item', 'B extra', '9'), ('item', 'B', '30')],
                     [('added_spell', 'B extra', '9'), ('spell', 'B', '30')]),
            ("b",): ([('test', 'over', 'A'), ('test', 'base', 'base'),
                      ('absent', 'restored', 'original topic')], [('switch', 'A')],
                     [('flag', 's', '2')], [('numeric', '10'), ('setting', 'A')],
                     [('test_race', 'A', '1')], [('item', 'A', '20')], [('spell', 'A', '20')]),
            ("a", "b"): ([('test', 'base', 'base'), ('test', 'over', 'original'),
                          ('absent', 'restored', 'original topic')], [('switch', 'core')],
                         [('flag', 's', '1')], [('numeric', '10'), ('setting', 'core')],
                         [('test_race', 'core', '0')], [('item', 'core', '10')], [('spell', 'core', '10')]),
        }
        for disabled, wanted in expected.items():
            actual = run_case(data / "game.json", disabled)
            assert actual == wanted, (disabled, actual, wanted)
        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "classes": [class_("B", 3), class_("Extra", 9, "added_class")],
            "birthsigns": [birthsign("B", ["spell"]), birthsign("Extra", [], "added_sign")],
            "factions": {"test_faction": faction("B", ["First", "Second"]),
                         "added_faction": faction("Extra", [])},
        }), encoding="utf-8")
        for section, ident, field, make in (
            ("class_variants", "test_class", "class", class_),
            ("birthsign_variants", "test_sign", "birthsign", lambda name: birthsign(name, [])),
            ("faction_variants", "test_faction", "faction", lambda name: faction(name, [name])),
        ):
            (data / f"game_{section}_0.json").write_text(json.dumps({section: [
                {"id": ident, "versions": [
                    {"source": "", field: make("core")},
                    {"source": "a", field: make("A")},
                    {"source": "b", field: make("B")},
                ]},
                {"id": {"class_variants": "added_class", "birthsign_variants": "added_sign",
                        "faction_variants": "added_faction"}[section],
                 "versions": [{"source": "b", field: make("Extra")}]},
            ]}), encoding="utf-8")
        for disabled, name, extra in (((), "B", True), (("b",), "A", False),
                                      (("a", "b"), "core", False)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            lines = result.stdout.splitlines()
            for kind, ident in (("CLASS", "test_class"), ("BIRTHSIGN", "test_sign"),
                                ("FACTION", "test_faction")):
                selected = [line.split("\t") for line in lines if line.startswith(f"{kind}\t{ident}\t")]
                assert len(selected) == 1 and selected[0][2] == name, (disabled, kind, selected)
            for kind, ident in (("CLASS", "added_class"), ("BIRTHSIGN", "added_sign"),
                                ("FACTION", "added_faction")):
                selected = [line for line in lines if line.startswith(f"{kind}\t{ident}\t")]
                assert bool(selected) == extra, (disabled, kind, selected)
        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "sounds": {"test_sound": {"file": "b.snd", "volume": 1, "min": 30, "max": 100},
                       "added_sound": {"file": "extra.snd", "volume": 1, "min": 9, "max": 100}},
        }), encoding="utf-8")
        (data / "game_sound_variants_0.json").write_text(json.dumps({"sound_variants": [
            {"id": "test_sound", "versions": [
                {"source": "", "entry": {"file": "core.snd", "volume": 1, "min": 10, "max": 100}},
                {"source": "a", "entry": {"file": "a.snd", "volume": 1, "min": 20, "max": 100}},
                {"source": "b", "entry": {"file": "b.snd", "volume": 1, "min": 30, "max": 100}},
            ]},
            {"id": "added_sound", "versions": [
                {"source": "b", "entry": {"file": "extra.snd", "volume": 1, "min": 9, "max": 100}},
            ]},
        ]}), encoding="utf-8")
        for disabled, file, minimum, extra in (((), "b.snd", "30", True),
                                                (("b",), "a.snd", "20", False),
                                                (("a", "b"), "core.snd", "10", False)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            selected = [line.split("\t") for line in result.stdout.splitlines()
                        if line.startswith("SOUND\ttest_sound\t")]
            assert len(selected) == 1 and selected[0][2:] == [file, minimum], (disabled, selected)
            added = [line for line in result.stdout.splitlines() if line.startswith("SOUND\tadded_sound\t")]
            assert bool(added) == extra, (disabled, added)
        def list_entry(item, all_=0, each=0, none=0):
            return {"all": all_, "each": each, "none": none, "e": [[2, item]]}

        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "leveled_items": {"test_list": list_entry("b_item", 0, 1, 50),
                              "added_list": list_entry("extra_item", 0, 0, 9)},
        }), encoding="utf-8")
        (data / "game_leveled_item_variants_0.json").write_text(json.dumps({
            "leveled_item_variants": [
                {"id": "test_list", "versions": [
                    {"source": "", "entry": list_entry("core_item")},
                    {"source": "a", "entry": list_entry("a_item", 1, 0, 25)},
                    {"source": "b", "entry": list_entry("b_item", 0, 1, 50)},
                ]},
                {"id": "added_list", "versions": [
                    {"source": "b", "entry": list_entry("extra_item", 0, 0, 9)},
                ]},
            ],
        }), encoding="utf-8")
        for disabled, selected, extra in (((), ["0", "1", "50", "b_item", "1"], True),
                                           (("b",), ["1", "0", "25", "a_item", "1"], False),
                                           (("a", "b"), ["0", "0", "0", "core_item", "1"], False)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            lists = [line.split("\t") for line in result.stdout.splitlines()
                     if line.startswith("LEVI\ttest_list\t")]
            assert len(lists) == 1 and lists[0][2:] == selected, (disabled, lists)
            added = [line for line in result.stdout.splitlines() if line.startswith("LEVI\tadded_list\t")]
            assert bool(added) == extra, (disabled, added)
        def creature_list(creature, all_=0, none=0):
            return {"all": all_, "none": none, "e": [[3, creature]]}

        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "leveled": {"test_creature_list": creature_list("b_rat", 0, 50),
                        "added_creature_list": creature_list("extra_rat", 0, 9)},
        }), encoding="utf-8")
        (data / "game_leveled_creature_variants_0.json").write_text(json.dumps({
            "leveled_creature_variants": [
                {"id": "test_creature_list", "versions": [
                    {"source": "", "entry": creature_list("core_rat")},
                    {"source": "a", "entry": creature_list("a_rat", 1, 25)},
                    {"source": "b", "entry": creature_list("b_rat", 0, 50)},
                ]},
                {"id": "added_creature_list", "versions": [
                    {"source": "b", "entry": creature_list("extra_rat", 0, 9)},
                ]},
            ],
        }), encoding="utf-8")
        for disabled, selected, extra in (((), ["0", "50", "b_rat", "1"], True),
                                           (("b",), ["1", "25", "a_rat", "1"], False),
                                           (("a", "b"), ["0", "0", "core_rat", "1"], False)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            lists = [line.split("\t") for line in result.stdout.splitlines()
                     if line.startswith("LEVC\ttest_creature_list\t")]
            assert len(lists) == 1 and lists[0][2:] == selected, (disabled, lists)
            added = [line for line in result.stdout.splitlines()
                     if line.startswith("LEVC\tadded_creature_list\t")]
            assert bool(added) == extra, (disabled, added)
        def effect(flags, cast):
            return {"school": 5, "cost": 5, "flags": flags, "name": "Restore",
                    "rgb": [213, 234, 249], "cvfx": cast}

        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "magic_effects": {"76": effect(0x600, "b_cast"),
                              "200": effect(1, "extra_cast")},
        }), encoding="utf-8")
        (data / "game_magic_effect_variants_0.json").write_text(json.dumps({
            "magic_effect_variants": [
                {"id": "76", "versions": [
                    {"source": "", "entry": effect(0, "core_cast")},
                    {"source": "a", "entry": effect(0x200, "a_cast")},
                    {"source": "b", "entry": effect(0x600, "b_cast")},
                ]},
                {"id": "200", "versions": [
                    {"source": "b", "entry": effect(1, "extra_cast")},
                ]},
            ],
        }), encoding="utf-8")
        for disabled, selected, extra in (((), ["1536", "5", "b_cast"], True),
                                           (("b",), ["512", "5", "a_cast"], False),
                                           (("a", "b"), ["0", "5", "core_cast"], False)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            effects = [line.split("\t") for line in result.stdout.splitlines()
                       if line.startswith("MGEF\t76\t")]
            assert len(effects) == 1 and effects[0][2:] == selected, (disabled, effects)
            added = [line for line in result.stdout.splitlines() if line.startswith("MGEF\t200\t")]
            assert bool(added) == extra, (disabled, added)
        def region(name, clear, sleep, ambient):
            return {"name": name, "chances": [clear, 100 - clear], "sleep": sleep,
                    "ambient": [["wind", ambient]] if ambient else []}

        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "regions": {"test_region": region("B", 70, "b_rat", 15),
                        "added_region": region("Extra", 90, "extra_rat", 0)},
        }), encoding="utf-8")
        (data / "game_region_variants_0.json").write_text(json.dumps({
            "region_variants": [
                {"id": "test_region", "versions": [
                    {"source": "", "entry": region("core", 10, "core_rat", 0)},
                    {"source": "a", "entry": region("A", 40, "a_rat", 5)},
                    {"source": "b", "entry": region("B", 70, "b_rat", 15)},
                ]},
                {"id": "added_region", "versions": [
                    {"source": "b", "entry": region("Extra", 90, "extra_rat", 0)},
                ]},
            ],
        }), encoding="utf-8")
        for disabled, selected, extra in (((), ["B", "70", "b_rat", "1"], True),
                                           (("b",), ["A", "40", "a_rat", "1"], False),
                                           (("a", "b"), ["core", "10", "core_rat", "0"], False)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            regions = [line.split("\t") for line in result.stdout.splitlines()
                       if line.startswith("REGION\ttest_region\t")]
            assert len(regions) == 1 and regions[0][2:] == selected, (disabled, regions)
            added = [line for line in result.stdout.splitlines()
                     if line.startswith("REGION\tadded_region\t")]
            assert bool(added) == extra, (disabled, added)
        def skill(desc, attribute, use):
            return {"attribute": attribute, "specialization": 1, "desc": desc,
                    "use": [use, 1, 1, 1]}

        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "skills": [skill("B", 6, 0.7)],
        }), encoding="utf-8")
        (data / "game_skill_variants_0.json").write_text(json.dumps({
            "skill_variants": [{"id": 0, "versions": [
                {"source": "", "entry": skill("core", 1, 0.1)},
                {"source": "a", "entry": skill("A", 3, 0.4)},
                {"source": "b", "entry": skill("B", 6, 0.7)},
            ]}],
        }), encoding="utf-8")
        for disabled, selected in (((), ["6", "1", "B", "0.700"]),
                                   (("b",), ["3", "1", "A", "0.400"]),
                                   (("a", "b"), ["1", "1", "core", "0.100"])):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            skills = [line.split("\t") for line in result.stdout.splitlines()
                      if line.startswith("SKILL\t0\t")]
            assert len(skills) == 1 and skills[0][2:] == selected, (disabled, skills)
        def actor(name, level, source):
            return {"id": "test_actor", "name": name, "level": level, "script": source,
                    "lib": f"{source}.aml", "skel": level}

        def inventory(name, item, actor_id="test_actor"):
            return {"id": actor_id, "type": "NPC_", "name": name, "items": [[1, item]]}

        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "actors": [actor("B", 3, "b"), {**actor("Extra", 4, "b"), "id": "added_actor"}],
            "objects": {"test_actor": inventory("B", "b_item"),
                        "added_actor": inventory("Extra", "extra_item", "added_actor")},
        }), encoding="utf-8")
        (data / "game_actor_variants_0.json").write_text(json.dumps({
            "actor_variants": [
                {"id": "test_actor", "versions": [
                    {"source": "", "actor": actor("core", 1, "core")},
                    {"source": "a", "actor": actor("A", 2, "a")},
                    {"source": "b", "actor": actor("B", 3, "b")},
                ]},
                {"id": "added_actor", "versions": [
                    {"source": "b", "actor": {**actor("Extra", 4, "b"), "id": "added_actor"}},
                ]},
            ],
        }), encoding="utf-8")
        (data / "game_object_variants_0.json").write_text(json.dumps({
            "object_variants": [
                {"id": "test_actor", "versions": [
                    {"source": "", "object": inventory("core", "core_item")},
                    {"source": "a", "object": inventory("A", "a_item")},
                    {"source": "b", "object": inventory("B", "b_item")},
                ]},
                {"id": "added_actor", "versions": [
                    {"source": "b", "object": inventory("Extra", "extra_item", "added_actor")},
                ]},
            ],
        }), encoding="utf-8")
        for disabled, name, level, source, expected_item, extra in (
            ((), "B", "3", "b", "b_item", True),
            (("a",), "B", "3", "b", "b_item", True),
            (("b",), "A", "2", "a", "a_item", False),
            (("a", "b"), "core", "1", "core", "core_item", False),
        ):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            lines = result.stdout.splitlines()
            selected = [line.split("\t") for line in lines if line.startswith("ACTOR\ttest_actor\t")]
            assert len(selected) == 1 and selected[0][2:] == [name, level, source, "1",
                                                             "1" if "b" in disabled else "0",
                                                             f"{source}.aml", level], (disabled, selected)
            items = [line.split("\t") for line in lines if line.startswith("INVENTORY\ttest_actor\t")]
            assert len(items) == 1 and items[0][2:] == [expected_item, "1"], (disabled, items)
            added = [line.split("\t") for line in lines if line.startswith("ACTOR\tadded_actor\t")]
            assert len(added) == 1 and (added[0][5] == ("1" if extra else "0")), (disabled, added)
            added_items = [line for line in lines if line.startswith("INVENTORY\tadded_actor\t")]
            assert bool(added_items) == extra, (disabled, added_items)
        (data / "game.json").write_text(json.dumps({"cell": "Test", "chargen": False, "cells": [
            {"name": "Core land", "file": "ext_core", "interior": False, "grid": [-3, -3]},
            {"name": "Added land", "file": "ext_added", "interior": False, "grid": [-7, -9]},
            {"name": "Neighbor land", "file": "ext_neighbor", "interior": False, "grid": [-3, -2]},
            {"name": "Texture only", "file": "ext_texture", "interior": False, "grid": [-5, -5]},
        ]}),
                                        encoding="utf-8")
        (data / "game_reference_variants_0.json").write_text(json.dumps({
            "reference_variants": [
                {"id": "crate", "sources": ["", "a", "b"]},
                {"id": "added", "sources": ["b"]},
            ],
        }), encoding="utf-8")
        (data / "game_land_variants_0.json").write_text(json.dumps({
            "land_variants": [
                {"id": "-3,-3", "sources": ["", "a", "b"],
                 "files": ["core_land", "a_land", "ext_core"]},
                {"id": "-7,-9", "sources": ["b"], "files": ["ext_added"],
                 "absent_file": "empty_land"},
            ],
        }), encoding="utf-8")
        (data / "game_ltex_variants_0.json").write_text(json.dumps({
            "ltex_variants": [{"id": "7", "sources": ["c"]}],
        }), encoding="utf-8")
        (data / "game_land_geometry_0.json").write_text(json.dumps({"land_geometry": [
            {"id": "-3,-3", "neighbors": ["-3,-3", "-7,-9"], "profiles": [
                {"versions": [2, 0], "file": "both_current"},
                {"versions": [1, -1], "file": "a_only"},
                {"versions": [0, -1], "file": "core_only"},
            ]},
            {"id": "-3,-2", "neighbors": ["-3,-3"], "profiles": [
                {"versions": [2], "file": "neighbor_b"},
                {"versions": [1], "file": "neighbor_a"},
                {"versions": [0], "file": "neighbor_core"},
            ]},
            {"id": "-5,-5", "neighbors": [], "textures": ["7"], "profiles": [
                {"versions": [0], "file": "texture_on"},
                {"versions": [-1], "file": "texture_off"},
            ]},
        ]}), encoding="utf-8")
        for disabled, crate, added in (((), 2, 0), (("a",), 2, 0), (("b",), 1, -1),
                                       (("a", "b"), 0, -1), (("c",), 2, 0),
                                       (("a", "b", "c"), 0, -1)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            selected = dict((parts[1], int(parts[2])) for line in result.stdout.splitlines()
                            if (parts := line.split("\t"))[0] == "REFVAR")
            assert selected == {"crate": crate, "added": added}, (disabled, selected)
            land = dict((parts[1], int(parts[2])) for line in result.stdout.splitlines()
                        if (parts := line.split("\t"))[0] == "LANDVAR")
            assert land == {"-3,-3": crate, "-7,-9": added}, (disabled, land)
            ltex = dict((parts[1], int(parts[2])) for line in result.stdout.splitlines()
                        if (parts := line.split("\t"))[0] == "LTEXVAR")
            assert ltex == {"7": -1 if "c" in disabled else 0}, (disabled, ltex)
            geometry = dict((parts[1], parts[2]) for line in result.stdout.splitlines()
                            if (parts := line.split("\t"))[0] == "LANDCELL")
            assert geometry == {"ext_core": {2: "both_current", 1: "a_only", 0: "core_only"}[crate],
                                "ext_added": "ext_added" if added == 0 else "empty_land",
                                "ext_neighbor": {2: "neighbor_b", 1: "neighbor_a", 0: "neighbor_core"}[crate],
                                "ext_texture": "texture_off" if "c" in disabled else "texture_on"}, (disabled, geometry)
        (data / "cells").mkdir()
        cell_path = data / "cells/test.json"
        def path(x):
            return {"points": [[x, 20, 30]], "edges": []}

        for disabled, expected in (((), "1\t70"), (("b",), "1\t40"),
                                   (("a", "b"), "1\t10")):
            cell_path.write_text(json.dumps({"refs": [], "pathgrid": path(70),
                "pathgrid_variants": [
                    {"source": "", "pathgrid": path(10)},
                    {"source": "a", "pathgrid": path(40)},
                    {"source": "b", "pathgrid": path(70)},
                ]}), encoding="utf-8")
            env = os.environ.copy()
            env["MW3DS_PATHGRID_FIXTURE"] = data.as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            assert f"PATHGRID\t{expected}" in result.stdout, (disabled, result.stdout)
        cell_path.write_text(json.dumps({"refs": [], "pathgrid": path(70),
            "pathgrid_variants": [{"source": "b", "pathgrid": path(70)}]}), encoding="utf-8")
        env["MW3DS_DISABLED_ESP_IDS"] = "b"
        result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
        assert result.returncode == 0 and "PATHGRID\t0\t0" in result.stdout, result.stderr + result.stdout
    print("native record selection: core combinations and actor/inventory/CELL references/path grids/LAND, CLAS/BSGN/FACT/SOUN/LEVI/LEVC/MGEF/REGN/SKIL overrides PASS")


if __name__ == "__main__":
    main()
