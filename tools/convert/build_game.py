"""Builds data/game.json: everything the 3DS needs besides geometry.

  objects    records referenced by the level (items, doors, containers, NPCs ...)
  scripts    compiled local/global scripts (see mwscript.py for the tree format)
  dialogue   topics with responses pre-filtered for the level's NPCs (static filters
             resolved here, dynamic ones kept as conditions), result scripts compiled
  journal    quest entries for every journal the level can touch
  classes / races / birthsigns / skills / globals / gmst
  sounds     sound id -> converted file, plus voice files used by Say / responses
"""
import re
import math
import struct
from pathlib import Path

from mwfiles import DATA_FILES, read_records
from mwscript import ScriptError, compile_script, compile_snippet
from creature import creature_stats
from creature_sounds import resolve_creature_sounds
from npcstats import bind, npc_items, npc_stats, weapon_damage
from exit_routes import build_exit_routes

ITEM_TYPES = {"MISC", "BOOK", "ALCH", "INGR", "WEAP", "ARMO", "CLOT", "LIGH", "APPA", "LOCK", "PROB", "REPA"}
GAME_OBJECT_TYPES = ITEM_TYPES | {"STAT", "DOOR", "ACTI", "CONT"}
# Engine sounds used by the runtime (item pickup, doors, UI, journal, footsteps)
ENGINE_SOUNDS = [
    "Item Misc Up", "Item Misc Down", "Item Book Up", "Item Gold Up", "Item Potion Up", "Item Ingredient Up",
    "Item Weapon Shortblade Up", "Item Clothes Up", "Item Lockpick Up", "Item Probe Up", "Item Repair Up",
    "Item Apparatus Up", "Item Armor Light Up", "Item Armor Medium Up", "Item Armor Heavy Up",
    "Menu Click", "Menu Size", "Book Open", "Book Close", "Book Page", "scroll", "Open Lock", "LockedDoor",
    "LockedChest", "Disarm Trap", "Disarm Trap Fail", "Open Lock Fail", "FootBareLeft", "FootBareRight", "FootWaterLeft", "FootWaterRight", "Swim Left", "Swim Right", "chest open", "chest close", "Door Heavy Open",
    "Door Heavy Close", "Door Latched One Open", "Door Latched One Close", "Door Stone Open",
    # combat
    "SwishS", "SwishM", "SwishL", "Weapon Swish", "Health Damage", "Hand To Hand Hit", "Hand To Hand Hit 2", "drown",
    "Light Armor Hit", "Medium Armor Hit", "Heavy Armor Hit", "Body Fall Medium", "Item Gold Down",
    "skillraise", "levelUP", "Drink", "Swallow",
    "alteration cast", "conjuration cast", "destruction cast", "illusion cast", "mysticism cast", "restoration cast",
    "alteration hit", "conjuration hit", "destruction hit", "illusion hit", "mysticism hit", "restoration hit",
    "Spell Failure Destruction", "spellmake success",
    "bowPull", "bowShoot", "crossbowPull", "crossbowShoot", "Item Weapon Blunt Up", "Item Weapon Bow Up",
    "Item Weapon Longblade Up", "Item Weapon Spear Up", "Item Weapon Crossbow Up", "DefaultLand",
    "destruction bolt", "repair", "repair fail",
]


# A game started past character creation gets the first of these that exists, and gold
STARTER_WEAPONS = ["iron dagger", "chitin dagger", "iron shortsword", "iron_shortsword", "chitin short sword"]
STARTER_GOLD = 100


def sound_entry(rec):
    data = rec.get("DATA")
    return {"file": rec.zstr("FNAM"), "volume": data[0] / 255.0,
            "min": data[1], "max": data[2]}


def pick_water_sound(db):
    """Sound id for the shore ambience: the first SOUN whose file looks like waves / lapping water."""
    skip = ("underwater", "drip", "splash", "swim", "fall", "boil", "bubbl")
    for word in ("wave", "lap", "ocean", "sea", "water"):
        for sid, rec in sorted(db["SOUN"].items()):
            f = (rec.zstr("FNAM") or "").lower()
            if word in f.rsplit("\\", 1)[-1] and not any(s in f for s in skip):
                return sid
    return None


def resolve_leveled_item(db, lid, depth=0):
    """Item record for a leveled item list id: its lowest-level entry, following nested lists."""
    entries = db["LEVI"].get(lid.lower())
    if not entries or depth > 4:
        return None
    for _, iid in sorted(entries):
        rec = db["objects"].get(iid.lower())
        if rec is not None:
            return rec
        nested = resolve_leveled_item(db, iid, depth + 1)
        if nested is not None:
            return nested
    return None


def z(d):
    return d.split(b"\0", 1)[0].decode("latin-1") if d is not None else None


def txt(s):
    """Record strings are read as latin-1; display text is really Windows-1252 (curly quotes etc.)."""
    if not s:
        return ""
    try:
        return s.encode("latin-1").decode("cp1252", errors="replace")
    except UnicodeEncodeError:
        return s


def book_text(s):
    """Morrowind book markup (HTML-ish) -> plain text with newlines."""
    s = txt(s)
    # pictures stay, as markers the book screen draws: [[img:bookart\x.dds]]
    s = re.sub(r'(?i)<img[^>]*src\s*=\s*"?([^" >]+)"?[^>]*>',
               lambda m: "\n[[img:" + m.group(1).lower().replace("/", "\\") + "]]\n", s)
    s = re.sub(r"(?i)<br\s*/?>", "\n", s)
    s = re.sub(r"(?i)<p[^>]*>", "\n\n", s)
    # <DIV ALIGN="CENTER"> ...: those lines start with \x01 (the book screen centres them)
    out, center = [], False
    for piece in re.split(r"(?i)(<div[^>]*>|</div>)", s):
        if re.match(r"(?i)<div", piece):
            center = bool(re.search(r'(?i)align\s*=\s*"?center', piece))
            out.append("\n")
            continue
        if re.match(r"(?i)</div>", piece):
            out.append("\n")
            continue
        piece = re.sub(r"<[^>]*>", "", piece).replace("\r", "")
        if center:
            piece = "\n".join("\x01" + l.strip() if l.strip() and not l.strip().startswith("[[img:") else l
                              for l in piece.split("\n"))
        out.append(piece)
    s = "".join(out)
    s = re.sub(r"[ \t]+\n", "\n", s)
    return re.sub(r"\n{3,}", "\n\n", s).strip()


def i32(d, off=0):
    return struct.unpack_from("<i", d, off)[0]


def f32(d, off=0):
    return struct.unpack_from("<f", d, off)[0]


def leveled_item_entry(rec):
    """The complete LEVI version, including chance, flags and nested entries."""
    flags = i32(rec.get("DATA")) if rec.get("DATA") else 0
    entries, item = [], None
    for tag, raw in rec.subs:
        if tag == "INAM":
            item = raw.split(b"\0", 1)[0].decode("latin-1").lower()
        elif tag == "INTV" and item is not None:
            entries.append([struct.unpack_from("<H", raw)[0], item])
            item = None
    return {"all": flags & 1, "each": 1 if flags & 2 else 0,
            "none": (rec.get("NNAM") or bytes(1))[0], "e": entries}


def leveled_creature_entry(rec):
    """The complete LEVC version used for sleep and placed creature rolls."""
    flags = i32(rec.get("DATA")) if rec.get("DATA") else 0
    entries, creature = [], None
    for tag, raw in rec.subs:
        if tag == "CNAM":
            creature = raw.split(b"\0", 1)[0].decode("latin-1").lower()
        elif tag == "INTV" and creature is not None:
            entries.append([struct.unpack_from("<H", raw)[0], creature])
            creature = None
    return {"all": flags & 1, "none": (rec.get("NNAM") or bytes(1))[0], "e": entries}


# ---------------------------------------------------------------- actors

BOUND_ITEMS = ["bound_dagger", "bound_longsword", "bound_mace", "bound_battle_axe", "bound_spear", "bound_longbow",
               "bound_cuirass", "bound_helm", "bound_boots", "bound_shield", "bound_gauntlet_left", "bound_gauntlet_right"]


def normal_weapon_resistance(rec, db):
    """Resist Normal Weapons less Weakness to Normal Weapons from an actor's abilities (ghosts, daedra)."""
    total = 0
    for t, d in rec.subs:
        if t != "NPCS":
            continue
        sp = db["SPEL"].get(z(d).lower())
        if sp is None or i32(sp.get("SPDT")) != 1:
            continue
        for e in enam_effects(sp):
            total += e["min"] if e["effect"] == 98 else -e["min"] if e["effect"] == 36 else 0
    return total


# Effects an actor's abilities, diseases and curses keep on it for good that matter when it is the target or the
# defender (OpenMW reads them from its active spells): resistances and weaknesses, the elemental shields, Shield,
# Sanctuary, Chameleon, Invisibility, Reflect, Spell Absorption, Fortify Attack, Blind
CONSTANT_TARGET_EFFECTS = set(range(28, 37)) | set(range(90, 100)) | {3, 4, 5, 6, 39, 40, 42, 47, 67, 68, 117}


def constant_effects(rec, db):
    """[[effect, magnitude], ...] summed over the actor's own abilities / diseases / curses (NPCS) and, for an NPC, its
    race's abilities (the race record's NPCS)."""
    ids = [z(d).lower() for t, d in rec.subs if t == "NPCS"]
    if rec.tag == "NPC_":
        race = db["RACE"].get((rec.zstr("RNAM") or "").lower())
        if race is not None:
            ids += [z(d).lower() for t, d in race.subs if t == "NPCS"]
    total = {}
    accurate_attack_bonus = 0
    for sid in ids:
        sp = db["SPEL"].get(sid)
        if sp is None or i32(sp.get("SPDT")) not in (1, 2, 3, 4):
            continue
        for e in enam_effects(sp):
            if e["effect"] in CONSTANT_TARGET_EFFECTS:
                total[e["effect"]] = total.get(e["effect"], 0) + e["min"]
                if sid == "attack maximus" and e["effect"] == 117:
                    accurate_attack_bonus += e["min"]
    return [[k, v] for k, v in sorted(total.items()) if v], accurate_attack_bonus


def npc_info(rec, db):
    """An actor's game.json entry (with its AI Hello: how near it greets, AIDT byte 0)."""
    info = _npc_info(rec, db)
    effects, accurate_attack_bonus = constant_effects(rec, db)
    if effects:
        info["const_effects"] = effects
    if accurate_attack_bonus:
        info["accurate_attack_bonus"] = accurate_attack_bonus
    aidt = rec.get("AIDT")
    info["hello"] = aidt[0] if aidt else 30
    info["alarm"] = aidt[4] if aidt and len(aidt) > 4 else 0
    flag = rec.get("FLAG")
    flags = struct.unpack("<I", flag[:4])[0] if flag and len(flag) >= 4 else 0
    # NPC_: 0x2 essential, 0x4 respawns; CREA: 0x2 respawns, 0x80 essential
    info["respawn"] = 1 if flags & (0x2 if rec.tag == "CREA" else 0x4) else 0
    info["essential"] = 1 if flags & (0x80 if rec.tag == "CREA" else 0x2) else 0
    if rec.tag == "CREA" and flags & 0x30:
        info["afloat"] = flags & 0x71                # 0x10 swims, 0x20 flies: not dropped to the floor (0x40 walks, 0x1 biped)
    if (flags >> 10) & 3:
        info["blood"] = (flags >> 10) & 3            # 1 skeleton (white), 2 metal (gold sparks); 0 red
    if rec.tag == "CREA" and aidt and len(aidt) >= 12:
        # creatures trade and train too (Creeper, the mudcrab merchant): their AIDT services
        info["services"] = struct.unpack_from("<I", aidt, 8)[0] & 0x3FFFF
    return info


def actor_entry(rec, db, cells=()):
    entry = dict(npc_info(rec, db), cells=sorted(cells))
    carried_spells = [z(data).lower() for tag, data in rec.subs if tag == 'NPCS']
    entry['diseases'] = [sid for sid in carried_spells
                         if (spell := db['SPEL'].get(sid)) is not None and i32(spell.get('SPDT')) in (2, 3)]
    if entry.get('services', 0) & 0x800:
        entry['spells'] = carried_spells
    if entry.get("creature"):
        entry["sounds"] = resolve_creature_sounds(rec, db["objects"], db["SNDG"])
    return entry


def actor_inventory_entry(rec):
    return {"id": rec.id, "type": rec.tag, "name": txt(rec.zstr("FNAM")) or rec.id,
            "script": (rec.zstr("SCRI") or "").lower(),
            "items": [[count, item] for count, item in npc_items(rec)]}


def _npc_info(rec, db):
    if rec.tag == "CREA":
        return dict({"id": rec.id, "name": txt(rec.zstr("FNAM")) or rec.id, "race": "", "class": "", "faction": "",
                     "rank": 0, "female": 0, "disposition": 0, "reputation": 0,
                     "script": (rec.zstr("SCRI") or "").lower(),
                     # soul size (NPDT: type, level, 8 attributes, health, magicka, fatigue, soul)
                     "soul": struct.unpack_from("<i", rec.get("NPDT"), 52)[0] if len(rec.get("NPDT") or b"") >= 56 else 0,
                     "resist_normal": normal_weapon_resistance(rec, db)},
                    **creature_stats(rec, db["SPEL"], db))
    npdt = rec.get("NPDT")
    if len(npdt) == 12:           # autocalculated stats
        level, disp, rep, rank = struct.unpack_from("<hbbb", npdt)
    else:
        level = struct.unpack_from("<h", npdt)[0]
        disp, rep, rank = npdt[44], npdt[45], npdt[46]
    return {
        "id": rec.id, "name": txt(rec.zstr("FNAM")) or rec.id, "race": rec.zstr("RNAM") or "",
        "class": rec.zstr("CNAM") or "", "faction": rec.zstr("ANAM") or "", "rank": rank,
        "female": i32(rec.get("FLAG")) & 1, "level": level, "disposition": disp, "reputation": rep,
        "autocalc": 1 if i32(rec.get("FLAG")) & 0x10 else 0,      # spells chosen by the engine (autocalc)
        "script": (rec.zstr("SCRI") or "").lower(),
        **npc_stats(rec, db),
    }


# ---------------------------------------------------------------- magic effects

# Magic effects' GMST names (sEffect<key>) by index: their display names
EFFECT_KEYS = """WaterBreathing SwiftSwim WaterWalking Shield FireShield LightningShield FrostShield Burden Feather Jump Levitate SlowFall Lock Open FireDamage ShockDamage FrostDamage DrainAttribute DrainHealth DrainSpellpoints DrainFatigue DrainSkill DamageAttribute DamageHealth DamageMagicka DamageFatigue DamageSkill Poison WeaknesstoFire WeaknesstoFrost WeaknesstoShock WeaknesstoMagicka WeaknesstoCommonDisease WeaknesstoBlightDisease WeaknesstoCorprusDisease WeaknesstoPoison WeaknesstoNormalWeapons DisintegrateWeapon DisintegrateArmor Invisibility Chameleon Light Sanctuary NightEye Charm Paralyze Silence Blind Sound CalmHumanoid CalmCreature FrenzyHumanoid FrenzyCreature DemoralizeHumanoid DemoralizeCreature RallyHumanoid RallyCreature Dispel Soultrap Telekinesis Mark Recall DivineIntervention AlmsiviIntervention DetectAnimal DetectEnchantment DetectKey SpellAbsorption Reflect CureCommonDisease CureBlightDisease CureCorprusDisease CurePoison CureParalyzation RestoreAttribute RestoreHealth RestoreSpellPoints RestoreFatigue RestoreSkill FortifyAttribute FortifyHealth FortifySpellpoints FortifyFatigue FortifySkill FortifyMagickaMultiplier AbsorbAttribute AbsorbHealth AbsorbSpellPoints AbsorbFatigue AbsorbSkill ResistFire ResistFrost ResistShock ResistMagicka ResistCommonDisease ResistBlightDisease ResistCorprusDisease ResistPoison ResistNormalWeapons ResistParalysis RemoveCurse TurnUndead SummonScamp SummonClannfear SummonDaedroth SummonDremora SummonAncestralGhost SummonSkeletalMinion SummonLeastBonewalker SummonGreaterBonewalker SummonBonelord SummonWingedTwilight SummonHunger SummonGoldenSaint SummonFlameAtronach SummonFrostAtronach SummonStormAtronach FortifyAttackBonus CommandCreatures CommandHumanoids BoundDagger BoundLongsword BoundMace BoundBattleAxe BoundSpear BoundLongbow ExtraSpell BoundCuirass BoundHelm BoundBoots BoundShield BoundGloves Corpus Vampirism SummonCenturionSphere SunDamage StuntedMagicka""".split()
EFFECT_KEYS += "SummonFabricant SummonCreature01 SummonCreature02 SummonCreature03 SummonCreature04 SummonCreature05".split()


def magic_effect_entry(k, rec, db):
    """A complete MGEF version, including gameplay flags and visual/audio IDs."""
    medt = rec.get("MEDT")
    school, cost = struct.unpack_from("<if", medt)
    flags = struct.unpack_from("<i", medt, 8)[0]
    rgb = list(struct.unpack_from("<iii", medt, 12))
    name = db["GMST"].get("seffect" + EFFECT_KEYS[k].lower(), "") if k < len(EFFECT_KEYS) else ""
    vfx = {tag.lower(): (rec.zstr(tag) or "").lower()
           for tag in ("CVFX", "BVFX", "HVFX", "AVFX") if rec.zstr(tag)}
    if rec.zstr("ITEX"):
        vfx["icon"] = rec.zstr("ITEX").lower()
    vfx.update({tag.lower(): rec.zstr(tag).lower()
                for tag in ("CSND", "BSND", "HSND", "ASND") if rec.zstr(tag)})
    return {"school": school, "cost": cost, "flags": (flags & 0xE00) | hardcoded_flags(k),
            "name": name or f"Effect {k}", "rgb": rgb, **vfx}


def magic_effects(db):
    """Latest converted magic effect records, preserving the original output format."""
    latest = {struct.unpack("<i", r.get("INDX"))[0]: r
              for r in read_records(DATA_FILES / "Morrowind.esm", {"MGEF"})}
    return {str(k): magic_effect_entry(k, latest[k], db)
            for k in db["MGEF"] if k in latest}


def build_magic_effect_variants(db):
    return [{"id": str(k), "versions": [
        {"source": source, "entry": magic_effect_entry(k, rec, db)}
        for source, rec in chain]}
        for k, chain in db["magic_effect_variants"].items()]


# Effects with OpenMW's "applied once" flag 0x1000 (set in code by its loader, not in the ESM: the HardcodedFlags table in
# components/esm3/loadmgef.cpp): the stat changes that are undone at the end, cures, summons, bound items, detects,
# resists and so on. Their duration counts as it is; others count at least 1
FIXED_MAGIC_FLAGS = tuple(int(value.strip(), 0) for value in
                         (Path(__file__).resolve().parents[2] / 'include/magic_effect_flags.inc').read_text().split(',')
                         if value.strip())
assert len(FIXED_MAGIC_FLAGS) == 143
APPLIED_ONCE = {effect for effect, flags in enumerate(FIXED_MAGIC_FLAGS) if flags & 0x1000}


def hardcoded_flags(k):
    """TES3 engine flags, shared with the runtime, including continuous VFX."""
    return FIXED_MAGIC_FLAGS[k] if 0 <= k < len(FIXED_MAGIC_FLAGS) else 0


# ---------------------------------------------------------------- dialogue

def info_conditions(info):
    """[(type char, function code or name, op char, value)] from SCVR + INTV/FLTV pairs."""
    out, subs = [], info.subs
    for i, (t, d) in enumerate(subs):
        if t != "SCVR":
            continue
        s = d.decode("latin-1")
        val = 0
        if i + 1 < len(subs) and subs[i + 1][0] in ("INTV", "FLTV"):
            nd = subs[i + 1][1]
            val = i32(nd) if subs[i + 1][0] == "INTV" else f32(nd)
        out.append((s[1], s[2:4], s[4], s[5:], val))
    return out


def compare(op, a, b):
    return {"0": a == b, "1": a != b, "2": a > b, "3": a >= b, "4": a < b, "5": a <= b}.get(op, False)


def static_match(info, actor, dial_type):
    """Resolves the filters that only depend on who is speaking (and the cell they stand in).
    None = never matches."""
    onam = info.zstr("ONAM")
    if onam and onam.lower() != actor["id"].lower():
        return None
    if info.zstr("RNAM") and info.zstr("RNAM").lower() != actor["race"].lower():
        return None
    if info.zstr("CNAM") and info.zstr("CNAM").lower() != actor["class"].lower():
        return None
    fnam = info.zstr("FNAM")
    if fnam:
        if fnam.upper() == "FFFF":
            if actor["faction"]:
                return None
        elif fnam.lower() != actor["faction"].lower():
            return None
    # Cell restrictions are checked at run time by speaker_filters. A quest
    # can move or place an actor into a cell absent from its initial placements.
    data = info.get("DATA")
    rank, gender, pc_rank = struct.unpack_from("<bbb", data, 8)
    if gender != -1 and gender != actor["female"]:
        return None
    # the speaker's rank: in the INFO's faction, or with none named in their own (-1 without one); not asked
    # of a "no faction" line (OpenMW's testActor)
    if rank != -1 and (fnam or "").upper() != "FFFF" and (actor["rank"] if actor["faction"] else -1) < rank:
        return None
    dynamic = []
    # The player's faction (joined while playing): member of DNAM at least at pc_rank, or at least
    # pc_rank in the speaker's faction (checked at run time: 'F' / 'G' conditions)
    dnam = info.zstr("DNAM")
    if dnam and dnam.upper() != "FFFF":
        dynamic.append(["F", dnam.lower(), "3", max(pc_rank, 0)])
    elif pc_rank != -1:
        dynamic.append(["G", "", "3", pc_rank])
    for kind, func, op, name, val in info_conditions(info):
        if kind in "789A":
            nl = name.lower()
            v = {"7": actor["id"].lower() != nl, "8": actor["faction"].lower() != nl,
                 "9": actor["class"].lower() != nl, "A": actor["race"].lower() != nl}[kind]
            if not v:           # OpenMW ignores the operator and value of the Not family: only the plain truth counts
                return None
        dynamic.append([kind, func if kind == "1" else name.lower(), op, val])
    return dynamic


def speaker_filters(info):
    """Who may say a response, checked against the speaker at run time: their id, race, class, faction
    ("ffff": none), the cell they stand in (name prefix), sex, least faction rank."""
    out = {}
    for key, sub in (("id", "ONAM"), ("race", "RNAM"), ("class", "CNAM"), ("faction", "FNAM"), ("cell", "ANAM")):
        v = info.zstr(sub)
        if v:
            out[key] = v.lower()
    rank, gender = struct.unpack_from("<bb", info.get("DATA"), 8)
    if gender != -1:
        out["sex"] = gender
    if rank != -1:
        out["rank"] = rank
    return out


# Voiced lines people say on their own: greetings, idle muttering, and what they shout when they attack,
# are hit, flee, catch a thief or an intruder
VOICE_TOPICS = ("hello", "idle", "attack", "hit", "flee", "thief", "intruder")


def dialogue_info_entry(dial, info, actors, locals_by_actor, globals_, errors, actor_ids=None):
    """Compile one INFO version with the same rules as the active dialogue."""
    who, dynamic = [], None
    named = (info.zstr("ONAM") or "").lower()
    candidates = actor_ids.get(named, ()) if named and actor_ids is not None else range(len(actors))
    for ai in candidates:
        actor = actors[ai]
        if actor.get("creature") and (info.zstr("ONAM") or "").lower() != actor["id"].lower():
            continue
        d = static_match(info, actor, dial["type"])
        if d is not None:
            who.append(ai)
            dynamic = d
    if not who:
        return None
    script_src = info.zstr("BNAM") or ""
    names = sorted({n for ai in who for n in locals_by_actor.get(ai, [])})
    try:
        script = compile_snippet(script_src, globals_, names) if script_src.strip() else []
    except (ScriptError, IndexError) as e:
        errors.append(f"result script {dial['name']}/{info.zstr('INAM')}: {e}")
        script = []
    return {
        "id": (info.zstr("INAM") or "").lower(),
        "who": speaker_filters(info), "text": txt(info.zstr("NAME")), "conds": dynamic,
        "disp": i32(info.get("DATA"), 4), "script": script,
        "sound": info.zstr("SNAM") or "",
    }


def build_dialogue(db, actors, locals_by_actor, globals_, errors):
    """Topics, greetings and voice lines any of the level's actors can say."""
    topics = []
    for dial in db["dialogue"]:
        dtype = dial["type"]
        if dtype not in (0, 1, 2, 3):
            continue                # 3: persuasion reactions and service / info refusals
        if dtype == 1 and dial["name"].lower() not in VOICE_TOPICS:
            continue           # (Alarm has one line; unused)
        infos = []
        for info in dial["infos"]:
            entry = dialogue_info_entry(dial, info, actors, locals_by_actor, globals_, errors)
            if entry is not None:
                infos.append(entry)
        if infos:
            topics.append({"name": dial["name"], "type": dtype, "infos": infos})
    return topics


def build_dialogue_variants(db, actors, locals_by_actor, globals_, errors):
    """Convert INFO chains once so a 3DS reload can select an enabled ESP's version."""
    result = []
    dials = {(dial["name"].casefold(), dial["type"]): dial for dial in db["dialogue"]}
    actor_ids = {}
    for ai, actor in enumerate(actors):
        actor_ids.setdefault(actor["id"].lower(), []).append(ai)
    for (name, dtype, info_id), chain in db.get("dialogue_variants", {}).items():
        if dtype not in (0, 1, 2, 3) or (dtype == 1 and name not in VOICE_TOPICS):
            continue
        dial = dials[(name, dtype)]
        versions = []
        for source, info in chain:
            entry = dialogue_info_entry(dial, info, actors, locals_by_actor, globals_, errors, actor_ids)
            versions.append({"source": source, "info": entry,
                             "prev": (info.zstr("PNAM") or "").lower(),
                             "next": (info.zstr("NNAM") or "").lower()})
        result.append({"topic": name, "type": dtype, "id": info_id, "versions": versions})
    return result


def build_script_variants(db, globals_, errors):
    """Compile each SCPT version so the loader can restore an earlier enabled script."""
    result = []
    for name, chain in db.get("script_variants", {}).items():
        versions = []
        for source, script in chain:
            try:
                entry = compile_script(script, globals_)
            except (ScriptError, IndexError) as e:
                errors.append(f"script variant {name}/{source or 'core'}: {e}")
                entry = None
            versions.append({"source": source, "script": entry})
        result.append({"id": name, "versions": versions})
    return result


def plugin_journal_infos(quest_ids):
    """Journal INFOs of Tribunal.esm and Bloodmoon.esm for the given quests, as {quest: {INAM: record}}.
    Morrowind.esm carries no QSTN / QSTF / QSTR at all: the quest names and the finished / restart flags
    of its own quests are in these two files, which replace its entries by INAM and add new ones."""
    out = {}
    for name in ("Tribunal.esm", "Bloodmoon.esm"):
        path = DATA_FILES / name
        if not path.exists():
            continue
        cur = None
        for r in read_records(path, {"DIAL", "INFO"}):
            if r.tag == "DIAL":
                d = r.get("DATA")
                cur = r.id.lower() if d and d[0] == 4 and r.id.lower() in quest_ids else None
            elif cur is not None:
                out.setdefault(cur, {})[r.zstr("INAM")] = r
    return out


def build_journals(db, quest_ids):
    plugin = plugin_journal_infos(quest_ids)
    out = {}
    for dial in db["dialogue"]:
        if dial["type"] != 4 or dial["name"].lower() not in quest_ids:
            continue
        key = dial["name"].lower()
        # Entries by INAM: the base file's order, a plugin's version replacing it, its new ones last
        infos = {i.zstr("INAM"): i for i in dial["infos"]}
        infos.update(plugin.get(key, {}))
        entries, title = [], ""
        for info in infos.values():
            idx = i32(info.get("DATA"), 4)
            text = txt(info.zstr("NAME"))
            if info.get("QSTN") is not None:
                title = text
                continue
            # A flag counts by its presence, as in OpenMW (QS_Finished / QS_Restart)
            entries.append({"index": idx, "text": text, "finished": info.get("QSTF") is not None,
                            "restart": info.get("QSTR") is not None})
        out[dial["name"].lower()] = {"name": dial["name"], "title": title, "entries": entries}
    return out


# ---------------------------------------------------------------- scripts

def walk_calls(node, fn):
    if isinstance(node, list):
        if len(node) >= 4 and node[0] == "c":
            fn(node)
        for x in node:
            walk_calls(x, fn)


def string_args(tree):
    out = set()
    walk_calls(tree, lambda n: out.update(a[1] for a in n[3] if isinstance(a, list) and a and a[0] == "s"))
    return out


# ---------------------------------------------------------------- records

def body_part_flags(rec):
    """Armor / clothing parts a beast race cannot wear (OpenMW canBeEquipped): 1 a head part (a full helm), 2 a foot part."""
    idx = [d[0] for tt, d in rec.subs if tt == "INDX" and d]
    return (1 if 0 in idx else 0) | (2 if 15 in idx or 16 in idx else 0)


def object_entry(rec):
    t = rec.tag
    # A nameless activator (smoke, the chargen room and boat) keeps no name: the crosshair names nothing
    e = {"id": rec.id, "type": t, "name": txt(rec.zstr("FNAM")) or ("" if t == "ACTI" else rec.id),
         "script": (rec.zstr("SCRI") or "").lower()}
    if t in ITEM_TYPES:
        # (a potion keeps its icon in TEXT, every other item in ITEX)
        e["icon"] = rec.zstr("TEXT" if t == "ALCH" else "ITEX") or ""
    if t in ("WEAP", "ARMO", "CLOT", "BOOK") and rec.zstr("ENAM"):
        e["magic"] = 1                     # enchanted: the Magic tab, the magic icon background
        e["ench"] = rec.zstr("ENAM").lower()
    # enchantment capacity (what enchanting can put into it)
    cap = {"WEAP": ("WPDT", "<h", 20), "ARMO": ("AODT", "<i", 16), "CLOT": ("CTDT", "<h", 10),
           "BOOK": ("BKDT", "<i", 16)}.get(t)
    # (the field's own size: CTDT is 12 bytes, its capacity a short at 10; + 4 left clothing with none)
    if cap and rec.get(cap[0]) and len(rec.get(cap[0])) >= cap[2] + struct.calcsize(cap[1]):
        e["enchant"] = struct.unpack_from(cap[1], rec.get(cap[0]), cap[2])[0]
    data = {"MISC": "MCDT", "BOOK": "BKDT", "ALCH": "ALDT", "INGR": "IRDT", "APPA": "AADT",
            "LOCK": "LKDT", "PROB": "PBDT", "REPA": "RIDT"}.get(t)
    if data and rec.get(data):
        d = rec.get(data)
        # AADT: type, quality, weight, value
        e["weight"], e["value"] = (f32(d, 8), i32(d, 12)) if t == "APPA" else (f32(d), i32(d, 4))
    if t == "REPA":
        e["uses"], e["quality"] = i32(rec.get("RIDT"), 8), f32(rec.get("RIDT"), 12)
    if t in ("LOCK", "PROB") and rec.get(data):
        e["quality"], e["uses"] = f32(rec.get(data), 8), i32(rec.get(data), 12)
    if t == "APPA" and rec.get("AADT"):
        # alchemy apparatus: 0 mortar and pestle, 1 alembic, 2 calcinator, 3 retort
        e["subtype"], e["quality"] = i32(rec.get("AADT")), f32(rec.get("AADT"), 4)
    if t == "ALCH":
        e["effects"] = enam_effects(rec)
    if t == "INGR":
        d = rec.get("IRDT")
        eff, sk, at = struct.unpack_from("<4i", d, 8), struct.unpack_from("<4i", d, 24), struct.unpack_from("<4i", d, 40)
        # alchemy: all four effects (effect, skill, attribute)
        e["ingr"] = [[eff[k], sk[k], at[k]] for k in range(4) if eff[k] >= 0]
        if eff[0] >= 0:
            e["effects"] = [{"effect": eff[0], "skill": sk[0], "attribute": at[0], "min": INGREDIENT_MAGNITUDE,
                             "max": INGREDIENT_MAGNITUDE, "duration": INGREDIENT_DURATION, "range": 0}]
    if t == "BOOK":
        e["text"] = book_text(rec.zstr("TEXT"))
        e["scroll"] = i32(rec.get("BKDT"), 8)
        if i32(rec.get("BKDT"), 12) >= 0:
            e["skill"] = i32(rec.get("BKDT"), 12)          # skill book: raises it on first read
    if t == "WEAP":
        d = rec.get("WPDT")
        e["weight"], e["value"], e["wtype"] = f32(d), i32(d, 4), struct.unpack_from("<h", d, 8)[0]
        e["health"] = struct.unpack_from("<H", d, 10)[0]
        e["speed"], e["reach"] = f32(d, 12), f32(d, 16)
        e["flags"] = i32(d, 28) if len(d) >= 32 else 0      # 1: ignores normal weapon resistance (silver)
        e.update(weapon_damage(rec))
    if t == "ARMO":
        d = rec.get("AODT")
        e["atype"], e["weight"], e["value"], e["armor"] = i32(d), f32(d, 4), i32(d, 8), i32(d, 20)
        e["health"] = i32(d, 12)
        e["flags"] = body_part_flags(rec)
    if t == "CLOT":
        d = rec.get("CTDT")
        # TES3 CTDT stores value as an unsigned 16-bit integer. High-priced
        # enchanted clothing otherwise becomes negative and cannot be traded.
        e["ctype"], e["weight"], e["value"] = i32(d), f32(d, 4), struct.unpack_from("<H", d, 8)[0]
        e["flags"] = body_part_flags(rec)
    if t == "LIGH":
        d = rec.get("LHDT")
        e["weight"], e["value"], e["flags"] = f32(d), i32(d, 4), i32(d, 20)
        e["sound"] = rec.zstr("SNAM") or ""
        e["radius"], e["color"] = i32(d, 12), list(d[16:19])     # what it lights when carried
    if t == "DOOR":
        e["open_sound"], e["close_sound"] = rec.zstr("SNAM") or "", rec.zstr("ANAM") or ""
    if t == "CONT":
        e["items"] = [[i32(d), z(d[4:])] for tt, d in rec.subs if tt == "NPCO"]
        e["organic"] = i32(rec.get("FLAG")) & 1 if rec.get("FLAG") else 0
        e["respawn"] = 1 if rec.get("FLAG") and i32(rec.get("FLAG")) & 2 else 0   # restocks (flora, merchants' chests)
        e["capacity"] = round(f32(rec.get("CNDT")), 3) if rec.get("CNDT") else 0   # weight it holds (what the player can put in)
    return e


def class_entry(rec):
    d = struct.unpack("<15i", rec.get("CLDT"))
    return {"id": rec.id, "name": txt(rec.zstr("FNAM")) or rec.id, "desc": txt(rec.zstr("DESC")),
            "attributes": list(d[0:2]), "specialization": d[2],
            "minor": [d[3 + 2 * i] for i in range(5)], "major": [d[4 + 2 * i] for i in range(5)],
            "playable": d[13] & 1}


def birthsign_entry(rec):
    return {"id": rec.id, "name": txt(rec.zstr("FNAM")) or rec.id, "desc": txt(rec.zstr("DESC")),
            "texture": rec.zstr("TNAM") or "", "spells": [z(d) for t, d in rec.subs if t == "NPCS"]}


def faction_entry(rec):
    fadt = rec.get("FADT")
    return {"name": txt(rec.zstr("FNAM")) or rec.id,
            "ranks": [txt(z(d)) for t, d in rec.subs if t == "RNAM"],
            "attrs": list(struct.unpack_from("<2i", fadt, 0)) if fadt else [],
            "reqs": [list(struct.unpack_from("<5i", fadt, 8 + 20 * k)) for k in range(10)] if fadt else [],
            "skills": [x for x in struct.unpack_from("<7i", fadt, 208) if x >= 0] if fadt else [],
            "reactions": faction_reactions(rec)}


def race_entry(rec):
    d = rec.get("RADT")
    bonuses = [list(struct.unpack_from("<ii", d, 8 * i)) for i in range(7)]
    attrs = [list(struct.unpack_from("<ii", d, 56 + 8 * i)) for i in range(8)]
    height, weight = struct.unpack_from("<2f", d, 120), struct.unpack_from("<2f", d, 128)
    flags = i32(d, 136)
    return {"id": rec.id, "name": txt(rec.zstr("FNAM")) or rec.id, "desc": txt(rec.zstr("DESC")),
            "skill_bonus": [b for b in bonuses if b[0] >= 0],
            "attributes": attrs, "height": list(height), "weight": list(weight),
            "playable": flags & 1, "beast": (flags >> 1) & 1,
            "spells": [z(dd) for tt, dd in rec.subs if tt == "NPCS"]}


def enam_effects(rec):
    """ENAM effect list of a spell / potion / enchantment. range: 0 self, 1 touch, 2 target."""
    effects = []
    for tt, dd in rec.subs:
        if tt == "ENAM":
            eid, skill, attr, rng, area, dur, mn, mx = struct.unpack_from("<hbbiiiii", dd)
            effects.append({"effect": eid, "skill": skill, "attribute": attr, "min": mn, "max": mx,
                            "duration": dur, "range": rng, **({"area": area} if area else {})})
    return effects


def enchantment_entry(rec):
    """An ENCH as an item effect: cast type, cost per use, charge and effects."""
    d = rec.get("ENDT")
    return {"type": i32(d), "cost": i32(d, 4), "charge": i32(d, 8), "effects": enam_effects(rec)}


def enchantments(db, objects):
    wanted = {o["ench"].lower() for o in objects.values() if o.get("ench")}
    return {eid: enchantment_entry(db["ENCH"][eid]) for eid in wanted if eid in db["ENCH"]}


def faction_reactions(rec):
    """How a faction feels about others: ANAM (the other faction) then INTV (reaction) pairs."""
    out, other = {}, None
    for t, d in rec.subs:
        if t == "ANAM":
            other = z(d).lower()
        elif t == "INTV" and other is not None:
            out[other] = i32(d)
            other = None
    return out


def spell_entry(rec):
    d = rec.get("SPDT")
    return {"id": rec.id, "name": txt(rec.zstr("FNAM")) or rec.id, "type": i32(d), "cost": i32(d, 4),
            "flags": i32(d, 8), "effects": enam_effects(rec)}


INGREDIENT_MAGNITUDE, INGREDIENT_DURATION = 5, 10     # eating raw: a weak dose of the first effect


def skill_entry(rec):
    data = rec.get("SKDT")
    return {"attribute": i32(data), "specialization": i32(data, 4), "desc": txt(rec.zstr("DESC")),
            "use": [round(f32(data, 8 + 4 * k), 3) for k in range(4)]}


def build(db, cells, actor_records, actor_cells, modular_esps=False):
    """cells: [{"name", "file", "interior", "refs": [{"id", "type", ...}], "npcs": [NPC_ records]}], the
    level's cells, the starting one first. actor_records: one NPC_ / CREA record per actor entry (the
    references' "actor" indices), actor_cells: the cells each is placed in."""
    errors = []
    # Some source ESMs have stray FLTV bytes in short / long globals (MuseumDonations can read as
    # 7e23). Values outside the declared storage range cannot be a real integer initial state.
    def global_value(t, v):
        if not math.isfinite(v):
            return 0.0
        if t == "s" and not -32768 <= v <= 32767:
            return 0.0
        if t == "l" and not -2147483648 <= v <= 2147483647:
            return 0.0
        return float(int(v)) if t in ("s", "l") else v

    globals_ = {k: (t, global_value(t, v)) for k, (t, v) in db["GLOB"].items()}
    glob_names = {k: v[0] for k, v in globals_.items()}      # name -> type, for the compiler's whole-number division
    global_variants = [
        {"id": name, "versions": [
            {"source": source, "entry": {"type": kind, "value": global_value(kind, value)}}
            for source, (kind, value) in chain]}
        for name, chain in db["global_variants"].items()
    ] if modular_esps else []
    gmst_variants = [
        {"id": name, "versions": [
            {"source": source, "value": txt(value) if isinstance(value, str) else value}
            for source, value in chain]}
        for name, chain in db["gmst_variants"].items()
    ] if modular_esps else []

    # Actors and their scripts' locals
    actors = [actor_entry(r, db, actor_cells[i]) for i, r in enumerate(actor_records)]
    actor_indices = {actor["id"].lower(): i for i, actor in enumerate(actors)}
    actor_variants = [
        {"id": aid, "versions": [{"source": source,
                                 "actor": actor_entry(record, db, actor_cells[actor_indices[aid]])}
                                for source, record in chain]}
        for aid, chain in db["object_variants"].items()
        if aid in actor_indices and all(record.tag in ("NPC_", "CREA") for _, record in chain)
    ] if modular_esps else []
    scripts_src = db["SCPT"]
    compiled = {}

    def compile_named(name):
        name = name.lower()
        if name in compiled or name not in scripts_src:
            return
        try:
            compiled[name] = compile_script(scripts_src[name], glob_names)
        except (ScriptError, IndexError) as e:
            errors.append(f"script {name}: {e}")
            return
        # follow StartScript / StopScript to global scripts
        def follow(n):
            if n[2] in ("startscript",) and n[3] and isinstance(n[3][0], list):
                compile_named(n[3][0][1])
        walk_calls(compiled[name]["body"], follow)

    object_ids = {r["id"].lower() for c in cells for r in c["refs"]}
    for oid in list(object_ids):
        rec = db["objects"].get(oid)
        if rec is not None and rec.zstr("SCRI"):
            compile_named(rec.zstr("SCRI"))
    # Every other script too: dialogue and quests start global scripts (StartScript) by name
    for name in list(scripts_src):
        compile_named(name)
    startup_scripts = []
    for name in db["SSCR"]:
        if name.lower() in compiled:
            startup_scripts.append(name)
        else:
            errors.append(f"startup script {name}: no compiled SCPT")
    locals_by_actor = {i: [n for _, n in compiled[a["script"]]["locals"]] for i, a in enumerate(actors)
                       if a["script"] in compiled}

    dialogue = build_dialogue(db, actors, locals_by_actor, glob_names, errors)

    dialogue_variants = build_dialogue_variants(db, actors, locals_by_actor, glob_names, errors) if modular_esps else []
    script_variants = build_script_variants(db, glob_names, errors) if modular_esps else []

    # Everything scripts and dialogue can name: items, quests, sounds, scripts
    trees = [s["body"] for s in compiled.values()] + [i["script"] for t in dialogue for i in t["infos"]]
    trees += [v["script"]["body"] for row in script_variants for v in row["versions"] if v["script"] is not None]
    trees += [v["info"]["script"] for row in dialogue_variants for v in row["versions"] if v["info"] is not None]
    names = set()
    for tree in trees:
        names |= {n.lower() for n in string_args(tree)}
    for t in dialogue:
        for i in t["infos"]:
            for kind, name, _, _ in i["conds"]:
                if kind in "456":
                    names.add(str(name).lower())
    # Scripts of items the level can hand out
    for n in list(names):
        rec = db["objects"].get(n)
        if rec is not None and rec.zstr("SCRI"):
            compile_named(rec.zstr("SCRI"))
    for tree in [s["body"] for s in compiled.values()]:
        names |= {n.lower() for n in string_args(tree)}

    objects = {}
    for oid in object_ids | names:
        rec = db["objects"].get(oid)
        if rec is not None:
            objects[oid] = object_entry(rec)
            if rec.tag == "CONT":
                for _, item in objects[oid]["items"]:
                    ir = db["objects"].get(item.lower())
                    if ir is not None:
                        objects[item.lower()] = object_entry(ir)
    bind(db)        # the leveled lists in an NPC's inventory become the items they wear and carry
    for a in actors:
        rec = db["objects"][a["id"].lower()]
        obj = actor_inventory_entry(rec)
        objects[a["id"].lower()] = obj
        # Their inventory can be bought or looted
        for _, item in obj["items"]:
            ir = db["objects"].get(item.lower())
            if ir is not None and ir.tag in ITEM_TYPES:
                objects[item.lower()] = object_entry(ir)

    # Leveled item entries in containers and inventories stay lists (picked by the player's level at
    # run time: "leveled_items"); every item they can give is exported
    leveled_items = {}
    levi = {r.id.lower(): r for r in read_records(DATA_FILES / "Morrowind.esm", {"LEVI"})}

    def add_list(lid, depth=0):
        if lid in leveled_items or lid not in levi or depth > 5:
            return
        entries = [[lvl, iid.lower()] for lvl, iid in db["LEVI"].get(lid, [])]
        leveled_items[lid] = dict(leveled_item_entry(levi[lid]), e=entries)
        for _, iid in entries:
            if iid in levi:
                add_list(iid, depth + 1)
            else:
                ir = db["objects"].get(iid)
                if ir is not None and ir.tag in ITEM_TYPES and iid not in objects:
                    objects[iid] = object_entry(ir)

    for o in list(objects.values()):
        if not o.get("items"):
            continue
        kept = []
        for count, item in o["items"]:
            rec = db["objects"].get(item.lower())
            if rec is None:
                if item.lower() in levi:
                    add_list(item.lower())
                    kept.append([count, item.lower()])
                continue
            if rec.tag in ITEM_TYPES and item.lower() not in objects:
                objects[item.lower()] = object_entry(rec)
            kept.append([count, item])
        o["items"] = kept

    leveled_item_variants = []
    if modular_esps:
        for lid, chain in db["leveled_item_variants"].items():
            if lid not in levi:
                continue
            # Additive lists and every earlier member must remain in the pack.
            add_list(lid)
            versions = []
            for source, record in chain:
                entry = leveled_item_entry(record)
                versions.append({"source": source, "entry": entry})
                for _, iid in entry["e"]:
                    if iid in levi:
                        add_list(iid)
                    elif iid not in objects:
                        item = db["objects"].get(iid)
                        if item is not None and item.tag in ITEM_TYPES:
                            objects[iid] = object_entry(item)
            leveled_item_variants.append({"id": lid, "versions": versions})

    # Keep every quest, including an expansion quest whose first Journal call
    # is reached through a computed script ID or dialogue result.
    quest_ids = {d["name"].lower() for d in db["dialogue"] if d["type"] == 4}
    journals = build_journals(db, quest_ids)

    # Sounds: sound records by id, plus raw files (voice lines)
    # Starting kit: what the "player" record carries (clothes), plus a weapon and some gold,
    # which a game started past character creation hands out
    player_rec = db["objects"].get("player")
    player_items = [[abs(i32(d)), z(d[4:])] for t, d in (player_rec.subs if player_rec else []) if t == "NPCO"]
    starter_weapon = next((w for w in STARTER_WEAPONS if w in db["objects"]), None)
    extra_items = ([[1, starter_weapon]] if starter_weapon else []) + [[STARTER_GOLD, "gold_001"]]
    for _, item in player_items + extra_items:
        rec = db["objects"].get(item.lower())
        if rec is not None:
            objects[item.lower()] = object_entry(rec)

    # Bound weapons and armor (summoned by spells)
    for bid in BOUND_ITEMS:
        rec = db["objects"].get(bid)
        if rec is not None:
            objects[bid] = object_entry(rec)

    object_variants = []
    if modular_esps:
        for oid, chain in db["object_variants"].items():
            if oid not in objects:
                continue
            if all(record.tag in ("NPC_", "CREA") for _, record in chain):
                versions = [{"source": source, "object": actor_inventory_entry(record)}
                            for source, record in chain]
            elif all(record.tag in GAME_OBJECT_TYPES for _, record in chain):
                versions = [{"source": source, "object": object_entry(record)}
                            for source, record in chain]
            else:
                continue
            object_variants.append({"id": oid, "versions": versions})
    variant_objects = [version["object"] for row in object_variants for version in row["versions"]]
    # An earlier container version may hold items that its current version no longer does.
    # Include them in the pack so restoring that container does not create missing IDs.
    for obj in variant_objects:
        for _, item in obj.get("items", []):
            iid = item.lower()
            if iid in db["LEVI"]:
                add_list(iid)
            elif iid not in objects:
                record = db["objects"].get(iid)
                if record is not None and record.tag in ITEM_TYPES:
                    objects[iid] = object_entry(record)

    sound_ids = {s.lower() for s in ENGINE_SOUNDS}
    sound_ids.update(db["SNDG"].values())
    for r in read_records(DATA_FILES / "Morrowind.esm", {"MGEF"}):
        sound_ids.update(r.zstr(t).lower() for t in ("CSND", "BSND", "HSND", "ASND") if r.zstr(t))
    for school in ("alteration", "conjuration", "destruction", "illusion", "mysticism", "restoration"):
        sound_ids.update(f"{school} {kind}" for kind in ("cast", "bolt", "hit", "area"))
    water_sound = pick_water_sound(db)
    if water_sound:
        sound_ids.add(water_sound)
    if modular_esps:
        sound_ids.update(db["sound_variants"])
    for o in [*objects.values(), *variant_objects]:
        for k in ("sound", "open_sound", "close_sound"):
            if o.get(k):
                sound_ids.add(o[k].lower())
    for tree in trees + [s["body"] for s in compiled.values()]:
        walk_calls(tree, lambda n: sound_ids.update(
            a[1].lower() for a in n[3][:1] if n[2] in ("playsound", "playsound3d", "playsoundvp", "playsound3dvp",
                                                       "playloopsound3d", "playloopsound3dvp") and isinstance(a, list)))
    sounds = {}
    for sid in sound_ids:
        rec = db["SOUN"].get(sid)
        if rec is not None:
            sounds[sid] = sound_entry(rec)
    sound_variants = [
        {"id": sid, "versions": [{"source": source, "entry": sound_entry(rec)}
                                for source, rec in chain]}
        for sid, chain in db["sound_variants"].items()
    ] if modular_esps else []
    voice_files = set()
    walk_calls(trees + [s["body"] for s in compiled.values()],
               lambda n: voice_files.add(n[3][0][1]) if n[2] == "say" and n[3] and isinstance(n[3][0], list) else None)
    for t in dialogue:
        for i in t["infos"]:
            if i["sound"]:
                voice_files.add(i["sound"])

    skills = []
    for idx in range(27):
        rec = db["SKIL"].get(idx)
        skills.append(skill_entry(rec))
    skill_variants = [
        {"id": idx, "versions": [{"source": source, "entry": skill_entry(rec)}
                              for source, rec in chain]}
        for idx, chain in db["skill_variants"].items() if 0 <= idx < len(skills)
    ] if modular_esps else []

    spells_needed = set()
    birthsigns = [birthsign_entry(rec) for rec in db["BSGN"].values()]
    birthsign_variants = [
        {"id": name, "versions": [{"source": source, "birthsign": birthsign_entry(record)}
                                for source, record in chain]}
        for name, chain in db["birthsign_variants"].items()
    ] if modular_esps else []
    for birthsign in birthsigns:
        spells_needed.update(s.lower() for s in birthsign["spells"])
    for row in birthsign_variants:
        for version in row["versions"]:
            spells_needed.update(s.lower() for s in version["birthsign"]["spells"])
    races = [race_entry(r) for r in db["RACE"].values()]
    race_variants = [
        {"id": name, "versions": [{"source": source, "race": race_entry(record)}
                                for source, record in chain]}
        for name, chain in db["race_variants"].items()
    ] if modular_esps else []
    for r in races:
        spells_needed.update(s.lower() for s in r["spells"])
    for row in race_variants:
        for version in row["versions"]:
            spells_needed.update(s.lower() for s in version["race"]["spells"])
    # Spells the level's spell merchants sell (their NPCS list)
    for a in actors:
        if a.get("services", 0) & 0x800:
            rec = db["objects"].get(a["id"].lower())
            a["spells"] = [z(d) for t, d in rec.subs if t == "NPCS"] if rec is not None else []
            spells_needed.update(s.lower() for s in a["spells"])
    # Spells the level's actors cast in combat; diseases they carry (caught from their blows)
    for a in actors:
        spells_needed.update(s.lower() for s in a.get("combat_spells", []))
        rec = db["objects"].get(a["id"].lower())
        dis = [z(d).lower() for t, d in (rec.subs if rec is not None else []) if t == "NPCS"]
        a["diseases"] = [s for s in dis if s in db["SPEL"] and i32(db["SPEL"][s].get("SPDT")) in (2, 3)]
        spells_needed.update(a["diseases"])
    # Spells scripts and dialogue name (AddSpell: diseases, abilities, gifts)
    spells_needed.update(n for n in names if n in db["SPEL"])
    # What autocalc may pick (spells flagged Autocalc for NPCs, PC Start for a new player)
    spells_needed.update(sid for sid, sp in db["SPEL"].items()
                         if sp.get("SPDT") and i32(sp.get("SPDT")) == 0 and i32(sp.get("SPDT"), 8) & 3)
    # Traps on doors and containers (TNAM): cast on whoever opens them
    for cell in db["CELL"].values():
        for tag, d in cell.subs:
            if tag == "TNAM":
                spells_needed.add(d.split(bytes(1), 1)[0].decode("latin-1").lower())
    if modular_esps:
        # A spell introduced by an ESP must exist in the baseline pack even if
        # no converted script or actor currently names it.
        spells_needed.update(db["spell_variants"])
        for row in actor_variants:
            for version in row['versions']:
                for field in ('spells', 'combat_spells', 'diseases'):
                    spells_needed.update(s.lower() for s in version['actor'].get(field, []))
    spells = {s: spell_entry(db["SPEL"][s]) for s in spells_needed if s in db["SPEL"]}
    spell_variants = [
        {"id": name, "versions": [{"source": source, "spell": spell_entry(record)}
                                for source, record in chain]}
        for name, chain in db["spell_variants"].items() if name in spells
    ] if modular_esps else []

    # Every faction: the player can join them (PCJoinFaction), dialogue names their ranks
    factions = {fid: faction_entry(rec) for fid, rec in db["FACT"].items()}
    faction_variants = [
        {"id": name, "versions": [{"source": source, "faction": faction_entry(record)}
                                for source, record in chain]}
        for name, chain in db["faction_variants"].items()
    ] if modular_esps else []

    for a in actors:
        del a["cells"]
    # Object ids scripts and dialogue name -> the cells (indices into cells) that hold them, so the
    # 3DS can read those cells' objects on demand instead of every cell at start
    named = set()

    def all_strings(node):
        if isinstance(node, str):
            named.add(node.lower())
        elif isinstance(node, list):
            for x in node:
                all_strings(x)
        elif isinstance(node, dict):
            for x in node.values():
                all_strings(x)
    all_strings(trees)
    named |= names
    ref_cells = {}
    for ci, c in enumerate(cells):
        for r in c["refs"]:
            idl = r["id"].lower()
            if idl in named and ci not in ref_cells.get(idl, []):
                ref_cells.setdefault(idl, []).append(ci)

    enchant_sources = {**objects, **{f"variant:{i}": obj for i, obj in enumerate(variant_objects)}}
    wanted_enchantments = {obj["ench"].lower() for obj in enchant_sources.values() if obj.get("ench")}

    game = {
        "ref_cells": ref_cells,
        "exit_routes": build_exit_routes(cells),
        "cell": cells[0]["name"],
        "cells": [dict({"name": c["name"], "file": c["file"], "interior": c["interior"]},
                       **({"grid": c["grid"], "sea": c.get("sea", 0.0)} if "grid" in c else {}),
                       **({"nosleep": True} if c.get("nosleep") else {})) for c in cells],
        "factions": factions,
        **({"faction_variants": faction_variants} if modular_esps else {}),
        "actors": actors,
        **({"actor_variants": actor_variants} if modular_esps else {}),
        **({"class_variants": [
            {"id": name, "versions": [{"source": source, "class": class_entry(record)}
                                    for source, record in chain]}
            for name, chain in db["class_variants"].items()]} if modular_esps else {}),
        **({"race_variants": race_variants} if modular_esps else {}),
        "objects": objects,
        **({"object_variants": object_variants} if modular_esps else {}),
        "scripts": compiled,
        **({"script_variants": script_variants, "dialogue_variants": dialogue_variants,
            "global_variants": global_variants, "gmst_variants": gmst_variants} if modular_esps else {}),
        "startup_scripts": startup_scripts,
        **({"startup_script_sources": [
            {"name": name, "sources": db["sscr_sources"][name.casefold()]}
            for name in startup_scripts
        ]} if modular_esps else {}),
        "dialogue": dialogue,
        "journal": journals,
        "globals": {k: {"type": v[0], "value": v[1]} for k, v in globals_.items()},
        "gmst": {k: txt(v) if isinstance(v, str) else v for k, v in db["GMST"].items()},
        "classes": [class_entry(r) for r in db["CLAS"].values()],
        "races": races,
        "birthsigns": birthsigns,
        **({"birthsign_variants": birthsign_variants} if modular_esps else {}),
        "spells": spells,
        **({"spell_variants": spell_variants} if modular_esps else {}),
        "enchantments": enchantments(db, enchant_sources),
        **({"enchantment_variants": [
            {"id": eid, "versions": [{"source": source, "entry": enchantment_entry(rec)}
                                     for source, rec in chain]}
            for eid, chain in db["enchantment_variants"].items()
            if eid in wanted_enchantments
        ]} if modular_esps else {}),
        "leveled_items": leveled_items,
        **({"leveled_item_variants": leveled_item_variants} if modular_esps else {}),
        "skills": skills,
        **({"skill_variants": skill_variants} if modular_esps else {}),
        "sounds": sounds,
        **({"sound_variants": sound_variants} if modular_esps else {}),
        "magic_effects": magic_effects(db),
        **({"magic_effect_variants": build_magic_effect_variants(db)} if modular_esps else {}),
        "start_items": player_items,
        "skip_chargen_items": extra_items,
        "ambient": {"water": water_sound or ""},
    }
    return game, sorted(voice_files), errors
