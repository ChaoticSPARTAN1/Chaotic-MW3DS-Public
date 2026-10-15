#include "game.h"
#include "magic_effect_flags.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <malloc.h>
#include <map>
#include <queue>
#include <zlib.h>

#include "cJSON.h"
#include "log.h"
#include "zfile.h"
#include "script.h"
#include "datapath.h"

std::string lower(const std::string& s)
{
	std::string out = s;
	for (size_t i = 0; i < out.size(); ++i)
	{
		const unsigned char c = out[i];
		if (c >= 'A' && c <= 'Z') out[i] = c - 'A' + 'a';
		// TES3 strings are decoded as Latin-1 by the converter and written as
		// UTF-8 JSON. Match Python's lower() for that source alphabet.
		else if (c == 0xc3 && i + 1 < out.size())
		{
			const unsigned char next = out[i + 1];
			if (next >= 0x80 && next <= 0xbf)
			{
				if ((next >= 0x80 && next <= 0x96) || (next >= 0x98 && next <= 0x9e)) out[i + 1] = next + 0x20;
				++i;
			}
		}
	}
	return out;
}

std::string voicePathKey(const std::string& path)
{
	std::string result;
	for (char ch : lower(path))
	{
		if (ch == '/') ch = '\\';
		if (ch != '\\' || result.empty() || result.back() != '\\') result.push_back(ch);
	}
	return result;
}

bool validEspId(const std::string& id)
{
	if (id.empty() || id.size() > 48 || id[0] < 'a' || id[0] > 'z') return false;
	for (char c : id) if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '_') return false;
	return true;
}

std::string GameData::pluginDependencyError(const std::unordered_set<std::string>& disabled) const
{
	for (const auto& plugin : plugins)
	{
		if (disabled.count(plugin.id)) continue;
		for (const auto& master : plugin.masters)
		{
			if (!disabled.count(master)) continue;
			auto named = std::find_if(plugins.begin(), plugins.end(), [&](const PluginDef& p) { return p.id == master; });
			return plugin.name + " requires " + (named == plugins.end() ? master : named->name) + ".";
		}
	}
	return "";
}

float validGlobalValue(char type, double raw)
{
	if (!std::isfinite(raw) || std::fabs(raw) > std::numeric_limits<float>::max())
		return 0.0f;
	if (type == 's' && (raw < -32768.0 || raw > 32767.0))
		return 0.0f;
	if (type == 'l' && (raw < -2147483648.0 || raw > 2147483647.0))
		return 0.0f;
	return type == 's' || type == 'l' ? (float)std::trunc(raw) : (float)raw;
}

int Script::localIndex(const std::string& lowerName) const
{
	for (size_t i = 0; i < localNames.size(); i++)
		if (localNames[i] == lowerName)
			return (int)i;
	return -1;
}

void GameData::levCandidates(const LeveledList& l, int level, std::vector<int>& out)
{
	out.clear();
	int top = 0;
	for (auto& e : l.entries)
		if (e.first > top && e.first <= level)
			top = e.first;
	for (size_t i = 0; i < l.entries.size(); i++)
		if (l.entries[i].first <= level && (l.all || l.entries[i].first == top))
			out.push_back((int)i);
}

// One of the entries at or below the player's level, at random (nested lists followed)
std::string GameData::pickLeveled(const std::string& list, int level, unsigned* seed) const
{
	auto it = leveled.find(list);
	if (it == leveled.end())
		return list;
	auto roll = [&](int n) {
		if (!seed)
			return rand() % n;
		*seed = *seed * 1103515245u + 12345u;
		return (int)((*seed >> 16) % (unsigned)n);
	};
	const LeveledList& l = it->second;
	if (l.none > 0 && roll(100) < l.none)
		return "";
	std::vector<int> ok;
	levCandidates(l, level, ok);
	if (ok.empty())
		return "";
	const std::string& pick = l.entries[ok[roll((int)ok.size())]].second;
	return leveled.count(pick) ? pickLeveled(pick, level, seed) : pick;
}

// School of each magic skill: alteration, conjuration, destruction, illusion, mysticism, restoration
static const int kSchoolSkillIdx[6] = { 11, 13, 10, 12, 14, 15 };

// What autocalc needs of each candidate spell, worked out once (the lookups and costs don't depend
// on who casts): per effect its school's skill and its cost term (calcWeakestSchool's x)
struct CalcEffect { int school, skill, attribute; float x; };
struct CalcSpell { const SpellDef* sp; std::vector<CalcEffect> effects; };

u32 g_gameGeneration = 1;

static const std::vector<CalcSpell>& calcSpells(const GameData& g, bool player)
{
	static std::vector<CalcSpell> lists[2];
	static bool built[2] = { false, false };
	// another session's data (a save loaded): the old lists point into freed spells. The generation, not the
	// address: a new GameData can be allocated right where the freed one was
	static u32 builtGen = 0;
	if (builtGen != g_gameGeneration)
	{
		builtGen = g_gameGeneration;
		lists[0].clear();
		lists[1].clear();
		built[0] = built[1] = false;
	}
	std::vector<CalcSpell>& out = lists[player ? 1 : 0];
	if (built[player ? 1 : 0])
		return out;
	built[player ? 1 : 0] = true;
	float costMult = g.gmstf("feffectcostmult", 0.5f);
	for (auto& kv : g.spells)
	{
		const SpellDef& sp = kv.second;
		if (sp.type != 0 || !(sp.flags & (player ? 2 : 1)))
			continue;
		CalcSpell cs;
		cs.sp = &sp;
		for (auto& e : sp.effects)
		{
			auto me = g.magicEffects.find(e.effect);
			if (me == g.magicEffects.end())
				continue;
			const MagicEffectDef& d = me->second;
			int mn = 1, mx = 1;
			if (!(d.flags & 0x8)) { mn = e.min; mx = e.max; }
			int dur = (d.flags & 0x4) ? 0 : e.duration;
			dur = dur < 1 ? 1 : dur;
			float x = 0.5f * ((mn > 1 ? mn : 1) + (mx > 1 ? mx : 1)) * 0.1f * d.cost * (1 + dur) + 0.05f * d.cost;
			x *= costMult;
			if (e.range == 2)
				x *= 1.5f;
			int school = d.school >= 0 && d.school < 6 ? d.school : 0;
			cs.effects.push_back({ school, e.skill, e.attribute, x });
		}
		out.push_back(cs);
	}
	std::sort(out.begin(), out.end(), [](const CalcSpell& a, const CalcSpell& b) { return a.sp->id < b.sp->id; });
	return out;
}

// The school a spell is hardest in for these skills, and 2 x that skill (calcWeakestSchool)
static int weakestSchool(const CalcSpell& cs, const int* skills, float* skillTerm)
{
	float minChance = 1e9f;
	int school = -1;
	*skillTerm = 0.0f;
	for (auto& e : cs.effects)
	{
		float s = 2.0f * skills[kSchoolSkillIdx[e.school]];
		if (s - e.x < minChance)
		{
			minChance = s - e.x;
			school = e.school;
			*skillTerm = s;
		}
	}
	return school;
}

std::vector<std::string> GameData::autoCalcSpells(const int* attributes, const int* skills, bool player) const
{
	static float magickaMult[2], chanceNeeded[2];
	static int timesCanCast, attSkillMin, capLimit[6], pcLimit;
	static bool init = false;
	if (!init)
	{
		init = true;
		magickaMult[0] = gmstf("fnpcbasemagickamult", 2.0f);
		magickaMult[1] = gmstf("fpcbasemagickamult", 1.0f);
		chanceNeeded[0] = gmstf("fautospellchance", 80.0f);
		chanceNeeded[1] = gmstf("fautopcspellchance", 50.0f);
		timesCanCast = (int)gmstf("iautospelltimescancast", 3.0f);
		attSkillMin = (int)gmstf("iautospellattskillmin", 70.0f);
		static const char* capNames[6] = { "iautospellalterationmax", "iautospellconjurationmax", "iautospelldestructionmax",
			"iautospellillusionmax", "iautospellmysticismmax", "iautospellrestorationmax" };
		for (int k = 0; k < 6; k++)
			capLimit[k] = (int)gmstf(capNames[k], 5.0f);
		pcLimit = (int)gmstf("iautopcspellmax", 100.0f);
	}
	int pi = player ? 1 : 0;
	float magicka = magickaMult[pi] * attributes[1];
	struct Cap { int count = 0, limit = 0, minCost = 1 << 30; const CalcSpell* weakest = nullptr; bool full = false; } caps[6], pc;
	for (int k = 0; k < 6; k++)
		caps[k].limit = capLimit[k];
	pc.limit = pcLimit;
	std::vector<const CalcSpell*> picked;
	for (const CalcSpell& cs : calcSpells(*this, player))
	{
		const SpellDef* sp = cs.sp;
		float skillTerm;
		int school = weakestSchool(cs, skills, &skillTerm);
		Cap& cap = player ? pc : caps[school >= 0 ? school : 0];
		if (cap.full && sp->cost <= cap.minCost)
			continue;
		if (magicka < (player ? 1 : timesCanCast) * sp->cost)
			continue;
		bool ok = true;
		for (auto& e : cs.effects)
			if ((e.skill >= 0 && e.skill < 27 && skills[e.skill] < attSkillMin)
				|| (e.attribute >= 0 && e.attribute < 8 && attributes[e.attribute] < attSkillMin))
				ok = false;
		if (!ok)
			continue;
		float chance = (sp->flags & 4) ? 100.0f : skillTerm - sp->cost + 0.2f * attributes[2] + 0.1f * attributes[7];
		if (chance < chanceNeeded[pi])
			continue;
		picked.push_back(&cs);
		if (cap.full)
		{
			// the cheapest of that school goes, and the next cheapest is the one to beat
			auto gone = std::find(picked.begin(), picked.end(), cap.weakest);
			if (gone != picked.end())
				picked.erase(gone);
			cap.minCost = 1 << 30;
			cap.weakest = nullptr;
			for (const CalcSpell* p : picked)
			{
				float st;
				if ((player || weakestSchool(*p, skills, &st) == school) && p->sp->cost < cap.minCost)
				{
					cap.minCost = p->sp->cost;
					cap.weakest = p;
				}
			}
		}
		else
		{
			if (sp->cost < cap.minCost)
			{
				cap.minCost = sp->cost;
				cap.weakest = &cs;
			}
			if (++cap.count >= cap.limit)
				cap.full = true;
		}
	}
	std::vector<std::string> out;
	for (const CalcSpell* p : picked)
		out.push_back(p->sp->id);
	return out;
}

const Object* GameData::object(const std::string& id) const
{
	auto it = objects.find(lower(id));
	return it == objects.end() ? nullptr : &it->second;
}

const Script* GameData::script(const std::string& name) const
{
	auto it = scripts.find(lower(name));
	return it == scripts.end() ? nullptr : &it->second;
}

std::string GameData::gmst(const char* name, const char* fallback) const
{
	auto it = gmstText.find(lower(name));
	return it == gmstText.end() ? fallback : it->second;
}

float GameData::gmstf(const char* name, float fallback) const
{
	auto it = gmstNum.find(lower(name));
	return it == gmstNum.end() ? fallback : it->second;
}

const Topic* GameData::topic(const std::string& name) const
{
	std::string l = lower(name);
	for (auto& t : topics)
		if (t.lower == l)
			return &t;
	return nullptr;
}

std::string GameData::factionName(const std::string& id) const
{
	auto it = factions.find(lower(id));
	return it == factions.end() ? id : it->second.name;
}

std::string GameData::rankName(const std::string& faction, int rank) const
{
	auto it = factions.find(lower(faction));
	if (it == factions.end() || rank < 0 || rank >= (int)it->second.ranks.size())
		return "";
	return it->second.ranks[rank];
}

// ---- JSON helpers

static std::string str(const cJSON* obj, const char* key)
{
	const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
	return cJSON_IsString(v) ? v->valuestring : "";
}

static double num(const cJSON* obj, const char* key, double fallback = 0.0)
{
	const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
	return cJSON_IsNumber(v) ? v->valuedouble : fallback;
}

static const cJSON* arr(const cJSON* obj, const char* key)
{
	return cJSON_GetObjectItemCaseSensitive(obj, key);
}

static const cJSON* selectAssetMedia(const cJSON* row, const std::unordered_set<std::string>& disabled, bool& invalid, int maxAssets = 64)
{
	const cJSON* assets = arr(row, "assets");
	if (!cJSON_IsArray(assets) || !cJSON_GetArraySize(assets) || cJSON_GetArraySize(assets) > maxAssets)
	{ invalid = true; return nullptr; }
	std::vector<int> selected;
	std::unordered_set<std::string> paths;
	const cJSON* asset;
	cJSON_ArrayForEach(asset, assets)
	{
		if (str(asset, "id").empty() || !paths.insert(str(asset, "id")).second)
		{ invalid = true; return nullptr; }
		const cJSON* versions = arr(asset, "versions");
		if (!cJSON_IsArray(versions) || !cJSON_GetArraySize(versions))
		{ invalid = true; return nullptr; }
		int choice = -1;
		for (int i = 0; i < cJSON_GetArraySize(versions); ++i)
		{
			const cJSON* sources = arr(cJSON_GetArrayItem(versions, i), "sources");
			if (!cJSON_IsArray(sources) || !cJSON_GetArraySize(sources))
			{ invalid = true; return nullptr; }
			bool enabled = false;
			const cJSON* source;
			cJSON_ArrayForEach(source, sources)
			{
				if (!cJSON_IsString(source)) { invalid = true; return nullptr; }
				enabled |= !source->valuestring[0] || !disabled.count(source->valuestring);
			}
			if (enabled) choice = i;
		}
		selected.push_back(choice);
	}
	const cJSON* match = nullptr;
	const cJSON* profiles = arr(row, "profiles");
	if (!cJSON_IsArray(profiles)) { invalid = true; return nullptr; }
	const cJSON* profile;
	cJSON_ArrayForEach(profile, profiles)
	{
		const cJSON* choices = arr(profile, "versions");
		if (!cJSON_IsArray(choices) || cJSON_GetArraySize(choices) != (int)selected.size())
		{ invalid = true; return nullptr; }
		bool matches = true;
		for (size_t i = 0; i < selected.size(); ++i)
		{
			const cJSON* choice = cJSON_GetArrayItem(choices, i);
			if (!cJSON_IsNumber(choice) || !std::isfinite(choice->valuedouble) || choice->valuedouble != choice->valueint)
			{ invalid = true; return nullptr; }
			matches &= choice->valueint == selected[i];
		}
		if (matches) { if (match) { invalid = true; return nullptr; } match = profile; }
	}
	if (!match) invalid = true;
	return match;
}

// ---- Syntax tree conversion

static void convertExpr(const cJSON* j, Node& n, const Script* scope);

static void convertBlock(const cJSON* list, Node& n, const Script* scope);

static OpKind opKind(const char* s)
{
	static const char* names[] = { "+", "-", "*", "/", "==", "!=", "<", "<=", ">", ">=", "//" };
	for (int i = 0; i < 11; i++)
		if (strcmp(s, names[i]) == 0)
			return (OpKind)i;
	return OP_EQ;
}

static void convertCall(const cJSON* j, Node& n, const Script* scope)
{
	n.kind = N_CALL;
	const cJSON* ref = cJSON_GetArrayItem(j, 1);
	n.a = cJSON_IsString(ref) ? ref->valuestring : "";
	n.b = cJSON_GetArrayItem(j, 2)->valuestring;
	n.func = scriptFunctionId(n.b);
	const cJSON* args = cJSON_GetArrayItem(j, 3);
	const cJSON* a;
	cJSON_ArrayForEach(a, args)
	{
		n.kids.emplace_back();
		convertExpr(a, n.kids.back(), scope);
	}
}

static void convertExpr(const cJSON* j, Node& n, const Script* scope)
{
	if (cJSON_IsNumber(j))
	{
		n.kind = N_NUM;
		n.num = (float)j->valuedouble;
		return;
	}
	if (!cJSON_IsArray(j) || cJSON_GetArraySize(j) == 0)
	{
		n.kind = N_NUM;
		return;
	}
	const char* tag = cJSON_GetArrayItem(j, 0)->valuestring;
	if (strcmp(tag, "s") == 0)
	{
		n.kind = N_STR;
		n.a = cJSON_GetArrayItem(j, 1)->valuestring;
	}
	else if (strcmp(tag, "l") == 0)
	{
		n.kind = N_LOCAL;
		n.a = cJSON_GetArrayItem(j, 1)->valuestring;
		n.func = scope ? scope->localIndex(n.a) : -1;
	}
	else if (strcmp(tag, "g") == 0)
	{
		n.kind = N_GLOBAL;
		n.a = cJSON_GetArrayItem(j, 1)->valuestring;
	}
	else if (strcmp(tag, "r") == 0)
	{
		n.kind = N_REMOTE;
		n.a = cJSON_GetArrayItem(j, 1)->valuestring;
		n.b = cJSON_GetArrayItem(j, 2)->valuestring;
	}
	else if (strcmp(tag, "c") == 0)
		convertCall(j, n, scope);
	else if (strcmp(tag, "neg") == 0)
	{
		n.kind = N_NEG;
		n.kids.emplace_back();
		convertExpr(cJSON_GetArrayItem(j, 1), n.kids.back(), scope);
	}
	else
	{
		n.kind = N_OP;
		n.op = opKind(tag);
		n.kids.resize(2);
		convertExpr(cJSON_GetArrayItem(j, 1), n.kids[0], scope);
		convertExpr(cJSON_GetArrayItem(j, 2), n.kids[1], scope);
	}
}

static void convertStatement(const cJSON* j, Node& n, const Script* scope)
{
	const char* tag = cJSON_GetArrayItem(j, 0)->valuestring;
	if (strcmp(tag, "set") == 0)
	{
		n.kind = N_SET;
		n.kids.resize(2);
		convertExpr(cJSON_GetArrayItem(j, 1), n.kids[0], scope);
		convertExpr(cJSON_GetArrayItem(j, 2), n.kids[1], scope);
	}
	else if (strcmp(tag, "if") == 0)
	{
		n.kind = N_IF;
		const cJSON* branch;
		cJSON_ArrayForEach(branch, cJSON_GetArrayItem(j, 1))
		{
			n.kids.emplace_back();
			convertExpr(cJSON_GetArrayItem(branch, 0), n.kids.back(), scope);
			n.kids.emplace_back();
			convertBlock(cJSON_GetArrayItem(branch, 1), n.kids.back(), scope);
		}
		const cJSON* elseBody = cJSON_GetArrayItem(j, 2);
		if (cJSON_IsArray(elseBody))
		{
			n.kids.emplace_back();
			convertBlock(elseBody, n.kids.back(), scope);
		}
	}
	else if (strcmp(tag, "while") == 0)
	{
		n.kind = N_WHILE;
		n.kids.resize(2);
		convertExpr(cJSON_GetArrayItem(j, 1), n.kids[0], scope);
		convertBlock(cJSON_GetArrayItem(j, 2), n.kids[1], scope);
	}
	else if (strcmp(tag, "ret") == 0)
		n.kind = N_RET;
	else if (strcmp(tag, "c") == 0)
		convertCall(j, n, scope);
}

static void convertBlock(const cJSON* list, Node& n, const Script* scope)
{
	n.kind = N_BLOCK;
	const cJSON* s;
	cJSON_ArrayForEach(s, list)
	{
		n.kids.emplace_back();
		convertStatement(s, n.kids.back(), scope);
	}
}

static bool treeCalls(const Node& n, const char* func)
{
	if (n.kind == N_CALL && n.b == func)
		return true;
	for (auto& k : n.kids)
		if (treeCalls(k, func))
			return true;
	return false;
}

// ---- Loading

static char* readFile(const char* path, size_t* size)
{
	return zreadAll(path, size);
}

static std::vector<SpellEffect> readEffects(const cJSON* list)
{
	std::vector<SpellEffect> out;
	const cJSON* e;
	cJSON_ArrayForEach(e, list)
		out.push_back({ (int)num(e, "effect"), (int)num(e, "skill"), (int)num(e, "attribute"),
			(int)num(e, "min"), (int)num(e, "max"), (int)num(e, "duration"), (int)num(e, "range"), (int)num(e, "area") });
	return out;
}

// Big top-level sections are in files of their own (game_<name>.json, {"<name>": ...}) so only one
// is parsed at a time: a whole parsed game.json is several times its size and doesn't fit the
// heap next to the converted data. Older data has them inside game.json. The returned node stays
// valid until the next call (or sectionDone).
static cJSON* s_section = nullptr;
static std::string s_dataDir;

static void sectionDone()
{
	cJSON_Delete(s_section);
	s_section = nullptr;
}

// Reads game_<file>.json and returns its <name> member (nullptr: no such file)
static const cJSON* sectionFile(const std::string& file, const char* name)
{
	sectionDone();
	std::string path = s_dataDir + "/game_" + file + ".json";
	size_t size = 0;
	char* text = zreadAll(path.c_str(), &size);
	if (!text)
		return nullptr;
	s_section = cJSON_Parse(text);
	free(text);
	if (!s_section)
	{
		logf("game: %s: JSON parse error", path.c_str());
		return nullptr;
	}
	logf("game: %s (%u KB), heap used %d KB", file.c_str(), (unsigned)(size / 1024), mallinfo().uordblks / 1024);
	return cJSON_GetObjectItemCaseSensitive(s_section, name);
}

// Calls fn(item) for every member of a section: in game.json, in game_<name>.json, or in the parts
// game_<name>_0.json, _1 ... the converter splits big sections into (read one at a time)
template <typename Fn>
static void forSection(const cJSON* root, const char* name, Fn fn)
{
	const cJSON* it;
	if (const cJSON* v = cJSON_GetObjectItemCaseSensitive(root, name))
	{
		cJSON_ArrayForEach(it, v)
			fn(it);
		return;
	}
	if (const cJSON* v = sectionFile(name, name))
	{
		cJSON_ArrayForEach(it, v)
			fn(it);
		sectionDone();
		return;
	}
	for (int k = 0;; k++)
	{
		const cJSON* v = sectionFile(std::string(name) + "_" + std::to_string(k), name);
		if (!v)
			break;
		cJSON_ArrayForEach(it, v)
			fn(it);
	}
	sectionDone();
}

static const cJSON* section(const cJSON* root, const char* name)
{
	sectionDone();
	if (const cJSON* v = cJSON_GetObjectItemCaseSensitive(root, name))
		return v;
	std::string path = s_dataDir + "/game_" + name + ".json";
	size_t size = 0;
	char* text = zreadAll(path.c_str(), &size);
	if (!text)
		return nullptr;
	s_section = cJSON_Parse(text);
	free(text);
	if (!s_section)
	{
		logf("game: %s: JSON parse error", path.c_str());
		return nullptr;
	}
	logf("game: %s (%u KB), heap used %d KB", name, (unsigned)(size / 1024), mallinfo().uordblks / 1024);
	return cJSON_GetObjectItemCaseSensitive(s_section, name);
}

static Info readInfo(const cJSON* ij, int uid)
{
	Info info;
	info.uid = uid;
	info.id = str(ij, "id");
	const cJSON* a;
	cJSON_ArrayForEach(a, arr(ij, "actors"))
		info.actors.push_back(a->valueint);
	if (const cJSON* who = cJSON_GetObjectItem(ij, "who"))
	{
		info.whoId = str(who, "id");
		info.whoRace = str(who, "race");
		info.whoClass = str(who, "class");
		info.whoFaction = str(who, "faction");
		info.whoCell = str(who, "cell");
		info.whoSex = num(who, "sex", -1);
		info.whoRank = num(who, "rank", -1);
	}
	info.text = str(ij, "text");
	info.sound = str(ij, "sound");
	info.disposition = num(ij, "disp");
	const cJSON* c;
	cJSON_ArrayForEach(c, arr(ij, "conds"))
	{
		Cond cond;
		cond.kind = cJSON_GetArrayItem(c, 0)->valuestring[0];
		const cJSON* name = cJSON_GetArrayItem(c, 1);
		cond.name = cJSON_IsString(name) ? name->valuestring : "";
		cond.func = cond.kind == '1' ? atoi(cond.name.c_str()) : 0;
		cond.op = cJSON_GetArrayItem(c, 2)->valuestring[0];
		cond.value = (float)cJSON_GetArrayItem(c, 3)->valuedouble;
		info.conds.push_back(cond);
	}
	convertBlock(arr(ij, "script"), info.script, nullptr);
	return info;
}

static Script readScript(const cJSON* it)
{
	Script script;
	script.name = str(it, "name");
	const cJSON* local;
	cJSON_ArrayForEach(local, arr(it, "locals"))
	{
		script.localTypes.push_back(cJSON_GetArrayItem(local, 0)->valuestring[0]);
		script.localNames.push_back(cJSON_GetArrayItem(local, 1)->valuestring);
	}
	convertBlock(arr(it, "body"), script.body, &script);
	script.usesOnActivate = treeCalls(script.body, "onactivate");
	script.scriptedHits = treeCalls(script.body, "hitonme") || treeCalls(script.body, "sethealth");
	return script;
}

static RaceDef readRace(const cJSON* it)
{
	RaceDef race;
	race.id = str(it, "id"); race.name = str(it, "name"); race.desc = str(it, "desc");
	const cJSON* bonus;
	cJSON_ArrayForEach(bonus, arr(it, "skill_bonus"))
		race.skillBonus.emplace_back(cJSON_GetArrayItem(bonus, 0)->valueint,
			cJSON_GetArrayItem(bonus, 1)->valueint);
	for (int i = 0; i < 8; i++)
		for (int sex = 0; sex < 2; sex++)
			race.attributes[i][sex] = cJSON_GetArrayItem(cJSON_GetArrayItem(arr(it, "attributes"), i), sex)->valueint;
	race.playable = num(it, "playable") != 0;
	race.beast = num(it, "beast") != 0;
	const cJSON* spell;
	cJSON_ArrayForEach(spell, arr(it, "spells"))
		race.spells.push_back(spell->valuestring);
	return race;
}

static ClassDef readClass(const cJSON* it)
{
	ClassDef c;
	c.id = str(it, "id"); c.name = str(it, "name"); c.desc = str(it, "desc");
	for (int i = 0; i < 2; i++) c.attributes[i] = cJSON_GetArrayItem(arr(it, "attributes"), i)->valueint;
	for (int i = 0; i < 5; i++)
	{
		c.major[i] = cJSON_GetArrayItem(arr(it, "major"), i)->valueint;
		c.minor[i] = cJSON_GetArrayItem(arr(it, "minor"), i)->valueint;
	}
	c.specialization = num(it, "specialization");
	c.playable = num(it, "playable") != 0;
	return c;
}

static BirthDef readBirthsign(const cJSON* it)
{
	BirthDef b;
	b.id = str(it, "id"); b.name = str(it, "name"); b.desc = str(it, "desc"); b.texture = str(it, "texture");
	const cJSON* s;
	cJSON_ArrayForEach(s, arr(it, "spells"))
		b.spells.push_back(s->valuestring);
	return b;
}

static FactionDef readFaction(const cJSON* it)
{
	FactionDef f;
	f.name = str(it, "name");
	const cJSON* rk;
	cJSON_ArrayForEach(rk, arr(it, "ranks"))
		f.ranks.push_back(rk->valuestring);
	for (int k = 0; k < 2; k++)
		if (const cJSON* v = cJSON_GetArrayItem(arr(it, "attrs"), k))
			f.attrs[k] = v->valueint;
	for (int r = 0; r < 10; r++)
		for (int k = 0; k < 5; k++)
			if (const cJSON* v = cJSON_GetArrayItem(cJSON_GetArrayItem(arr(it, "reqs"), r), k))
				f.reqs[r][k] = v->valueint;
	cJSON_ArrayForEach(rk, arr(it, "skills"))
		f.skills.push_back(rk->valueint);
	cJSON_ArrayForEach(rk, cJSON_GetObjectItem(it, "reactions"))
		f.reactions[lower(rk->string)] = rk->valueint;
	return f;
}

static Object readObject(const cJSON* it)
{
	Object o;
	o.id = str(it, "id"); o.type = str(it, "type"); o.name = str(it, "name"); o.script = str(it, "script");
	o.icon = str(it, "icon"); o.iconIx = num(it, "ic", -1); o.text = str(it, "text"); o.sound = str(it, "sound");
	o.openSound = str(it, "open_sound"); o.closeSound = str(it, "close_sound");
	o.weight = num(it, "weight"); o.value = num(it, "value"); o.armor = num(it, "armor");
	o.flags = num(it, "flags"); o.scroll = num(it, "scroll") != 0;
	o.respawn = num(it, "respawn") != 0; o.organic = num(it, "organic") != 0;
	if (cJSON_GetObjectItem(it, "capacity")) o.capacity = num(it, "capacity");
	o.lightRadius = (int)num(it, "radius");
	if (const cJSON* color = cJSON_GetObjectItem(it, "color"))
		for (int k = 0; k < 3; k++)
			if (const cJSON* c = cJSON_GetArrayItem(color, k)) o.lightColor[k] = (u8)c->valueint;
	// Read magic for every object type: enchanted weapons need their Magic tab and resistance behavior.
	o.magic = num(it, "magic") != 0;
	o.bookSkill = num(it, "skill", -1);
	o.subtype = num(it, "wtype", num(it, "atype", num(it, "ctype", num(it, "subtype", -1))));
	for (int k = 0; k < 2; k++)
	{
		const cJSON* v;
		if ((v = cJSON_GetArrayItem(arr(it, "chop"), k))) o.chop[k] = v->valueint;
		if ((v = cJSON_GetArrayItem(arr(it, "slash"), k))) o.slash[k] = v->valueint;
		if ((v = cJSON_GetArrayItem(arr(it, "thrust"), k))) o.thrust[k] = v->valueint;
	}
	o.speed = num(it, "speed", 1.0); o.reach = num(it, "reach", 1.0);
	o.health = num(it, "health"); o.uses = num(it, "uses"); o.quality = num(it, "quality");
	o.effects = readEffects(arr(it, "effects"));
	o.ench = str(it, "ench"); o.enchant = num(it, "enchant");
	const cJSON* ingredient;
	cJSON_ArrayForEach(ingredient, arr(it, "ingr"))
		o.ingredient.push_back({ cJSON_GetArrayItem(ingredient, 0)->valueint,
			cJSON_GetArrayItem(ingredient, 1)->valueint, cJSON_GetArrayItem(ingredient, 2)->valueint });
	const cJSON* item;
	cJSON_ArrayForEach(item, arr(it, "items"))
		o.items.emplace_back((int)cJSON_GetArrayItem(item, 0)->valuedouble,
			cJSON_GetArrayItem(item, 1)->valuestring);
	return o;
}

static SpellDef readSpell(const cJSON* it)
{
	SpellDef s;
	s.id = str(it, "id"); s.name = str(it, "name"); s.type = num(it, "type");
	s.cost = num(it, "cost"); s.flags = num(it, "flags");
	s.effects = readEffects(arr(it, "effects"));
	return s;
}

// True if the currently converted version belongs to a disabled ESP. A null
// chosen value means every version was supplied by disabled ESPs.
static bool selectEarlierVersion(const cJSON* row, const std::unordered_set<std::string>& disabled,
	const cJSON*& chosen)
{
	const cJSON* versions = arr(row, "versions");
	const cJSON* latest = cJSON_GetArrayItem(versions, cJSON_GetArraySize(versions) - 1);
	chosen = nullptr;
	if (!latest || !disabled.count(str(latest, "source"))) return false;
	for (int i = cJSON_GetArraySize(versions) - 1; i >= 0; i--)
	{
		const cJSON* version = cJSON_GetArrayItem(versions, i);
		if (!disabled.count(str(version, "source"))) { chosen = version; break; }
	}
	return true;
}

struct InfoLink { std::string id, prev, next; };

// The base dialogue is already ordered. Reorder touched topics when an earlier
// INFO version has different PNAM/NNAM links, preserving order for unrelated lines.
static void orderSelectedInfos(Topic& topic, const std::vector<InfoLink>& links)
{
	auto& infos = topic.infos;
	if (infos.size() < 2 || links.empty()) return;
	std::unordered_map<std::string, int> byId;
	for (size_t i = 0; i < infos.size(); i++) byId[infos[i].id] = (int)i;
	std::vector<std::vector<int>> edges(infos.size());
	std::vector<int> incoming(infos.size());
	auto link = [&](int before, int after) {
		if (before < 0 || after < 0 || before == after) return;
		auto& to = edges[before];
		if (std::find(to.begin(), to.end(), after) != to.end()) return;
		to.push_back(after);
		incoming[after]++;
	};
	auto index = [&](const std::string& id) {
		auto it = byId.find(id);
		return it == byId.end() ? -1 : it->second;
	};
	for (const InfoLink& row : links)
	{
		int i = index(row.id);
		link(index(row.prev), i);
		link(i, index(row.next));
	}
	std::priority_queue<int, std::vector<int>, std::greater<int>> ready;
	for (size_t i = 0; i < incoming.size(); i++)
		if (!incoming[i]) ready.push((int)i);
	std::vector<Info> ordered;
	ordered.reserve(infos.size());
	std::vector<bool> seen(infos.size());
	while (ordered.size() < infos.size())
	{
		if (ready.empty())
			for (size_t i = 0; i < seen.size(); i++)
				if (!seen[i]) { ready.push((int)i); break; }
		int i = ready.top(); ready.pop();
		if (seen[i]) continue;
		seen[i] = true;
		ordered.push_back(std::move(infos[i]));
		for (int j : edges[i])
			if (--incoming[j] == 0) ready.push(j);
	}
	infos = std::move(ordered);
}

static void readUiTheme(UiThemeDef& t, const cJSON* ui)
{
	if (const cJSON* ic = cJSON_GetObjectItem(ui, "icons"))
	{
		t.iconSize = num(ic, "size", 32);
		t.iconPage = num(ic, "page", 256);
		const cJSON* p;
		cJSON_ArrayForEach(p, arr(ic, "pages"))
			t.iconPages.emplace_back(str(p, "file"), (int)num(p, "height"));
	}
	if (const cJSON* a = cJSON_GetObjectItem(ui, "atlas"))
	{
		t.atlasFile = str(a, "file");
		t.atlasW = num(a, "width"); t.atlasH = num(a, "height");
		const cJSON* p;
		cJSON_ArrayForEach(p, cJSON_GetObjectItem(a, "pieces"))
		{
			auto v = [&](int k) { const cJSON* e = cJSON_GetArrayItem(p, k); return e ? (u16)e->valueint : (u16)0; };
			t.pieces[p->string] = { v(0), v(1), v(2), v(3) };
		}
	}
	if (const cJSON* f = cJSON_GetObjectItem(ui, "font"))
	{
		t.fontFile = str(f, "file");
		t.fontW = num(f, "width"); t.fontH = num(f, "height");
		t.fontLine = num(f, "line");
		const cJSON* gl;
		cJSON_ArrayForEach(gl, cJSON_GetObjectItem(f, "glyphs"))
		{
			auto v = [&](int k) { const cJSON* e = cJSON_GetArrayItem(gl, k); return e ? (float)e->valuedouble : 0.0f; };
			t.glyphs[(u32)strtoul(gl->string, nullptr, 10)] = { (u16)v(0), (u16)v(1), (u16)v(2), (u16)v(3), v(4), v(5), v(6) };
		}
	}
	const cJSON* c;
	cJSON_ArrayForEach(c, cJSON_GetObjectItem(ui, "colors"))
	{
		auto v = [&](int k) { const cJSON* e = cJSON_GetArrayItem(c, k); return e ? (u32)(e->valueint & 255) : 0u; };
		t.colors[c->string] = 0xFF000000u | (v(2) << 16) | (v(1) << 8) | v(0);
	}
}

static void readArt(ArtDef& artDef, const cJSON* art)
{
	auto one = [&](const cJSON* a) { ArtRef r; r.file = str(a, "file"); r.w = (int)num(a, "w"); r.h = (int)num(a, "h"); return r; };
	const cJSON* a;
	cJSON_ArrayForEach(a, cJSON_GetObjectItem(art, "splash"))
		artDef.splash.push_back(one(a));
	cJSON_ArrayForEach(a, cJSON_GetObjectItem(art, "levelup"))
		artDef.levelup[lower(a->string)] = one(a);
	cJSON_ArrayForEach(a, cJSON_GetObjectItem(art, "bookart"))
		artDef.bookart[lower(a->string)] = one(a);
	cJSON_ArrayForEach(a, cJSON_GetObjectItem(art, "hud"))
		artDef.hud[lower(a->string)] = one(a);
	cJSON_ArrayForEach(a, cJSON_GetObjectItem(art, "book"))
		artDef.book[lower(a->string)] = one(a);
}

static bool presentationFile(const std::string& file)
{
    if (file.size() > 180 || file.size() < 8 || file.substr(file.size() - 4) != ".t3x"
        || (file.rfind("ui/", 0) != 0 && file.rfind("art/", 0) != 0)) return false;
    size_t start = 0;
    for (size_t at = 0; at <= file.size(); ++at)
    {
        if (at == file.size() || file[at] == '/')
        {
            const std::string part = file.substr(start, at - start);
            if (part.empty() || part == "." || part == "..") return false;
            start = at + 1;
        }
        else if (!((file[at] >= 'a' && file[at] <= 'z') || (file[at] >= '0' && file[at] <= '9')
                   || file[at] == '_' || file[at] == '.')) return false;
    }
    return true;
}

static bool presentationEntry(const cJSON* entry, const std::string& kind)
{
    auto integer = [](const cJSON* value, int low, int high) {
        return cJSON_IsNumber(value) && std::isfinite(value->valuedouble)
            && value->valuedouble == value->valueint && value->valueint >= low && value->valueint <= high;
    };
    if (!cJSON_IsObject(entry) || !presentationFile(str(entry, "file"))) return false;
    if (kind == "icons")
    {
        const cJSON* h = cJSON_GetObjectItem(entry, "height");
        return integer(h, 8, 1024) && !(h->valueint & (h->valueint - 1));
    }
    int width = 0, height = 0;
    if (kind == "art")
        return integer(cJSON_GetObjectItem(entry, "w"), 1, 1024)
            && integer(cJSON_GetObjectItem(entry, "h"), 1, 1024);
    const cJSON* w = cJSON_GetObjectItem(entry, "width");
    const cJSON* h = cJSON_GetObjectItem(entry, "height");
    if (!integer(w, 8, 1024) || !integer(h, 8, 1024)) return false;
    width = w->valueint; height = h->valueint;
    if ((width & (width - 1)) || (height & (height - 1))) return false;
    if (kind == "font")
    {
        const double line = num(entry, "line");
        if (!std::isfinite(line) || line <= 0 || line > 512) return false;
    }
    const cJSON* rows = cJSON_GetObjectItem(entry, kind == "font" ? "glyphs" : "pieces");
    if (!cJSON_IsObject(rows) || cJSON_GetArraySize(rows) > 1024) return false;
    std::unordered_set<std::string> keys;
    const cJSON* row;
    cJSON_ArrayForEach(row, rows)
    {
        if (!row->string || !keys.insert(row->string).second || !cJSON_IsArray(row)
            || cJSON_GetArraySize(row) != (kind == "font" ? 7 : 4)) return false;
        if (kind == "font")
        {
            char* end = nullptr;
            const unsigned long cp = strtoul(row->string, &end, 10);
            if (!row->string[0] || !end || *end || cp > 0x10ffff) return false;
            for (int k = 4; k < 7; ++k)
            {
                const cJSON* metric = cJSON_GetArrayItem(row, k);
                if (!cJSON_IsNumber(metric) || !std::isfinite(metric->valuedouble)
                    || std::fabs(metric->valuedouble) > 4096) return false;
            }
        }
        else if (strlen(row->string) > 96) return false;
        int rect[4];
        for (int k = 0; k < 4; ++k)
        {
            const cJSON* part = cJSON_GetArrayItem(row, k);
            if (!integer(part, 0, 1024)) return false;
            rect[k] = part->valueint;
        }
        if (rect[0] + rect[2] > width || rect[1] + rect[3] > height) return false;
    }
    return true;
}

static bool selectPresentation(const cJSON* root, GameData& g,
    const std::unordered_set<std::string>& disabledEspIds)
{
    bool invalid = false;
    std::unordered_set<std::string> outputs;
    g.ui.files.clear();
    forSection(root, "presentation_media", [&](const cJSON* row) {
        const std::string id = str(row, "id"), kind = str(row, "kind");
        if (!presentationFile(id) || !outputs.insert(id).second || outputs.size() > 4096
            || (kind != "icons" && kind != "atlas" && kind != "font" && kind != "art")
            || (kind == "atlas" && id != "ui/atlas.t3x") || (kind == "font" && id != "ui/font.t3x")
            || (kind == "art" && id.rfind("art/", 0) != 0)) { invalid = true; return; }
        const cJSON* chosen = selectAssetMedia(row, disabledEspIds, invalid, 1024);
        if (!chosen) { invalid = true; return; }
        const cJSON* entry = cJSON_GetObjectItem(chosen, "entry");
        if (!cJSON_IsNull(entry) && !presentationEntry(entry, kind)) { invalid = true; return; }
        std::string file;
        if (!cJSON_IsNull(entry))
        {
            file = str(entry, "file");
            const cJSON* expected = cJSON_GetObjectItem(chosen, "crc");
            if (!cJSON_IsNumber(expected) || expected->valuedouble < 0 || expected->valuedouble > 4294967295.0
                || std::trunc(expected->valuedouble) != expected->valuedouble) { invalid = true; return; }
            FILE* input = fopen((s_dataDir + "/" + file).c_str(), "rb");
            if (!input) { invalid = true; return; }
            unsigned char buffer[8192]; size_t total = 0, count;
            uLong crc = crc32(0L, Z_NULL, 0);
            while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0 && total <= 8 * 1024 * 1024)
            {
                total += count;
                crc = crc32(crc, buffer, count);
            }
            bool valid = !ferror(input) && feof(input) && total >= 8 && total <= 8 * 1024 * 1024
                && crc == (uLong)expected->valuedouble;
            fclose(input);
            if (!valid) { invalid = true; return; }
        }
        g.ui.files[id] = file;
        if (kind == "icons")
        {
            const cJSON* index = cJSON_GetObjectItem(row, "index");
            if (!cJSON_IsNumber(index) || index->valuedouble != index->valueint || index->valueint < 0
                || (size_t)index->valueint >= g.ui.iconPages.size() || cJSON_IsNull(entry)
                || g.ui.iconPages[index->valueint].first != id
                || g.ui.iconPages[index->valueint].second != (int)num(entry, "height")) { invalid = true; return; }
            g.ui.iconPages[index->valueint].first = file;
        }
        else if (kind == "font" || kind == "atlas")
        {
            UiThemeDef replacement;
            if (entry && !cJSON_IsNull(entry))
            {
                cJSON* wrapper = cJSON_CreateObject();
                cJSON_AddItemReferenceToObject(wrapper, kind.c_str(), (cJSON*)entry);
                readUiTheme(replacement, wrapper);
                cJSON_Delete(wrapper);
            }
            if (kind == "font")
            {
                g.ui.fontFile = replacement.fontFile; g.ui.fontW = replacement.fontW;
                g.ui.fontH = replacement.fontH; g.ui.fontLine = replacement.fontLine;
                g.ui.glyphs = std::move(replacement.glyphs);
            }
            else
            {
                g.ui.atlasFile = replacement.atlasFile; g.ui.atlasW = replacement.atlasW;
                g.ui.atlasH = replacement.atlasH; g.ui.pieces = std::move(replacement.pieces);
            }
        }
        else
        {
            const ArtRef image{file, (int)num(entry, "w"), (int)num(entry, "h")};
            for (auto it = g.art.splash.begin(); it != g.art.splash.end(); )
                if (it->file != id) ++it;
                else if (file.empty()) it = g.art.splash.erase(it);
                else { *it = image; ++it; }
            for (auto* group : {&g.art.levelup, &g.art.bookart, &g.art.hud, &g.art.book})
                for (auto it = group->begin(); it != group->end(); )
                    if (it->second.file != id) ++it;
                    else if (file.empty()) it = group->erase(it);
                    else { it->second = image; ++it; }
        }
    });
    const cJSON* expectedCount = cJSON_GetObjectItem(root, "presentation_media_count");
    if (expectedCount)
        invalid |= !cJSON_IsNumber(expectedCount) || expectedCount->valuedouble != expectedCount->valueint
            || expectedCount->valueint < 0 || expectedCount->valueint > 4096
            || (size_t)expectedCount->valueint != outputs.size();
    else invalid |= !outputs.empty();
    if (invalid) logf("game: invalid presentation source profiles");
    return !invalid;
}

static bool audioName(const std::string& name)
{
	if (name.size() < 5 || name.size() > 192 || name.substr(name.size() - 4) != ".snd") return false;
	for (size_t i = 0; i < name.size() - 4; ++i)
		if (!((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '_'))
			return false;
	return true;
}

static bool audioSourceHeader(const AudioSource& source, bool music)
{
	const std::string path = music ? s_dataDir + "/music/" + source.file : shardedPath(s_dataDir, "snd", source.file);
	FILE* input = fopen(path.c_str(), "rb");
	if (!input) return false;
	char magic[4]; u32 header[2];
	bool valid = fread(magic, 1, 4, input) == 4 && fread(header, 4, 2, input) == 2
		&& (!memcmp(magic, "SND1", 4) || !memcmp(magic, "SND2", 4))
		&& header[0] >= 8000 && header[0] <= 48000 && header[1];
	if (valid)
	{
		const u64 payload = !memcmp(magic, "SND2", 4) ? ((u64)header[1] + 1) / 2 : (u64)header[1] * 2;
		valid = payload + 12 == source.bytes && !fseek(input, 0, SEEK_END) && ftell(input) == (long)source.bytes;
	}
	fclose(input);
	return valid;
}

static bool selectAudio(const cJSON* root, GameData& game,
	const std::unordered_set<std::string>& disabled)
{
	bool invalid = false;
	game.audioFiles.clear();
	forSection(root, "audio_media", [&](const cJSON* row) {
		const std::string logical = str(row, "id");
		const bool music = logical.rfind("music/", 0) == 0;
		const std::string folder = music ? "music/" : "snd/";
		if (logical.rfind(folder, 0) != 0 || !audioName(logical.substr(folder.size()))
			|| game.audioFiles.count(logical) || game.audioFiles.size() >= 65536) { invalid = true; return; }
		const cJSON* chosen = selectAssetMedia(row, disabled, invalid, 1024);
		if (!chosen) { invalid = true; return; }
		const cJSON* file = cJSON_GetObjectItem(chosen, "file");
		const cJSON* crc = cJSON_GetObjectItem(chosen, "crc");
		const cJSON* bytes = cJSON_GetObjectItem(chosen, "bytes");
		if (!cJSON_IsString(file) || !cJSON_IsNumber(bytes) || !std::isfinite(bytes->valuedouble)
			|| bytes->valuedouble != bytes->valueint || bytes->valueint < 0 || bytes->valueint > 128 * 1024 * 1024)
		{ invalid = true; return; }
		AudioSource source;
		source.file = file->valuestring;
		if (source.file.empty())
		{
			if (!cJSON_IsNull(crc) || bytes->valueint) { invalid = true; return; }
		}
		else
		{
			if (!audioName(source.file) || !cJSON_IsNumber(crc) || !std::isfinite(crc->valuedouble)
				|| crc->valuedouble < 0 || crc->valuedouble > 4294967295.0 || std::trunc(crc->valuedouble) != crc->valuedouble
				|| bytes->valueint < 13) { invalid = true; return; }
			source.crc = (u32)crc->valuedouble; source.bytes = bytes->valueint;
			if (!audioSourceHeader(source, music)) { invalid = true; return; }
		}
		game.audioFiles.emplace(logical, source);
	});
	const cJSON* count = cJSON_GetObjectItem(root, "audio_media_count");
	if (count)
		invalid |= !cJSON_IsNumber(count) || count->valuedouble != count->valueint || count->valueint < 0
			|| count->valueint > 65536 || (size_t)count->valueint != game.audioFiles.size();
	else invalid |= !game.audioFiles.empty();
	if (invalid) logf("game: invalid audio source profiles");
	return !invalid;
}

static bool movieId(const std::string& id)
{
	if (id.empty() || id.size() > 192) return false;
	size_t start = 0;
	for (size_t i = 0; i <= id.size(); ++i)
	{
		if (i == id.size() || id[i] == '/')
		{
			const std::string part = id.substr(start, i - start);
			if (part.empty() || part == "." || part == "..") return false;
			start = i + 1;
		}
		else if (id[i] < 32 || id[i] > 126 || id[i] == ':' || id[i] == '\\'
			|| (id[i] >= 'A' && id[i] <= 'Z')) return false;
	}
	return true;
}

static bool readMusicCatalog(const cJSON* root, GameData& game)
{
	game.musicCatalog = false; game.musicTracks.clear();
	const cJSON* version = cJSON_GetObjectItem(root, "music_catalog_version");
	const cJSON* tracks = cJSON_GetObjectItem(root, "music_tracks");
	const cJSON* count = cJSON_GetObjectItem(root, "music_tracks_count");
	if (!version) return !tracks && !count; // Older packs use the original generated names.
	if (!cJSON_IsNumber(version) || version->valuedouble != 1 || !cJSON_IsObject(tracks)
		|| !cJSON_IsNumber(count) || count->valuedouble != count->valueint
		|| count->valueint < 0 || count->valueint > 16384) return false;
	const cJSON* it = nullptr;
	cJSON_ArrayForEach(it, tracks)
	{
		const std::string path = it->string ? it->string : "";
		const size_t dot = path.rfind('.');
		const std::string ext = dot == std::string::npos ? "" : path.substr(dot);
		if (!movieId(path) || (ext != ".wav" && ext != ".mp3" && ext != ".ogg" && ext != ".flac")
			|| !cJSON_IsString(it) || !audioName(it->valuestring)
			|| !game.musicTracks.emplace(path, it->valuestring).second || game.musicTracks.size() > 16384)
			return false;
	}
	game.musicCatalog = (size_t)count->valueint == game.musicTracks.size();
	return game.musicCatalog;
}

static bool selectPlaceNames(const cJSON* root, GameData& game,
	const std::unordered_set<std::string>& disabled)
{
	const cJSON* version = cJSON_GetObjectItem(root, "place_names_version");
	const cJSON* count = cJSON_GetObjectItem(root, "map_places_count");
	if (!version)
	{
		bool unexpected = count != nullptr;
		forSection(root, "map_places", [&](const cJSON*) { unexpected = true; });
		for (auto& label : game.map.labels)
		{
			label.cells = 0;
			for (const auto& cell : game.cells)
				label.cells += cell.available && !cell.interior && lower(cell.name) == lower(label.text);
		}
		return !unexpected;
	}
	if (!cJSON_IsNumber(version) || version->valuedouble != 1 || !cJSON_IsNumber(count)
		|| count->valuedouble != count->valueint || count->valueint < 0 || count->valueint > 65536) return false;
	bool invalid = false;
	std::unordered_map<std::string, CellDef*> cells;
	for (auto& cell : game.cells) cells.emplace(cell.file, &cell);
	const cJSON* row;
	cJSON_ArrayForEach(row, arr(root, "cells"))
	{
		auto found = cells.find(str(row, "file"));
		if (found == cells.end()) { invalid = true; continue; }
		CellDef& cell = *found->second;
		if (cell.interior) continue;
		const cJSON* name = cJSON_GetObjectItem(row, "exterior_name");
		if (!cJSON_IsString(name) || strlen(name->valuestring) > 1024) { invalid = true; continue; }
		cell.exteriorName = name->valuestring;
	}
	auto selectedName = [&](const cJSON* item) -> const cJSON* {
		const cJSON* versions = cJSON_GetObjectItem(item, "versions");
		if (!cJSON_IsArray(versions) || cJSON_GetArraySize(versions) < 1 || cJSON_GetArraySize(versions) > 1024)
		{ invalid = true; return nullptr; }
		const cJSON* selected = nullptr;
		const cJSON* entry;
		cJSON_ArrayForEach(entry, versions)
		{
			const cJSON* source = cJSON_GetObjectItem(entry, "source");
			const cJSON* name = cJSON_GetObjectItem(entry, "name");
			if (!cJSON_IsString(source) || strlen(source->valuestring) > 192
				|| !cJSON_IsString(name) || strlen(name->valuestring) > 1024) { invalid = true; continue; }
			if (!*source->valuestring || !disabled.count(source->valuestring)) selected = name;
		}
		return selected;
	};
	std::unordered_set<std::string> headerIds;
	forSection(root, "cell_header_variants", [&](const cJSON* item) {
		const std::string id = str(item, "id");
		auto found = cells.find(id);
		if (found == cells.end() || !headerIds.insert(id).second) { invalid = true; return; }
		const cJSON* name = selectedName(item);
		if (!found->second->interior) found->second->exteriorName = name ? name->valuestring : "";
	});
	for (auto& cell : game.cells)
	{
		if (cell.interior || !cell.available) continue;
		auto region = game.regions.find(cell.region);
		cell.name = !cell.exteriorName.empty() ? cell.exteriorName
			: region != game.regions.end() ? region->second.name : "Wilderness";
	}
	struct Place { std::string text; double x = 0, y = 0; int cells = 0; };
	std::map<std::string, Place> places;
	std::unordered_map<std::string, const CellDef*> converted;
	for (const auto& cell : game.cells)
		if (!cell.interior && !converted.emplace(std::to_string(cell.gx) + "," + std::to_string(cell.gy), &cell).second)
			invalid = true;
	std::unordered_set<std::string> grids;
	size_t rows = 0;
	forSection(root, "map_places", [&](const cJSON* item) {
		if (++rows > 65536) { invalid = true; return; }
		const cJSON* grid = cJSON_GetObjectItem(item, "grid");
		if (!cJSON_IsArray(grid) || cJSON_GetArraySize(grid) != 2) { invalid = true; return; }
		const cJSON* x = cJSON_GetArrayItem(grid, 0);
		const cJSON* y = cJSON_GetArrayItem(grid, 1);
		auto coordinate = [](const cJSON* v) { return cJSON_IsNumber(v) && std::isfinite(v->valuedouble)
			&& v->valuedouble == v->valueint && v->valueint >= -32768 && v->valueint <= 32767; };
		if (!coordinate(x) || !coordinate(y)
			|| !grids.insert(std::to_string(x->valueint) + "," + std::to_string(y->valueint)).second)
		{ invalid = true; return; }
		const cJSON* name = selectedName(item);
		auto cell = converted.find(std::to_string(x->valueint) + "," + std::to_string(y->valueint));
		if (cell != converted.end())
		{
			if (cell->second->available
				? (name ? cell->second->exteriorName != name->valuestring : !cell->second->exteriorName.empty())
				: name != nullptr)
				invalid = true;
		}
		if (!name || !*name->valuestring) return;
		const std::string text = name->valuestring;
		Place& place = places[lower(text)];
		if (place.text.empty() || text < place.text) place.text = text;
		place.x += x->valueint; place.y += y->valueint; place.cells++;
	});
	invalid |= rows != (size_t)count->valueint;
	for (const auto& pair : converted)
		if (pair.second->available && !pair.second->exteriorName.empty() && !grids.count(pair.first)) invalid = true;
	if (invalid) { logf("game: invalid place name metadata"); return false; }
	game.map.labels.clear();
	for (const auto& pair : places)
	{
		const Place& place = pair.second;
		game.map.labels.push_back({place.text, (float)((place.x / place.cells + 0.5) * 8192),
			(float)((place.y / place.cells + 0.5) * 8192), place.cells});
	}
	return true;
}

static bool readPlugins(const cJSON* root, GameData& game)
{
	game.plugins.clear(); game.espSwitches = false;
	const cJSON* version = cJSON_GetObjectItem(root, "esp_switches_version");
	const cJSON* rows = cJSON_GetObjectItem(root, "mods");
	if (version && (!cJSON_IsNumber(version) || version->valuedouble != 1 || !cJSON_IsArray(rows))) return false;
	std::unordered_map<std::string, size_t> order;
	const cJSON* row;
	cJSON_ArrayForEach(row, rows)
	{
		PluginDef plugin;
		plugin.id = str(row, "id"); plugin.name = str(row, "name");
		if (!validEspId(plugin.id)) { if (version) return false; else continue; }
		if (plugin.name.empty() && !version) plugin.name = plugin.id;
		if (plugin.name.empty() || plugin.name.size() > 512 || game.plugins.size() >= 1024) return false;
		if (!order.emplace(plugin.id, game.plugins.size()).second && version) return false;
		const cJSON* masters = cJSON_GetObjectItem(row, "masters");
		if (masters && !cJSON_IsArray(masters)) { if (version) return false; else masters = nullptr; }
		std::unordered_set<std::string> unique;
		const cJSON* master;
		cJSON_ArrayForEach(master, masters)
		{
			if (!cJSON_IsString(master) || !validEspId(master->valuestring)) { if (version) return false; else continue; }
			if (!unique.insert(master->valuestring).second) { if (version) return false; else continue; }
			if (unique.size() > 1024) return false;
			plugin.masters.emplace_back(master->valuestring);
		}
		game.plugins.push_back(std::move(plugin));
	}
	if (version)
	{
		for (size_t i = 0; i < game.plugins.size(); ++i)
			for (const auto& master : game.plugins[i].masters)
			{
				auto found = order.find(master);
				if (found == order.end() || found->second >= i) return false;
			}
		game.espSwitches = true;
	}
	return true;
}

static bool movieFileName(const std::string& file)
{
	if (file.rfind("movies/", 0) != 0 || file.size() < 12 || file.size() > 192
		|| file.substr(file.size() - 4) != ".mwv") return false;
	for (size_t i = 7; i < file.size() - 4; ++i)
		if (!((file[i] >= 'a' && file[i] <= 'z') || (file[i] >= '0' && file[i] <= '9') || file[i] == '_')) return false;
	return true;
}

static bool movieInteger(const cJSON* row, const char* key, u32 low, u32 high, u32& value)
{
	const cJSON* item = cJSON_GetObjectItem(row, key);
	if (!cJSON_IsNumber(item) || !std::isfinite(item->valuedouble) || std::trunc(item->valuedouble) != item->valuedouble
		|| item->valuedouble < low || item->valuedouble > high) return false;
	value = (u32)item->valuedouble;
	return true;
}

static bool readMovie(const cJSON* entry, MovieDef& movie)
{
	if (!cJSON_IsObject(entry) || !movieFileName(str(entry, "file"))) return false;
	movie.file = str(entry, "file");
	if (!movieInteger(entry, "crc", 0, 0xffffffffu, movie.crc)
		|| !movieInteger(entry, "bytes", 24, 512 * 1024 * 1024, movie.bytes)
		|| !movieInteger(entry, "frames", 1, 36000, movie.frames)
		|| !movieInteger(entry, "fps100", 10, 6000, movie.fps100)
		|| !movieInteger(entry, "w", 1, 256, movie.w) || !movieInteger(entry, "h", 1, 256, movie.h)) return false;
	const cJSON* sound = cJSON_GetObjectItem(entry, "sound");
	if (!cJSON_IsString(sound)) return false;
	movie.sound.file = sound->valuestring;
	if (!movieInteger(entry, "sound_bytes", 0, 128 * 1024 * 1024, movie.sound.bytes)) return false;
	if (movie.sound.file.empty()) return !movie.sound.bytes && cJSON_IsNull(cJSON_GetObjectItem(entry, "sound_crc"));
	return audioName(movie.sound.file) && movie.sound.bytes >= 13
		&& movieInteger(entry, "sound_crc", 0, 0xffffffffu, movie.sound.crc);
}

static bool selectMovies(const cJSON* root, GameData& game,
	const std::unordered_set<std::string>& disabled)
{
	game.movieCatalog = false; game.movieFiles.clear();
	const cJSON* version = cJSON_GetObjectItem(root, "movie_catalog_version");
	const cJSON* count = cJSON_GetObjectItem(root, "movie_media_count");
	bool invalid = false;
	if (!version)
	{
		forSection(root, "movie_media", [&](const cJSON*) { invalid = true; });
		const cJSON* entry;
		cJSON_ArrayForEach(entry, cJSON_GetObjectItem(root, "movies"))
			if (cJSON_GetObjectItem(entry, "crc")) invalid = true;
		return !invalid && !count;
	}
	if (!cJSON_IsNumber(version) || version->valuedouble != 1) return false;
	const cJSON* catalog = cJSON_GetObjectItem(root, "movies");
	if (!cJSON_IsObject(catalog)) return false;
	const cJSON* item;
	cJSON_ArrayForEach(item, catalog)
	{
		MovieDef movie;
		if (!item->string || !movieId(item->string) || game.movieFiles.size() >= 1024
			|| game.movieFiles.count(item->string) || !readMovie(item, movie)) return false;
		game.movieFiles[item->string] = movie;
	}
	std::unordered_set<std::string> rows;
	forSection(root, "movie_media", [&](const cJSON* row) {
		const std::string id = str(row, "id");
		if (!movieId(id) || !rows.insert(id).second || rows.size() > 1024) { invalid = true; return; }
		const cJSON* chosen = selectAssetMedia(row, disabled, invalid, 1024);
		if (!chosen) { invalid = true; return; }
		const cJSON* entry = cJSON_GetObjectItem(chosen, "entry");
		MovieDef movie;
		if (!cJSON_IsNull(entry) && !readMovie(entry, movie)) { invalid = true; return; }
		game.movieFiles[id] = movie;
	});
	u32 expected = 0;
	invalid |= !movieInteger(root, "movie_media_count", 0, 1024, expected) || expected != rows.size()
		|| game.movieFiles.size() > 1024;
	for (const auto& selected : game.movieFiles)
	{
		const MovieDef& movie = selected.second;
		if (movie.file.empty()) continue;
		FILE* input = fopen((s_dataDir + "/" + movie.file).c_str(), "rb");
		if (!input) { invalid = true; continue; }
		char magic[4]; u32 header[4];
		bool valid = fread(magic, 1, 4, input) == 4 && fread(header, 4, 4, input) == 4
			&& !memcmp(magic, "MWV1", 4) && header[0] == movie.frames && header[1] == movie.fps100
			&& header[2] == movie.w && header[3] == movie.h
			&& !fseek(input, 0, SEEK_END) && ftell(input) == (long)movie.bytes;
		fclose(input);
		if (!valid) invalid = true;
		if (!movie.sound.file.empty())
		{
			if (!audioSourceHeader(movie.sound, true)) invalid = true;
			auto inserted = game.audioFiles.emplace("music/" + movie.sound.file, movie.sound);
			if (!inserted.second && !(inserted.first->second == movie.sound)) invalid = true;
		}
	}
	if (invalid) logf("game: invalid movie source profiles");
	game.movieCatalog = !invalid;
	return !invalid;
}

bool gameLoadPresentation(GameData& g, const char* dataDir,
    const std::unordered_set<std::string>& disabledEspIds)
{
    sectionDone();
    const std::string previousDir = s_dataDir;
    s_dataDir = dataDir;
    size_t size = 0;
    char* text = zreadAll((s_dataDir + "/game.json").c_str(), &size);
    cJSON* root = text ? cJSON_Parse(text) : nullptr;
    free(text);
    if (!root) { s_dataDir = previousDir; return false; }
    g.ui = UiThemeDef{}; g.art = ArtDef{};
    readUiTheme(g.ui, section(root, "ui"));
    readArt(g.art, cJSON_GetObjectItem(root, "art"));
    bool ok = selectPresentation(root, g, disabledEspIds) && selectAudio(root, g, disabledEspIds)
        && selectMovies(root, g, disabledEspIds) && readMusicCatalog(root, g);
    sectionDone(); cJSON_Delete(root); s_dataDir = previousDir;
    return ok;
}

bool gameLoad(GameData& g, const char* path, const std::unordered_set<std::string>& disabledEspIds)
{
	g_gameGeneration++;
	s_dataDir = path;
	size_t slash = s_dataDir.rfind('/');
	s_dataDir = slash == std::string::npos ? "." : s_dataDir.substr(0, slash);
	size_t size = 0;
	char* text = readFile(path, &size);
	if (!text)
	{
		logf("game: cannot read %s", path);
		return false;
	}
	logf("game: parsing %u KB, heap used %d KB", (unsigned)(size / 1024), mallinfo().uordblks / 1024);
	cJSON* root = cJSON_Parse(text);
	free(text);
	if (!root)
	{
		logf("game: JSON parse error near %.40s", cJSON_GetErrorPtr());
		return false;
	}
	logf("game: data parsed; building records");
	if (!readPlugins(root, g)) { logf("game: invalid plugin catalog"); cJSON_Delete(root); return false; }
	const cJSON* geometryVersion = cJSON_GetObjectItem(root, "geometry_reference_version");
	g.strictGeometryReferences = geometryVersion != nullptr;
	if (geometryVersion && (!cJSON_IsNumber(geometryVersion) || geometryVersion->valuedouble != 1))
	{ logf("game: invalid geometry reference version"); cJSON_Delete(root); return false; }
	const std::string dependencyError = g.pluginDependencyError(disabledEspIds);
	if (!dependencyError.empty()) { logf("game: %s", dependencyError.c_str()); cJSON_Delete(root); return false; }

	const cJSON* it0;
	g.cellName = str(root, "cell");
	g.chargen = !cJSON_IsFalse(cJSON_GetObjectItem(root, "chargen"));
	g.distantVariants = cJSON_IsTrue(cJSON_GetObjectItem(root, "distant_variants"));
	bool invalidTextureChoice = false;
	auto textureFilename = [](const std::string& name) {
		if (name.size() <= 4 || name.size() > 192 || name.substr(name.size() - 4) != ".t3x") return false;
		for (size_t i = 0; i < name.size() - 4; i++)
			if (!((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '_'))
				return false;
		return true;
	};
	forSection(root, "texture_variants", [&](const cJSON* row) {
		const std::string id = str(row, "id");
		if (!textureFilename(id) || g.textureFiles.count(id)) { invalidTextureChoice = true; return; }
		const cJSON* versions = arr(row, "versions");
		if (!cJSON_GetArraySize(versions)) { invalidTextureChoice = true; return; }
		std::string selected;
		const cJSON* version;
		cJSON_ArrayForEach(version, versions)
		{
			const cJSON* providers = arr(version, "sources");
			if (!cJSON_GetArraySize(providers)) { invalidTextureChoice = true; return; }
			bool active = false;
			const cJSON* source;
			cJSON_ArrayForEach(source, providers)
			{
				if (!cJSON_IsString(source)) { invalidTextureChoice = true; return; }
				active |= !source->valuestring[0] || !disabledEspIds.count(source->valuestring);
			}
			const std::string file = str(version, "file");
			if (!textureFilename(file)) { invalidTextureChoice = true; return; }
			if (active) selected = file;
		}
		if (!selected.empty())
		{
			const std::string path = shardedPath(s_dataDir.c_str(), "tex", selected);
			FILE* file = fopen(path.c_str(), "rb");
			if (!file)
			{
				logf("game: selected texture missing: %s", path.c_str());
				invalidTextureChoice = true;
				return;
			}
			fclose(file);
		}
		g.textureFiles[id] = selected;
	});
	if (invalidTextureChoice)
	{
		logf("game: invalid modular texture choices");
		cJSON_Delete(root);
		return false;
	}
	cJSON_ArrayForEach(it0, arr(root, "cells"))
	{
		CellDef c{ str(it0, "name"), str(it0, "file"), cJSON_IsTrue(cJSON_GetObjectItem(it0, "interior")) != 0 };
		if (const cJSON* g = cJSON_GetObjectItem(it0, "grid"))
		{
			c.gx = cJSON_GetArrayItem(g, 0)->valueint;
			c.gy = cJSON_GetArrayItem(g, 1)->valueint;
		}
		c.sea = num(it0, "sea");
		c.noSleep = cJSON_IsTrue(cJSON_GetObjectItem(it0, "nosleep"));
		c.region = str(it0, "region");
		g.cells.push_back(c);
	}
	const cJSON* it;
	cJSON_ArrayForEach(it, arr(root, "startup_scripts"))
		if (cJSON_IsString(it))
			g.startupScripts.emplace_back(it->valuestring);
	if (!disabledEspIds.empty())
	{
		int removed = 0;
		forSection(root, "startup_script_sources", [&](const cJSON* row) {
			bool enabled = false;
			const cJSON* source;
			cJSON_ArrayForEach(source, arr(row, "sources"))
				if (cJSON_IsString(source) && !disabledEspIds.count(source->valuestring))
					enabled = true;
			if (enabled) return;
			const std::string name = lower(str(row, "name"));
			auto end = std::remove_if(g.startupScripts.begin(), g.startupScripts.end(),
				[&](const std::string& script) { return lower(script) == name; });
			removed += (int)std::distance(end, g.startupScripts.end());
			g.startupScripts.erase(end, g.startupScripts.end());
		});
		if (removed) logf("game: %d startup scripts omitted after disabled ESPs", removed);
	}
	bool invalidActorScale = false;
	auto readActor = [&](const cJSON* it) {
		ActorDef a;
		a.id = str(it, "id"); a.name = str(it, "name"); a.race = str(it, "race"); a.cls = str(it, "class");
		a.faction = str(it, "faction"); a.script = str(it, "script");
		a.rank = num(it, "rank"); a.female = num(it, "female"); a.level = num(it, "level");
		a.disposition = num(it, "disposition"); a.reputation = num(it, "reputation");
		for (int k = 0; k < 8; k++)
			if (const cJSON* v = cJSON_GetArrayItem(arr(it, "attributes"), k))
				a.attributes[k] = v->valueint;
		for (int k = 0; k < 27; k++)
			a.skills[k] = cJSON_GetArrayItem(arr(it, "skills"), k) ? cJSON_GetArrayItem(arr(it, "skills"), k)->valueint : 20;
		a.health = num(it, "health", 50); a.fatigue = num(it, "fatigue", 200); a.gold = num(it, "gold");
		a.fight = num(it, "fight", 30); a.services = (unsigned)num(it, "services");
		a.weapon = lower(str(it, "weapon")); a.armor = num(it, "armor"); a.wander = num(it, "wander");
		a.lib = str(it, "lib");
		a.skel = num(it, "skel", -1);
		a.mediaVersion = num(it, "media_version");
		if (const cJSON* scale = arr(it, "media_scale"))
		{
			if (!cJSON_IsArray(scale) || cJSON_GetArraySize(scale) != 3) invalidActorScale = true;
			else for (int k = 0; k < 3; ++k)
			{
				const cJSON* value = cJSON_GetArrayItem(scale, k);
				if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) || value->valuedouble <= 0 || value->valuedouble > 100)
				{ invalidActorScale = true; break; }
				a.mediaScale[k] = value->valuedouble;
			}
			a.sourceMedia = true;
		}
		if (const cJSON* ai = cJSON_GetObjectItem(it, "ai"))
		{
			a.aiPackage = cJSON_GetArrayItem(ai, 0)->valueint;
			a.aiTarget = cJSON_GetArrayItem(ai, 1)->valuestring;
			for (int k = 0; k < 3; k++)
				a.aiDest[k] = (float)cJSON_GetArrayItem(ai, 2 + k)->valuedouble;
			a.aiDuration = (float)cJSON_GetArrayItem(ai, 5)->valuedouble;
		}
		a.creature = cJSON_IsTrue(cJSON_GetObjectItem(it, "creature"));
		for (int k = 0; k < 8; k++)
			if (const cJSON* sound = cJSON_GetArrayItem(arr(it, "sounds"), k))
				if (cJSON_IsString(sound)) a.sounds[k] = sound->valuestring;
		a.magicka = num(it, "magicka"); a.flee = num(it, "flee"); a.soul = num(it, "soul"); a.resistNormal = num(it, "resist_normal"); a.hello = (int)num(it, "hello", 30); a.alarm = (int)num(it, "alarm", 100);
		a.respawn = num(it, "respawn") != 0; a.essential = num(it, "essential") != 0; a.blood = (int)num(it, "blood"); a.afloat = (u8)num(it, "afloat");
		a.autocalc = num(it, "autocalc") != 0;
		a.ammo = lower(str(it, "ammo")); a.shield = lower(str(it, "shield"));
		const cJSON* cs;
		cJSON_ArrayForEach(cs, arr(it, "combat_spells"))
			a.combatSpells.push_back(lower(cs->valuestring));
		cJSON_ArrayForEach(cs, arr(it, "diseases"))
			a.diseases.push_back(lower(cs->valuestring));
		cJSON_ArrayForEach(cs, arr(it, "const_effects"))
			if (cJSON_GetArraySize(cs) >= 2)
				a.constEffects.push_back({ cJSON_GetArrayItem(cs, 0)->valueint, (float)cJSON_GetArrayItem(cs, 1)->valuedouble });
		a.accurateAttackBonus = (float)num(it, "accurate_attack_bonus");
		const cJSON* sp;
		cJSON_ArrayForEach(sp, arr(it, "spells"))
			a.spells.push_back(lower(sp->valuestring));
		const cJSON* at;
		cJSON_ArrayForEach(at, arr(it, "attack"))
			a.attack.emplace_back(cJSON_GetArrayItem(at, 0)->valueint, cJSON_GetArrayItem(at, 1)->valueint);
		const cJSON* td;
		cJSON_ArrayForEach(td, arr(it, "travel"))
		{
			TravelDest d;
			d.cell = str(td, "cell");
			for (int k = 0; k < 3; k++)
			{
				d.pos[k] = cJSON_GetArrayItem(arr(td, "pos"), k)->valuedouble;
				d.rot[k] = cJSON_GetArrayItem(arr(td, "rot"), k)->valuedouble;
			}
			if (const cJSON* g = arr(td, "grid"))
			{
				d.hasGrid = true;
				d.grid[0] = cJSON_GetArrayItem(g, 0)->valueint;
				d.grid[1] = cJSON_GetArrayItem(g, 1)->valueint;
			}
			a.travel.push_back(d);
		}
		return a;
	};
	forSection(root, "actors", [&](const cJSON* it) {
		g.actors.push_back(readActor(it));
	});
	if (!disabledEspIds.empty())
	{
		std::unordered_map<std::string, size_t> actorById;
		for (size_t i = 0; i < g.actors.size(); i++)
			actorById[lower(g.actors[i].id)] = i;
		int changed = 0, removed = 0;
		forSection(root, "actor_variants", [&](const cJSON* row) {
			const cJSON* chosen = nullptr;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			auto it = actorById.find(lower(str(row, "id")));
			if (it == actorById.end()) return;
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "actor") : nullptr;
			if (cJSON_IsObject(selected))
			{
				g.actors[it->second] = readActor(selected);
				g.actors[it->second].selectedEarlier = true;
			}
			else
			{
				g.actors[it->second].available = false;
				removed++;
			}
			changed++;
		});
		logf("game: %d actor selections after disabled ESPs (%d unavailable)", changed, removed);
	}
	logf("game: %d actors ready", (int)g.actors.size());
	bool invalidActorMedia = false;
	std::unordered_map<std::string, size_t> mediaActorById;
	for (size_t i = 0; i < g.actors.size(); i++) mediaActorById[lower(g.actors[i].id)] = i;
	std::unordered_set<std::string> selectedActorMedia;
	std::unordered_set<std::string> validatedActorMediaFiles;
	forSection(root, "actor_media", [&](const cJSON* row) {
		const std::string id = lower(str(row, "id"));
		auto actor = mediaActorById.find(id);
		const cJSON* slot = cJSON_GetObjectItem(row, "version");
		if (actor == mediaActorById.end() || !cJSON_IsNumber(slot) || slot->valuedouble < 0
			|| slot->valuedouble != slot->valueint) { invalidActorMedia = true; return; }
		ActorDef& chosen = g.actors[actor->second];
		if (!chosen.available || chosen.mediaVersion != slot->valueint) return;
		if (!selectedActorMedia.insert(id).second) { invalidActorMedia = true; return; }
		const cJSON* match = selectAssetMedia(row, disabledEspIds, invalidActorMedia, 1024);
		if (!match) return;
		const std::string library = str(match, "lib");
		const cJSON* skeleton = cJSON_GetObjectItem(match, "skel");
		if (!cJSON_IsNumber(skeleton) || skeleton->valuedouble != skeleton->valueint
			|| skeleton->valueint < -1 || skeleton->valueint > 100000
			|| library.empty() != (skeleton->valueint == -1)) { invalidActorMedia = true; return; }
		if (!library.empty())
		{
			if (library.size() > 192 || library.size() < 21 || library.compare(0, 13, "cells/actors/")
				|| library.substr(library.size() - 4) != ".aml") { invalidActorMedia = true; return; }
			for (size_t i = 13; i < library.size() - 4; i++)
				if (!((library[i] >= 'a' && library[i] <= 'z') || (library[i] >= '0' && library[i] <= '9')
					|| library[i] == '_' || library[i] == '/')) { invalidActorMedia = true; return; }
			for (const auto& path : { s_dataDir + "/" + library,
				cellPath(s_dataDir, "skel_" + std::to_string(skeleton->valueint), ".skl") })
			{
				if (validatedActorMediaFiles.count(path)) continue;
				FILE* file = fopen(path.c_str(), "rb");
				if (!file) { logf("game: actor media missing: %s", path.c_str()); invalidActorMedia = true; return; }
				unsigned char header[12] = {};
				const size_t bytes = fread(header, 1, sizeof(header), file);
				fclose(file);
				const unsigned value = header[4] | ((unsigned)header[5] << 8) | ((unsigned)header[6] << 16) | ((unsigned)header[7] << 24);
				const char* magic = path == s_dataDir + "/" + library ? "MWL1" : "MWS1";
				if (bytes != sizeof(header) || (memcmp(header, "MWZ1", 4) == 0 ? value < 12 :
					memcmp(header, magic, 4) != 0 || value != 1))
				{ logf("game: invalid actor media header: %s", path.c_str()); invalidActorMedia = true; return; }
				validatedActorMediaFiles.insert(path);
			}
		}
		const cJSON* scale = arr(match, "scale");
		if (cJSON_GetArraySize(scale) != 3) { invalidActorMedia = true; return; }
		for (int i = 0; i < 3; i++)
		{
			const cJSON* value = cJSON_GetArrayItem(scale, i);
			if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) || value->valuedouble <= 0
				|| value->valuedouble > 100) { invalidActorMedia = true; return; }
			chosen.mediaScale[i] = value->valuedouble;
		}
		// Derived NPC numbers must follow the same selected BODY/race/equipment
		// inputs as the library. Identity, AI, dialogue voices and script state
		// remain those of the already selected NPC/CREA record.
		if (const cJSON* derived = arr(match, "actor"))
		{
			if (!cJSON_IsObject(derived) || lower(str(derived, "id")) != lower(chosen.id))
			{ invalidActorMedia = true; return; }
			for (const auto& field : { std::make_pair("attributes", 8), std::make_pair("skills", 27) })
			{
				const cJSON* values = arr(derived, field.first);
				if (!values && !strcmp(field.first, "skills") && chosen.creature) continue;
				if (!cJSON_IsArray(values) || cJSON_GetArraySize(values) != field.second) { invalidActorMedia = true; return; }
				const cJSON* value;
				cJSON_ArrayForEach(value, values)
					if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) || value->valuedouble < 0 || value->valuedouble > 100000)
					{ invalidActorMedia = true; return; }
			}
			for (const char* field : { "health", "fatigue", "magicka", "armor", "resist_normal", "accurate_attack_bonus" })
				if (const cJSON* value = arr(derived, field))
					if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) || fabs(value->valuedouble) > 1000000)
					{ invalidActorMedia = true; return; }
			for (const char* field : { "weapon", "ammo", "shield" })
				if (const cJSON* value = arr(derived, field))
					if (!cJSON_IsString(value)) { invalidActorMedia = true; return; }
			for (const char* field : { "combat_spells", "diseases" }) if (const cJSON* spells = arr(derived, field))
			{
				if (!cJSON_IsArray(spells)) { invalidActorMedia = true; return; }
				const cJSON* spell;
				cJSON_ArrayForEach(spell, spells) if (!cJSON_IsString(spell)) { invalidActorMedia = true; return; }
			}
			if (const cJSON* effects = arr(derived, "const_effects"))
			{
				if (!cJSON_IsArray(effects)) { invalidActorMedia = true; return; }
				const cJSON* effect;
				cJSON_ArrayForEach(effect, effects)
				{
					const cJSON* id = cJSON_GetArrayItem(effect, 0), *magnitude = cJSON_GetArrayItem(effect, 1);
					if (!cJSON_IsArray(effect) || cJSON_GetArraySize(effect) != 2 || !cJSON_IsNumber(id)
						|| id->valuedouble != id->valueint || id->valueint < 0 || id->valueint > 142 || !cJSON_IsNumber(magnitude)
						|| !std::isfinite(magnitude->valuedouble) || fabs(magnitude->valuedouble) > 1000000)
					{ invalidActorMedia = true; return; }
				}
			}
			// These are the dependency-derived fields only. The converter's raw
			// actor entry can also contain unnormalised AI/travel metadata, which
			// belongs to the previously selected actor and must not be parsed here.
			for (int k = 0; k < 8; ++k) chosen.attributes[k] = cJSON_GetArrayItem(arr(derived, "attributes"), k)->valueint;
			for (int k = 0; k < 27; ++k)
			{
				const cJSON* value = cJSON_GetArrayItem(arr(derived, "skills"), k);
				chosen.skills[k] = value ? value->valueint : 20;
			}
			chosen.health = num(derived, "health", 50); chosen.fatigue = num(derived, "fatigue", 200);
			chosen.magicka = num(derived, "magicka"); chosen.armor = num(derived, "armor");
			chosen.weapon = lower(str(derived, "weapon")); chosen.ammo = lower(str(derived, "ammo")); chosen.shield = lower(str(derived, "shield"));
			chosen.combatSpells.clear(); chosen.constEffects.clear(); chosen.diseases.clear();
			const cJSON* value;
			cJSON_ArrayForEach(value, arr(derived, "combat_spells")) chosen.combatSpells.push_back(lower(value->valuestring));
			cJSON_ArrayForEach(value, arr(derived, "diseases")) chosen.diseases.push_back(lower(value->valuestring));
			cJSON_ArrayForEach(value, arr(derived, "const_effects"))
				chosen.constEffects.push_back({ cJSON_GetArrayItem(value, 0)->valueint, (float)cJSON_GetArrayItem(value, 1)->valuedouble });
			chosen.resistNormal = num(derived, "resist_normal"); chosen.accurateAttackBonus = num(derived, "accurate_attack_bonus");
		}
		chosen.sourceMedia = true;
		chosen.selectedEarlier |= chosen.lib != library || chosen.skel != skeleton->valueint;
		if (const cJSON* replace = arr(match, "replace"))
		{
			if (!cJSON_IsBool(replace)) { invalidActorMedia = true; return; }
			chosen.selectedEarlier |= cJSON_IsTrue(replace);
		}
		chosen.lib = library; chosen.skel = skeleton->valueint;
	});
	if (invalidActorMedia || invalidActorScale) { logf("game: invalid actor mesh asset profile"); cJSON_Delete(root); return false; }
	if (!validatedActorMediaFiles.empty())
		logf("game: validated %u unique actor media files", (unsigned)validatedActorMediaFiles.size());

	forSection(root, "objects", [&](const cJSON* it) {
		g.objects[it->string] = readObject(it);
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "object_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "object") : nullptr;
			if (cJSON_IsObject(selected)) g.objects[id] = readObject(selected);
			else g.objects.erase(id);
			changed++;
		});
		logf("game: %d object selections after disabled ESPs", changed);
	}
	logf("game: %d objects ready", (int)g.objects.size());

	forSection(root, "scripts", [&](const cJSON* it) {
		g.scripts[it->string] = readScript(it);
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "script_variants", [&](const cJSON* row) {
			const cJSON* chosen = nullptr;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			std::string id = lower(str(row, "id"));
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "script") : nullptr;
			if (cJSON_IsObject(selected)) g.scripts[id] = readScript(selected);
			else g.scripts.erase(id);
			changed++;
		});
		logf("game: %d script selections after disabled ESPs", changed);
	}
	logf("game: %d scripts ready", (int)g.scripts.size());

	int nextInfoUid = 0;
	forSection(root, "dialogue", [&](const cJSON* it) {
		Topic t;
		t.name = str(it, "name");
		t.lower = lower(t.name);
		t.type = num(it, "type");
		const cJSON* ij;
		cJSON_ArrayForEach(ij, arr(it, "infos"))
		{
			t.infos.push_back(readInfo(ij, nextInfoUid++));
		}
		g.topics.push_back(std::move(t));
	});
	logf("game: %d dialogue topics ready", (int)g.topics.size());
	if (!disabledEspIds.empty())
	{
		std::unordered_map<std::string, int> topicIndex;
		for (size_t i = 0; i < g.topics.size(); i++)
			topicIndex[std::to_string(g.topics[i].type) + ":" + g.topics[i].lower] = (int)i;
		std::unordered_map<int, std::vector<InfoLink>> changedLinks;
		int changed = 0;
		forSection(root, "dialogue_variants", [&](const cJSON* row) {
			const cJSON* chosen = nullptr;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string key = std::to_string((int)num(row, "type")) + ":" + lower(str(row, "topic"));
			auto topicIt = topicIndex.find(key);
			if (topicIt == topicIndex.end() && (!chosen || !cJSON_IsObject(cJSON_GetObjectItem(chosen, "info")))) return;
			if (topicIt == topicIndex.end())
			{
				Topic t;
				t.name = str(row, "topic"); t.lower = lower(t.name); t.type = (int)num(row, "type");
				g.topics.push_back(std::move(t));
				topicIt = topicIndex.emplace(key, (int)g.topics.size() - 1).first;
			}
			Topic& topic = g.topics[topicIt->second];
			const std::string id = lower(str(row, "id"));
			auto old = std::find_if(topic.infos.begin(), topic.infos.end(), [&](const Info& info) { return info.id == id; });
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "info") : nullptr;
			if (cJSON_IsObject(selected))
			{
				Info info = readInfo(selected, old == topic.infos.end() ? nextInfoUid++ : old->uid);
				if (old == topic.infos.end()) topic.infos.push_back(std::move(info));
				else *old = std::move(info);
				changedLinks[topicIt->second].push_back({ id, lower(str(chosen, "prev")), lower(str(chosen, "next")) });
			}
			else if (old != topic.infos.end()) topic.infos.erase(old);
			changed++;
		});
		for (auto& entry : changedLinks)
			orderSelectedInfos(g.topics[entry.first], entry.second);
		g.topics.erase(std::remove_if(g.topics.begin(), g.topics.end(),
			[](const Topic& t) { return t.infos.empty(); }), g.topics.end());
		logf("game: %d dialogue INFO selections after disabled ESPs", changed);
	}

	forSection(root, "journal", [&](const cJSON* it) {
		Journal& jn = g.journals[it->string];
		jn.name = str(it, "name");
		jn.title = str(it, "title");
		const cJSON* e;
		cJSON_ArrayForEach(e, arr(it, "entries"))
			jn.entries.push_back({ (int)num(e, "index"), str(e, "text"),
				cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "finished")) != 0,
				cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "restart")) != 0 });
	});

	cJSON_ArrayForEach(it, arr(root, "globals"))
	{
		std::string type = str(it, "type");
		char kind = type.empty() ? 'f' : type[0];
		g.globals[it->string] = { kind, validGlobalValue(kind, num(it, "value")) };
	}
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "global_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* entry = chosen ? cJSON_GetObjectItem(chosen, "entry") : nullptr;
			if (cJSON_IsObject(entry))
			{
				std::string type = str(entry, "type");
				char kind = type.empty() ? 'f' : type[0];
				g.globals[id] = { kind, validGlobalValue(kind, num(entry, "value")) };
			}
			else g.globals.erase(id);
			changed++;
		});
		logf("game: %d global selections after disabled ESPs", changed);
	}

	forSection(root, "gmst", [&](const cJSON* it) {
		if (cJSON_IsString(it))
			g.gmstText[it->string] = it->valuestring;
		else if (cJSON_IsNumber(it))
			g.gmstNum[it->string] = (float)it->valuedouble;
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "gmst_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			g.gmstText.erase(id);
			g.gmstNum.erase(id);
			const cJSON* value = chosen ? cJSON_GetObjectItem(chosen, "value") : nullptr;
			if (cJSON_IsString(value)) g.gmstText[id] = value->valuestring;
			else if (cJSON_IsNumber(value)) g.gmstNum[id] = (float)value->valuedouble;
			changed++;
		});
		logf("game: %d game setting selections after disabled ESPs", changed);
	}

	forSection(root, "classes", [&](const cJSON* it) {
		g.classes.push_back(readClass(it));
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "class_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			auto old = std::find_if(g.classes.begin(), g.classes.end(),
				[&](const ClassDef& c) { return lower(c.id) == id; });
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "class") : nullptr;
			if (cJSON_IsObject(selected))
			{
				ClassDef c = readClass(selected);
				if (old == g.classes.end()) g.classes.push_back(std::move(c));
				else *old = std::move(c);
			}
			else if (old != g.classes.end()) g.classes.erase(old);
			changed++;
		});
		logf("game: %d class selections after disabled ESPs", changed);
	}

	forSection(root, "races", [&](const cJSON* it) {
		g.races.push_back(readRace(it));
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "race_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			auto old = std::find_if(g.races.begin(), g.races.end(),
				[&](const RaceDef& race) { return lower(race.id) == id; });
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "race") : nullptr;
			if (cJSON_IsObject(selected))
			{
				RaceDef race = readRace(selected);
				if (old == g.races.end()) g.races.push_back(std::move(race));
				else *old = std::move(race);
			}
			else if (old != g.races.end()) g.races.erase(old);
			changed++;
		});
		logf("game: %d race selections after disabled ESPs", changed);
	}

	forSection(root, "birthsigns", [&](const cJSON* it) {
		g.birthsigns.push_back(readBirthsign(it));
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "birthsign_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			auto old = std::find_if(g.birthsigns.begin(), g.birthsigns.end(),
				[&](const BirthDef& b) { return lower(b.id) == id; });
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "birthsign") : nullptr;
			if (cJSON_IsObject(selected))
			{
				BirthDef b = readBirthsign(selected);
				if (old == g.birthsigns.end()) g.birthsigns.push_back(std::move(b));
				else *old = std::move(b);
			}
			else if (old != g.birthsigns.end()) g.birthsigns.erase(old);
			changed++;
		});
		logf("game: %d birthsign selections after disabled ESPs", changed);
	}

	forSection(root, "spells", [&](const cJSON* it) {
		g.spells[it->string] = readSpell(it);
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "spell_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "spell") : nullptr;
			if (cJSON_IsObject(selected)) g.spells[id] = readSpell(selected);
			else g.spells.erase(id);
			changed++;
		});
		logf("game: %d spell selections after disabled ESPs", changed);
	}
	auto readEnchantment = [&](const std::string& id, const cJSON* it) {
		SpellDef s;
		s.id = id;
		s.type = ENCH_ONCE + (int)num(it, "type");
		s.cost = num(it, "cost");
		s.charge = num(it, "charge");
		s.effects = readEffects(arr(it, "effects"));
		g.spells[id] = std::move(s);
	};
	forSection(root, "enchantments", [&](const cJSON* it) {
		readEnchantment(it->string, it);
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "enchantment_variants", [&](const cJSON* row) {
			const cJSON* chosen = nullptr;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "entry") : nullptr;
			if (cJSON_IsObject(selected)) readEnchantment(id, selected);
			else g.spells.erase(id);
			changed++;
		});
		logf("game: %d enchantment selections after disabled ESPs", changed);
	}
	auto readMagicEffect = [](const cJSON* it, int effect) {
		MagicEffectDef me = { (int)num(it, "school"), (float)num(it, "cost", 1.0),
			(int)num(it, "flags"), (int)num(it, "ic", -1), str(it, "name") };
		me.flags = magicEffectFlags(effect, me.flags);
		me.cvfx = str(it, "cvfx"); me.bvfx = str(it, "bvfx"); me.hvfx = str(it, "hvfx"); me.avfx = str(it, "avfx");
		me.snd[0] = str(it, "csnd"); me.snd[1] = str(it, "bsnd"); me.snd[2] = str(it, "hsnd"); me.snd[3] = str(it, "asnd");
		if (const cJSON* c = cJSON_GetObjectItem(it, "rgb"))
			if (cJSON_GetArraySize(c) == 3)
				me.rgb = (std::min(255, cJSON_GetArrayItem(c, 0)->valueint) << 16) | (std::min(255, cJSON_GetArrayItem(c, 1)->valueint) << 8)
					| std::min(255, cJSON_GetArrayItem(c, 2)->valueint);
		return me;
	};
	cJSON_ArrayForEach(it, arr(root, "magic_effects"))
		g.magicEffects[atoi(it->string)] = readMagicEffect(it, atoi(it->string));
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "magic_effect_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const int id = atoi(str(row, "id").c_str());
			const cJSON* entry = chosen ? cJSON_GetObjectItem(chosen, "entry") : nullptr;
			if (cJSON_IsObject(entry)) g.magicEffects[id] = readMagicEffect(entry, id);
			else g.magicEffects.erase(id);
			changed++;
		});
		logf("game: %d magic effect selections after disabled ESPs", changed);
	}

	auto readSkill = [&](const cJSON* it) {
		SkillDef sd = { (int)num(it, "attribute"), (int)num(it, "specialization"), str(it, "desc"), { 1, 1, 1, 1 } };
		for (int k = 0; k < 4; k++)
			if (const cJSON* u = cJSON_GetArrayItem(arr(it, "use"), k))
				sd.use[k] = u->valuedouble;
		return sd;
	};
	cJSON_ArrayForEach(it, arr(root, "skills"))
		g.skills.push_back(readSkill(it));
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "skill_variants", [&](const cJSON* row) {
			const cJSON* chosen = nullptr;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const int id = (int)num(row, "id", -1);
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "entry") : nullptr;
			if (id < 0 || id >= (int)g.skills.size() || !cJSON_IsObject(selected)) return;
			g.skills[id] = readSkill(selected);
			changed++;
		});
		logf("game: %d skill selections after disabled ESPs", changed);
	}

	cJSON_ArrayForEach(it, arr(root, "sounds"))
		g.sounds[it->string] = { str(it, "file"), (float)num(it, "volume", 1.0), (int)num(it, "min"), (int)num(it, "max") };
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "sound_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* entry = chosen ? cJSON_GetObjectItem(chosen, "entry") : nullptr;
			if (cJSON_IsObject(entry))
				g.sounds[id] = { str(entry, "file"), (float)num(entry, "volume", 1.0),
					(int)num(entry, "min"), (int)num(entry, "max") };
			else g.sounds.erase(id);
			changed++;
		});
		logf("game: %d sound selections after disabled ESPs", changed);
	}
	forSection(root, "voices", [&](const cJSON* it) {
		std::string path = voicePathKey(it->string);
		// Older ESP-generated indices retain doubled separators from Say
		// literals. Match the converter's virtual paths, preferring a canonical
		// entry when both the old alias and an explicit entry are present.
		if (path == it->string || !g.voices.count(path)) g.voices[path] = it->valuestring;
		if (path.rfind("vo\\aiv\\", 0) == 0) g.hasVoicedDialoguePack = true;
	});
	cJSON_ArrayForEach(it, arr(root, "music_battle"))
		if (cJSON_IsString(it))
			g.battleMusic.push_back(it->valuestring);
	cJSON_ArrayForEach(it, arr(root, "music"))
		g.music.push_back(it->valuestring);

	for (int k = 0; k < 2; k++)
		cJSON_ArrayForEach(it, arr(root, k ? "skip_chargen_items" : "start_items"))
		{
			const cJSON* id = cJSON_GetArrayItem(it, 1);
			if (cJSON_IsString(id))
				(k ? g.skipChargenItems : g.startItems).emplace_back(cJSON_GetArrayItem(it, 0)->valueint, lower(id->valuestring));
		}
	g.waterSound = str(cJSON_GetObjectItem(root, "ambient"), "water");
	auto selectSourceVersions = [&](const char* section, std::unordered_map<std::string, int>& choices) {
		int changed = 0;
		forSection(root, section, [&](const cJSON* row) {
			const cJSON* sources = arr(row, "sources");
			int latest = cJSON_GetArraySize(sources) - 1;
			int selected = -1;
			for (int i = latest; i >= 0; i--)
			{
				const cJSON* source = cJSON_GetArrayItem(sources, i);
				if (cJSON_IsString(source) && !disabledEspIds.count(source->valuestring))
				{
					selected = i;
					break;
				}
			}
			choices[str(row, "id")] = selected;
			changed += selected != latest;
		});
		return changed;
	};
	int referenceSelections = selectSourceVersions("reference_variants", g.refVariantChoice);
	if (referenceSelections)
		logf("game: %d CELL reference selections after disabled ESPs", referenceSelections);
	int landSelections = selectSourceVersions("land_variants", g.landVariantChoice);
	if (landSelections)
		logf("game: %d LAND selections after disabled ESPs", landSelections);
	int textureSelections = selectSourceVersions("ltex_variants", g.ltexVariantChoice);
	if (textureSelections)
		logf("game: %d LTEX selections after disabled ESPs", textureSelections);
	forSection(root, "land_variants", [&](const cJSON* row) {
		const std::string id = str(row, "id");
		auto selected = g.landVariantChoice.find(id);
		if (selected == g.landVariantChoice.end()) return;
		const cJSON* files = arr(row, "files");
		const cJSON* file = selected->second < 0 ? cJSON_GetObjectItem(row, "absent_file")
			: cJSON_GetArrayItem(files, selected->second);
		if (!cJSON_IsString(file) || !file->valuestring[0]) return;
		for (auto& cell : g.cells)
			if (!cell.interior && id == std::to_string(cell.gx) + "," + std::to_string(cell.gy))
			{
				cell.geometryFile = file->valuestring;
				break;
			}
	});
	bool missingLandGeometry = false;
	forSection(root, "land_geometry", [&](const cJSON* row) {
		const cJSON* neighbors = arr(row, "neighbors");
		const cJSON* textures = arr(row, "textures");
		const int landCount = cJSON_GetArraySize(neighbors);
		const int count = landCount + cJSON_GetArraySize(textures);
		if (!count) { missingLandGeometry = true; return; }
		bool found = false;
		const cJSON* profile;
		cJSON_ArrayForEach(profile, arr(row, "profiles"))
		{
			const cJSON* versions = arr(profile, "versions");
			if (cJSON_GetArraySize(versions) != count) continue;
			bool matches = true;
			for (int i = 0; i < count; i++)
			{
				const cJSON* neighbor = i < landCount ? cJSON_GetArrayItem(neighbors, i)
					: cJSON_GetArrayItem(textures, i - landCount);
				const cJSON* version = cJSON_GetArrayItem(versions, i);
				if (!cJSON_IsString(neighbor) || !cJSON_IsNumber(version)) { matches = false; break; }
				const auto& choices = i < landCount ? g.landVariantChoice : g.ltexVariantChoice;
				auto selected = choices.find(neighbor->valuestring);
				if (selected == choices.end() || selected->second != version->valueint)
				{
					matches = false;
					break;
				}
			}
			if (!matches) continue;
			const std::string id = str(row, "id"), file = str(profile, "file");
			if (file.empty()) { missingLandGeometry = true; break; }
			found = true;
			for (auto& cell : g.cells)
				if (!cell.interior && id == std::to_string(cell.gx) + "," + std::to_string(cell.gy))
				{
					cell.geometryFile = file;
					break;
				}
			break;
		}
		if (!found)
		{
			logf("game: no LAND geometry profile for %s", str(row, "id").c_str());
			missingLandGeometry = true;
		}
	});
	if (missingLandGeometry)
	{
		cJSON_Delete(root);
		return false;
	}
	bool missingDistantStatics = false;
	std::unordered_set<std::string> distantStaticRows;
	forSection(root, "distant_static_variants", [&](const cJSON* row) {
		const std::string id = str(row, "id");
		if (id.empty() || !distantStaticRows.insert(id).second) { missingDistantStatics = true; return; }
		if (cJSON_GetObjectItem(row, "assets"))
		{
			const cJSON* profile = selectAssetMedia(row, disabledEspIds, missingDistantStatics, 1024);
			if (!profile) return;
			const cJSON* file = cJSON_GetObjectItem(profile, "file");
			if (cJSON_IsString(file)) g.distantStaticFiles[id] = file->valuestring;
			else if (!cJSON_IsNull(file)) missingDistantStatics = true;
			return;
		}
		const cJSON* references = arr(row, "references");
		const cJSON* objects = arr(row, "objects");
		const int refCount = cJSON_GetArraySize(references);
		const int count = refCount + cJSON_GetArraySize(objects);
		std::vector<int> selectedVersions;
		for (int i = 0; i < refCount; i++)
		{
			const cJSON* id = cJSON_GetArrayItem(references, i);
			if (!cJSON_IsString(id)) { missingDistantStatics = true; break; }
			auto choice = g.refVariantChoice.find(id->valuestring);
			if (choice == g.refVariantChoice.end()) { missingDistantStatics = true; break; }
			selectedVersions.push_back(choice->second);
		}
		const cJSON* object;
		cJSON_ArrayForEach(object, objects)
		{
			const cJSON* sources = arr(object, "sources");
			if (!cJSON_IsString(cJSON_GetObjectItem(object, "id")) || !cJSON_GetArraySize(sources))
			{
				missingDistantStatics = true;
				break;
			}
			int selected = -1;
			for (int i = cJSON_GetArraySize(sources) - 1; i >= 0; i--)
			{
				const cJSON* source = cJSON_GetArrayItem(sources, i);
				if (!cJSON_IsString(source)) { missingDistantStatics = true; break; }
				if (!disabledEspIds.count(source->valuestring)) { selected = i; break; }
			}
			selectedVersions.push_back(selected);
		}
		if (missingDistantStatics) return;
		bool found = false;
		const cJSON* profile;
		cJSON_ArrayForEach(profile, arr(row, "profiles"))
		{
			const cJSON* versions = arr(profile, "versions");
			if (cJSON_GetArraySize(versions) != count) continue;
			bool matches = count > 0 && selectedVersions.size() == (size_t)count;
			for (int i = 0; matches && i < count; i++)
			{
				const cJSON* version = cJSON_GetArrayItem(versions, i);
				matches = cJSON_IsNumber(version) && version->valuedouble == selectedVersions[i];
			}
			if (!matches) continue;
			found = true;
			const cJSON* file = cJSON_GetObjectItem(profile, "file");
			if (cJSON_IsString(file)) g.distantStaticFiles[str(row, "id")] = file->valuestring;
			else if (!cJSON_IsNull(file)) missingDistantStatics = true;
			break;
		}
		if (!found)
		{
			logf("game: no distant static profile for %s", str(row, "id").c_str());
			missingDistantStatics = true;
		}
	});
	if (missingDistantStatics)
	{
		cJSON_Delete(root);
		return false;
	}
	if (!disabledEspIds.empty())
	{
		int changed = 0, absent = 0;
		forSection(root, "cell_header_variants", [&](const cJSON* row) {
			const cJSON* chosen = nullptr;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = str(row, "id");
			for (auto& cell : g.cells)
			{
				if (cell.file != id) continue;
				cell.available = chosen != nullptr || !cell.interior;
				if (chosen)
				{
					cell.noSleep = cJSON_IsTrue(cJSON_GetObjectItem(chosen, "nosleep"));
					cell.region = str(chosen, "region");
					const std::string file = str(chosen, "file");
					// Exterior header names/regions do not replace the LAND profile.
					if (!file.empty() && (cell.interior || cell.geometryFile.empty())) cell.geometryFile = file;
				}
				else
				{
					cell.noSleep = false;
					cell.region.clear();
					absent += cell.interior;
				}
				changed++;
				break;
			}
		});
		if (changed) logf("game: %d CELL header selections, %d additive cells absent", changed, absent);
	}
	bool missingObjectGeometry = false;
	int selectedObjectGeometry = 0;
	forSection(root, "object_geometry", [&](const cJSON* row) {
		const std::string id = str(row, "id");
		CellDef* cell = nullptr;
		for (auto& candidate : g.cells)
			if (candidate.file == id) { cell = &candidate; break; }
		if (!cell) { missingObjectGeometry = true; return; }
		const std::string base = cell->geometryFile.empty() ? cell->file : cell->geometryFile;
		const cJSON* objects = arr(row, "objects");
		std::vector<int> selections;
		const cJSON* object;
		cJSON_ArrayForEach(object, objects)
		{
			const cJSON* sources = arr(object, "sources");
			if (!cJSON_IsString(cJSON_GetObjectItem(object, "id")) || !cJSON_GetArraySize(sources))
			{
				missingObjectGeometry = true;
				return;
			}
			int selected = -1;
			for (int i = cJSON_GetArraySize(sources) - 1; i >= 0; i--)
			{
				const cJSON* source = cJSON_GetArrayItem(sources, i);
				if (!cJSON_IsString(source)) { missingObjectGeometry = true; return; }
				if (!disabledEspIds.count(source->valuestring)) { selected = i; break; }
			}
			selections.push_back(selected);
		}
		if (selections.empty()) { missingObjectGeometry = true; return; }
		bool found = false;
		const cJSON* profile;
		cJSON_ArrayForEach(profile, arr(row, "profiles"))
		{
			if (str(profile, "base") != base) continue;
			const cJSON* versions = arr(profile, "versions");
			if (cJSON_GetArraySize(versions) != (int)selections.size()) continue;
			bool matches = true;
			for (int i = 0; i < (int)selections.size(); i++)
			{
				const cJSON* version = cJSON_GetArrayItem(versions, i);
				if (!cJSON_IsNumber(version) || version->valueint != selections[i])
				{ matches = false; break; }
			}
			if (!matches) continue;
			const std::string file = str(profile, "file");
			if (file.empty()) { missingObjectGeometry = true; return; }
			cell->geometryFile = file;
			selectedObjectGeometry += file != base;
			found = true;
			break;
		}
		if (!found)
		{
			logf("game: no object geometry profile for %s using %s", id.c_str(), base.c_str());
			missingObjectGeometry = true;
		}
	});
	if (missingObjectGeometry)
	{
		cJSON_Delete(root);
		return false;
	}
	if (selectedObjectGeometry)
		logf("game: %d cells selected alternate object geometry", selectedObjectGeometry);
	bool invalidMeshGeometry = false;
	int selectedMeshGeometry = 0;
	std::unordered_map<std::string, std::string> meshBases;
	std::unordered_set<std::string> selectedMeshCells;
	for (const auto& cell : g.cells)
		meshBases[cell.file] = cell.geometryFile.empty() ? cell.file : cell.geometryFile;
	auto meshCellFilename = [](const std::string& file) {
		if (file.empty() || file.size() > 192) return false;
		for (char c : file)
			if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
		return true;
	};
	forSection(root, "mesh_geometry", [&](const cJSON* row) {
		const std::string id = str(row, "id"), base = str(row, "base");
		if (!meshBases.count(id) || !meshCellFilename(base)) { invalidMeshGeometry = true; return; }
		if (meshBases[id] != base) return;
		if (!selectedMeshCells.insert(id).second) { invalidMeshGeometry = true; return; }
		std::vector<int> selections;
		const cJSON* asset;
		cJSON_ArrayForEach(asset, arr(row, "assets"))
		{
			if (str(asset, "id").empty()) { invalidMeshGeometry = true; return; }
			const cJSON* versions = arr(asset, "versions");
			if (!cJSON_GetArraySize(versions)) { invalidMeshGeometry = true; return; }
			int selected = -1;
			for (int i = 0; i < cJSON_GetArraySize(versions); i++)
			{
				const cJSON* providers = arr(cJSON_GetArrayItem(versions, i), "sources");
				if (!cJSON_GetArraySize(providers)) { invalidMeshGeometry = true; return; }
				bool active = false;
				const cJSON* provider;
				cJSON_ArrayForEach(provider, providers)
				{
					if (!cJSON_IsString(provider)) { invalidMeshGeometry = true; return; }
					active |= !provider->valuestring[0] || !disabledEspIds.count(provider->valuestring);
				}
				if (active) selected = i;
			}
			selections.push_back(selected);
		}
		if (selections.empty()) { invalidMeshGeometry = true; return; }
		bool found = false;
		const cJSON* profile;
		cJSON_ArrayForEach(profile, arr(row, "profiles"))
		{
			const cJSON* versions = arr(profile, "versions");
			if (cJSON_GetArraySize(versions) != (int)selections.size()) continue;
			bool matches = true;
			for (int i = 0; i < (int)selections.size(); i++)
			{
				const cJSON* version = cJSON_GetArrayItem(versions, i);
				if (!cJSON_IsNumber(version) || version->valuedouble != selections[i])
				{ matches = false; break; }
			}
			if (!matches) continue;
			const std::string file = str(profile, "file");
			if (!meshCellFilename(file)) { invalidMeshGeometry = true; return; }
			for (auto& cell : g.cells) if (cell.file == id) cell.geometryFile = file;
			selectedMeshGeometry += file != base;
			found = true;
			break;
		}
		if (!found)
		{
			logf("game: no mesh asset geometry profile for %s using %s", id.c_str(), base.c_str());
			invalidMeshGeometry = true;
		}
	});
	if (invalidMeshGeometry) { cJSON_Delete(root); return false; }
	if (selectedMeshGeometry)
		logf("game: %d cells selected alternate mesh asset geometry", selectedMeshGeometry);
	if (g.strictGeometryReferences)
		for (const auto& cell : g.cells)
		{
			if (!cell.available || cell.geometryFile.empty() || cell.geometryFile == cell.file) continue;
			const std::string path = cellPath(s_dataDir, cell.geometryFile, ".json");
			FILE* input = fopen(path.c_str(), "rb");
			if (!input) { logf("game: missing geometry references %s", path.c_str()); cJSON_Delete(root); return false; }
			fclose(input);
		}
	forSection(root, "ref_cells", [&](const cJSON* it0) {
		const cJSON* c;
		cJSON_ArrayForEach(c, it0)
			g.refCells[it0->string].push_back(c->valueint);
	});
	forSection(root, "exit_routes", [&](const cJSON* cell) {
		const cJSON* entry;
		cJSON_ArrayForEach(entry, cell)
		{
			GameData::ExitRoute route;
			route.door = str(entry, "door");
			route.exit = str(entry, "exit");
			route.hops = (int)num(entry, "hops");
			const cJSON* position = arr(entry, "pos");
			for (int axis = 0; axis < 3; axis++)
				if (const cJSON* v = cJSON_GetArrayItem(position, axis)) route.pos[axis] = (float)v->valuedouble;
			const cJSON* segment;
			cJSON_ArrayForEach(segment, arr(entry, "path"))
			{
				if (!cJSON_IsString(segment)) continue;
				if (!route.path.empty()) route.path += " > ";
				route.path += segment->valuestring;
			}
			g.exitRoutes[cell->string].push_back(route);
		}
	});
	if (const cJSON* m = cJSON_GetObjectItem(root, "map"))
	{
		g.map.file = str(m, "file");
		g.map.originX = cJSON_GetArrayItem(arr(m, "origin"), 0)->valuedouble;
		g.map.originY = cJSON_GetArrayItem(arr(m, "origin"), 1)->valuedouble;
		g.map.unitsPerPixel = num(m, "units_per_pixel", 128);
		g.map.width = num(m, "width"); g.map.height = num(m, "height");
		g.map.texWidth = num(m, "tex_width"); g.map.texHeight = num(m, "tex_height");
		const cJSON* l;
		cJSON_ArrayForEach(l, arr(m, "labels"))
			g.map.labels.push_back({ str(l, "text"), (float)num(l, "x"), (float)num(l, "y") });
		if (const cJSON* d = cJSON_GetObjectItem(m, "detail"))
		{
			g.map.detailUnitsPerPixel = num(d, "units_per_pixel");
			g.map.detailWidth = num(d, "width"); g.map.detailHeight = num(d, "height");
			cJSON_ArrayForEach(l, arr(d, "tiles"))
			{
				MapTile t;
				t.file = str(l, "file");
				t.x = num(l, "x"); t.y = num(l, "y"); t.w = num(l, "w"); t.h = num(l, "h");
				t.ox = num(l, "ox"); t.oy = num(l, "oy");
				t.texWidth = num(l, "tex_width"); t.texHeight = num(l, "tex_height");
				g.map.tiles.push_back(t);
			}
		}
		auto readMapPatch = [&](const cJSON* variant) {
			MapPatch patch;
			patch.cell = str(variant, "cell");
			const cJSON* neighbors = arr(variant, "neighbors");
			const cJSON* textures = arr(variant, "textures");
			const cJSON* versions = arr(variant, "versions");
			const int landCount = cJSON_GetArraySize(neighbors);
			const int count = landCount + cJSON_GetArraySize(textures);
			bool selected = count > 0 && cJSON_GetArraySize(versions) == count;
			for (int i = 0; selected && i < count; i++)
			{
				const cJSON* key = i < landCount ? cJSON_GetArrayItem(neighbors, i)
					: cJSON_GetArrayItem(textures, i - landCount);
				const cJSON* version = cJSON_GetArrayItem(versions, i);
				if (!cJSON_IsString(key) || !cJSON_IsNumber(version)) { selected = false; break; }
				const auto& choices = i < landCount ? g.landVariantChoice : g.ltexVariantChoice;
				auto choice = choices.find(key->valuestring);
				selected = choice != choices.end() && choice->second == version->valueint;
			}
			if (!selected) return;
			auto readPatch = [&](const cJSON* entry, MapPatchImage& image) {
				if (!entry) return;
				image.file = str(entry, "file");
				image.x = num(entry, "x"); image.y = num(entry, "y");
				image.w = num(entry, "w"); image.h = num(entry, "h");
				image.texWidth = num(entry, "tex_width"); image.texHeight = num(entry, "tex_height");
			};
			readPatch(cJSON_GetObjectItem(variant, "base"), patch.base);
			readPatch(cJSON_GetObjectItem(variant, "detail"), patch.detail);
			g.map.patches.push_back(std::move(patch));
		};
		// Older audit packs put these rows beside the base map. New packs stream
		// them separately so a large world never inflates the root JSON.
		const cJSON* variant;
		cJSON_ArrayForEach(variant, arr(m, "variants")) readMapPatch(variant);
		forSection(root, "map_variants", readMapPatch);
	}
	bool invalidLandMedia = false;
	std::unordered_set<std::string> landMediaCells;
	forSection(root, "land_media", [&](const cJSON* row) {
		const std::string id = str(row, "id");
		char* end = nullptr;
		long gx = strtol(id.c_str(), &end, 10);
		if (end == id.c_str() || *end != ',') { invalidLandMedia = true; return; }
		const char* yStart = end + 1;
		long gy = strtol(yStart, &end, 10);
		if (end == yStart || *end || gx < std::numeric_limits<int>::min() || gx > std::numeric_limits<int>::max()
			|| gy < std::numeric_limits<int>::min() || gy > std::numeric_limits<int>::max()
			|| id != std::to_string(gx) + "," + std::to_string(gy) || !landMediaCells.insert(id).second
			|| landMediaCells.size() > 4096) { invalidLandMedia = true; return; }
		const cJSON* profile = selectAssetMedia(row, disabledEspIds, invalidLandMedia, 1024);
		if (!profile) return;
		const cJSON* distant = cJSON_GetObjectItem(profile, "distant");
		if (cJSON_IsString(distant))
		{
			const std::string file = distant->valuestring;
			if (file.empty() || file.size() > 80 || file.rfind("distant_land_v_", 0) != 0
				|| file.size() < 4 || file.substr(file.size() - 4) != ".bin"
				|| !std::all_of(file.begin(), file.end(), [](char c) {
					return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
				})) { invalidLandMedia = true; return; }
			g.distantTerrainFiles[id] = file;
		}
		else if (!cJSON_IsNull(distant)) { invalidLandMedia = true; return; }
		MapPatch patch;
		patch.cell = id;
		auto readImage = [&](const char* field, MapPatchImage& image, int width, int height) {
			const cJSON* entry = cJSON_GetObjectItem(profile, field);
			if (cJSON_IsNull(entry)) return;
			if (!cJSON_IsObject(entry)) { invalidLandMedia = true; return; }
			image.file = str(entry, "file");
			if (!textureFilename(image.file) || image.file.rfind("map_v_media_", 0) != 0)
			{ invalidLandMedia = true; return; }
			for (const auto& part : { std::make_pair("x", &image.x), std::make_pair("y", &image.y),
				std::make_pair("w", &image.w), std::make_pair("h", &image.h),
				std::make_pair("tex_width", &image.texWidth), std::make_pair("tex_height", &image.texHeight) })
			{
				const cJSON* value = cJSON_GetObjectItem(entry, part.first);
				if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) || value->valuedouble != value->valueint
					|| value->valueint < 0 || value->valueint > 1048576) { invalidLandMedia = true; return; }
				*part.second = value->valueint;
			}
			if (image.w <= 0 || image.h <= 0 || image.x + image.w > width || image.y + image.h > height
				|| image.texWidth < 8 || image.texHeight < 8 || image.texWidth > 1024 || image.texHeight > 1024
				|| (image.texWidth & (image.texWidth - 1)) || (image.texHeight & (image.texHeight - 1))
				|| image.w > image.texWidth || image.h > image.texHeight) { invalidLandMedia = true; return; }
			const cJSON* crc = cJSON_GetObjectItem(entry, "crc");
			if (!cJSON_IsNumber(crc) || !std::isfinite(crc->valuedouble) || crc->valuedouble < 0
				|| crc->valuedouble > 4294967295.0 || floor(crc->valuedouble) != crc->valuedouble)
			{ invalidLandMedia = true; return; }
			const std::string path = shardedPath(s_dataDir, "land", image.file);
			FILE* file = fopen(path.c_str(), "rb");
			if (!file) { invalidLandMedia = true; return; }
			long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
			bool valid = size >= 5 && size <= 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0;
			uLong actual = crc32(0, Z_NULL, 0);
			u8 buffer[4096];
			long read = 0;
			while (valid && read < size)
			{
				size_t got = fread(buffer, 1, std::min<long>(sizeof(buffer), size - read), file);
				if (!got) { valid = false; break; }
				actual = crc32(actual, buffer, got); read += got;
			}
			fclose(file);
			if (!valid || actual != (uLong)crc->valuedouble) invalidLandMedia = true;
		};
		readImage("base", patch.base, g.map.width, g.map.height);
		readImage("detail", patch.detail, g.map.detailWidth, g.map.detailHeight);
		if (invalidLandMedia) return;
		// A joint row owns this cell even when its selected profile is baseline.
		g.map.patches.erase(std::remove_if(g.map.patches.begin(), g.map.patches.end(),
			[&](const MapPatch& earlier) { return earlier.cell == id; }), g.map.patches.end());
		if (!patch.base.file.empty() || !patch.detail.file.empty()) g.map.patches.push_back(std::move(patch));
	});
	if (invalidLandMedia || (g.distantVariants && !g.distantTerrainFiles.empty()))
	{
		logf("game: invalid baked terrain/map source profile");
		cJSON_Delete(root); return false;
	}

	readUiTheme(g.ui, section(root, "ui"));

	const cJSON* ts;
	if (const cJSON* wt = cJSON_GetObjectItem(root, "weather"))
	{
		static const char* kinds[4] = { "sky", "fog", "ambient", "sun" };
		for (int k = 0; k < 4; k++)
			for (int t = 0; t < 4; t++)
				for (int c = 0; c < 3; c++)
					if (const cJSON* v = cJSON_GetArrayItem(cJSON_GetArrayItem(cJSON_GetObjectItem(wt, kinds[k]), t), c))
						g.weather[k][t][c] = (float)v->valuedouble;
		g.hasWeather = true;
	}
	const cJSON* wty;
	cJSON_ArrayForEach(wty, cJSON_GetObjectItem(root, "weather_types"))
	{
		WeatherType t;
		t.name = str(wty, "name");
		static const char* kinds[4] = { "sky", "fog", "ambient", "sun" };
		for (int k = 0; k < 4; k++)
			for (int ti = 0; ti < 4; ti++)
				for (int c = 0; c < 3; c++)
					if (const cJSON* v = cJSON_GetArrayItem(cJSON_GetArrayItem(cJSON_GetObjectItem(wty, kinds[k]), ti), c))
						t.colors[k][ti][c] = (float)v->valuedouble;
		for (int k = 0; k < 2; k++)
			if (const cJSON* v = cJSON_GetArrayItem(cJSON_GetObjectItem(wty, "fog_depth"), k))
				t.fog[k] = (float)v->valuedouble;
		t.sound = str(wty, "sound");
		t.delta = (float)num(wty, "delta", t.delta);
		t.wind = (float)num(wty, "wind", t.wind);
		t.glare = (float)num(wty, "glare", t.glare);
		t.rainThreshold = (float)num(wty, "rain_threshold", t.rainThreshold);
		t.thunderFreq = (float)num(wty, "thunder_freq", t.thunderFreq);
		t.thunderThreshold = (float)num(wty, "thunder_threshold", t.thunderThreshold);
		t.flashDecrement = (float)num(wty, "flash_decrement", t.flashDecrement);
		t.cloudsMax = (float)num(wty, "clouds_max", t.cloudsMax);
		t.precip = num(wty, "precip", 0.0) != 0.0;
		g.weatherTypes.push_back(t);
	}
	g.weatherHours = (float)num(root, "weather_hours", 20.0);
	if (const cJSON* wc = cJSON_GetObjectItem(root, "weather_clock"))
	{
		WeatherClock& c = g.weatherClock;
		c.sunrise = (float)num(wc, "sunrise", c.sunrise);
		c.sunset = (float)num(wc, "sunset", c.sunset);
		c.sunriseDur = (float)num(wc, "sunrise_duration", c.sunriseDur);
		c.sunsetDur = (float)num(wc, "sunset_duration", c.sunsetDur);
		for (int k = 0; k < 4; k++)
			for (int j = 0; j < 4; j++)
				if (const cJSON* v = cJSON_GetArrayItem(cJSON_GetArrayItem(cJSON_GetObjectItem(wc, "windows"), k), j))
					c.win[k][j] = (float)v->valuedouble;
	}
	auto readRegion = [&](const cJSON* rg) {
		RegionDef r;
		r.name = str(rg, "name");
		r.sleep = str(rg, "sleep");
		{
			const cJSON* a;
			cJSON_ArrayForEach(a, cJSON_GetObjectItem(rg, "ambient"))
				r.ambient.emplace_back(cJSON_GetArrayItem(a, 0)->valuestring, cJSON_GetArrayItem(a, 1)->valueint);
		}
		for (int k = 0; k < 10; k++)
			if (const cJSON* v = cJSON_GetArrayItem(cJSON_GetObjectItem(rg, "chances"), k))
				r.chances[k] = v->valueint;
		return r;
	};
	const cJSON* rg;
	cJSON_ArrayForEach(rg, cJSON_GetObjectItem(root, "regions"))
		g.regions[rg->string] = readRegion(rg);
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "region_variants", [&](const cJSON* row) {
			const cJSON* chosen = nullptr;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "entry") : nullptr;
			if (cJSON_IsObject(selected)) g.regions[id] = readRegion(selected);
			else g.regions.erase(id);
			changed++;
		});
		logf("game: %d region selections after disabled ESPs", changed);
	}
	const cJSON* lv;
	cJSON_ArrayForEach(lv, cJSON_GetObjectItem(root, "leveled"))
	{
		g.leveledKinds[lv->string] = 1;
		GameData::LeveledList& l = g.leveled[lv->string];
		l.all = num(lv, "all") != 0;
		l.none = (int)num(lv, "none");
		const cJSON* e;
		cJSON_ArrayForEach(e, cJSON_GetObjectItem(lv, "e"))
			l.entries.emplace_back(cJSON_GetArrayItem(e, 0)->valueint, cJSON_GetArrayItem(e, 1)->valuestring);
	}
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "leveled_creature_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* entry = chosen ? cJSON_GetObjectItem(chosen, "entry") : nullptr;
			if (cJSON_IsObject(entry))
			{
				GameData::LeveledList list;
				list.all = num(entry, "all") != 0;
				list.none = (int)num(entry, "none");
				const cJSON* member;
				cJSON_ArrayForEach(member, cJSON_GetObjectItem(entry, "e"))
				{
					const cJSON* level = cJSON_GetArrayItem(member, 0);
					const cJSON* creature = cJSON_GetArrayItem(member, 1);
					if (cJSON_IsNumber(level) && cJSON_IsString(creature))
						list.entries.emplace_back(level->valueint, lower(creature->valuestring));
				}
				g.leveled[id] = std::move(list);
				g.leveledKinds[id] = 1;
			}
			else
			{
				g.leveled.erase(id);
				g.leveledKinds.erase(id);
			}
			changed++;
		});
		logf("game: %d leveled creature selections after disabled ESPs", changed);
	}
	// leveled item lists (containers, inventories) share the creature lists' map: ids don't clash
	forSection(root, "leveled_items", [&](const cJSON* lv) {
		g.leveledKinds[lv->string] = 2;
		GameData::LeveledList& l = g.leveled[lv->string];
		l.all = num(lv, "all") != 0;
		l.each = num(lv, "each") != 0;
		l.none = (int)num(lv, "none");
		const cJSON* e;
		cJSON_ArrayForEach(e, cJSON_GetObjectItem(lv, "e"))
			l.entries.emplace_back(cJSON_GetArrayItem(e, 0)->valueint, cJSON_GetArrayItem(e, 1)->valuestring);
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "leveled_item_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* entry = chosen ? cJSON_GetObjectItem(chosen, "entry") : nullptr;
			if (cJSON_IsObject(entry))
			{
				GameData::LeveledList list;
				list.all = num(entry, "all") != 0;
				list.each = num(entry, "each") != 0;
				list.none = (int)num(entry, "none");
				const cJSON* member;
				cJSON_ArrayForEach(member, cJSON_GetObjectItem(entry, "e"))
				{
					const cJSON* level = cJSON_GetArrayItem(member, 0);
					const cJSON* item = cJSON_GetArrayItem(member, 1);
					if (cJSON_IsNumber(level) && cJSON_IsString(item))
						list.entries.emplace_back(level->valueint, lower(item->valuestring));
				}
				g.leveled[id] = std::move(list);
				g.leveledKinds[id] = 2;
			}
			else
			{
				g.leveled.erase(id);
				g.leveledKinds.erase(id);
			}
			changed++;
		});
		logf("game: %d leveled item selections after disabled ESPs", changed);
	}
	// Autocalc NPCs: the spells the engine picks for them (to cast in a fight, and to sell)
	int autoNpcs = 0;
	for (auto& a : g.actors)
	{
		if (!a.autocalc || a.creature)
			continue;
		for (auto& id : g.autoCalcSpells(a.attributes, a.skills, false))
		{
			std::string l = lower(id);
			if (std::find(a.spells.begin(), a.spells.end(), l) == a.spells.end())
				a.spells.push_back(l);
			auto sp = g.spells.find(l);
			if (sp == g.spells.end())
				continue;
			bool harm = false, heal = false;
			for (auto& e : sp->second.effects)
			{
				auto me = g.magicEffects.find(e.effect);
				harm |= me != g.magicEffects.end() && (me->second.flags & 0x10) && e.range > 0;
				heal |= e.effect == 75 && e.range == 0;
			}
			if ((harm || heal) && std::find(a.combatSpells.begin(), a.combatSpells.end(), l) == a.combatSpells.end())
				a.combatSpells.push_back(l);
		}
		autoNpcs++;
	}
	logf("game: autocalc spells for %d NPCs", autoNpcs);
	for (auto& t : g.topics)
		for (auto& info : t.infos)
			if (!info.whoId.empty())
				g.speakers.insert(lower(info.whoId));
	const cJSON* mk = cJSON_GetObjectItem(root, "markers");
	const cJSON* pm;
	cJSON_ArrayForEach(pm, cJSON_GetObjectItem(mk, "prison"))
	{
		GameData::PrisonMarker p = {};
		for (int k = 0; k < 3; k++)
			p.pos[k] = (float)cJSON_GetArrayItem(cJSON_GetObjectItem(pm, "pos"), k)->valuedouble;
		for (int k = 0; k < 4; k++)
			p.dest[k] = (float)cJSON_GetArrayItem(cJSON_GetObjectItem(pm, "dest"), k)->valuedouble;
		p.cell = str(pm, "cell");
		g.prisonMarkers.push_back(p);
	}
	for (int k = 0; k < 2; k++)
	{
		const cJSON* m;
		cJSON_ArrayForEach(m, cJSON_GetObjectItem(mk, k ? "temple" : "divine"))
		{
			std::vector<float> v;
			const cJSON* x;
			cJSON_ArrayForEach(x, m)
				v.push_back((float)x->valuedouble);
			if (v.size() == 4)
				(k ? g.templeMarkers : g.divineMarkers).push_back(v);
		}
	}
	const cJSON* sp;
	cJSON_ArrayForEach(sp, cJSON_GetObjectItem(root, "spawn"))
		g.spawns[sp->string] = { (int)num(sp, "actor"), str(sp, "lib"), str(sp, "type"), (int)num(sp, "skeleton") };
	cJSON_ArrayForEach(ts, cJSON_GetObjectItem(root, "town_spawns"))
	{
		std::vector<float> v;
		const cJSON* n;
		cJSON_ArrayForEach(n, ts)
			v.push_back((float)n->valuedouble);
		if (v.size() == 4)
			g.townSpawns[lower(ts->string)] = v;
	}
	readArt(g.art, cJSON_GetObjectItem(root, "art"));

	if (const cJSON* sb = cJSON_GetObjectItem(root, "sky_bodies"))
	{
		SkyBodiesDef& d = g.skyBodies;
		d.sun = str(sb, "sun"); d.glare = str(sb, "glare"); d.stars = str(sb, "stars");
		for (int k = 0; k < 8; k++)
		{
			const cJSON* a = cJSON_GetArrayItem(cJSON_GetObjectItem(sb, "masser"), k);
			const cJSON* b = cJSON_GetArrayItem(cJSON_GetObjectItem(sb, "secunda"), k);
			d.masser[k] = cJSON_IsString(a) ? a->valuestring : "";
			d.secunda[k] = cJSON_IsString(b) ? b->valuestring : "";
		}
		const char* names[2] = { "masser", "secunda" };
		for (int m = 0; m < 2; m++)
			if (const cJSON* md = cJSON_GetObjectItem(cJSON_GetObjectItem(sb, "moons"), names[m]))
			{
				MoonDef& o = d.moons[m];
				o.size = num(md, "Size", o.size); o.fadeInStart = num(md, "Fade In Start", o.fadeInStart);
				o.fadeInFinish = num(md, "Fade In Finish", o.fadeInFinish); o.fadeOutStart = num(md, "Fade Out Start", o.fadeOutStart);
				o.fadeOutFinish = num(md, "Fade Out Finish", o.fadeOutFinish); o.axisOffset = num(md, "Axis Offset", o.axisOffset);
				o.speed = num(md, "Speed", o.speed); o.dailyIncrement = num(md, "Daily Increment", o.dailyIncrement);
			}
		d.sunrise = num(sb, "sunrise", 6); d.sunset = num(sb, "sunset", 18);
	}
	auto readFirstPerson = [&](const cJSON* fp)
	{
		const cJSON* race;
		cJSON_ArrayForEach(race, cJSON_GetObjectItem(fp, "races"))
			for (int female = 0; female < 2; female++)
			{
				const cJSON* slot;
				cJSON_ArrayForEach(slot, cJSON_GetObjectItem(race, female ? "f" : "m"))
					g.firstPerson.races[female][race->string][atoi(slot->string)] = slot->valuestring;
			}
		const cJSON* vf;
		cJSON_ArrayForEach(vf, cJSON_GetObjectItem(fp, "vfx"))
			if (cJSON_IsString(vf))
				g.firstPerson.vfx[vf->string] = vf->valuestring;
		if (const cJSON* tp = cJSON_GetObjectItem(fp, "third"))
		{
			ThirdPersonDef& t = g.firstPerson.third;
			cJSON_ArrayForEach(race, cJSON_GetObjectItem(tp, "races"))
				for (int female = 0; female < 2; female++)
				{
					const cJSON* slot;
					cJSON_ArrayForEach(slot, cJSON_GetObjectItem(race, female ? "f" : "m"))
						t.races[female][race->string][atoi(slot->string)] = slot->valuestring;
				}
			for (int hair = 0; hair < 2; hair++)
				cJSON_ArrayForEach(race, cJSON_GetObjectItem(tp, hair ? "hairs" : "heads"))
					for (int female = 0; female < 2; female++)
					{
						const cJSON* e;
						auto& list = (hair ? t.hairs : t.heads)[female][race->string];
						cJSON_ArrayForEach(e, cJSON_GetObjectItem(race, female ? "f" : "m"))
							list.emplace_back(cJSON_GetArrayItem(e, 0)->valuestring, cJSON_GetArrayItem(e, 1)->valuestring);
					}
			const cJSON* ti;
			cJSON_ArrayForEach(ti, cJSON_GetObjectItem(tp, "items"))
			{
				auto& slots = t.items[lower(ti->string)];
				const cJSON* slot;
				cJSON_ArrayForEach(slot, ti)
					slots[atoi(slot->string)] = { cJSON_GetArrayItem(slot, 0)->valuestring, cJSON_GetArrayItem(slot, 1)->valuestring };
			}
		}
		const cJSON* item;
		cJSON_ArrayForEach(item, cJSON_GetObjectItem(fp, "items"))
		{
			FpItem& fi = g.firstPerson.items[lower(item->string)];
			fi.model = str(item, "model");
			const cJSON* slot;
			cJSON_ArrayForEach(slot, cJSON_GetObjectItem(item, "slots"))
				fi.slots[atoi(slot->string)] = { cJSON_GetArrayItem(slot, 0)->valuestring, cJSON_GetArrayItem(slot, 1)->valuestring };
		}
	};
	// The converter splits large first-person definitions into _0, _1, ...
	// sections. Read each part before sectionFile releases its JSON tree.
	if (const cJSON* fp = section(root, "firstperson"))
		readFirstPerson(fp);
	else
		for (int k = 0;; k++)
		{
			const cJSON* fp = sectionFile(std::string("firstperson_") + std::to_string(k), "firstperson");
			if (!fp) break;
			readFirstPerson(fp);
		}
	sectionDone();

	const cJSON* lu;
	bool invalidFirstPersonRecords = false;
	std::unordered_set<std::string> firstPersonRecordIds;
	std::unordered_set<std::string> selectedRecordPieces;
	auto validPieceName = [](const std::string& name) {
		if (name.size() > 180) return false;
		for (char c : name)
			if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.')) return false;
		return true;
	};
	auto readPieceSlots = [&](const cJSON* slots, std::unordered_map<int, std::pair<std::string, std::string>>& target) {
		if (!cJSON_IsObject(slots)) return false;
		const cJSON* slot;
		cJSON_ArrayForEach(slot, slots)
		{
			if (!slot->string || !slot->string[0] || strlen(slot->string) > 2) return false;
			for (const char* digit = slot->string; *digit; ++digit) if (*digit < '0' || *digit > '9') return false;
			const int index = atoi(slot->string);
			const cJSON* male = cJSON_GetArrayItem(slot, 0);
			const cJSON* female = cJSON_GetArrayItem(slot, 1);
			if (index > 31 || !cJSON_IsArray(slot) || cJSON_GetArraySize(slot) != 2 || !cJSON_IsString(male) || !cJSON_IsString(female)
				|| !validPieceName(male->valuestring) || !validPieceName(female->valuestring) || target.count(index)) return false;
			target[index] = { male->valuestring, female->valuestring };
		}
		return true;
	};
	forSection(root, "firstperson_record_variants", [&](const cJSON* row) {
		const std::string id = lower(str(row, "id"));
		if (id.empty() || !firstPersonRecordIds.insert(id).second) { invalidFirstPersonRecords = true; return; }
		const cJSON* versions = arr(row, "versions");
		if (!cJSON_IsArray(versions) || !cJSON_GetArraySize(versions)) { invalidFirstPersonRecords = true; return; }
		const cJSON* version;
		cJSON_ArrayForEach(version, versions)
			if (!cJSON_IsString(arr(version, "source")) || !cJSON_IsObject(arr(version, "first")) || !cJSON_IsObject(arr(version, "third")))
			{ invalidFirstPersonRecords = true; return; }
		const cJSON* selected;
		if (!selectEarlierVersion(row, disabledEspIds, selected)) return;
		if (!selected)
		{
			g.firstPerson.items.erase(id); g.firstPerson.third.items.erase(id);
			return;
		}
		FpItem item;
		const cJSON* first = arr(selected, "first");
		const cJSON* model = arr(first, "model");
		if (model)
		{
			if (!cJSON_IsString(model) || !validPieceName(model->valuestring)) { invalidFirstPersonRecords = true; return; }
			item.model = model->valuestring;
			if (!item.model.empty()) selectedRecordPieces.insert(item.model);
		}
		const cJSON* slots = arr(first, "slots");
		std::unordered_map<int, std::pair<std::string, std::string>> third;
		if ((slots && !readPieceSlots(slots, item.slots)) || !readPieceSlots(arr(selected, "third"), third))
		{ invalidFirstPersonRecords = true; return; }
		for (const auto* choices : { &item.slots, &third })
			for (const auto& slot : *choices)
			{
				if (!slot.second.first.empty()) selectedRecordPieces.insert(slot.second.first);
				if (!slot.second.second.empty()) selectedRecordPieces.insert(slot.second.second);
			}
		if (item.model.empty() && item.slots.empty()) g.firstPerson.items.erase(id);
		else g.firstPerson.items[id] = std::move(item);
		if (third.empty()) g.firstPerson.third.items.erase(id);
		else g.firstPerson.third.items[id] = std::move(third);
	});
	if (invalidFirstPersonRecords) { logf("game: invalid first-person item record choices"); cJSON_Delete(root); return false; }
	bool invalidFirstPersonBindings = false;
	std::unordered_set<std::string> firstPersonBindingIds;
	auto rememberPiece = [&](const std::string& piece) { if (!piece.empty()) selectedRecordPieces.insert(piece); };
	auto readRaceSlots = [&](const cJSON* values, std::unordered_map<int, std::string>& target) {
		if (!cJSON_IsObject(values)) return false;
		const cJSON* slot;
		cJSON_ArrayForEach(slot, values)
		{
			if (!slot->string || !slot->string[0] || strlen(slot->string) > 2 || !cJSON_IsString(slot)) return false;
			for (const char* digit = slot->string; *digit; ++digit) if (*digit < '0' || *digit > '9') return false;
			const int index = atoi(slot->string);
			if (index > 31 || !validPieceName(slot->valuestring) || target.count(index)) return false;
			target[index] = slot->valuestring; rememberPiece(slot->valuestring);
		}
		return true;
	};
	auto readHeadChoices = [&](const cJSON* values, std::vector<std::pair<std::string, std::string>>& target) {
		if (!cJSON_IsArray(values)) return false;
		std::unordered_set<std::string> ids;
		const cJSON* value;
		cJSON_ArrayForEach(value, values)
		{
			const cJSON* id = cJSON_GetArrayItem(value, 0);
			const cJSON* piece = cJSON_GetArrayItem(value, 1);
			if (!cJSON_IsArray(value) || cJSON_GetArraySize(value) != 2 || !cJSON_IsString(id) || !id->valuestring[0]
				|| !ids.insert(lower(id->valuestring)).second || !cJSON_IsString(piece) || !piece->valuestring[0]
				|| !validPieceName(piece->valuestring)) return false;
			target.emplace_back(id->valuestring, piece->valuestring); rememberPiece(piece->valuestring);
		}
		return true;
	};
	forSection(root, "firstperson_bindings", [&](const cJSON* row) {
		const std::string id = lower(str(row, "id")), kind = str(row, "kind");
		if (id.empty() || (kind != "race" && kind != "item") || !firstPersonBindingIds.insert(kind + ":" + id).second)
		{ invalidFirstPersonBindings = true; return; }
		const cJSON* profile = selectAssetMedia(row, disabledEspIds, invalidFirstPersonBindings, 1024);
		if (!profile) return;
		if (kind == "race")
		{
			for (int sex = 0; sex < 2; ++sex)
			{
				const char* key = sex ? "f" : "m";
				std::unordered_map<int, std::string> first, third;
				std::vector<std::pair<std::string, std::string>> heads, hairs;
				if (!readRaceSlots(arr(arr(profile, "first"), key), first) || !readRaceSlots(arr(arr(profile, "races"), key), third)
					|| !readHeadChoices(arr(arr(profile, "heads"), key), heads) || !readHeadChoices(arr(arr(profile, "hairs"), key), hairs))
				{ invalidFirstPersonBindings = true; return; }
				g.firstPerson.races[sex][id] = std::move(first);
				g.firstPerson.third.races[sex][id] = std::move(third);
				g.firstPerson.third.heads[sex][id] = std::move(heads);
				g.firstPerson.third.hairs[sex][id] = std::move(hairs);
			}
		}
		else
		{
			const cJSON* first = arr(profile, "first");
			if (!cJSON_IsObject(first)) { invalidFirstPersonBindings = true; return; }
			FpItem item;
			const cJSON* model = arr(first, "model");
			if (model)
			{
				if (!cJSON_IsString(model) || !validPieceName(model->valuestring)) { invalidFirstPersonBindings = true; return; }
				item.model = model->valuestring; rememberPiece(item.model);
			}
			const cJSON* slots = arr(first, "slots");
			std::unordered_map<int, std::pair<std::string, std::string>> third;
			if ((slots && !readPieceSlots(slots, item.slots)) || !readPieceSlots(arr(profile, "third"), third))
			{ invalidFirstPersonBindings = true; return; }
			for (const auto* choices : { &item.slots, &third }) for (const auto& slot : *choices)
			{ rememberPiece(slot.second.first); rememberPiece(slot.second.second); }
			if (item.model.empty() && item.slots.empty()) g.firstPerson.items.erase(id);
			else g.firstPerson.items[id] = std::move(item);
			if (third.empty()) g.firstPerson.third.items.erase(id);
			else g.firstPerson.third.items[id] = std::move(third);
		}
	});
	if (invalidFirstPersonBindings) { logf("game: invalid player BODY/race attachment profiles"); cJSON_Delete(root); return false; }
	bool invalidFirstPersonMedia = false;
	forSection(root, "firstperson_media", [&](const cJSON* row) {
		const std::string id = str(row, "id");
		auto validName = [](const std::string& name) {
			if (name.size() < 5 || name.size() > 192) return false;
			const std::string extension = name.substr(name.size() - 4);
			if (extension != ".fpm" && extension != ".skl") return false;
			for (char c : name)
				if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.')) return false;
			return true;
		};
		if (!validName(id) || g.firstPerson.selectedFiles.count(id)) { invalidFirstPersonMedia = true; return; }
		const cJSON* profile = selectAssetMedia(row, disabledEspIds, invalidFirstPersonMedia);
		if (!profile) return;
		const cJSON* value = arr(profile, "file");
		if (!cJSON_IsString(value)) { invalidFirstPersonMedia = true; return; }
		const std::string file = value->valuestring;
		if (!file.empty())
		{
			if (!validName(file) || file.substr(file.size() - 4) != id.substr(id.size() - 4))
			{ invalidFirstPersonMedia = true; return; }
			FILE* source = zopen((s_dataDir + "/fp/" + file).c_str());
			if (!source) { logf("game: first-person media missing: %s", file.c_str()); invalidFirstPersonMedia = true; return; }
			unsigned char header[8] = {};
			const size_t count = fread(header, 1, sizeof(header), source);
			zclose(source);
			if (count != sizeof(header) || memcmp(header, id.substr(id.size() - 4) == ".skl" ? "MWS1" : "MWP1", 4))
			{ invalidFirstPersonMedia = true; return; }
		}
		g.firstPerson.selectedFiles[id] = file;
	});
	if (invalidFirstPersonMedia) { logf("game: invalid first-person mesh asset profile"); cJSON_Delete(root); return false; }
	for (const auto& piece : selectedRecordPieces)
	{
		// Explicit binary source choices have already been checked, including
		// intentional absence. An earlier record may also use an ordinary file.
		if (g.firstPerson.selectedFiles.count(piece + ".fpm")) continue;
		FILE* file = zopen((s_dataDir + "/fp/" + piece + ".fpm").c_str());
		char magic[4] = {};
		const bool valid = file && fread(magic, 1, sizeof(magic), file) == sizeof(magic) && !memcmp(magic, "MWP1", 4);
		if (file) zclose(file);
		if (!valid) { logf("game: earlier first-person piece missing: %s", piece.c_str()); cJSON_Delete(root); return false; }
	}
	cJSON_ArrayForEach(lu, cJSON_GetObjectItem(root, "levelup"))
		if (cJSON_IsString(lu))
			g.levelUpText[lower(lu->string)] = lu->valuestring;
	cJSON_ArrayForEach(it, arr(root, "quiz"))
	{
		QuizQuestion q;
		q.question = str(it, "question");
		q.sound = str(it, "sound");
		for (int i = 0; i < 3; i++)
		{
			const cJSON* a = cJSON_GetArrayItem(arr(it, "answers"), i);
			q.answers[i] = cJSON_IsString(a) ? a->valuestring : "";
		}
		g.quiz.push_back(q);
	}

	forSection(root, "factions", [&](const cJSON* it) {
		g.factions[it->string] = readFaction(it);
	});
	if (!disabledEspIds.empty())
	{
		int changed = 0;
		forSection(root, "faction_variants", [&](const cJSON* row) {
			const cJSON* chosen;
			if (!selectEarlierVersion(row, disabledEspIds, chosen)) return;
			const std::string id = lower(str(row, "id"));
			const cJSON* selected = chosen ? cJSON_GetObjectItem(chosen, "faction") : nullptr;
			if (cJSON_IsObject(selected)) g.factions[id] = readFaction(selected);
			else g.factions.erase(id);
			changed++;
		});
		logf("game: %d faction selections after disabled ESPs", changed);
	}

	if (!selectPresentation(root, g, disabledEspIds) || !selectAudio(root, g, disabledEspIds)
		|| !selectMovies(root, g, disabledEspIds) || !readMusicCatalog(root, g)
		|| !selectPlaceNames(root, g, disabledEspIds))
	{
		sectionDone(); cJSON_Delete(root); return false;
	}
	sectionDone();
	cJSON_Delete(root);
	logf("game: %d objects, %d scripts, %d topics, %d journals, %d sounds, %d voices",
		(int)g.objects.size(), (int)g.scripts.size(), (int)g.topics.size(), (int)g.journals.size(),
		(int)g.sounds.size(), (int)g.voices.size());
	return true;
}

u32 GameData::enchantGlow(const std::string& itemId) const
{
	const Object* o = object(itemId);
	if (!o || o->ench.empty())
		return 0;
	auto sp = spells.find(o->ench);
	if (sp == spells.end() || sp->second.effects.empty())
		return 0;
	auto me = magicEffects.find(sp->second.effects[0].effect);
	return me != magicEffects.end() ? me->second.rgb : 0;
}
