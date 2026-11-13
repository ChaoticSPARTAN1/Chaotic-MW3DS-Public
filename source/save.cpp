// Save games: one JSON file with everything that changes while playing. References are stored
// by cell file + index with their id, so a save made before the data was re-converted skips references
// that no longer line up instead of applying their state to the wrong object. Only objects that
// changed are written; cells not in memory keep theirs in World::cellStates (the same items).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "cJSON.h"
#include "log.h"
#include "saves.h"
#include "zfile.h"
#include <vector>
#include <zlib.h>
#include "world.h"

static const int kSaveVersion = 1;

// Print the existing cJSON tree a leaf at a time into zlib. A late character's
// JSON can exceed a megabyte; allocating that much beside the tree and a loaded
// cell can fail on the 3DS even while a small compressed save fits easily.
struct SaveStream
{
	FILE* file;
	z_stream z = {};
	u8 output[16384];
	bool ok = true;
	bool compressed = true;
	u32 raw = 0;

	bool write(const char* data, size_t size)
	{
		if (!ok || size > 64 * 1024 * 1024 || raw > 64 * 1024 * 1024 - size)
			return ok = false;
		raw += (u32)size;
		if (!compressed)
			return ok = fwrite(data, 1, size, file) == size;
		z.next_in = (Bytef*)data;
		z.avail_in = (uInt)size;
		while (z.avail_in && ok)
		{
			z.next_out = output;
			z.avail_out = sizeof(output);
			int status = deflate(&z, Z_NO_FLUSH);
			ok = status == Z_OK && fwrite(output, 1, sizeof(output) - z.avail_out, file) == sizeof(output) - z.avail_out;
		}
		return ok;
	}

	bool node(const cJSON* item)
	{
		if (!item || !ok)
			return false;
		if (cJSON_IsObject(item) || cJSON_IsArray(item))
		{
			const bool object = cJSON_IsObject(item);
			if (!write(object ? "{" : "[", 1)) return false;
			bool first = true;
			for (const cJSON* child = item->child; child; child = child->next)
			{
				if (!first && !write(",", 1)) return false;
				first = false;
				if (object)
				{
					cJSON* key = cJSON_CreateStringReference(child->string ? child->string : "");
					char* quoted = key ? cJSON_PrintUnformatted(key) : nullptr;
					cJSON_Delete(key);
					bool wrote = quoted && write(quoted, strlen(quoted)) && write(":", 1);
					free(quoted);
					if (!wrote) return ok = false;
				}
				if (!node(child)) return false;
			}
			return write(object ? "}" : "]", 1);
		}
		char* value = cJSON_PrintUnformatted(item);
		bool wrote = value && write(value, strlen(value));
		free(value);
		return wrote && ok;
	}

	bool finish()
	{
		if (!ok) return false;
		if (!compressed) return raw >= 128;
		int status;
		do {
			z.next_out = output;
			z.avail_out = sizeof(output);
			status = deflate(&z, Z_FINISH);
			ok = (status == Z_OK || status == Z_STREAM_END)
				&& fwrite(output, 1, sizeof(output) - z.avail_out, file) == sizeof(output) - z.avail_out;
		} while (ok && status != Z_STREAM_END);
		return ok && raw >= 128;
	}
};

static cJSON* floats(const float* v, int n)
{
	return cJSON_CreateFloatArray(v, n);
}

static void readFloats(const cJSON* a, float* out, int n)
{
	for (int i = 0; i < n && i < cJSON_GetArraySize(a); i++)
		out[i] = (float)cJSON_GetArrayItem(a, i)->valuedouble;
}

static std::string str(const cJSON* o, const char* key)
{
	const cJSON* v = cJSON_GetObjectItem(o, key);
	return cJSON_IsString(v) ? v->valuestring : "";
}

static double num(const cJSON* o, const char* key, double fallback = 0.0)
{
	const cJSON* v = cJSON_GetObjectItem(o, key);
	return cJSON_IsNumber(v) ? v->valuedouble : fallback;
}

// ---- objects and scripts

cJSON* World::refState(int i) const
{
	const Ref& r = refs[i];
	cJSON* o = cJSON_CreateObject();
	cJSON_AddStringToObject(o, "c", cells[r.cell].file.c_str());
	cJSON_AddNumberToObject(o, "i", (double)(i - cells[r.cell].refBase));
	cJSON_AddStringToObject(o, "id", r.idLower.c_str());
	cJSON_AddNumberToObject(o, "enabled", r.enabled);
	cJSON_AddNumberToObject(o, "taken", r.pickedUp);
	cJSON_AddNumberToObject(o, "lock", r.lockLevel);
	if (r.disarmed)
		cJSON_AddNumberToObject(o, "disarmed", 1);
	cJSON_AddNumberToObject(o, "door", r.doorTarget);
	cJSON_AddNumberToObject(o, "disp", r.disposition);
	cJSON_AddNumberToObject(o, "talked", r.talkedToPC);
	if (!r.objectGroup.empty())
	{
		cJSON* anim = cJSON_AddObjectToObject(o, "object_animation");
		cJSON_AddStringToObject(anim, "group", r.objectGroup.c_str());
		cJSON_AddNumberToObject(anim, "time", r.objectTime);
		cJSON_AddNumberToObject(anim, "mode", r.objectMode);
		cJSON_AddNumberToObject(anim, "loops", r.objectLoops);
	}
	if (r.at >= 0)
		cJSON_AddStringToObject(o, "at", cells[r.at].file.c_str());
	if (r.physicsDynamic)
		cJSON_AddNumberToObject(o, "phys", 1);
	// Objects scripts moved or turned (a raised portcullis, an opened Dwemer door)
	if (r.actor < 0 && r.moved)
	{
		cJSON_AddItemToObject(o, "opos", floats(r.pos, 3));
		cJSON_AddItemToObject(o, "orot", floats(r.rot, 3));
	}
	if (r.actor >= 0)
	{
		if (r.werewolf)
			cJSON_AddNumberToObject(o, "werewolf", 1);
		cJSON_AddNumberToObject(o, "health", r.health);
		cJSON_AddNumberToObject(o, "fatigue", r.fatigue);
		cJSON_AddNumberToObject(o, "gold", r.gold);
		if (r.hello >= 0)
			cJSON_AddNumberToObject(o, "hello", r.hello);
		if (r.friendlyHits)
			cJSON_AddNumberToObject(o, "fhits", r.friendlyHits);
		if (r.diedAt >= 0.0f)
			cJSON_AddNumberToObject(o, "died_at", r.diedAt);
		if (r.lastBarter > -999.0f)
			cJSON_AddNumberToObject(o, "bartered", r.lastBarter);
		cJSON_AddNumberToObject(o, "dead", r.dead);
		cJSON_AddNumberToObject(o, "aggressor", r.aggressor);
		if (r.fight >= 0)
			cJSON_AddNumberToObject(o, "fight", r.fight);
		if (r.reputation)
			cJSON_AddNumberToObject(o, "rep", r.reputation);
		if (r.level >= 0)
			cJSON_AddNumberToObject(o, "level", r.level);
		if (r.rank >= 0)
			cJSON_AddNumberToObject(o, "rank", r.rank);
		if (!r.statDelta.empty())
			cJSON_AddItemToObject(o, "stat_delta", floats(r.statDelta.data(), r.statDelta.size()));
		if (!r.statDamage.empty())
			cJSON_AddItemToObject(o, "stat_damage", floats(r.statDamage.data(), r.statDamage.size()));
		for (int k = 0; k < 2; k++)
		{
			const std::vector<std::string>& ids = k ? r.noSpells : r.spells;
			if (ids.empty())
				continue;
			cJSON* list = cJSON_AddArrayToObject(o, k ? "no_spells" : "spells");
			for (auto& id : ids)
				cJSON_AddItemToArray(list, cJSON_CreateString(id.c_str()));
		}
		if (r.moved)
		{
			cJSON_AddItemToObject(o, "pos", floats(r.pos, 3));
			cJSON_AddNumberToObject(o, "yaw", r.rot[2]);
		}
		if (r.aiPackage != AIPKG_NONE)
		{
			cJSON* ai = cJSON_AddObjectToObject(o, "ai");
			cJSON_AddNumberToObject(ai, "type", r.aiPackage);
			cJSON_AddStringToObject(ai, "target", r.aiTarget.c_str());
			cJSON_AddItemToObject(ai, "dest", floats(r.aiDest, 3));
			cJSON_AddNumberToObject(ai, "duration", r.aiDuration);
			cJSON_AddNumberToObject(ai, "start", r.aiStart);
			cJSON_AddNumberToObject(ai, "range", r.aiRange);
			cJSON_AddNumberToObject(ai, "done", r.aiDone);
			if (r.aiRepeat)
				cJSON_AddNumberToObject(ai, "repeat", 1);
			if (!r.aiCell.empty())
				cJSON_AddStringToObject(ai, "cell", r.aiCell.c_str());
		}
	}
	if (r.type == "CONT" || r.type == "NPC_" || r.type == "CREA")
	{
		cJSON* c = cJSON_AddArrayToObject(o, "contents");
		for (auto& it : r.contents)
		{
			cJSON* e = cJSON_CreateArray();
			cJSON_AddItemToArray(e, cJSON_CreateNumber(it.first));
			cJSON_AddItemToArray(e, cJSON_CreateString(it.second.c_str()));
			if (!it.plain())          // [count, id, condition, soul, charge]: a worn, filled or part-charged one
			{
				cJSON_AddItemToArray(e, cJSON_CreateNumber(it.condition));
				cJSON_AddItemToArray(e, cJSON_CreateString(it.soul.c_str()));
				cJSON_AddItemToArray(e, cJSON_CreateNumber(it.charge));
			}
			cJSON_AddItemToArray(c, e);
		}
	}
	return o;
}

// The state refState writes, hashed (FNV-1a): equal to baseHash while nothing about the object changed
u32 World::refHash(int i) const
{
	const Ref& r = refs[i];
	u32 h = 2166136261u;
	auto mix = [&](const void* p, size_t n) {
		const u8* b = (const u8*)p;
		for (size_t k = 0; k < n; k++)
			h = (h ^ b[k]) * 16777619u;
	};
	auto mixi = [&](int v) { mix(&v, sizeof(v)); };
	auto mixf = [&](float v) { mix(&v, sizeof(v)); };
	mixi(r.enabled);
	mixi(r.pickedUp);
	mixi(r.lockLevel);
	mixi(r.disarmed);
	mixf(r.doorTarget);
	mixi(r.disposition);
	mixi(r.talkedToPC);
	if (!r.objectGroup.empty())
	{
		mix(r.objectGroup.data(), r.objectGroup.size());
		mixf(r.objectTime); mixi(r.objectMode); mixi(r.objectLoops);
	}
	mixi(r.at);
	if (r.physicsDynamic) mixi(1);  // keep the converter's baseline hash for unchanged refs
	if (r.savedContents) mixi(1);  // do not re-roll an explicitly saved empty container after a level change
	if (r.actor < 0 && r.moved)
	{
		mix(r.pos, sizeof(r.pos));
		mix(r.rot, sizeof(r.rot));
	}
	if (r.actor >= 0)
	{
		if (r.werewolf) mixi(1);  // unchanged cell refs keep the converter's baseline hash
		mixf(r.health);
		mixf(r.fatigue);
		mixi(r.gold);
		mixi(r.dead);
		mixi(r.aggressor);
		mixi(r.fight);
		mixi(r.reputation);
		mixi(r.level);
		mixi(r.rank);
		mix(r.statDelta.data(), r.statDelta.size() * sizeof(float));
		mix(r.statDamage.data(), r.statDamage.size() * sizeof(float));
		for (auto& id : r.spells)
			mix(id.data(), id.size());
		for (auto& id : r.noSpells)
			mix(id.data(), id.size());
		mixi(r.friendlyHits);
		mixf(r.diedAt);
		mixi(r.hello);
		mixi(r.moved);
		if (r.moved)
		{
			mix(r.pos, sizeof(r.pos));
			mixf(r.rot[2]);
		}
		mixi(r.aiPackage);
		mix(r.aiTarget.data(), r.aiTarget.size());
		mix(r.aiDest, sizeof(r.aiDest));
		mixf(r.aiDuration);
		mixf(r.aiStart);
		mixi(r.aiRange);
		mixi(r.aiDone);
	}
	for (auto& c : r.contents)
	{
		mixi(c.first);
		mix(c.second.data(), c.second.size());
		mixi(c.condition);
		mix(c.soul.data(), c.soul.size());
		mixf(c.charge);
	}
	return h;
}

void World::applyRefState(Ref& r, const cJSON* it)
{
	if (r.actor < 0) pickIndexDirty = true;
	if (const cJSON* p = cJSON_GetObjectItem(it, "opos"))
	{
		readFloats(p, r.pos, 3);
		readFloats(cJSON_GetObjectItem(it, "orot"), r.rot, 3);
		r.moved = true;
	}
	r.enabled = num(it, "enabled", 1) != 0;
	r.physicsDynamic = num(it, "phys") != 0;
	r.physicsResting = false;
	r.pickedUp = num(it, "taken") != 0;
	r.lockLevel = (int)num(it, "lock");
	r.disarmed = num(it, "disarmed") != 0;
	r.doorTarget = r.doorAngle = num(it, "door");
	r.disposition = (int)num(it, "disp", r.disposition);
	r.talkedToPC = num(it, "talked") != 0;
	r.objectGroup.clear(); r.objectTime = 0.0f; r.objectMode = ANIM_HOLD; r.objectLoops = -1;
	if (const cJSON* anim = cJSON_GetObjectItem(it, "object_animation"))
	{
		r.objectGroup = str(anim, "group"); r.objectTime = (float)num(anim, "time");
		int mode = (int)num(anim, "mode", ANIM_HOLD);
		r.objectMode = mode == ANIM_LOOP ? ANIM_LOOP : ANIM_HOLD;
		r.objectLoops = std::max(-1, std::min(120, (int)num(anim, "loops", -1)));
	}
	if (r.actor >= 0)
	{
		r.werewolf = num(it, "werewolf") != 0;
		if (r.werewolf) r.relib = true;
		r.health = num(it, "health", r.health);
		r.fatigue = num(it, "fatigue", r.fatigue);
		r.gold = (int)num(it, "gold", r.gold);
		r.lastBarter = (float)num(it, "bartered", -1000.0);
		r.hello = (int)num(it, "hello", -1);
		r.friendlyHits = (int)num(it, "fhits", 0);
		r.diedAt = (float)num(it, "died_at", -1.0);
		r.dead = num(it, "dead") != 0;
		r.aggressor = num(it, "aggressor") != 0;
		r.fight = (int)num(it, "fight", -1);
		r.reputation = (int)num(it, "rep");
		r.level = (int)num(it, "level", -1);
		r.rank = (int)num(it, "rank", -1);
		if (r.actor >= 0)
		{
			// the record shows them as scripts left them (dialogue and combat read it)
			if (r.level >= 0)
				game.actors[r.actor].level = r.level;
			if (r.rank >= 0)
				game.actors[r.actor].rank = r.rank;
		}
		r.statDelta.clear();
		r.statDamage.clear();
		if (const cJSON* d = cJSON_GetObjectItem(it, "stat_delta"))
		{
			r.statDelta.assign(40, 0.0f);
			readFloats(d, r.statDelta.data(), 40);
		}
		if (const cJSON* d = cJSON_GetObjectItem(it, "stat_damage"))
		{
			r.statDamage.assign(35, 0.0f);
			readFloats(d, r.statDamage.data(), 35);
			for (float& damage : r.statDamage) if (!std::isfinite(damage) || damage < 0) damage = 0;
		}
		for (int k = 0; k < 2; k++)
		{
			std::vector<std::string>& list = k ? r.noSpells : r.spells;
			list.clear();
			const cJSON* e;
			cJSON_ArrayForEach(e, cJSON_GetObjectItem(it, k ? "no_spells" : "spells"))
				if (cJSON_IsString(e))
					list.push_back(e->valuestring);
		}
		if (const cJSON* p = cJSON_GetObjectItem(it, "pos"))
		{
			readFloats(p, r.pos, 3);
			r.rot[2] = num(it, "yaw");
			r.moved = true;
		}
		if (const cJSON* ai = cJSON_GetObjectItem(it, "ai"))
		{
			r.aiPackage = (int)num(ai, "type", AIPKG_NONE);
			r.aiTarget = str(ai, "target");
			readFloats(cJSON_GetObjectItem(ai, "dest"), r.aiDest, 3);
			r.aiDuration = num(ai, "duration");
			r.aiStart = num(ai, "start");
			r.aiRange = (int)num(ai, "range", -1);
			r.aiDone = num(ai, "done") != 0;
			r.aiRepeat = num(ai, "repeat") != 0;
			r.aiCell = str(ai, "cell");
		}
	}
	r.fitBox();                    // moved: its box goes with it
	if (const cJSON* c = cJSON_GetObjectItem(it, "contents"))
	{
		r.savedContents = true;
		r.contents.clear();
		const cJSON* e;
		cJSON_ArrayForEach(e, c)
		{
			r.contents.emplace_back(cJSON_GetArrayItem(e, 0)->valueint, cJSON_GetArrayItem(e, 1)->valuestring);
			if (cJSON_GetArraySize(e) >= 5)
			{
				r.contents.back().condition = cJSON_GetArrayItem(e, 2)->valueint;
				r.contents.back().soul = cJSON_GetArrayItem(e, 3)->valuestring;
				r.contents.back().charge = (float)cJSON_GetArrayItem(e, 4)->valuedouble;
			}
		}
	}
}

cJSON* World::scriptState(const ScriptInstance& s) const
{
	cJSON* o = cJSON_CreateObject();
	cJSON_AddStringToObject(o, "name", s.script->name.c_str());
	cJSON_AddNumberToObject(o, "ref", s.ref >= 0 && refs[s.ref].cell >= 0 ? s.ref - cells[refs[s.ref].cell].refBase : -1);
	if (s.ref >= 0 && refs[s.ref].cell >= 0)
	{
		cJSON_AddStringToObject(o, "ref_c", cells[refs[s.ref].cell].file.c_str());
		cJSON_AddStringToObject(o, "ref_id", refs[s.ref].idLower.c_str());
	}
	if (s.target >= 0 && s.target < (int)refs.size() && refs[s.target].cell >= 0)   // a global script's reference (cell file, index in it)
	{
		cJSON_AddStringToObject(o, "tgt_c", cells[refs[s.target].cell].file.c_str());
		cJSON_AddNumberToObject(o, "tgt_i", s.target - cells[refs[s.target].cell].refBase);
	}
	else if (s.target < 0 && !s.targetCell.empty())          // its cell is out of memory: as kept
	{
		cJSON_AddStringToObject(o, "tgt_c", s.targetCell.c_str());
		cJSON_AddNumberToObject(o, "tgt_i", s.targetIndex);
	}
	cJSON_AddStringToObject(o, "item", s.item.c_str());
	cJSON_AddNumberToObject(o, "running", s.running);
	cJSON_AddItemToObject(o, "locals", floats(s.locals.data(), s.locals.size()));
	return o;
}

// A cell's changed objects and its objects' scripts that hold anything, as text ("" when nothing)
std::string World::cellStateText(int c) const
{
	const LevelCell& lc = cells[c];
	int first = lc.refBase, last = lc.refBase + lc.refCount, n = 0;
	cJSON* st = cJSON_CreateObject();
	cJSON* rs = cJSON_AddArrayToObject(st, "refs");
	cJSON* sc = cJSON_AddArrayToObject(st, "scripts");
	for (int i = first; i < last; i++)
		if (refHash(i) != refs[i].baseHash)
		{
			cJSON_AddItemToArray(rs, refState(i));
			n++;
		}
	for (auto& s : scripts)
	{
		if (s.ref < first || s.ref >= last || !s.item.empty())
			continue;
		bool set = !s.running;
		for (float v : s.locals)
			set |= v != 0.0f;
		if (set)
		{
			cJSON_AddItemToArray(sc, scriptState(s));
			n++;
		}
	}
	std::string out;
	if (n)
	{
		char* t = cJSON_PrintUnformatted(st);
		out = t;
		free(t);
	}
	cJSON_Delete(st);
	return out;
}

// What changed in a cell before (a save, or its objects leaving memory), onto its freshly read objects
void World::applyCellState(int c)
{
	LevelCell& lc = cells[c];
	auto found = cellStates.find(lc.file);
	if (found == cellStates.end())
		return;
	cJSON* st = cJSON_Parse(found->second.c_str());
	cellStates.erase(found);
	if (!st)
		return;
	cJSON* dormant = cJSON_CreateObject();
	cJSON* dormantRefs = cJSON_AddArrayToObject(dormant, "refs");
	cJSON* dormantScripts = cJSON_AddArrayToObject(dormant, "scripts");
	auto at = [&](const cJSON* it, const char* key, const char* idKey) {
		int local = (int)num(it, key, -1);
		if (local < 0 || local >= lc.refCount)
			return -1;
		int i = lc.refBase + local;
		// a leveled spot holds what the save says stood there
		if (refs[i].idLower != str(it, idKey) && !refs[i].levList.empty())
			applyLevPick(i, str(it, idKey));
		return refs[i].idLower == str(it, idKey) ? i : -1;   // data re-converted since: skip it
	};
	const cJSON* it;
	int skipped = 0;
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(st, "refs"))
	{
		int i = at(it, "i", "id");
		if (i < 0)
		{
			skipped++;
			cJSON_AddItemToArray(dormantRefs, cJSON_Duplicate(it, true));
		}
		else
		{
			// A moved reference's destination may belong to a disabled ESP. Keep
			// its complete saved state, including the destination cell, until that
			// cell returns. Applying only its position would lose the move on save.
			std::string at = str(it, "at");
			int ac = at.empty() ? -1 : cellIndex(at);
			if (!at.empty() && ac < 0)
			{
				skipped++;
				cJSON_AddItemToArray(dormantRefs, cJSON_Duplicate(it, true));
				refs[i].modOtherHidden = refs[i].modHidden = true;
				continue;
			}
			applyRefState(refs[i], it);
			// Moved to another cell: drawn there from its mesh library
			if (ac >= 0 && ac != refs[i].cell)
			{
				refs[i].at = ac;
				spawned.push_back(i);
				if (cells[ac].live && refs[i].actor >= 0)
					attachSpawned(i);
			}
		}
	}
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(st, "scripts"))
	{
		int i = at(it, "ref", "ref_id");
		const Script* s = game.script(lower(str(it, "name")));
		if (i < 0 || !s)
		{
			skipped++;
			cJSON_AddItemToArray(dormantScripts, cJSON_Duplicate(it, true));
			continue;
		}
		if (refs[i].script < 0 || scripts[refs[i].script].script != s)
		{
			ScriptInstance inst;
			inst.script = s;
			inst.ref = i;
			refs[i].script = scripts.size();
			scripts.push_back(std::move(inst));
		}
		ScriptInstance& inst = scripts[refs[i].script];
		inst.running = num(it, "running", 1) != 0;
		const cJSON* savedLocals = cJSON_GetObjectItem(it, "locals");
		inst.locals.assign(std::max(s->localNames.size(), (size_t)cJSON_GetArraySize(savedLocals)), 0.0f);
		readFloats(savedLocals, inst.locals.data(), inst.locals.size());
	}
	if (skipped)
	{
		char* text = cJSON_PrintUnformatted(dormant);
		if (text)
		{
			dormantCellStates[lc.file] = text;
			free(text);
		}
	}
	cJSON_Delete(dormant);
	cJSON_Delete(st);
	if (skipped)
		logf("save: %s: %d saved entries no longer match the data", lc.file.c_str(), skipped);
}

bool World::saveGame(const char* path) const
{
	cJSON* root = cJSON_CreateObject();
	cJSON_AddNumberToObject(root, "version", compactSave ? 2 : kSaveVersion);
	cJSON_AddStringToObject(root, "cell", cells[current].file.c_str());     // unique, unlike outdoor names
	cJSON_AddItemToObject(root, "feet", floats(player.feet, 3));
	cJSON_AddNumberToObject(root, "yaw", player.yaw);
	cJSON_AddNumberToObject(root, "pitch", player.pitch);
	cJSON_AddNumberToObject(root, "time", time);
	cJSON_AddNumberToObject(root, "hour", gameHour);
	cJSON_AddNumberToObject(root, "controls", controlsEnabled);
	cJSON_AddNumberToObject(root, "jumping", jumpingEnabled);
	cJSON_AddNumberToObject(root, "fighting", fightingEnabled);
	cJSON_AddNumberToObject(root, "magic", magicEnabled);
	cJSON_AddNumberToObject(root, "controlsoff", controlsOff);
	cJSON_AddNumberToObject(root, "menus", menusEnabled);
	cJSON* leveledChanges = cJSON_AddObjectToObject(root, "leveled_changes");
	for (const auto& changed : originalLeveled)
	{
		auto list = game.leveled.find(changed.first);
		if (list == game.leveled.end()) continue;
		cJSON* entries = cJSON_AddArrayToObject(leveledChanges, changed.first.c_str());
		for (const auto& item : list->second.entries)
		{
			cJSON* pair = cJSON_CreateArray();
			cJSON_AddItemToArray(pair, cJSON_CreateNumber(item.first));
			cJSON_AddItemToArray(pair, cJSON_CreateString(item.second.c_str()));
			cJSON_AddItemToArray(entries, pair);
		}
	}

	cJSON* st = cJSON_AddObjectToObject(root, "stats");
	cJSON_AddStringToObject(st, "name", stats.name.c_str());
	cJSON_AddStringToObject(st, "race", stats.race.c_str());
	cJSON_AddStringToObject(st, "class", stats.cls.c_str());
	if (stats.cls == kCustomClassId && validCustomClass(stats.customClass))
	{
		const ClassDef& c = stats.customClass;
		cJSON* made = cJSON_AddObjectToObject(st, "custom_class");
		cJSON_AddStringToObject(made, "name", c.name.c_str());
		cJSON_AddStringToObject(made, "description", c.desc.c_str());
		cJSON_AddNumberToObject(made, "specialization", c.specialization);
		cJSON* attrs = cJSON_AddArrayToObject(made, "attributes");
		for (int v : c.attributes) cJSON_AddItemToArray(attrs, cJSON_CreateNumber(v));
		cJSON* major = cJSON_AddArrayToObject(made, "major");
		cJSON* minor = cJSON_AddArrayToObject(made, "minor");
		for (int v : c.major) cJSON_AddItemToArray(major, cJSON_CreateNumber(v));
		for (int v : c.minor) cJSON_AddItemToArray(minor, cJSON_CreateNumber(v));
	}

	cJSON_AddStringToObject(st, "birthsign", stats.birthsign.c_str());
	cJSON_AddNumberToObject(st, "female", stats.female);
	float bars[6] = { stats.health, stats.healthMax, stats.magicka, stats.magickaMax, stats.fatigue, stats.fatigueMax };
	cJSON_AddItemToObject(st, "bars", floats(bars, 6));
	cJSON_AddNumberToObject(st, "level", stats.level);
	cJSON_AddNumberToObject(st, "level_progress", stats.levelProgress);
	cJSON_AddBoolToObject(st, "skill_tracker_ready", stats.skillTrackerReady);
	cJSON_AddItemToObject(st, "skill_level_start", cJSON_CreateIntArray(stats.skillLevelStart, 27));
	cJSON_AddNumberToObject(st, "health_bonus", stats.healthBonus);
	cJSON_AddItemToObject(st, "skill_progress", floats(stats.skillProgress, 27));
	cJSON_AddItemToObject(st, "skill_bonus", cJSON_CreateIntArray(stats.skillBonus, 27));
	cJSON_AddItemToObject(st, "attr_bonus", cJSON_CreateIntArray(stats.attrBonus, 8));
	cJSON_AddItemToObject(st, "attr_ups", cJSON_CreateIntArray(stats.attrSkillUps, 8));
	cJSON* levelHistory = cJSON_AddArrayToObject(st, "level_history");
	for (const LevelGainRecord& record : stats.levelHistory)
	{
		cJSON* entry = cJSON_CreateObject();
		cJSON_AddNumberToObject(entry, "level", record.level);
		cJSON_AddItemToObject(entry, "skills", cJSON_CreateIntArray(record.skills, 27));
		cJSON_AddItemToObject(entry, "attr_ups", cJSON_CreateIntArray(record.attrUps, 8));
		cJSON_AddItemToObject(entry, "picked", cJSON_CreateIntArray(record.picked, 3));
		cJSON_AddItemToObject(entry, "bonuses", cJSON_CreateIntArray(record.bonuses, 3));
		cJSON_AddItemToArray(levelHistory, entry);
	}
	cJSON_AddItemToObject(st, "attr_damage", floats(stats.attrDamage, 8));
	cJSON_AddItemToObject(st, "skill_damage", floats(stats.skillDamage, 27));
	cJSON_AddItemToObject(root, "last_outside", floats(lastOutside, 3));    // (jail / Intervention from inside)
	const std::string markedFile = markCell >= 0 && markCell < (int)cells.size() ? cells[markCell].file : markFile;
	if (!markedFile.empty())
	{
		cJSON* mark = cJSON_AddObjectToObject(root, "mark");
		cJSON_AddStringToObject(mark, "cell", markedFile.c_str());
		cJSON_AddItemToObject(mark, "pos", floats(markPos, 3));
		cJSON_AddNumberToObject(mark, "yaw", markYaw);
	}
	cJSON* books = cJSON_AddArrayToObject(st, "books_read");
	for (auto& b : stats.booksRead)
		cJSON_AddItemToArray(books, cJSON_CreateString(b.c_str()));
	cJSON* sp = cJSON_AddArrayToObject(st, "spells");
	for (auto& s : stats.spells)
		cJSON_AddItemToArray(sp, cJSON_CreateString(s.c_str()));
	cJSON_AddStringToObject(st, "selected_spell", stats.selectedSpell.c_str());
	cJSON_AddStringToObject(st, "head", stats.head.c_str());
	cJSON_AddStringToObject(st, "hair", stats.hair.c_str());
	cJSON* qk = cJSON_AddArrayToObject(st, "quick_keys");
	for (auto& q : stats.quickKeys)
		cJSON_AddItemToArray(qk, cJSON_CreateString(q.c_str()));
	cJSON* pu = cJSON_AddObjectToObject(st, "powers_used");
	for (auto& p : stats.powerUsedDay)
		cJSON_AddNumberToObject(pu, p.first.c_str(), p.second);
	cJSON_AddNumberToObject(root, "bounty", bounty);
	cJSON_AddNumberToObject(root, "pc_vision_bonus", pcVisionBonus);
	cJSON_AddNumberToObject(root, "arrest_declined", arrestDeclined);
	cJSON_AddBoolToObject(root, "no_teleport", teleportDisabled);
	cJSON* le = cJSON_AddObjectToObject(root, "lazy_enabled");
	for (auto& e : lazyEnabled)
		cJSON_AddBoolToObject(le, e.first.c_str(), e.second);
	cJSON* tl = cJSON_AddObjectToObject(root, "topic_log");
	for (auto& t : topicLog)
	{
		cJSON* a = cJSON_AddArrayToObject(tl, t.first.c_str());
		for (auto& l : t.second)
			cJSON_AddItemToArray(a, cJSON_CreateString(l.c_str()));
	}
	cJSON* ci = cJSON_AddArrayToObject(root, "cleared_infos");
	for (auto& c : clearedInfos)
		cJSON_AddItemToArray(ci, cJSON_CreateString(c.c_str()));
	cJSON* cr = cJSON_AddObjectToObject(root, "cell_respawn");
	for (auto& c : cellRespawnAt)
		cJSON_AddNumberToObject(cr, c.first.c_str(), c.second);
	cJSON* cl = cJSON_AddObjectToObject(root, "cell_levels");
	for (auto& c : cellLevel)
		cJSON_AddNumberToObject(cl, c.first.c_str(), c.second);
	cJSON* wx = cJSON_AddObjectToObject(root, "weather");
	cJSON_AddNumberToObject(wx, "now", weatherNow);
	cJSON_AddNumberToObject(wx, "next", weatherNext);
	cJSON_AddNumberToObject(wx, "blend", weatherBlend);
	cJSON_AddNumberToObject(wx, "queued", weatherQueued);
	cJSON_AddNumberToObject(wx, "timer", weatherTimer);
	cJSON_AddStringToObject(wx, "region", weatherRegion.c_str());
	cJSON* fw = cJSON_AddObjectToObject(wx, "forced");
	for (auto& f : forcedWeather)
		cJSON_AddNumberToObject(fw, f.first.c_str(), f.second);
	cJSON* rc = cJSON_AddObjectToObject(wx, "chances");
	for (auto& r : regionChances)
		cJSON_AddItemToObject(rc, r.first.c_str(), cJSON_CreateIntArray(r.second.data(), r.second.size()));
	// Save-local items imported from an owned content file that the data converter
	// did not need in the world. They reuse existing artwork and never change pack files.
	cJSON* tools = cJSON_AddArrayToObject(root, "imported_objects");
	for (const auto& id : importedObjects)
	{
		const Object* item = game.object(id);
		if (!item) continue;
		cJSON* entry = cJSON_CreateObject();
		cJSON_AddStringToObject(entry, "id", item->id.c_str());
		cJSON_AddStringToObject(entry, "base", item->iconBase.c_str());
		cJSON_AddStringToObject(entry, "name", item->name.c_str());
		cJSON_AddNumberToObject(entry, "quality", item->quality);
		cJSON_AddNumberToObject(entry, "uses", item->uses);
		cJSON_AddNumberToObject(entry, "weight", item->weight);
		cJSON_AddNumberToObject(entry, "value", item->value);
		cJSON_AddNumberToObject(entry, "subtype", item->subtype);
		cJSON_AddNumberToObject(entry, "health", item->health);
		cJSON_AddNumberToObject(entry, "speed", item->speed);
		cJSON_AddNumberToObject(entry, "reach", item->reach);
		cJSON_AddNumberToObject(entry, "enchant", item->enchant);
		cJSON_AddNumberToObject(entry, "flags", item->flags);
		int damage[6] = { item->chop[0], item->chop[1], item->slash[0], item->slash[1], item->thrust[0], item->thrust[1] };
		cJSON_AddItemToObject(entry, "damage", cJSON_CreateIntArray(damage, 6));
		cJSON_AddItemToArray(tools, entry);
	}
	// Items the player enchanted: their enchantment and what they were made from
	cJSON* madeIt = cJSON_AddArrayToObject(root, "made_items");
	for (auto& id : madeItems)
	{
		const Object* o = game.object(id);
		auto en = o ? game.spells.find(o->ench) : game.spells.end();
		if (!o || en == game.spells.end())
			continue;
		cJSON* p = cJSON_CreateObject();
		cJSON_AddStringToObject(p, "id", id.c_str());
		cJSON_AddStringToObject(p, "base", o->iconBase.c_str());
		cJSON_AddStringToObject(p, "name", o->name.c_str());
		cJSON_AddNumberToObject(p, "value", o->value);
		cJSON_AddStringToObject(p, "ench", o->ench.c_str());
		cJSON_AddNumberToObject(p, "type", en->second.type);
		cJSON_AddNumberToObject(p, "cost", en->second.cost);
		cJSON_AddNumberToObject(p, "charge", en->second.charge);
		cJSON* ef = cJSON_AddArrayToObject(p, "effects");
		for (auto& e : en->second.effects)
		{
			int v[7] = { e.effect, e.skill, e.attribute, e.min, e.max, e.duration, e.range };
			cJSON_AddItemToArray(ef, cJSON_CreateIntArray(v, 7));
		}
		cJSON_AddItemToArray(madeIt, p);
	}
	// Spells the player made
	cJSON* made = cJSON_AddArrayToObject(root, "made_spells");
	for (auto& id : madeSpells)
	{
		auto sp = game.spells.find(id);
		if (sp == game.spells.end())
			continue;
		cJSON* p = cJSON_CreateObject();
		cJSON_AddStringToObject(p, "id", id.c_str());
		cJSON_AddStringToObject(p, "name", sp->second.name.c_str());
		cJSON_AddNumberToObject(p, "cost", sp->second.cost);
		cJSON* ef = cJSON_AddArrayToObject(p, "effects");
		for (auto& e : sp->second.effects)
		{
			int v[7] = { e.effect, e.skill, e.attribute, e.min, e.max, e.duration, e.range };
			cJSON_AddItemToArray(ef, cJSON_CreateIntArray(v, 7));
		}
		cJSON_AddItemToArray(made, p);
	}
	// Potions the player made: their objects, so the inventory's ids find them again
	cJSON* potions = cJSON_AddArrayToObject(root, "potions");
	for (auto& id : brewed)
		if (const Object* o = game.object(id))
		{
			cJSON* p = cJSON_CreateObject();
			cJSON_AddStringToObject(p, "id", o->id.c_str());
			cJSON_AddStringToObject(p, "name", o->name.c_str());
			cJSON_AddNumberToObject(p, "value", o->value);
			cJSON_AddNumberToObject(p, "weight", o->weight);
			cJSON_AddStringToObject(p, "icon", o->icon.c_str());
			cJSON_AddNumberToObject(p, "icon_ix", o->iconIx);
			cJSON* ef = cJSON_AddArrayToObject(p, "effects");
			for (auto& e : o->effects)
			{
				int v[5] = { e.effect, e.skill, e.attribute, e.min, e.duration };
				cJSON_AddItemToArray(ef, cJSON_CreateIntArray(v, 5));
			}
			cJSON_AddItemToArray(potions, p);
		}
	cJSON* stolenOwners = cJSON_AddObjectToObject(root, "stolen_from");
	for (auto& s : stolenFrom)
	{
		cJSON* a = cJSON_AddArrayToObject(stolenOwners, s.first.c_str());
		for (auto& o : s.second)
			cJSON_AddItemToArray(a, cJSON_CreateString(o.c_str()));
	}
	cJSON* stolenItems = cJSON_AddObjectToObject(root, "stolen");
	for (auto& s : stolen)
		cJSON_AddNumberToObject(stolenItems, s.first.c_str(), s.second);
	cJSON_AddNumberToObject(root, "reputation", pcReputation);
	cJSON* fr = cJSON_AddObjectToObject(root, "faction_ranks");
	for (auto& f : pcRank)
		cJSON_AddNumberToObject(fr, f.first.c_str(), f.second);
	cJSON* fp = cJSON_AddObjectToObject(root, "faction_rep");
	for (auto& f : pcFacRep)
		cJSON_AddNumberToObject(fp, f.first.c_str(), f.second);
	cJSON_AddNumberToObject(root, "corprus_since", corprusSince);
	if (std::any_of(std::begin(corprusGains), std::end(corprusGains), [](int n) { return n != 0; }))
		cJSON_AddItemToObject(root, "corprus_gains", cJSON_CreateIntArray(corprusGains, 8));
	cJSON* mk = cJSON_AddArrayToObject(root, "map_known");
	for (auto& m : mapKnown)
		cJSON_AddItemToArray(mk, cJSON_CreateString(m.c_str()));
	cJSON* mn = cJSON_AddArrayToObject(root, "map_notes");
	for (auto& m : mapNotes)
	{
		cJSON* n = cJSON_CreateObject();
		cJSON_AddNumberToObject(n, "x", m.x);
		cJSON_AddNumberToObject(n, "y", m.y);
		cJSON_AddStringToObject(n, "text", m.text.c_str());
		if (!m.quest.empty()) cJSON_AddStringToObject(n, "quest", m.quest.c_str());
		if (!m.cell.empty()) cJSON_AddStringToObject(n, "cell", m.cell.c_str());
		cJSON_AddItemToArray(mn, n);
	}
	cJSON* mc = cJSON_AddArrayToObject(root, "map_cells");
	for (int k : mapCells)
		cJSON_AddItemToArray(mc, cJSON_CreateNumber(k));
	// (one hex digit a square)
	cJSON* fog = cJSON_AddObjectToObject(root, "map_fog");
	for (auto& f : mapFog)
	{
		std::string hex(f.second.size(), '0');
		for (size_t k = 0; k < f.second.size(); k++)
			hex[k] = "0123456789abcdef"[f.second[k] & 15];
		cJSON_AddStringToObject(fog, f.first.c_str(), hex.c_str());
	}
	cJSON* ex = cJSON_AddArrayToObject(root, "expelled");
	for (auto& f : pcExpelled)
		cJSON_AddItemToArray(ex, cJSON_CreateString(f.c_str()));
	cJSON* fre = cJSON_AddObjectToObject(root, "faction_reactions");
	for (auto& f : factionReactions)
		cJSON_AddNumberToObject(fre, f.first.c_str(), f.second);

	cJSON* inv = cJSON_AddArrayToObject(root, "inventory");
	for (auto& it : inventory)
	{
		cJSON* o = cJSON_CreateObject();
		cJSON_AddStringToObject(o, "id", it.id.c_str());
		cJSON_AddNumberToObject(o, "count", it.count);
		cJSON_AddNumberToObject(o, "equipped", it.equipped);
		if (it.condition >= 0)
			cJSON_AddNumberToObject(o, "condition", it.condition);
		if (!it.soul.empty())
			cJSON_AddStringToObject(o, "soul", it.soul.c_str());
		if (it.charge >= 0.0f)
			cJSON_AddNumberToObject(o, "charge", it.charge);
		if (it.equipped && !it.constantKey.empty())
		{
			cJSON_AddStringToObject(o, "constant_key", it.constantKey.c_str());
			cJSON* values = cJSON_AddArrayToObject(o, "constant_effects");
			for (float value : it.constantEffects) cJSON_AddItemToArray(values, cJSON_CreateNumber(value));
		}
		cJSON_AddItemToArray(inv, o);
	}
	cJSON* jl = cJSON_AddArrayToObject(root, "journal");
	for (auto& j : journal)
	{
		cJSON* o = cJSON_CreateObject();
		cJSON_AddStringToObject(o, "quest", j.quest.c_str());
		cJSON_AddNumberToObject(o, "index", j.index);
		cJSON_AddStringToObject(o, "text", j.text.c_str());
		cJSON_AddItemToArray(jl, o);
	}
	cJSON* ji = cJSON_AddObjectToObject(root, "journal_index");
	for (auto& q : journalIndex)
		cJSON_AddNumberToObject(ji, q.first.c_str(), q.second);
	cJSON* qf = cJSON_AddArrayToObject(root, "quests_finished");
	for (auto& q : questFinished)
		cJSON_AddItemToArray(qf, cJSON_CreateString(q.c_str()));
	cJSON* cm = cJSON_AddArrayToObject(root, "completion_manual");
	for (auto& q : completionManual)
		cJSON_AddItemToArray(cm, cJSON_CreateString(q.c_str()));
	cJSON_AddStringToObject(root, "tracked_quest", (trackedQuest.empty() ? dormantTrackedQuest : trackedQuest).c_str());
	cJSON_AddStringToObject(root, "tracked_lead_quest", trackedLeadQuest.c_str());
	cJSON_AddStringToObject(root, "tracked_lead_id", trackedLeadId.c_str());
	cJSON_AddStringToObject(root, "tracked_lead_cell", trackedLeadCell.c_str());
	cJSON_AddNumberToObject(root, "tracked_lead_stage", trackedLeadStage);
	cJSON_AddNumberToObject(root, "tracked_lead_index", trackedLeadIndex);
	cJSON* topics = cJSON_AddArrayToObject(root, "topics");
	for (auto& t : knownTopics)
		cJSON_AddItemToArray(topics, cJSON_CreateString(t.c_str()));
	cJSON* gl = cJSON_AddObjectToObject(root, "globals");
	for (auto& g : globals)
		cJSON_AddNumberToObject(gl, g.first.c_str(), g.second);

	// Objects are named by cell file + index within the cell: cells are read on demand, so the
	// global index differs from session to session. Only changed ones; cells out of memory: as stored
	cJSON* rs = cJSON_AddArrayToObject(root, "refs");
	cJSON* sc = cJSON_AddArrayToObject(root, "scripts");
	for (auto& lc : cells)
		if (lc.refsLoaded)
			for (int i = lc.refBase; i < lc.refBase + lc.refCount; i++)
				if (refHash(i) != refs[i].baseHash)
					cJSON_AddItemToArray(rs, refState(i));
	for (auto& sc0 : scripts)
		if (sc0.ref < 0 || sc0.ref >= (int)refs.size() || !refs[sc0.ref].spawnedRef)
			cJSON_AddItemToArray(sc, scriptState(sc0));
	for (const std::string& raw : dormantScriptStates)
		if (cJSON* saved = cJSON_Parse(raw.c_str()))
			cJSON_AddItemToArray(sc, saved);
	auto appendCellState = [&](const std::string& raw) {
		cJSON* st = cJSON_Parse(raw.c_str());
		if (!st) return;
		cJSON* a;
		while ((a = cJSON_DetachItemFromArray(cJSON_GetObjectItem(st, "refs"), 0)))
			cJSON_AddItemToArray(rs, a);
		while ((a = cJSON_DetachItemFromArray(cJSON_GetObjectItem(st, "scripts"), 0)))
			cJSON_AddItemToArray(sc, a);
		cJSON_Delete(st);
	};
	if (compactSave)
	{
		// Keep unloaded cell snapshots out of the CJSON tree. A late imported
		// character can have tens of thousands of refs while only nine cells draw.
		cJSON* packed = cJSON_AddArrayToObject(root, "cell_states");
		auto add = [&](const auto& states) {
			for (const auto& stored : states)
			{
				cJSON* entry = cJSON_CreateObject();
				cJSON_AddStringToObject(entry, "cell", stored.first.c_str());
				cJSON_AddItemToObject(entry, "state", cJSON_CreateStringReference(stored.second.c_str()));
				cJSON_AddItemToArray(packed, entry);
			}
		};
		add(cellStates); add(dormantCellStates);
	}
	else
	{
		for (auto& stored : cellStates) appendCellState(stored.second);
		for (auto& stored : dormantCellStates) appendCellState(stored.second);
	}
	// Spell effects still running on the player (summons come back beside them on loading)
	cJSON* fx = cJSON_AddArrayToObject(root, "effects");
	for (auto& e : effects)
	{
		cJSON* o = cJSON_CreateObject();
		cJSON_AddNumberToObject(o, "e", e.effect);
		cJSON_AddNumberToObject(o, "attr", e.attribute);
		cJSON_AddNumberToObject(o, "skill", e.skill);
		cJSON_AddNumberToObject(o, "mag", e.magnitude);
		cJSON_AddNumberToObject(o, "left", e.remaining);
		cJSON_AddStringToObject(o, "src", e.source.c_str());
		if (e.ref >= 0 && e.ref < (int)refs.size())
			cJSON_AddStringToObject(o, "summon", refs[e.ref].idLower.c_str());
		if (!e.item.empty())
			cJSON_AddStringToObject(o, "item", e.item.c_str());
		if (!e.prev.empty())
			cJSON_AddStringToObject(o, "prev", e.prev.c_str());
		cJSON_AddItemToArray(fx, o);
	}
	// Creatures placed by scripts (not summons): in memory, and those waiting for their cell
	cJSON* placed = cJSON_AddArrayToObject(root, "placed");
	auto addPlaced = [&](const std::string& id, const std::string& cell, const float* pos, float yaw, float health,
		bool dead, bool hasScriptState, bool scriptRunning, const std::vector<float>& scriptLocals) {
		cJSON* o = cJSON_CreateObject();
		cJSON_AddStringToObject(o, "id", id.c_str());
		cJSON_AddStringToObject(o, "c", cell.c_str());
		cJSON_AddItemToObject(o, "pos", floats(pos, 3));
		cJSON_AddNumberToObject(o, "yaw", yaw);
		cJSON_AddNumberToObject(o, "health", health);
		cJSON_AddNumberToObject(o, "dead", dead);
		if (hasScriptState)
		{
			cJSON_AddNumberToObject(o, "script_running", scriptRunning);
			cJSON_AddItemToObject(o, "script_locals", floats(scriptLocals.data(), scriptLocals.size()));
		}
		cJSON_AddItemToArray(placed, o);
	};
	for (int i : spawned)
		if (refs[i].spawnedRef && !refs[i].ally && !refs[i].dropped)
		{
			int si = refs[i].script;
			static const std::vector<float> empty;
			addPlaced(refs[i].idLower, cells[refs[i].cell].file, refs[i].pos, refs[i].rot[2], refs[i].health,
				refs[i].dead, si >= 0, si < 0 || scripts[si].running, si < 0 ? empty : scripts[si].locals);
		}
	for (auto& p : pendingSpawns)
		addPlaced(p.id, p.cell, p.pos, p.yaw, p.health, p.dead, p.hasScriptState, p.scriptRunning, p.scriptLocals);
	// Dropped items: in memory, and those waiting for their cell
	cJSON* dr = cJSON_AddArrayToObject(root, "dropped");
	auto addDropped = [&](const InventoryItem& it, const std::string& cell, const float* pos, float yaw) {
		cJSON* o = cJSON_CreateObject();
		cJSON_AddStringToObject(o, "id", it.id.c_str());
		cJSON_AddNumberToObject(o, "n", it.count);
		if (it.condition >= 0)
			cJSON_AddNumberToObject(o, "cond", it.condition);
		if (!it.soul.empty())
			cJSON_AddStringToObject(o, "soul", it.soul.c_str());
		if (it.charge >= 0.0f)
			cJSON_AddNumberToObject(o, "charge", it.charge);
		cJSON_AddStringToObject(o, "c", cell.c_str());
		cJSON_AddItemToObject(o, "pos", floats(pos, 3));
		cJSON_AddNumberToObject(o, "yaw", yaw);
		cJSON_AddItemToArray(dr, o);
	};
	for (int i : spawned)
		if (refs[i].dropped && !refs[i].pickedUp && refs[i].cell >= 0)
			addDropped({ refs[i].idLower, refs[i].count, false, refs[i].dropState.condition, refs[i].dropState.soul,
				refs[i].dropState.charge }, cells[refs[i].cell].file, refs[i].pos, refs[i].rot[2]);
	for (auto& d : droppedWaiting)
		addDropped(d.item, d.cell, d.pos, d.yaw);
	cJSON* dc = cJSON_AddObjectToObject(root, "dead_counts");
	for (auto& d : deadCounts)
		cJSON_AddNumberToObject(dc, d.first.c_str(), d.second);

	// Write to a temporary file first so a failed write never destroys the previous save
	std::string tmp = std::string(path) + ".tmp";
	MarkScope mark("save write");
	FILE* f = fopen(tmp.c_str(), "wb");
	bool ok = f && fwrite("MWZ1\0\0\0\0", 1, 8, f) == 8;
	const char* failAt = ok ? "" : "open/header";
	if (ok)
	{
		SaveStream stream{ f };
		bool compressed = deflateInit(&stream.z, 6) == Z_OK;
		if (!compressed)
		{
			// A full cell can leave too little contiguous heap for zlib's working
			// buffers. Plain JSON is an existing readable save format.
			fclose(f);
			f = fopen(tmp.c_str(), "wb");
			stream.file = f;
			stream.compressed = false;
			ok = f != nullptr;
			if (!ok) failAt = "plain fallback open";
			else logf("save: compression unavailable, writing plain JSON for %s", path);
		}
		if (ok)
		{
			ok = stream.node(root);
			if (!ok) failAt = "JSON stream";
			if (ok) ok = stream.finish();
			if (!ok && !*failAt) failAt = "stream finish";
			if (compressed) deflateEnd(&stream.z);
		}
		if (ok && compressed)
		{
			ok = fseek(f, 4, SEEK_SET) == 0 && fwrite(&stream.raw, 1, 4, f) == 4;
			if (!ok) failAt = "header length";
		}
	}
	cJSON_Delete(root);
	if (f && fclose(f) != 0) { ok = false; failAt = "close"; }
	if (ok)
	{
		std::string backup = std::string(path) + ".bak";
		bool hadOld = false;
		if (FILE* old = fopen(path, "rb")) { hadOld = true; fclose(old); }
		if (hadOld)
		{
			remove(backup.c_str());
			ok = rename(path, backup.c_str()) == 0;
			if (!ok) failAt = "backup old";
		}
		if (ok)
		{
			ok = rename(tmp.c_str(), path) == 0;
			if (!ok)
			{
				failAt = "rename";
				if (hadOld && rename(backup.c_str(), path) != 0)
					logf("save: previous save remains at %s", backup.c_str());
			}
			else if (hadOld)
				remove(backup.c_str());
		}
	}
	if (!ok)
		remove(tmp.c_str());
	if (!ok) logf("save: failed at %s for %s", failAt, path);
	logf("save: %s %s (%s)", path, ok ? "written" : "FAILED", cellName().c_str());
	if (ok)
		writeSaveMeta(path, stats.name, cellName(), stats.level, osGetTime());
	return ok;
}

static cJSON* readSave(const char* path)
{
	const size_t bytes = zDecodedBytes(path);
	if (!bytes || bytes > 64 * 1024 * 1024) return nullptr;
	bool linear = false;
	// Keep a large temporary inflate buffer out of the fragmented ordinary heap.
	// The parsed tree still uses ordinary memory and the buffer is released here.
	char* text = bytes > 2 * 1024 * 1024 ? zreadAllPreferLinear(path, nullptr, &linear) : zreadAll(path);
	if (!text)
		return nullptr;
	cJSON* root = cJSON_Parse(text);
	if (linear) linearFree(text); else free(text);
	if (root && num(root, "version") != kSaveVersion && num(root, "version") != 2)
	{
		logf("save: %s has version %d, ignored", path, (int)num(root, "version"));
		cJSON_Delete(root);
		return nullptr;
	}
	return root;
}

std::string World::savedCell(const char* path)
{
	cJSON* root = readSave(path);
	std::string cell = root ? str(root, "cell") : "";
	cJSON_Delete(root);
	return cell;
}

bool World::applySave(const char* path, bool keepPosition)
{
	logf("save: applying %s", path);
	cJSON* root = readSave(path);
	if (!root)
		return false;
	compactSave = num(root, "version") == 2;
	++game.appearanceRevision;
	const cJSON* it;
	// A session can load another save after scripts edited lists: restore the data pack first.
	for (const auto& changed : originalLeveled)
		game.leveled[changed.first] = changed.second;
	originalLeveled.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "leveled_changes"))
	{
		if (!it->string || !cJSON_IsArray(it)) continue;
		std::string id = lower(it->string);
		auto list = game.leveled.find(id);
		if (list == game.leveled.end() || cJSON_GetArraySize(it) > 2048) continue;
		std::vector<std::pair<int, std::string>> entries;
		const cJSON* pair;
		bool valid = true;
		cJSON_ArrayForEach(pair, it)
		{
			const cJSON* level = cJSON_GetArrayItem(pair, 0);
			const cJSON* entry = cJSON_GetArrayItem(pair, 1);
			if (!cJSON_IsNumber(level) || level->valueint < 0 || level->valueint > 65535
				|| !cJSON_IsString(entry) || strlen(entry->valuestring) > 128)
			{ valid = false; break; }
			entries.emplace_back(level->valueint, lower(entry->valuestring));
		}
		if (!valid) continue;
		originalLeveled.emplace(id, list->second);
		list->second.entries = std::move(entries);
	}
	if (!keepPosition)
	{
		readFloats(cJSON_GetObjectItem(root, "feet"), player.feet, 3);
		player.yaw = num(root, "yaw");
		player.pitch = num(root, "pitch");
	}
	player.vz = 0.0f;
	player.fallTop = player.feet[2];            // a load isn't a fall (it began at 0: a drop to the floor of a deep cell)
	player.landedFall = 0.0f;
	time = num(root, "time");
	gameHour = num(root, "hour", 9.0);
	dayCounted = -1;                    // (the calendar globals come from the save: no days to move them for)
	hourWritten = -1.0f;
	controlsEnabled = num(root, "controls", 1) != 0;
	jumpingEnabled = num(root, "jumping", 1) != 0;
	// (a save without these is from before they were kept: fighting and magic on, as for controls)
	fightingEnabled = num(root, "fighting", 1) != 0;
	magicEnabled = num(root, "magic", 1) != 0;
	controlsOff = (unsigned)num(root, "controlsoff");
	moveFlags.clear();
	forceSneak = false;
	menusEnabled = (unsigned)num(root, "menus");

	const cJSON* st = cJSON_GetObjectItem(root, "stats");
	stats.name = str(st, "name");
	stats.race = str(st, "race");
	stats.cls = str(st, "class");
	stats.customClass = ClassDef{};
	if (stats.cls == kCustomClassId)
	{
		const cJSON* made = cJSON_GetObjectItem(st, "custom_class");
		ClassDef c = {}; c.id = kCustomClassId; c.playable = true;
		c.name = str(made, "name"); c.desc = str(made, "description");
		c.specialization = (int)num(made, "specialization", -1);
		auto readClassArray = [](const cJSON* a, int* values, int count) {
			if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) != count) return false;
			for (int i = 0; i < count; ++i) {
				const cJSON* item = cJSON_GetArrayItem(a, i);
				if (!cJSON_IsNumber(item)) return false;
				values[i] = item->valueint;
			}
			return true;
		};
		if (readClassArray(cJSON_GetObjectItem(made, "attributes"), c.attributes, 2)
			&& readClassArray(cJSON_GetObjectItem(made, "major"), c.major, 5)
			&& readClassArray(cJSON_GetObjectItem(made, "minor"), c.minor, 5) && validCustomClass(c))
			stats.customClass = c;
		else { cJSON_Delete(root); logf("save: invalid custom class, refused"); return false; }
	}

	stats.birthsign = str(st, "birthsign");
	stats.female = num(st, "female") != 0;
	stats.level = (int)num(st, "level", 1);
	stats.levelProgress = (int)num(st, "level_progress");
	stats.skillTrackerReady = cJSON_IsTrue(cJSON_GetObjectItem(st, "skill_tracker_ready"));
	stats.healthBonus = num(st, "health_bonus");
	readFloats(cJSON_GetObjectItem(st, "skill_progress"), stats.skillProgress, 27);
	auto readInts = [](const cJSON* a, int* out, int n) {
		for (int i = 0; i < n && i < cJSON_GetArraySize(a); i++)
			out[i] = cJSON_GetArrayItem(a, i)->valueint;
	};
	readInts(cJSON_GetObjectItem(st, "skill_level_start"), stats.skillLevelStart, 27);
	readInts(cJSON_GetObjectItem(st, "skill_bonus"), stats.skillBonus, 27);
	readInts(cJSON_GetObjectItem(st, "attr_bonus"), stats.attrBonus, 8);
	readInts(cJSON_GetObjectItem(st, "attr_ups"), stats.attrSkillUps, 8);
	stats.levelHistory.clear();
	const cJSON* levelHistory = cJSON_GetObjectItem(st, "level_history");
	cJSON* entry = nullptr;
	cJSON_ArrayForEach(entry, levelHistory)
	{
		if (stats.levelHistory.size() >= 128) break;
		if (!cJSON_IsObject(entry)) continue;
		LevelGainRecord record;
		record.level = (int)num(entry, "level");
		if (record.level < 2 || record.level > stats.level) continue;
		readInts(cJSON_GetObjectItem(entry, "skills"), record.skills, 27);
		readInts(cJSON_GetObjectItem(entry, "attr_ups"), record.attrUps, 8);
		readInts(cJSON_GetObjectItem(entry, "picked"), record.picked, 3);
		readInts(cJSON_GetObjectItem(entry, "bonuses"), record.bonuses, 3);
		for (int& skill : record.skills) skill = std::max(0, std::min(skill, 100));
		for (int& gain : record.attrUps) gain = std::max(0, std::min(gain, 100));
		for (int& pick : record.picked) if (pick < 0 || pick >= 8) pick = -1;
		for (int& bonus : record.bonuses) bonus = std::max(0, std::min(bonus, 100));
		stats.levelHistory.push_back(record);
	}
	memset(stats.attrDamage, 0, sizeof(stats.attrDamage));
	memset(stats.skillDamage, 0, sizeof(stats.skillDamage));
	readFloats(cJSON_GetObjectItem(st, "attr_damage"), stats.attrDamage, 8);
	readFloats(cJSON_GetObjectItem(st, "skill_damage"), stats.skillDamage, 27);
	memset(lastOutside, 0, sizeof(lastOutside));
	readFloats(cJSON_GetObjectItem(root, "last_outside"), lastOutside, 3);
	markCell = -1;
	markFile.clear();
	if (const cJSON* mark = cJSON_GetObjectItem(root, "mark"))
	{
		markFile = str(mark, "cell");
		markCell = cellIndex(markFile);
		readFloats(cJSON_GetObjectItem(mark, "pos"), markPos, 3);
		markYaw = num(mark, "yaw");
	}
	stats.booksRead.clear();
	const cJSON* book;
	cJSON_ArrayForEach(book, cJSON_GetObjectItem(st, "books_read"))
		if (cJSON_IsString(book))
			stats.booksRead.insert(book->valuestring);
	stats.spells.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(st, "spells"))
		if (cJSON_IsString(it))
			stats.spells.push_back(it->valuestring);
	stats.selectedSpell = str(st, "selected_spell");
	stats.head = str(st, "head");
	stats.hair = str(st, "hair");
	for (int k = 0; k < 4; k++)
	{
		const cJSON* q = cJSON_GetArrayItem(cJSON_GetObjectItem(st, "quick_keys"), k);
		stats.quickKeys[k] = cJSON_IsString(q) ? q->valuestring : "";
	}
	stats.powerUsedDay.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(st, "powers_used"))
		stats.powerUsedDay[it->string] = it->valueint;
	bounty = (int)num(root, "bounty");
	pcVisionBonus = (float)num(root, "pc_vision_bonus");
	pcReputation = (int)num(root, "reputation");
	pcRank.clear();
	pcFacRep.clear();
	const cJSON* f;
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "faction_ranks"))
		pcRank[f->string] = f->valueint;
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "faction_rep"))
		pcFacRep[f->string] = f->valueint;
	corprusSince = num(root, "corprus_since", -1.0);
	std::fill(std::begin(corprusGains), std::end(corprusGains), 0);
	readInts(cJSON_GetObjectItem(root, "corprus_gains"), corprusGains, 8);
	for (int& gain : corprusGains) gain = std::max(0, gain);
	mapKnown.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "map_known"))
		if (cJSON_IsString(f))
			mapKnown.insert(f->valuestring);
	mapNotes.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "map_notes"))
		if (mapNotes.size() < 128 && cJSON_IsObject(f) && cJSON_IsNumber(cJSON_GetObjectItem(f, "x"))
			&& cJSON_IsNumber(cJSON_GetObjectItem(f, "y")))
		{
			std::string title = str(f, "text");
			if (!title.empty() && title.size() <= 64)
			{
				std::string quest = lower(str(f, "quest"));
				// Keep a note's quest link while its ESP is disabled. It becomes useful again
				// when that quest's journal definition is restored on the next reload.
				std::string cell = lower(str(f, "cell"));
				if (cell.size() > 128 || (!cell.empty() && cell != "@exterior" && cell.rfind("cell:", 0) != 0)) continue;
				MapNote note{ (float)num(f, "x"), (float)num(f, "y"), title, quest };
				note.cell = cell;
				mapNotes.push_back(std::move(note));
			}
		}
	mapFog.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "map_fog"))
		if (cJSON_IsString(f) && strlen(f->valuestring) == (size_t)(kMapFog * kMapFog))
		{
			std::vector<u8>& g = mapFog[f->string];
			g.resize(kMapFog * kMapFog);
			for (int k = 0; k < kMapFog * kMapFog; k++)
			{
				char c = f->valuestring[k];
				g[k] = c >= 'a' ? c - 'a' + 10 : c - '0';
			}
		}
	mapCells.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "map_cells"))
		if (cJSON_IsNumber(f))
			mapCells.insert(f->valueint);
	// A save from before the cells were kept: the named places it knew
	if (!cJSON_GetObjectItem(root, "map_cells"))
		for (auto& c : cells)
			if (!c.interior && !c.name.empty() && mapKnown.count(lower(c.name)))
				mapCells.insert(mapCellKey(c.gx, c.gy));
	pcExpelled.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "expelled"))
		if (cJSON_IsString(f))
			pcExpelled.insert(f->valuestring);
	factionReactions.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "faction_reactions"))
		factionReactions[f->string] = f->valueint;
	arrestDeclined = (int)num(root, "arrest_declined", -1);
	teleportDisabled = cJSON_IsTrue(cJSON_GetObjectItem(root, "no_teleport"));
	lazyEnabled.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "lazy_enabled"))
		lazyEnabled[f->string] = cJSON_IsTrue(f);
	// ones whose cell was read already (the player's)
	for (auto it = lazyEnabled.begin(); it != lazyEnabled.end();)
	{
		int ri = findRef(it->first);
		if (ri < 0)
		{
			++it;
			continue;
		}
		setEnabled(ri, it->second);
		it = lazyEnabled.erase(it);
	}
	topicLog.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "topic_log"))
	{
		const cJSON* l;
		cJSON_ArrayForEach(l, f)
			if (cJSON_IsString(l))
				topicLog[f->string].push_back(l->valuestring);
	}
	clearedInfos.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "cleared_infos"))
		if (cJSON_IsString(f))
			clearedInfos.insert(f->valuestring);
	cellLevel.clear();
	cellRespawnAt.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "cell_respawn"))
		cellRespawnAt[f->string] = (float)f->valuedouble;
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "cell_levels"))
		cellLevel[f->string] = f->valueint;
	if (const cJSON* wx = cJSON_GetObjectItem(root, "weather"))
	{
		weatherNow = (int)num(wx, "now");
		weatherNext = (int)num(wx, "next");
		weatherBlend = (float)num(wx, "blend", 1.0);
		weatherQueued = (int)num(wx, "queued", -1);
		weatherTimer = (float)num(wx, "timer", game.weatherHours);
		weatherSeen = -1.0f;
		weatherCell = -1;
		if (weatherNext != weatherNow && weatherBlend >= 1.0f)
			weatherBlend = 0.0f;
		weatherRegion = str(wx, "region");
		forcedWeather.clear();
		regionChances.clear();
		cJSON_ArrayForEach(f, cJSON_GetObjectItem(wx, "forced"))
			forcedWeather[f->string] = f->valueint;
		cJSON_ArrayForEach(f, cJSON_GetObjectItem(wx, "chances"))
		{
			const cJSON* v;
			cJSON_ArrayForEach(v, f)
				regionChances[f->string].push_back(v->valueint);
		}
	}
	importedObjects.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "imported_objects"))
	{
		if (importedObjects.size() >= 64) break;
		std::string id = lower(str(it, "id")), base = lower(str(it, "base")), name = str(it, "name");
		const Object* original = game.object(base);
		double quality = num(it, "quality", -1), uses = num(it, "uses", -1);
		double weight = num(it, "weight", -1), value = num(it, "value", -1);
		if (id.empty() || id.size() > 128 || name.empty() || name.size() > 256 || !original
			|| (original->type != "PROB" && original->type != "LOCK" && original->type != "REPA"
				&& original->type != "WEAP" && original->type != "CLOT")
			|| id == base || !std::isfinite(quality) || quality < 0 || quality > 1e6
			|| !std::isfinite(uses) || uses < 0 || uses > 1000000 || floor(uses) != uses
			|| !std::isfinite(weight) || weight < 0 || weight > 1e6
			|| !std::isfinite(value) || value < 0 || value > 2147483647 || floor(value) != value)
			continue;
		Object tool = *original;
		tool.id = id; tool.name = name; tool.iconBase = base; tool.script.clear();
		tool.quality = (float)quality; tool.uses = (int)uses; tool.weight = (float)weight; tool.value = (int)value;
		if (original->type == "WEAP" || original->type == "CLOT")
		{
			int subtype = (int)num(it, "subtype", -1), health = (int)num(it, "health");
			double speed = num(it, "speed", 1), reach = num(it, "reach", 1);
			const cJSON* damage = cJSON_GetObjectItem(it, "damage");
			if (subtype != original->subtype || health < 0 || health > 65535
				|| !std::isfinite(speed) || speed < 0 || speed > 100
				|| !std::isfinite(reach) || reach < 0 || reach > 100
				|| !cJSON_IsArray(damage) || cJSON_GetArraySize(damage) != 6) continue;
			bool valid = true;
			for (int k = 0; k < 6; k++)
			{
				const cJSON* value = cJSON_GetArrayItem(damage, k);
				if (!cJSON_IsNumber(value) || value->valuedouble < 0 || value->valuedouble > 255
					|| value->valuedouble != value->valueint) { valid = false; break; }
				(k < 2 ? tool.chop : k < 4 ? tool.slash : tool.thrust)[k % 2] = (u8)value->valueint;
			}
			if (!valid) continue;
			tool.subtype = subtype; tool.health = health; tool.speed = (float)speed; tool.reach = (float)reach;
			tool.enchant = std::clamp((int)num(it, "enchant"), 0, 65535);
			tool.flags = (int)num(it, "flags"); tool.ench.clear(); tool.magic = false;
		}
		const Object* existing = game.object(id);
		// Never overwrite an existing content record with different saved data.
		if (existing && (existing->type != tool.type || existing->name != tool.name || existing->iconBase != base
			|| existing->quality != tool.quality || existing->uses != tool.uses || existing->value != tool.value
			|| existing->weight != tool.weight || existing->health != tool.health || existing->subtype != tool.subtype
			|| existing->speed != tool.speed || existing->reach != tool.reach || existing->enchant != tool.enchant
			|| existing->flags != tool.flags || memcmp(existing->chop, tool.chop, 2)
			|| memcmp(existing->slash, tool.slash, 2) || memcmp(existing->thrust, tool.thrust, 2))) continue;
		game.objects[id] = tool;
		auto binding = game.firstPerson.items.find(base);
		if (binding != game.firstPerson.items.end()) game.firstPerson.items[id] = binding->second;
		if (std::find(importedObjects.begin(), importedObjects.end(), id) == importedObjects.end()) importedObjects.push_back(id);
	}
	madeItems.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "made_items"))
	{
		const Object* base = game.object(str(f, "base"));
		if (!base)
			continue;
		SpellDef en;
		en.id = str(f, "ench");
		en.type = (int)num(f, "type");
		en.cost = (int)num(f, "cost");
		en.charge = (int)num(f, "charge");
		const cJSON* e;
		cJSON_ArrayForEach(e, cJSON_GetObjectItem(f, "effects"))
		{
			int v[7] = {};
			for (int k = 0; k < 7; k++)
				v[k] = cJSON_GetArrayItem(e, k) ? cJSON_GetArrayItem(e, k)->valueint : 0;
			en.effects.push_back({ v[0], v[1], v[2], v[3], v[4], v[5], v[6] });
		}
		Object o = *base;
		o.id = str(f, "id");
		o.name = str(f, "name");
		o.value = (int)num(f, "value");
		o.ench = en.id;
		o.magic = true;
		o.iconBase = base->id;
		o.script.clear();
		game.spells[en.id] = en;
		game.objects[lower(o.id)] = o;
		madeItems.push_back(lower(o.id));
	}
	madeSpells.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "made_spells"))
	{
		SpellDef sp;
		sp.id = str(f, "id");
		sp.name = str(f, "name");
		sp.type = 0;
		sp.cost = (int)num(f, "cost");
		const cJSON* e;
		cJSON_ArrayForEach(e, cJSON_GetObjectItem(f, "effects"))
		{
			int v[7] = {};
			for (int k = 0; k < 7; k++)
				v[k] = cJSON_GetArrayItem(e, k) ? cJSON_GetArrayItem(e, k)->valueint : 0;
			sp.effects.push_back({ v[0], v[1], v[2], v[3], v[4], v[5], v[6] });
		}
		game.spells[sp.id] = sp;
		madeSpells.push_back(sp.id);
	}
	brewed.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "potions"))
	{
		Object o;
		o.id = str(f, "id");
		o.type = "ALCH";
		o.name = str(f, "name");
		o.value = (int)num(f, "value");
		o.weight = (float)num(f, "weight");
		o.icon = str(f, "icon");
		o.iconIx = (int)num(f, "icon_ix", -1);
		const cJSON* e;
		cJSON_ArrayForEach(e, cJSON_GetObjectItem(f, "effects"))
		{
			SpellEffect se = {};
			se.effect = cJSON_GetArrayItem(e, 0)->valueint;
			se.skill = cJSON_GetArrayItem(e, 1)->valueint;
			se.attribute = cJSON_GetArrayItem(e, 2)->valueint;
			se.min = se.max = cJSON_GetArrayItem(e, 3)->valueint;
			se.duration = cJSON_GetArrayItem(e, 4)->valueint;
			o.effects.push_back(se);
		}
		game.objects[lower(o.id)] = o;
		brewed.push_back(lower(o.id));
	}
	stolenFrom.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "stolen_from"))
	{
		const cJSON* o;
		cJSON_ArrayForEach(o, f)
			if (cJSON_IsString(o))
				stolenFrom[f->string].push_back(o->valuestring);
	}
	stolen.clear();
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "stolen"))
		stolen[f->string] = f->valueint;
	// Running spell effects (before the stats, which they change); summons come back at the end
	effects.clear();
	std::vector<std::pair<size_t, std::string>> summons;
	cJSON_ArrayForEach(f, cJSON_GetObjectItem(root, "effects"))
	{
		ActiveEffect e = { (int)num(f, "e"), (int)num(f, "attr", -1), (int)num(f, "skill", -1),
			(float)num(f, "mag"), (float)num(f, "left"), str(f, "src") };
		e.item = str(f, "item");
		e.prev = str(f, "prev");
		if (!str(f, "summon").empty())
			summons.emplace_back(effects.size(), str(f, "summon"));
		effects.push_back(e);
	}
	recomputeStats();
	float bars[6] = { stats.health, stats.healthMax, stats.magicka, stats.magickaMax, stats.fatigue, stats.fatigueMax };
	readFloats(cJSON_GetObjectItem(st, "bars"), bars, 6);
	stats.health = bars[0];
	stats.magicka = bars[2];
	stats.fatigue = bars[4];

	inventory.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "inventory"))
	{
		inventory.push_back({ str(it, "id"), (int)num(it, "count"), num(it, "equipped") != 0, (int)num(it, "condition", -1),
			str(it, "soul"), (float)num(it, "charge", -1.0) });
		InventoryItem& item = inventory.back();
		item.constantKey = str(it, "constant_key");
		cJSON* value;
		cJSON_ArrayForEach(value, cJSON_GetObjectItem(it, "constant_effects"))
		{
			if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) || value->valuedouble < 0.0
				|| value->valuedouble > 1e9 || item.constantEffects.size() >= 2048)
			{ item.constantKey.clear(); item.constantEffects.clear(); break; }
			item.constantEffects.push_back((float)value->valuedouble);
		}
	}
	journal.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "journal"))
		journal.push_back({ str(it, "quest"), (int)num(it, "index"), str(it, "text") });
	journalIndex.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "journal_index"))
		journalIndex[it->string] = it->valueint;
	questFinished.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "quests_finished"))
		if (cJSON_IsString(it))
			questFinished.insert(it->valuestring);
	completionManual.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "completion_manual"))
		if (cJSON_IsString(it) && strlen(it->valuestring) < 256)
			completionManual.insert(it->valuestring);
	// Saves made before boolean quest flags were loaded correctly can have finished journal entries
	// but an empty completion set. Rebuild that set from the written entries in chronological order.
	if (questFinished.empty())
		for (const JournalLine& line : journal)
		{
			auto q = game.journals.find(line.quest);
			if (q == game.journals.end()) continue;
			for (const JournalEntry& entry : q->second.entries)
				if (entry.index == line.index)
				{
					if (entry.finished) questFinished.insert(line.quest);
					else if (entry.restart) questFinished.erase(line.quest);
					break;
				}
		}
	dormantTrackedQuest.clear();
	trackedQuest = lower(str(root, "tracked_quest"));
	if (!trackedQuest.empty() && !game.journals.count(trackedQuest))
	{
		dormantTrackedQuest = trackedQuest;
		trackedQuest.clear();
	}
	else if (questFinished.count(trackedQuest))
		trackedQuest.clear();
	trackedLeadQuest = lower(str(root, "tracked_lead_quest"));
	trackedLeadId = lower(str(root, "tracked_lead_id"));
	trackedLeadCell = str(root, "tracked_lead_cell");
	trackedLeadStage = (int)num(root, "tracked_lead_stage");
	trackedLeadIndex = (int)num(root, "tracked_lead_index", -1);
	if (dormantTrackedQuest.empty() && (trackedLeadQuest != trackedQuest || trackedLeadStage != getJournal(trackedQuest)
		|| trackedLeadIndex < 0 || trackedLeadIndex >= 8))
	{
		trackedLeadQuest.clear();
		trackedLeadId.clear();
		trackedLeadCell.clear();
		trackedLeadStage = 0;
		trackedLeadIndex = -1;
	}
	knownTopics.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "topics"))
		if (cJSON_IsString(it))
			knownTopics.insert(it->valuestring);
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "globals"))
	{
		auto def = game.globals.find(it->string);
		globals[it->string] = def == game.globals.end() ? (float)it->valuedouble
			: validGlobalValue(def->second.type, it->valuedouble);
	}

	// Objects and their scripts, grouped by cell: applied now to cells in memory, to the rest when
	// their objects are read (so a save doesn't read every cell it mentions)
	cellStates.clear();
	dormantCellStates.clear();
	dormantScriptStates.clear();
	// v2 stores each cell as a JSON string so only one cell's refs need a tree.
	auto mergeCell = [&](const std::string& file, const std::string& raw) {
		auto existing = cellStates.find(file);
		if (existing == cellStates.end()) { cellStates[file] = raw; return; }
		cJSON* a = cJSON_Parse(existing->second.c_str());
		cJSON* b = cJSON_Parse(raw.c_str());
		if (a && b)
		{
			for (const char* key : { "refs", "scripts" })
			{
				cJSON* dst = cJSON_GetObjectItem(a, key);
				cJSON* src = cJSON_GetObjectItem(b, key);
				if (!dst) dst = cJSON_AddArrayToObject(a, key);
				while (src && src->child) cJSON_AddItemToArray(dst, cJSON_DetachItemViaPointer(src, src->child));
			}
			if (char* joined = cJSON_PrintUnformatted(a)) { existing->second = joined; free(joined); }
		}
		cJSON_Delete(a); cJSON_Delete(b);
	};
	if (compactSave)
	{
		cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "cell_states"))
		{
			const cJSON* raw = cJSON_GetObjectItem(it, "state");
			std::string file = str(it, "cell");
			if (!file.empty() && cJSON_IsString(raw)) mergeCell(file, raw->valuestring);
		}
		cJSON_DeleteItemFromObject(root, "cell_states"); // release the second copy before loading cells
	}
	std::unordered_map<std::string, cJSON*> byCell;
	auto group = [&](const std::string& file, const char* kind) {
		cJSON*& g = byCell[file];
		if (!g)
		{
			g = cJSON_CreateObject();
			cJSON_AddArrayToObject(g, "refs");
			cJSON_AddArrayToObject(g, "scripts");
		}
		return cJSON_GetObjectItem(g, kind);
	};
	deadCounts.clear();
	const cJSON* dcs = cJSON_GetObjectItem(root, "dead_counts");
	cJSON_ArrayForEach(it, dcs)
		deadCounts[it->string] = it->valueint;
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "refs"))
	{
		cJSON_AddItemToArray(group(str(it, "c"), "refs"), cJSON_Duplicate(it, true));
		if (!dcs && num(it, "dead") != 0)
			deadCounts[str(it, "id")]++;          // saves from before dead_counts
	}
	// Global scripts and carried items' replace the running ones; objects' go with their cell
	std::vector<ScriptInstance> kept;
	for (auto& s : scripts)
		if (s.ref >= 0 && s.item.empty())
			kept.push_back(std::move(s));
	scripts = std::move(kept);
	rebuildScriptIndex();
	int skipped = 0;
	std::vector<std::pair<size_t, std::pair<std::string, int>>> targets;     // global scripts' references, found below
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "scripts"))
	{
		std::string item = str(it, "item");
		if (item.empty() && cJSON_GetObjectItem(it, "ref_c"))
		{
			// Older saves wrote placed actors' negative cell-relative indices here. Their
			// scripts are recreated with the actor; loading them as global scripts would
			// run actor commands on the player (notably BecomeWerewolf).
			if (num(it, "ref", -1) >= 0)
				cJSON_AddItemToArray(group(str(it, "ref_c"), "scripts"), cJSON_Duplicate(it, true));
			continue;
		}
		const Script* s = game.script(lower(str(it, "name")));
		if (!s)
		{
			skipped++;
			if (char* text = cJSON_PrintUnformatted(it))
			{
				dormantScriptStates.emplace_back(text);
				free(text);
			}
			continue;
		}
		ScriptInstance inst;
		inst.script = s;
		inst.item = item;
		inst.running = num(it, "running", 1) != 0;
		const cJSON* savedLocals = cJSON_GetObjectItem(it, "locals");
		inst.locals.assign(std::max(s->localNames.size(), (size_t)cJSON_GetArraySize(savedLocals)), 0.0f);
		readFloats(savedLocals, inst.locals.data(), inst.locals.size());
		if (item.empty() && cJSON_GetObjectItem(it, "tgt_c"))
			targets.emplace_back(scripts.size(), std::make_pair(str(it, "tgt_c"), (int)num(it, "tgt_i")));
		scripts.push_back(std::move(inst));
	}
	for (auto& g : byCell)
	{
		char* t = cJSON_PrintUnformatted(g.second);
		if (t) mergeCell(g.first, t);
		free(t);
		cJSON_Delete(g.second);
	}
	for (size_t c = 0; c < cells.size(); c++)
		if (cells[c].refsLoaded)
			applyCellState(c);
	// Placed creatures: at once where their cell's objects are in memory, else when it is read
	pendingSpawns.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "placed"))
	{
		PendingSpawn p = { str(it, "id"), str(it, "c"), {}, (float)num(it, "yaw"), (float)num(it, "health"),
			num(it, "dead") != 0 };
		readFloats(cJSON_GetObjectItem(it, "pos"), p.pos, 3);
		if (const cJSON* locals = cJSON_GetObjectItem(it, "script_locals"))
		{
			p.hasScriptState = true;
			p.scriptRunning = num(it, "script_running", 1) != 0;
			p.scriptLocals.assign(cJSON_GetArraySize(locals), 0.0f);
			readFloats(locals, p.scriptLocals.data(), p.scriptLocals.size());
		}
		int c = cellIndex(p.cell);
		if (c >= 0 && cells[c].refsLoaded)
		{
			int ri = spawnActor(p.id, p.pos, p.yaw, c);
			if (ri >= 0)
			{
				refs[ri].health = p.health;
				refs[ri].dead = p.dead;
				int si = refs[ri].script;
				if (p.hasScriptState && si >= 0)
				{
					scripts[si].running = p.scriptRunning;
						for (size_t local = 0; local < scripts[si].locals.size() && local < p.scriptLocals.size(); local++)
							scripts[si].locals[local] = p.scriptLocals[local];
				}
			}
		}
		else
			pendingSpawns.push_back(p);
	}
	droppedWaiting.clear();
	cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "dropped"))
	{
		DroppedItem d;
		d.item = { str(it, "id"), (int)num(it, "n", 1), false, (int)num(it, "cond", -1), str(it, "soul"),
			(float)num(it, "charge", -1.0) };
		d.cell = str(it, "c");
		d.yaw = (float)num(it, "yaw");
		readFloats(cJSON_GetObjectItem(it, "pos"), d.pos, 3);
		int c = cellIndex(d.cell);
		if (c >= 0 && cells[c].refsLoaded)
			dropItem(d.item, d.pos, d.yaw, c);
		else
			droppedWaiting.push_back(d);
	}
	// Cells with references moved elsewhere are read now, so those stand where they were moved to
	std::vector<std::string> movedOrigins;
	for (const auto& g : cellStates)
		if (strstr(g.second.c_str(), "\"at\":")) movedOrigins.push_back(g.first);
	for (const auto& file : movedOrigins)
		{
			const int c = cellIndex(file);
			if (c >= 0) ensureRefs(c);
		}
	// Global scripts started on an object: it is read if need be
	for (auto& t : targets)
	{
		int c = cellIndex(t.second.first);
		if (c >= 0 && ensureRefs(c) && t.second.second >= 0 && t.second.second < cells[c].refCount)
			scripts[t.first].target = cells[c].refBase + t.second.second;
	}
	cJSON_Delete(root);

	streamExterior(true);          // outdoors: the cells around the saved position
	refreshHidden();
	// Summoned creatures of running spells appear beside the player again
	for (size_t k = 0; k < summons.size(); k++)
	{
		ActiveEffect& e = effects[summons[k].first];
		float a = player.yaw + 0.6f * (k % 2 ? 1.0f : -1.0f);
		float pos[3] = { player.feet[0] + sinf(a) * 128.0f, player.feet[1] + cosf(a) * 128.0f, player.feet[2] };
		e.ref = spawnActor(summons[k].second, pos, player.yaw);
		if (e.ref < 0)
		{
			e.remaining = 0.0f;       // ends at once
			continue;
		}
		refs[e.ref].ally = true;
		refs[e.ref].aiPackage = AIPKG_FOLLOW;
		refs[e.ref].aiTarget = "player";
	}
	refreshStats(false);           // bars from the save already include worn constant effects
	for (size_t i = 0; i < refs.size(); i++)
		if (active(i))
			syncActor(i);
	logf("save: loaded %s, %s at %.0f %.0f %.0f%s", path, cellName().c_str(), player.feet[0], player.feet[1],
		player.feet[2], skipped ? " (some entries no longer match the data)" : "");
	return true;
}
