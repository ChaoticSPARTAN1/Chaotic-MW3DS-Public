// Combat and bartering, with Morrowind's formulas (as documented by OpenMW) where the game has
// the numbers:
//   hit chance  (weapon skill + agility / 5 + luck / 10) x fatigue term
//               - (defender agility / 5 + luck / 10) x defender fatigue term     (percent)
//               unaware targets (sneak attacks) are always hit
//   damage      weapon min..max by attack charge, x (0.5 + strength / 100), x condition / max condition,
//               x max(0.25, damage / (damage + armor rating)); sneak attacks on unaware targets x4
//   hand-to-hand  skill x (0.1 .. 0.5 by charge) to fatigue; to health once fatigue is gone (x 0.1)
//   blocking    a raised shield (automatic when facing the blow and not attacking):
//               chance = clamp((block + agility / 5 + luck / 10) x (1 + charge) x fatigue term [x 1.25 standing]
//                              - (attack skill + agility / 5 + luck / 10) x fatigue term, 10, 50)
//   knockdown   damage >= agility x fKnockDownMult and a roll >= agility x iKnockDownOddsMult / 100
//               + iKnockDownOddsBase; fatigue at 0 knocks out
//   wear        weapons lose damage x fWeaponDamageMult per hit, the struck armor piece what it absorbed
//   fleeing     below (10 + flee / 2.5) % health an actor runs for a while, then comes back
//   prices      base value x (buying: 1 - (pc - npc) / 200, selling: 0.5 - (npc - pc) / 200), where
//               pc = (disposition - 50 + mercantile + luck / 10 + personality / 5) x fatigue term, npc alike
// Crime: assault and murder add a bounty (killing whoever attacked first, or creatures, is free);
// guards come to arrest the player.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "audio.h"
#include "log.h"
#include "session.h"
#include "dialogue.h"

enum { SKILL_BLOCK = 0, SKILL_MEDIUM_ARMOR = 2, SKILL_HEAVY_ARMOR = 3, SKILL_BLUNT = 4, SKILL_LONG_BLADE = 5,
       SKILL_AXE = 6, SKILL_SPEAR = 7, SKILL_SECURITY = 18, SKILL_SNEAK = 19, SKILL_LIGHT_ARMOR = 21, SKILL_SHORT_BLADE = 22,
       SKILL_MARKSMAN = 23, SKILL_MERCANTILE = 24, SKILL_HAND_TO_HAND = 26, SKILL_UNARMORED = 17 };

// ActorDef records the weapon initially selected from an NPC's inventory.
// Scripts can remove it at runtime (for example, the Helm of Tohan fistfight).
static const Object* heldWeapon(const World& w, const Ref& r)
{
	if (r.actor < 0) return nullptr;
	const std::string& id = w.game.actors[w.actorFormIndex(r)].weapon;
	return !id.empty() && w.refItemCount(r, id) > 0 ? w.game.object(id) : nullptr;
}

static int impactWeaponClass(const Object* weapon)
{
	if (!weapon || weapon->type != "WEAP") return 0;
	int type = weapon->subtype;
	if (type == 0) return 1;              // short blade
	if (type == 1 || type == 6 || type == 7) return 2; // one-handed blade / spear / axe
	if (type == 2 || type == 8) return 3; // two-handed blade / axe
	if (type >= 3 && type <= 5) return 4; // blunt
	return 0;
}

static std::string impactMaterial(const Ref& ref)
{
	const std::string& id = ref.idLower;
	auto has = [&](const char* token) { return id.find(token) != std::string::npos; };
	if (has("ice") || has("frost")) return "Ice";
	if (has("snow")) return "Snow";
	if (has("dwemer") || has("dwe_") || has("metal") || has("iron") || has("grate") || has("anvil")) return "Metal";
	if (has("glass") || has("bottle")) return "Ice";
	if (has("tree") || has("wood") || has("plank") || has("crate") || has("barrel") || has("fence")
		|| has("chest") || has("door") || ref.type == "DOOR" || ref.type == "CONT") return "Wood";
	if (has("stone") || has("rock") || has("cave") || has("wall")) return "Stone";
	if (ref.type == "LIGH" || ref.type == "WEAP" || ref.type == "ARMO") return "Metal";
	if (ref.type == "ALCH") return "Ice";
	return "Stone";
}

bool Session::impactWorldHit(const float from[3], const float to[3], float at[3], std::string& material)
{
	float best = 2.0f;
	LoadedCell* bestCell = nullptr;
	u32 triangle = 0;
	for (LoadedCell* cell : w.loaded)
	{
		float t;
		u32 tri;
		if (collisionRaycast(cell->cell.collision, from, to, &t, &tri) && t < best)
			best = t, bestCell = cell, triangle = tri;
	}
	if (!bestCell) return false;
	for (int axis = 0; axis < 3; axis++) at[axis] = from[axis] + (to[axis] - from[axis]) * best;
	const LevelCell& level = w.cells[bestCell->index];
	material = level.interior ? "Stone" : "Dirt";
	const Ref* nearestBox = nullptr;
	float boxVolume = 1e30f;
	for (int i = level.refBase; i < level.refBase + level.refCount; i++)
	{
		const Ref& ref = w.refs[i];
		if (ref.colCount && triangle >= ref.colFirst && triangle - ref.colFirst < ref.colCount)
		{
			material = impactMaterial(ref);
			return true;
		}
		// Most converted scenery is baked into the cell collision. Its reference still has a
		// tight bounds box, so the smallest box enclosing the ray hit identifies its surface.
		if (!ref.hasBox || !ref.visible() || ref.actor >= 0) continue;
		float volume = 1.0f;
		bool inside = true;
		for (int axis = 0; axis < 3; axis++)
		{
			if (at[axis] < ref.boxMin[axis] - 8.0f || at[axis] > ref.boxMax[axis] + 8.0f)
				inside = false;
			volume *= std::max(1.0f, ref.boxMax[axis] - ref.boxMin[axis]);
		}
		if (inside && volume < boxVolume)
			nearestBox = &ref, boxVolume = volume;
	}
	if (nearestBox) material = impactMaterial(*nearestBox);
	return true;
}

void Session::impactEffect(const std::string& material, int weaponClass, const float pos[3], bool visual)
{
	if (!impactEffectsEnabled || impactSounds.empty()) return;
	std::string key = lower(material);
	if (key != "water" && key != "dmgdwemer" && key != "dmgghost" && key != "dmgskeleton")
		key += std::to_string(std::max(0, std::min(4, weaponClass)));
	auto sounds = impactSounds.find(key);
	if (sounds != impactSounds.end() && !sounds->second.empty())
	{
		const auto& variants = sounds->second;
		float volume = 0.3f, pan = 0.0f;
		mix3d(pos, volume, pan, 80.0f, 2000.0f);
		if (volume > 0.01f)
			audioPlay(variants[rand() % variants.size()], volume, pan, false, 0.9f + (rand() % 21) * 0.01f);
	}
	if (visual && weaponClass > 0)
	{
		const char* effect = key.find("water") != std::string::npos ? "impact_water"
			: key.find("ice") != std::string::npos || key.find("snow") != std::string::npos ? "impact_snow"
			: key.find("parry") != std::string::npos ? "impact_parry"
			: key.find("metal") != std::string::npos ? "impact_metal" : "impact_dust";
		if (w.game.firstPerson.vfx.find(effect) == w.game.firstPerson.vfx.end())
			effect = key.find("ice") != std::string::npos || key.find("snow") != std::string::npos
				? "vfx_frosthit" : key.find("metal") != std::string::npos ? "vfx_shieldhit" : "vfx_alterationhit";
		spawnVfx(effect, pos, 0.3f);
	}
	logf("impact: %s %s", key.c_str(), sounds != impactSounds.end() ? "sound" : "visual only");
}

static float trailHeightNear(float x, float y);     // (below: the player's footsteps)
static const float kCombatDistance = 128.0f;      // fCombatDistance: reach 1.0 weapons
static const float kTurnSpeed = 6.0f;              // radians per second
static const float kHostileGiveUp = 5000.0f;
static const float kArmorSlotWeight[11] = { 0.1f, 0.3f, 0.1f, 0.1f, 0.1f, 0.1f, 0.05f, 0.05f, 0.1f, 0.05f, 0.05f };
// Base weights per armor slot (iHelmWeight ...): lighter than 60% light armor, than 90% medium
static const float kArmorSlotBaseWeight[11] = { 5, 30, 10, 10, 15, 20, 5, 5, 15, 5, 5 };
static const float kArcherMinRange = 350.0f, kArcherMaxRange = 1600.0f;

// Light, Medium or Heavy Armor: the piece's weight against its slot's base weight (fLightMaxMod, fMedMaxMod)
int Session::armorSkill(const Object* o)
{
	float wt = o->subtype >= 0 && o->subtype < 11 ? kArmorSlotBaseWeight[o->subtype] : 0.0f;
	return o->weight <= wt * w.game.gmstf("flightmaxmod", 0.6f) + 0.0005f ? SKILL_LIGHT_ARMOR
		: o->weight <= wt * w.game.gmstf("fmedmaxmod", 0.9f) + 0.0005f ? SKILL_MEDIUM_ARMOR : SKILL_HEAVY_ARMOR;
}

static float fatigueTerm(float fatigue, float fatigueMax)
{
	return 1.25f - 0.5f * (1.0f - (fatigueMax > 0.0f ? fmaxf(0.0f, fatigue) / fatigueMax : 1.0f));
}

static float frand() { return (rand() % 1000) / 1000.0f; }

static bool isRanged(const Object* w) { return w && w->subtype >= WEAP_BOW && w->subtype <= WEAP_THROWN; }

// OpenMW's canFight for a creature that only swims (isPureWaterCreature: it swims, and neither walks, flies nor goes
// on two legs): it can fight the player only when they wade, a quarter of their height under the surface
// (World::isWading; the swim depth is 0.9 of it, fSwimHeightScale), or stand in reach and in sight. One that can't
// doesn't start a fight (Actors::engageCombat), and gives up the one it's in (AiCombat::attack)
static bool waterCreatureCanFight(World& w, int ri)
{
	const Ref& r = w.refs[ri];
	if (r.type != "CREA" || (w.game.actors[r.actor].afloat & 0x71) != 0x10)
		return true;
	const Player& p = w.player;
	if (w.underWater(p.feet[2] + 95.0f * 0.25f / 0.9f))
		return true;
	float reach = kCombatDistance * 0.9f + 40.0f;
	float dx = p.feet[0] - r.pos[0], dy = p.feet[1] - r.pos[1];
	if (dx * dx + dy * dy > reach * reach || fabsf(p.feet[2] - r.pos[2]) > reach)
		return false;
	float eyeA[3] = { r.pos[0], r.pos[1], r.pos[2] + 100.0f }, eyeB[3] = { p.feet[0], p.feet[1], playerEyeZ(p) };
	return w.lineOfSight(eyeA, eyeB);
}

static int weaponSkill(const Object* w)
{
	if (!w)
		return SKILL_HAND_TO_HAND;
	switch (w->subtype)
	{
	case 0: return SKILL_SHORT_BLADE;
	case 1: case 2: return SKILL_LONG_BLADE;
	case 3: case 4: case 5: return SKILL_BLUNT;
	case 6: return SKILL_SPEAR;
	case 7: case 8: return SKILL_AXE;
	default: return SKILL_MARKSMAN;
	}
}

static const char* attackGroup(const Object* w)
{
	if (!w)
		return "AttackHH";
	switch (w->subtype)
	{
	case 2: case 4: case 8: return "Attack2c";
	case 5: case 6: return "Attack2w";
	case WEAP_BOW: return "AttackBow";
	case WEAP_CROSSBOW: return "AttackXbow";
	case WEAP_THROWN: return "AttackThrow";
	default: return "Attack1h";
	}
}

// A creature strikes with its own Attack1; one that has none (biped creatures use the NPC groups) with the
// group for what it holds, or hand to hand
static const char* creatureAttackGroup(const ActorSet& set, const Actor& a, const Object* w)
{
	return actorFindGroup(actorSkeleton(set, a.skeleton), "Attack1") >= 0 ? "Attack1" : attackGroup(w);
}

// At the hit of a melee blow (Attack1h ...), the follow-through by its strength: under 0.33 the small one ("Attack1hS"),
// under 0.66 the medium one ("Attack1hM"), else the large one the group runs on into (OpenMW's character controller)
static void attackFollowThrough(ActorSet& set, Actor& a, float strength)
{
	const Skeleton& sk = actorSkeleton(set, a.skeleton);
	if (strength >= 0.66f || a.mode != ANIM_ONCE || a.group < 0 || a.group >= (int)sk.groups.size()
		|| strncmp(sk.groups[a.group].name, "Attack", 6) != 0)
		return;
	std::string next = std::string(sk.groups[a.group].name) + (strength < 0.33f ? "S" : "M");
	if (actorFindGroup(sk, next.c_str()) >= 0)
		actorPlay(set, a, next.c_str(), ANIM_ONCE);
}

// First-person animation family of a weapon (tools/convert/firstperson.py group names); a lockpick or probe in
// hand moves as a one-handed weapon does (OpenMW's PickProbe weapon type uses the "1h" short group)
static const char* vmGroup(const Object* w, bool tool)
{
	if (!w)
		return tool ? "1h" : "HH";
	switch (w->subtype)
	{
	case 2: case 4: case 8: return "2c";
	case 5: case 6: return "2w";
	case WEAP_BOW: return "Bow";
	case WEAP_CROSSBOW: return "Xbow";
	case WEAP_THROWN: return "Throw";
	default: return "1h";
	}
}

static float weaponReach(const Object* w)
{
	return (w && !isRanged(w) ? w->reach : 0.7f) * kCombatDistance + 30.0f;
}

// Damage of one blow: attack kind from how the player moves (thrust forward, slash sideways, chop)
static float weaponDamage(const Object* w, int kind, float charge, float strength)
{
	const u8* r = kind == 1 ? w->slash : kind == 2 ? w->thrust : w->chop;
	float dmg = r[0] + (r[1] - r[0]) * charge;
	return dmg * (0.5f + 0.01f * strength);
}

// An NPC's attack type, the more likely the more it does on average (OpenMW's chooseBestAttack): 0 chop, 1 slash, 2 thrust
static int npcAttackKind(const Object* w)
{
	int slash = (w->slash[0] + w->slash[1]) / 2, chop = (w->chop[0] + w->chop[1]) / 2, thrust = (w->thrust[0] + w->thrust[1]) / 2;
	float roll = frand() * (slash + chop + thrust);
	return roll <= slash ? 1 : roll <= slash + thrust ? 2 : 0;
}

// A creature's blow: with the weapon it carries (skeletons, dremora), the weapon's damage for the swing with no Strength
// bonus (OpenMW's Creature::hit); without one, one of its own attacks between its minimum and maximum
static float creatureDamage(const ActorDef& def, const Object* wpn, float charge)
{
	if (wpn)
	{
		int kind = npcAttackKind(wpn);
		const u8* r = kind == 1 ? wpn->slash : kind == 2 ? wpn->thrust : wpn->chop;
		return r[0] + (r[1] - r[0]) * charge;
	}
	const auto& at = def.attack[rand() % def.attack.size()];
	return at.first + (at.second - at.first) * charge;
}

static float applyArmor(float dmg, float armor)
{
	if (armor <= 0.0f || dmg <= 0.0f)
		return dmg;
	return dmg * fmaxf(0.25f, dmg / (dmg + armor));
}

static float angleDiff(float a, float b)
{
	float d = fmodf(a - b + 3.14159265f, 6.2831853f);
	if (d < 0.0f)
		d += 6.2831853f;
	return d - 3.14159265f;
}

// ---- Equipment

InventoryItem* Session::playerWeaponItem()
{
	// Transformation leaves the inventory intact, but combat uses claws rather
	// than whatever was equipped before the transformation.
	if (werewolf) return nullptr;
	for (auto& it : w.inventory)
		if (it.equipped)
			if (const Object* o = w.game.object(it.id))
				if (o->type == "WEAP" && o->subtype < WEAP_ARROW)
					return &it;
	return nullptr;
}

const Object* Session::playerWeapon()
{
	InventoryItem* it = playerWeaponItem();
	return it ? w.game.object(it->id) : nullptr;
}

const Object* Session::playerAmmo()
{
	const Object* wpn = playerWeapon();
	if (!wpn || !isRanged(wpn))
		return nullptr;
	if (wpn->subtype == WEAP_THROWN)
		return wpn;
	int want = wpn->subtype == WEAP_BOW ? WEAP_ARROW : WEAP_BOLT;
	for (auto& it : w.inventory)
		if (it.equipped && it.count > 0)
			if (const Object* o = w.game.object(it.id))
				if (o->type == "WEAP" && o->subtype == want)
					return o;
	return nullptr;
}

int Session::itemCondition(const InventoryItem& it)
{
	const Object* o = w.game.object(it.id);
	int max = o ? o->health : 0;
	return it.condition < 0 ? max : it.condition;
}

// Wears an equipped weapon / armor piece down; one of a stack splits off first
void Session::wearItem(InventoryItem* it, float amount)
{
	const Object* o = it ? w.game.object(it->id) : nullptr;
	if (!o || o->health <= 0)
		return;
	int cond = itemCondition(*it);
	if (cond <= 0)
		return;
	int loss = (int)fmaxf(1.0f, amount);
	if (it->count > 1)
	{
		InventoryItem one = *it;
		one.count = 1;
		it->count--;
		it->equipped = false;
		w.inventory.push_back(one);
		it = &w.inventory.back();
	}
	it->condition = cond - loss < 0 ? 0 : cond - loss;
	if (it->condition == 0)
	{
		notify(o->name + (o->type == "WEAP" ? " is broken." : " is broken and gives no protection."));
		logf("combat: %s broke", o->id.c_str());
		if (o->type == "WEAP")
			it->equipped = false;
	}
}

// The armor rating (OpenMW's getArmorRating): each of the nine slots counts what is worn there, its armor
// times the wearer's skill in that weight class over iBaseArmorSkill, times its condition; a slot with no
// armor counts the Unarmored rating (fUnarmoredBase1 x skill) x (fUnarmoredBase2 x skill). Slots weigh
// cuirass 0.3, the shield hand, helmet, greaves, boots and pauldrons 0.1, each hand 0.05; Shield adds.
float Session::playerArmor()
{
	// ARMO subtype -> slot (a bracer takes its hand's slot)
	static const int kSlot[11] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 6, 7 };
	static const float kWeight[9] = { 0.1f, 0.3f, 0.1f, 0.1f, 0.1f, 0.1f, 0.05f, 0.05f, 0.1f };
	const PlayerStats& s = w.stats;
	float unarmored = (w.game.gmstf("funarmoredbase1", 0.1f) * s.skills[SKILL_UNARMORED])
		* (w.game.gmstf("funarmoredbase2", 0.065f) * s.skills[SKILL_UNARMORED]);
	float slotRating[9];
	bool worn[9] = {};
	for (int k = 0; k < 9; k++)
		slotRating[k] = unarmored;
	for (auto& it : w.inventory)
		if (it.equipped)
			if (const Object* o = w.game.object(it.id))
				if (o->type == "ARMO" && o->subtype >= 0 && o->subtype < 11)
				{
					float wt = kArmorSlotBaseWeight[o->subtype];
					int skill = o->weight <= wt * w.game.gmstf("flightmaxmod", 0.6f) + 0.0005f ? SKILL_LIGHT_ARMOR
						: o->weight <= wt * w.game.gmstf("fmedmaxmod", 0.9f) + 0.0005f ? SKILL_MEDIUM_ARMOR : SKILL_HEAVY_ARMOR;
					float r = o->weight == 0.0f ? (float)o->armor
						: o->armor * (float)s.skills[skill] / w.game.gmstf("ibasearmorskill", 30.0f);
					float cond = o->health > 0 ? (float)itemCondition(it) / o->health : 1.0f;
					int slot = kSlot[o->subtype];
					slotRating[slot] = r * cond;
					worn[slot] = true;
				}
	float rating = 0.0f;
	for (int k = 0; k < 9; k++)
		rating += kWeight[k] * slotRating[k];
	return rating + w.effectTotal(3);         // Shield
}

// ---- Shared rules

bool Session::shieldBlocks(float blockSkill, float agility, float luck, float fatigue, float fatigueMax, bool still,
	float attackSkill, float attackAgility, float attackLuck, float attackFatigue, float attackFatigueMax, float charge)
{
	float x = blockChance(blockSkill, agility, luck, fatigue, fatigueMax, still, attackSkill, attackAgility, attackLuck,
		attackFatigue, attackFatigueMax, charge);                     // (formulas.cpp)
	return rand() % 100 < (int)x;
}

void Session::knockDown(int ri, bool out)
{
	if (out && ri >= 0)
		w.refs[ri].knockedOut = true;
	Ref& r = w.refs[ri];
	if (r.dead || r.knockTimer > 0.0f)
		return;
	r.knockTimer = out ? 3.5f : 2.7f;
	r.hitAt = -1.0f;
	r.castSpell = -1;
	if (Actor* a = w.actorOf(ri))
	{
		ActorSet& set = *w.actorsOf(ri);
		if (actorPlay(set, *a, out ? "KnockOut" : "KnockDown", ANIM_HOLD))
		{
			const AnimGroup& g = actorSkeleton(set, a->skeleton).groups[a->group];
			r.knockTimer = fmaxf(r.knockTimer, g.stop - g.start);
		}
	}
	playSound(ri, "Body Fall Medium");
	logf("combat: %s knocked %s", r.id.c_str(), out ? "out" : "down");
}

// ---- NPCs

void Session::makeHostile(int ri)
{
	Ref& r = w.refs[ri];
	if (r.dead || r.ai == AI_COMBAT)
		return;
	r.ai = AI_COMBAT;
	r.chaseStranded = false;
	r.combatFleeGoalActive = false;
	r.attackTimer = 0.3f + frand() * 0.5f;
	r.castTimer = 1.0f + frand() * 2.0f;
	r.hitAt = -1.0f;
	r.lastSeen = w.time;
	if (dlg.open && dlg.ref == ri)
		closeScreen();
	if (Actor* a = w.actorOf(ri))
		a->showWeapon = heldWeapon(w, r) != nullptr;
}

// StopCombat: the fight is over for them (OpenMW drops their combat packages; the only one fought here is the player's)
void Session::stopCombat(int ri)
{
	Ref& r = w.refs[ri];
	if (r.actor < 0 || r.ai != AI_COMBAT)
		return;
	r.ai = AI_IDLE;
	r.fleeing = false;
	r.aggressor = false;
}

void Session::killNpc(int ri, bool byPlayer)
{
	Ref& r = w.refs[ri];
	if (byPlayer && werewolf)
		w.globals["_mw3ds_werewolf_kills"] += 1.0f;
	r.diedAt = w.gameHour;
	// An essential person: the prophecy can't be fulfilled now (Morrowind says so, and plays on)
	if (r.actor >= 0 && w.game.actors[r.actor].essential && !r.dead)
		messageBox(w.game.gmst("skilledessential", "With this character's death, the thread of prophecy is severed. "
			"Restore a saved game to restore the weave of fate, or persist in the doomed world you have created."), {});
	// Soultrap on them: a creature's soul fills a gem
	if (r.soulTrapUntil > w.time && r.actor >= 0 && w.game.actors[r.actor].creature)
	{
		const ActorDef& def = w.game.actors[r.actor];
		if (def.soul > 0 && w.trapSoul(def.id, def.soul))
		{
			notify(w.game.gmst("ssoultrapsuccess", "You have trapped a soul."));
			playSound(-1, "conjuration hit");
			logf("soultrap: %s (soul %d)", def.id.c_str(), def.soul);
		}
	}
	if (byPlayer && isCrimeVictim(ri))
	{
		// Murder is a crime when anyone else could report it: OpenMW counts any living NPC within the alarm radius
		// (hearing is enough, not just sight); a kill with nobody about, a writ carried out alone, isn't one
		int witness = -1;
		float alarmRadius = w.game.gmstf("falarmradius", 2000.0f);
		for (int i : w.loadedActors)
		{
			const Ref& o = w.refs[i];
			if (i != ri && o.type == "NPC_" && !o.dead && !o.ally && o.knockTimer <= 0.0f && w.active(i)
				&& w.distanceToPlayer(i) < alarmRadius)
			{
				witness = i;
				break;
			}
		}
		if (witness >= 0)
			reportCrime(ri, kBountyMurder);
		if (witness >= 0)
			crimeSeen(CRIME_MURDER, 0, ri);
		logf("crime: %s murdered, %s", r.id.c_str(), witness >= 0 ? ("seen by " + w.refs[witness].id).c_str() : "unseen");
		r.murdered = true;
	}
	r.dead = r.died = true;
	w.deadCounts[r.idLower]++;
	r.health = 0.0f;
	r.ai = AI_IDLE;
	r.hitAt = -1.0f;
	r.fleeing = false;
	r.knockTimer = 0.0f;
	if (r.gold > 0)
		r.contents.emplace_back(r.gold, "gold_001");
	r.gold = 0;
	if (Actor* a = w.actorOf(ri))
	{
		a->showWeapon = false;
		if (!actorPlay(*w.actorsOf(ri), *a, "Death1", ANIM_HOLD))
			logf("combat: %s has no death animation", r.id.c_str());
	}
	w.syncActor(ri);
	if (r.actor >= 0 && w.game.actors[r.actor].creature)
	{
		const ActorDef& def = w.game.actors[r.actor];
		playSound(ri, def.sounds[6]);
		// A fish dying under water does not hit a solid floor. Other creatures
		// use their own landing sound (small, medium, large, or mechanical).
		if (!((def.afloat & 0x10) && !(def.afloat & 0x40) && w.underWater(r.pos[2])))
			playSound(ri, def.sounds[7].empty() ? "Body Fall Medium" : def.sounds[7]);
	}
	else
		playSound(ri, "Body Fall Medium");
	logf("combat: %s died", r.id.c_str());
}

// fatigueOnly: hand-to-hand on someone standing, which only tires (OpenMW: fists hurt fatigue or, on someone down or
// paralyzed, health; never both)
void Session::damageNpc(int ri, float dmg, bool fatigueOnly)
{
	Ref& r = w.refs[ri];
	if (fatigueOnly)
	{
		r.fatigue -= dmg;
		playSound(ri, "Hand To Hand Hit");
	}
	else
	{
		r.health -= dmg;
		playSound(ri, "Health Damage");
		// the blood splat (Morrowind.ini [Blood]: red, a skeleton's white, a dwemer machine's gold sparks)
		int blood = r.actor >= 0 ? w.game.actors[r.actor].blood : 0;
		float at[3] = { r.pos[0], r.pos[1], r.pos[2] + 80.0f };
		spawnVfx("blood" + std::to_string(blood >= 0 && blood < 3 ? blood : 0), at, 0.5f);
	}
	enemyRef = ri;
	enemyUntil = w.time + 6.0f;
	if (r.health > 0.0f && !fatigueOnly && rand() % 100 < (int)w.game.gmstf("ivoicehitodds", 30.0f))
	{
		if (r.actor >= 0 && w.game.actors[r.actor].creature)
			playSound(ri, w.game.actors[r.actor].sounds[4]);
		else
			npcSayTopic(ri, "Hit");
	}
	if (r.health <= 0.0f)
		killNpc(ri);
	else if (r.fatigue <= 0.0f)
		knockDown(ri, true);
	else if (w.actorOf(ri) && r.hitAt < 0.0f && r.knockTimer <= 0.0f)
		actorPlay(*w.actorsOf(ri), *w.actorOf(ri), "Hit1", ANIM_ONCE);
}

void Session::damagePlayer(float dmg, bool fatigueOnly)
{
	if (testGod)
		return;
	PlayerStats& s = w.stats;
	if (fatigueOnly)
	{
		s.fatigue = fmaxf(0.0f, s.fatigue - dmg);
		playSound(-1, "Hand To Hand Hit");
	}
	else
	{
		s.health -= dmg;
		playSound(-1, "Health Damage");
	}
	hurtFlash = 1.0f;
	sheatheTimer = 0.0f;
	if (weaponDrawn && vm.action == VM_IDLE)
		vm.play(VM_HIT, "Hit1");
	if (s.health <= 0.0f && !playerDead)
		playerDies();
}

// Health gone, whatever took it (blows, spells, traps, falls, scripts)
void Session::playerDies()
{
	PlayerStats& s = w.stats;
	if (testGod)
	{
		s.health = s.healthMax;
		logf("test: god mode kept the player alive");
		return;
	}
	s.health = 0.0f;
	playerDead = true;
	deathTimer = 0.0f;
	deathWasThirdPerson = thirdPerson;
	thirdPerson = true;
	previewFace = vanityMode = false;
	thirdDistance = 0.0f;
	body.rebuild(w, weaponDrawn);
	body.die(w);
	if (screen != SCR_NONE)
		closeScreen();
	messages.clear();
	for (auto& r : w.refs)
		r.ai = AI_IDLE;
	logf("combat: player died");
	// Pick the newest usable manual save or autosave once, rather than always
	// falling back to save.json. Reading a save every frame costs about 70 ms.
	reloadPath.clear();
	for (const SaveInfo& save : savesList(dataDir))
	{
		if (save.bundled) continue;
		if (!World::savedCell(save.path.c_str()).empty())
		{
			reloadPath = save.path;
			break;
		}
	}
	deathHaveSave = !reloadPath.empty();
	// Keep the world visible while the body falls; the choice appears afterward.
}

float Session::playerNormalWeaponDamage(float damage, bool special) const
{
	if (special) return damage;
	return damage * (1.0f - fminf(1.0f, (w.effectTotal(98) - w.effectTotal(36)) / 100.0f));
}

// A blow (or arrow) from an actor reaches the player: block, armor, wear, knockdown
void Session::npcHitsPlayer(int ri, float dmg, bool fatigueOnly, int skill, bool unarmed, bool ranged)
{
	Ref& r = w.refs[ri];
	const ActorDef& def = w.game.actors[r.actor];
	PlayerStats& s = w.stats;
	// Diseased creatures pass their disease on with a blow, not with a shot (formulas.cpp catchDiseases; OpenMW's
	// diseaseContact is melee only)
	if (!ranged)
		catchDiseases(ri);
	// A knocked-down player takes fCombatKODamageMult x the blow (OpenMW, for every attacker; not for paralysis alone)
	if (w.player.knockTimer > 0.0f && w.effectTotal(45) <= 0.0f)
		dmg *= w.game.gmstf("fcombatkodamagemult", 1.5f);
	// Worn Resist Normal Weapons applies to ordinary melee weapons before armor.
	// Creature attacks and fists have no weapon to resist; projectile.cpp checks
	// the launcher and missile separately before arriving here.
	if (!fatigueOnly && !unarmed && !ranged)
		if (const Object* weapon = heldWeapon(w, r))
			dmg = playerNormalWeaponDamage(dmg, (weapon->flags & 3) || weapon->magic);
	const float rawDmg = fatigueOnly ? 0.0f : dmg;            // knockdown judges the blow before armor
	// A raised shield: automatic while the player faces the attacker (mid-swing too, as in OpenMW)
	InventoryItem* shield = nullptr;
	for (auto& it : w.inventory)
		if (it.equipped && w.game.object(it.id) && w.game.object(it.id)->type == "ARMO"
			&& w.game.object(it.id)->subtype == ARMO_SHIELD && itemCondition(it) > 0)
			shield = &it;
	float toAttacker = atan2f(r.pos[0] - w.player.feet[0], r.pos[1] - w.player.feet[1]);
	// (OpenMW: within fCombatBlockLeftAngle .. fCombatBlockRightAngle of facing; not while down or paralyzed; melee
	// only, arrows and thrown weapons aren't blocked)
	float blockAngle = angleDiff(toAttacker, w.player.yaw) * 57.2958f;
	if (shield && !ranged && w.player.knockTimer <= 0.0f && w.effectTotal(45) <= 0.0f
		&& blockAngle >= w.game.gmstf("fcombatblockleftangle", -90.0f) && blockAngle <= w.game.gmstf("fcombatblockrightangle", 20.0f)
		&& shieldBlocks(s.skills[SKILL_BLOCK], s.attributes[ATTR_AGILITY], s.attributes[ATTR_LUCK], s.fatigue, s.fatigueMax,
			playerMoveForward <= 0.0f, w.actorStat(ri, skill, true), w.actorStat(ri, ATTR_AGILITY), w.actorStat(ri, ATTR_LUCK), r.fatigue,
			r.fatigueMax, 0.5f))
	{
		wearItem(shield, dmg);
		useSkill(SKILL_BLOCK, 0);
		blockUntil = w.time + 0.8f;
		// The block tires: fFatigueBlockBase + load x fFatigueBlockMult + the attacker's weapon weight x swing x
		// fWeaponFatigueBlockMult
		const Object* aw = heldWeapon(w, r);
		s.fatigue -= w.game.gmstf("ffatigueblockbase", 0.0f) + playerLoad * w.game.gmstf("ffatigueblockmult", 0.0f)
			+ (aw && aw->type == "WEAP" ? aw->weight * 0.5f * w.game.gmstf("fweaponfatigueblockmult", 0.0f) : 0.0f);
		const Object* so = w.game.object(shield->id);
		float wt = kArmorSlotBaseWeight[ARMO_SHIELD];
		playSound(-1, so->weight <= wt * w.game.gmstf("flightmaxmod", 0.6f) + 0.0005f ? "Light Armor Hit"
			: so->weight <= wt * w.game.gmstf("fmedmaxmod", 0.9f) + 0.0005f ? "Medium Armor Hit" : "Heavy Armor Hit");
		float at[3] = { w.player.feet[0], w.player.feet[1], w.player.feet[2] + 100.0f };
		impactEffect("Parry", impactWeaponClass(heldWeapon(w, r)), at);
		logf("combat: player blocked %s", r.id.c_str());
		return;
	}
	if (!fatigueOnly)
	{
		float after = dmg > 0.0f ? fmaxf(1.0f, applyArmor(dmg, playerArmor())) : 0.0f;
		// The piece of armor that took it (OpenMW's pickRandomArmor: roll 0..99; cuirass below 30, helmet 30s, greaves
		// 40s, boots 50s, left pauldron 60s, right 70s, left hand 80-84, right hand 85-89, shield 90+) wears down by
		// the damage it took off, and trains its armor skill; a bare slot trains Unarmored. A creature's own attack
		// (no weapon) does not wear the armor
		int roll = rand() % 100;
		int slot = roll >= 90 ? ARMO_SHIELD : roll >= 85 ? 7 : roll >= 80 ? 6 : roll >= 70 ? 3 : roll >= 60 ? 2
			: roll >= 50 ? 5 : roll >= 40 ? 4 : roll >= 30 ? 0 : 1;
		bool armored = false;
		for (auto& it : w.inventory)
			if (it.equipped)
				if (const Object* o = w.game.object(it.id))
					if (o->type == "ARMO" && (o->subtype == slot || (slot == 6 && o->subtype == 9) || (slot == 7 && o->subtype == 10)))
					{
						armored = true;
						float wt = kArmorSlotBaseWeight[o->subtype];
						useSkill(o->weight <= wt * w.game.gmstf("flightmaxmod", 0.6f) + 0.0005f ? SKILL_LIGHT_ARMOR
							: o->weight <= wt * w.game.gmstf("fmedmaxmod", 0.9f) + 0.0005f ? SKILL_MEDIUM_ARMOR : SKILL_HEAVY_ARMOR, 0);
						float wear = -floorf(after - dmg);           // (OpenMW: floor(adjusted - raw), taken off)
						if (!(unarmed && def.creature) && wear > 0.0f)
							wearItem(&it, wear);
						break;
					}
		if (!armored)
			useSkill(SKILL_UNARMORED, 0);      // a blow on a bare spot trains Unarmored
		dmg = after;
	}
	dmg *= difficultyScale(true);
	logf("combat: %s hits the player for %.1f%s", r.id.c_str(), dmg, fatigueOnly ? " fatigue" : "");
	if (!ranged)
	{
		float at[3] = { w.player.feet[0], w.player.feet[1], w.player.feet[2] + 100.0f };
		impactEffect("Dmg", impactWeaponClass(heldWeapon(w, r)), at, false);
	}
	damagePlayer(dmg, fatigueOnly);
	// Knockdown: a heavy blow (before armor) the player's agility doesn't hold against (OpenMW's applyStagger)
	int agi = s.attributes[ATTR_AGILITY];
	if (!playerDead && rawDmg > 0.0f && rawDmg >= agi * w.game.gmstf("fknockdownmult", 0.6f) && rand() % 100 >= knockdownOdds(agi))
	{
		w.player.knockTimer = 2.0f;
		logf("combat: player knocked down");
	}
	if (!playerDead && s.fatigue <= 0.0f && w.player.knockTimer <= 0.0f)
		w.player.knockTimer = 3.0f;
}

// A weapon blow's roll against its hit chance (percent). Vanilla: it lands or misses. Glancing Blows and
// Crits (GBAC 1.2.1, Options > Combat): it always lands; what would miss glances (x0.5), and a crit
// ((chance / 10)^2 percent) does x4 in melee, x1.5 at range; every blow is scaled by
//   f = (hit + crit) / (glance x 0.5 + hit + crit x critMod)
// so the average damage stays vanilla's. Skill progress takes the same factors (glance 0.5 f, crit critMod f).
// vanilla: this blow keeps vanilla's rules even under GBAC (sneak attacks, plain weapons on the immune)
Session::BlowRoll Session::rollBlow(float chance, bool ranged, bool vanilla)
{
	BlowRoll b;
	// Fortify Attack can push the chance far above 100 (Accurate Attack adds 1000).
	// The optional glancing/crit mode also needs an ordinary hit at that point.
	if (chance >= 100.0f)
	{
		b.lands = true;
		return b;
	}
	if (combatMode != COMBAT_GBAC || vanilla)
	{
		b.lands = rand() % 100 < (int)chance;
		return b;
	}
	float h = fmaxf(0.0f, chance);
	float crit = (h * 0.1f) * (h * 0.1f);
	float hit = h - crit, glance = 100.0f - h;
	float critMod = ranged ? 1.5f : 4.0f, glanceMod = 0.5f;
	float f = (hit + crit) / (glance * glanceMod + hit + crit * critMod);
	if (h < (float)(rand() % 100 + 1))
		b.kind = 0;
	else
		b.kind = crit >= (float)(rand() % 100 + 1) ? 2 : 1;
	float k = b.kind == 0 ? glanceMod : b.kind == 2 ? critMod : 1.0f;
	b.damage = k * f;
	b.skill = k * f;
	return b;
}

void Session::addIndicator(const std::string& text, u32 rgb)
{
	if (!hitIndicators)
		return;
	// a random spot within 10% x 5% of the screen around the middle (the mod's OFFSET_RANGE)
	float ox = ((rand() % 1000) / 1000.0f - 0.5f) * 0.1f * 400.0f;
	float oy = ((rand() % 1000) / 1000.0f - 0.5f) * 0.05f * 240.0f;
	indicators.push_back({ text, rgb, 200.0f + ox, 110.0f + oy, 1.0f });
}

// Drawn with the HUD (the crosshair's depth); 0.1 of the screen's height a second upward, fading out
void Session::drawIndicators(float dt)
{
	for (size_t i = 0; i < indicators.size();)
	{
		Indicator& d = indicators[i];
		float alpha = fmaxf(0.0f, fminf(1.0f, d.timer));
		u32 col = C2D_Color32((d.rgb >> 16) & 255, (d.rgb >> 8) & 255, d.rgb & 255, (u8)(alpha * 255.0f));
		uiTextCentered(d.x + aimShift, d.y, 0.55f, col, d.text);
		d.y -= 0.1f * 240.0f * dt;
		d.timer -= dt;
		if (d.timer <= 0.0f)
			indicators.erase(indicators.begin() + i);
		else
			i++;
	}
}

void Session::blowSound(int ref, const BlowRoll& b)
{
	if (b.kind == 0)
		playSound(ref, "Hand To Hand Hit 2");
	else if (b.kind == 2 && combatMode == COMBAT_GBAC)
		playSound(ref, "critical damage");
}

// OpenMW's applyElementalShields, on any blow or shot that lands: the victim's Fire / Lightning / Frost Shield burns
// the attacker, less the attacker's own resistance to that element. False when the attacker died of it
bool Session::playerShieldsBurn(int attacker)
{
	Ref& r = w.refs[attacker];
	for (int e = 4; e <= 6; e++)
	{
		float mag = w.effectTotal(e);
		if (mag <= 0.0f)
			continue;
		int element = e == 4 ? 14 : e == 5 ? 15 : 16;
		float dmg = elementalShieldDamage(mag, w.actorStat(attacker, 10, true), w.actorStat(attacker, ATTR_WILLPOWER), w.actorStat(attacker, ATTR_LUCK),
			r.fatigue, r.fatigueMax, actorResistBase(attacker, element), rand() % 100);
		damageNpc(attacker, dmg * difficultyScale(false), false);
		logf("combat: %s burned by the player's shield for %.1f", r.id.c_str(), dmg);
		if (r.dead)
			return false;
	}
	return true;
}

bool Session::npcShieldsBurn(int victim)
{
	const PlayerStats& s = w.stats;
	for (int e = 4; e <= 6; e++)
	{
		float mag = w.actorEffect(victim, e);
		if (mag <= 0.0f)
			continue;
		int element = e == 4 ? 14 : e == 5 ? 15 : 16;
		float dmg = elementalShieldDamage(mag, s.skills[10], s.attributes[ATTR_WILLPOWER], s.attributes[ATTR_LUCK], s.fatigue,
			s.fatigueMax, resistBase(element), rand() % 100);
		logf("combat: %s's shield burns the player for %.1f", w.refs[victim].id.c_str(), dmg);
		damagePlayer(dmg * difficultyScale(true), false);
		if (playerDead)
			return false;
	}
	return true;
}

// An NPC's blow lands now (the hit moment of its attack animation)
void Session::npcStrike(int ri)
{
	Ref& r = w.refs[ri];
	const ActorDef& def = w.game.actors[w.actorFormIndex(r)];
	const Object* wpn = heldWeapon(w, r);
	if (wpn && (wpn->type != "WEAP" || isRanged(wpn)))
		wpn = nullptr;
	float charge = frand();                    // the swing's strength (OpenMW's AI: uniform 0..1)
	// The swing tires them: fFatigueAttackBase + fWeaponFatigueMult x weapon weight x swing (OpenMW's applyFatigueLoss)
	r.fatigue -= w.game.gmstf("ffatigueattackbase", 2.0f) + (wpn ? wpn->weight : 0.0f) * charge * w.game.gmstf("fweaponfatiguemult", 0.25f);
	// OpenMW's getHitChance: the attack term less the player's evasion (none while down or paralyzed), rounded
	bool helpless = w.player.knockTimer > 0.0f || w.effectTotal(45) > 0.0f;
	float chance = roundf(attackTermOf(w.actorStat(ri, weaponSkill(wpn), true), w.actorStat(ri, ATTR_AGILITY), w.actorStat(ri, ATTR_LUCK),
		r.fatigue, r.fatigueMax, w.actorEffect(ri, 117), w.actorEffect(ri, 47)) - playerDefense(helpless));
	BlowRoll roll = rollBlow(chance, false, false);
	// (a missed blow follows through as the weakest)
	if (Actor* a = w.actorOf(ri))
		attackFollowThrough(*w.actorsOf(ri), *a, roll.lands ? charge : 0.0f);
	if (!roll.lands)
	{
		playSound(ri, charge > 0.6f ? "SwishL" : "SwishM");
		return;
	}
	blowSound(-1, roll);
	// Its weapon's on-strike enchantment, before the block (OpenMW)
	npcStrikeEnchantment(ri, wpn);
	if (!playerShieldsBurn(ri))
		return;
	if (def.creature && (wpn || !def.attack.empty()))
		npcHitsPlayer(ri, creatureDamage(def, wpn, charge) * roll.damage, false, weaponSkill(wpn), !wpn);
	else if (wpn)
		npcHitsPlayer(ri, weaponDamage(wpn, npcAttackKind(wpn), charge, w.actorStat(ri, ATTR_STRENGTH)) * roll.damage, false,
			weaponSkill(wpn));
	else    // fists: GBAC leaves them alone while the player still has fatigue (they only tire)
	{
		// Hand to hand: Hand-to-hand x (fMinHandToHandMult + (fMax - fMin) x swing); on a player who is down or
		// paralyzed it is health damage x fHandtoHandHealthPer (OpenMW's getHandToHandDamage)
		float lo = w.game.gmstf("fminhandtohandmult", 0.1f), hi = w.game.gmstf("fmaxhandtohandmult", 0.5f);
		float dmg = w.actorStat(ri, SKILL_HAND_TO_HAND, true) * (lo + (hi - lo) * charge);
		if (w.player.knockTimer > 0.0f || w.effectTotal(45) > 0.0f)
			npcHitsPlayer(ri, dmg * w.game.gmstf("fhandtohandhealthper", 0.1f) * roll.damage, false, SKILL_HAND_TO_HAND, true);
		else
			npcHitsPlayer(ri, dmg * (w.stats.fatigue > 0.0f ? 1.0f : roll.damage), true, SKILL_HAND_TO_HAND, true);
	}
}

static const float kNpcSwimDepth = 95.0f;          // as the player's: feet below the surface

// A way the body fits along, with supporting ground a walker can actually use.
static bool bodyWayClear(World& w, int ri, const Cell& cell, float dx, float dy, float len, float* endFloor = nullptr)
{
	const Ref& r = w.refs[ri];
	const float* pos = r.pos;
	if (endFloor) *endFloor = pos[2];
	for (float side : { -22.0f, 22.0f })
		for (float h : { 35.0f, 90.0f })
		{
			float a[3] = { pos[0] + dy * side, pos[1] - dx * side, pos[2] + h };
			float b[3] = { a[0] + dx * len, a[1] + dy * len, a[2] };
			if (!w.lineOfSight(a, b))
				return false;
		}
	const u8 afloat = r.type == "CREA" && r.actor >= 0 ? w.game.actors[r.actor].afloat : 0;
	bool freeMover = (afloat & 0x20) != 0 || ((afloat & 0x10) != 0 && cell.hasWater() && w.underWater(pos[2]));
	if (!freeMover)
	{
		// A clear ray can cross a dock's opening or a ledge. Sample the same floor footprint and
		// drop limits as npcStep so evasion does not spend seconds trying an unwalkable direction.
		float z = pos[2];
		float swimZ = cell.hasWater() && r.type == "NPC_" ? cell.waterZ - kNpcSwimDepth : -1e9f;
		bool trail = r.trailUntil > w.time;
		bool outdoors = !w.cells[w.placeOf(ri)].interior;
		float maxDrop = outdoors ? (trail ? 250.0f : 80.0f) : 48.0f;
		float rise = outdoors || (!r.path.empty() && w.pathPoints[r.path.front()].pos[2] > pos[2] + 24.0f) ? 80.0f : 40.0f;
		int samples = std::max(1, (int)ceilf(len / 16.0f));
		for (int i = 1; i <= samples; i++)
		{
			float d = len * i / samples, x = pos[0] + dx * d, y = pos[1] + dy * d, floorZ = -1e9f;
			bool found = false;
			for (LoadedCell* loaded : w.loaded)
			{
				if (!collisionReaches(loaded->cell.collision, x, y, kActorFootReach + 8.0f)) continue;
				float f;
				if (collisionFootFloor(loaded->cell.collision, x, y, kActorFootReach, z + rise, z - 300.0f, &f)
					&& f > floorZ)
					floorZ = f, found = true;
			}
			if (!found && (swimZ < -1e8f || z > swimZ + 1.0f)) return false;
			floorZ = fmaxf(floorZ, swimZ);
			if (floorZ < z - maxDrop && floorZ > swimZ + 0.5f) return false;
			if (floorZ < z - 48.0f && floorZ > swimZ + 0.5f && trail)
			{
				float th = trailHeightNear(x, y);
				if (th > -1e8f && floorZ < th - 45.0f) return false;
			}
			z = floorZ;
		}
		if (endFloor) *endFloor = z;
	}
	return true;
}

// Walks toward `target`: straight when nothing is in the way, else along the path grid; steps
// aside when stuck. faceMove turns the actor along its way. False when it can't make progress.
bool Session::npcMoveTo(int ri, const float target[3], float speed, float dt, bool faceMove)
{
	Ref& r = w.refs[ri];
	Cell* cell = w.cellOf(ri);
	if (!cell)
		return false;
	const u8 afloat = r.type == "CREA" && r.actor >= 0 ? w.game.actors[r.actor].afloat : 0;
	bool flyer = (afloat & 0x20) != 0;
	bool swimmer = (afloat & 0x10) != 0 && cell->hasWater() && w.underWater(r.pos[2]);
	bool freeMover = flyer || swimmer;
	bool plannedGround = r.fleeing && r.combatFleeGoalActive && r.combatFleeGroundRoute;
	if (freeMover || plannedGround) r.path.clear(); // a validated ground leg needs no replacement grid route
	r.repathTimer -= dt;
	if (!freeMover && !plannedGround && r.repathTimer <= 0.0f)
	{
		r.repathTimer = 0.8f + frand() * 0.4f;
		float a[3] = { r.pos[0], r.pos[1], r.pos[2] + 50.0f }, b[3] = { target[0], target[1], target[2] + 50.0f };
		// straight when nothing is in the way, unless an edge stopped the straight way lately
		// A follower can see the player across an open stairwell while standing a floor below.
		// Line of sight alone then sends it into the riser instead of along the authored stair route.
		bool differentFloor = r.ai == AI_IDLE && (r.aiPackage == AIPKG_FOLLOW || r.aiPackage == AIPKG_ESCORT || r.duelFoe >= 0)
			&& fabsf(target[2] - r.pos[2]) > 96.0f;
		bool straight = !differentFloor && w.time >= r.gridUntil && w.lineOfSight(a, b);
		if (straight != r.straightWay)
		{
			// A script's AITravel that lost sight of its spot on a straight way that took it down while the spot is above,
			// or up while it is below: the grid's way for a while, as for an edge, not the straight way again once the
			// spot shows (OpenMW's AiTravel keeps to its path from the start). From the top of the stairs on the prison
			// ship the guard saw the upper deck across the stairwell, went straight down the stairs, lost it at the foot,
			// and the grid took him up again, for good
			float rise = target[2] - r.straightZ, went = r.pos[2] - r.straightZ;
			if (!straight && r.aiPackage == AIPKG_TRAVEL && r.ai != AI_COMBAT && fabsf(rise) >= 40.0f && fabsf(went) >= 24.0f
				&& went * rise < 0.0f)
				r.gridUntil = w.time + 15.0f;
			r.straightWay = straight;
			r.straightZ = r.pos[2];
		}
		if (straight)
			r.path.clear();
		else if (!w.findPath(r.pos, target, r.path))
			r.path.clear();
		else
		{
			// a grid route that ends far from the target (the wilds have no grid: the nearest town's points were
			// what it found) leads away: straight then, going round what's in the way as below. Itermerel turned
			// back into Balmora whenever a hill hid the player he followed
			const float* end = w.pathPoints[r.path.back()].pos;
			float ex = end[0] - target[0], ey = end[1] - target[1];
			// (kept when the straight way has failed and the route's last point sees the target: the strider
			// platform at Gnisis ends in a cliff, and the grid's way down is the ramp 2000 units off)
			float e[3] = { end[0], end[1], end[2] + 50.0f };
			if (ex * ex + ey * ey > 600.0f * 600.0f && !(w.time < r.gridUntil && w.lineOfSight(e, b)))
				r.path.clear();
		}
	}
	float goal[3] = { target[0], target[1], target[2] };
	while (!r.path.empty())
	{
		const PathPoint& p = w.pathPoints[r.path.front()];
		float dx = p.pos[0] - r.pos[0], dy = p.pos[1] - r.pos[1];
		// a waypoint counts as reached close to it: from 50 away the guard on the prison ship cut the
		// corner round the stairwell opening and walked over its edge
		if (dx * dx + dy * dy > 20.0f * 20.0f)
		{
			memcpy(goal, p.pos, sizeof(goal));
			break;
		}
		r.path.erase(r.path.begin());
	}
	float dx = goal[0] - r.pos[0], dy = goal[1] - r.pos[1];
	float dist = sqrtf(dx * dx + dy * dy);
	float targetZ = flyer ? target[2] + 80.0f : swimmer ? fminf(target[2], cell->waterZ - 40.0f) : r.pos[2];
	if (dist < 1.0f)
		return freeMover && fabsf(targetZ - r.pos[2]) > 15.0f
			? npcStep(ri, *cell, 0.0f, 0.0f, speed * dt, targetZ) : true;
	dx /= dist;
	dy /= dist;
	// Stuck against something: a while along the way chosen when it got stuck (below)
	if (r.stuckTimer < 0.0f)
	{
		r.stuckTimer = fminf(0.0f, r.stuckTimer + dt);
		dx = r.evadeWay[0];
		dy = r.evadeWay[1];
	}
	if (faceMove)
	{
		float diff = angleDiff(atan2f(dx, dy), r.rot[2]);
		r.rot[2] += fmaxf(-kTurnSpeed * dt, fminf(kTurnSpeed * dt, diff));
	}
	float before[2] = { r.pos[0], r.pos[1] };
	bool stepped;
	if (plannedGround)
	{
		// Follow the checked leg with the same bounded strides as its trial.
		// Rebuilding a grid path here could send the retreat toward a town's
		// distant points instead of the reachable wilderness destination.
		float remaining = fminf(speed * dt, dist); stepped = true;
		while (stepped && remaining > 0.01f)
		{
			float step = fminf(12.0f, remaining);
			stepped = npcStep(ri, *cell, dx, dy, step, targetZ);
			remaining -= step;
		}
	}
	else stepped = npcStep(ri, *cell, dx, dy, fminf(speed * dt, dist), targetZ);
	if (!stepped && !freeMover && !plannedGround && r.path.empty() && w.time >= r.gridUntil)
	{
		// the straight way runs over an edge (a stairwell opening): the path grid goes round it
		r.gridUntil = w.time + 15.0f;
		r.repathTimer = 0.0f;
	}
	float moved = sqrtf((r.pos[0] - before[0]) * (r.pos[0] - before[0]) + (r.pos[1] - before[1]) * (r.pos[1] - before[1]));
	if (r.stuckTimer >= 0.0f)
	{
		// Measure net travel over a short window: sideways and forward/back collision jitter can
		// exceed a whole step in individual frames without the actor actually getting anywhere.
		if (r.stuckTimer == 0.0f) memcpy(r.lastPos, before, sizeof(before));
		r.stuckTimer += dt;
		float mx = r.pos[0] - r.lastPos[0], my = r.pos[1] - r.lastPos[1];
		float enough = speed * r.stuckTimer * 0.25f;
		if (r.stuckTimer > 0.5f && mx * mx + my * my >= enough * enough)
			r.stuckTimer = 0.0f;
		if (r.stuckTimer > 0.5f)
		{
			// stuck again where it was stuck last: look farther round, and keep to the way longer, each time
			float sx = r.pos[0] - r.evadeAt[0], sy = r.pos[1] - r.evadeAt[1];
			r.evadeTries = sx * sx + sy * sy < 150.0f * 150.0f ? std::min(r.evadeTries + 1, 5) : 0;
			r.evadeAt[0] = r.pos[0];
			r.evadeAt[1] = r.pos[1];
			r.stuckTimer = -1.0f - 0.5f * r.evadeTries;
			r.repathTimer = 0.0f;
			// OpenMW goes round with its navigation mesh. Here, with no path grid to go round by (the wilds have
			// none), the opening nearest the goal a body fits through, keeping to the side of the last one: a
			// follower walked into the gap between two rock pillars near Ald'ruhn again and again
			bool found = false;
			for (int k = 1 + r.evadeTries; k <= 6 && !found; k++)
				for (int s = 0; s < 2 && !found; s++)
				{
					float side = s == 0 ? r.evadeSide : -r.evadeSide, c = cosf(k * 0.45f), sn = side * sinf(k * 0.45f);
					float wx = dx * c + dy * sn, wy = dy * c - dx * sn;     // turned toward that side
					if (bodyWayClear(w, ri, *cell, wx, wy, 200.0f))
					{
						r.evadeWay[0] = wx;
						r.evadeWay[1] = wy;
						r.evadeSide = side;
						found = true;
					}
				}
			// else OpenMW's evasion (obstacle.cpp), a second each way in turn, as (right, forward): right and
			// forward, right, right and back, back, left and back, left, left and forward
			if (!found)
			{
				static const float kEvade[7][2] = { { 1, 1 }, { 1, 0 }, { 1, -1 }, { 0, -1 }, { -1, -1 }, { -1, 0 }, { -1, 1 } };
				r.evadeDir = (r.evadeDir + 1) % 7;
				const float* e = kEvade[r.evadeDir];
				float ex = dy * e[0] + dx * e[1], ey = -dx * e[0] + dy * e[1], el = sqrtf(ex * ex + ey * ey);
				r.evadeWay[0] = ex / el;
				r.evadeWay[1] = ey / el;
			}
		}
	}
	return moved > 0.0f;
}

// A spell from the actor's list: heal itself when hurt, else a harmful one at the player
// (target spells from afar, touch spells up close). Starts the cast; npcCombat releases it.
void Session::npcCastSpell(int ri)
{
	Ref& r = w.refs[ri];
	const ActorDef& def = w.game.actors[r.actor];
	float dist = w.distanceToPlayer(ri);
	float reach = weaponReach(nullptr) + 40.0f;
	int pick = -1, range = -1;
	for (size_t i = 0; i < def.combatSpells.size(); i++)
	{
		auto it = w.game.spells.find(def.combatSpells[i]);
		if (it == w.game.spells.end() || (it->second.type != 5 && it->second.cost > r.magicka))
			continue;
		const SpellDef& sp = it->second;
		for (auto& e : sp.effects)
		{
			if (e.effect == 75 && e.range == 0 && r.health < r.healthMax * 0.5f)
			{
				pick = i;
				range = 0;
			}
			else if (e.range == 2 && dist > reach && range != 0)
			{
				pick = i;
				range = 2;
			}
			else if (e.range == 1 && dist <= reach && range != 0)
			{
				pick = i;
				range = 1;
			}
		}
		if (range == 0)
			break;
	}
	if (pick < 0 || (range == 2 && rand() % 3 == 0))
		return;
	const SpellDef& sp = w.game.spells[def.combatSpells[pick]];
	if (sp.type != 5)
		r.magicka -= sp.cost;
	r.castSpell = pick;
	r.shooting = false;
	float windup = 0.6f;
	if (Actor* a = w.actorOf(ri))
	{
		ActorSet& set = *w.actorsOf(ri);
		a->showWeapon = false;
		if (actorPlay(set, *a, range == 0 ? "CastSelf" : range == 1 ? "CastTouch" : "CastTarget", ANIM_ONCE))
		{
			const AnimGroup& g = actorSkeleton(set, a->skeleton).groups[a->group];
			windup = g.loopStart - g.start;
		}
	}
	r.hitAt = w.time + windup;
	r.attackTimer = windup + 1.0f;
	static const char* school[6] = { "alteration", "conjuration", "destruction", "illusion", "mysticism", "restoration" };
	spellVfx(sp, 0, r.pos, ri);
	playSound(ri, std::string(school[spellSchool(sp)]) + " cast");
	logf("combat: %s casts %s (ref %d)", r.id.c_str(), sp.name.c_str(), ri);
}

static bool canCastRanged(const World& w, int ri)
{
	const Ref& r = w.refs[ri];
	if (w.actorEffect(ri, 46) > 0.0f) return false;
	for (const std::string& id : w.game.actors[r.actor].combatSpells)
	{
		auto spell = w.game.spells.find(id);
		if (spell == w.game.spells.end() || (spell->second.type != 5 && spell->second.cost > r.magicka)) continue;
		for (const SpellEffect& effect : spell->second.effects) if (effect.range == 2) return true;
	}
	return false;
}

// Their bow / crossbow / thrown weapon lets go at the player
void Session::npcFire(int ri)
{
	Ref& r = w.refs[ri];
	const ActorDef& def = w.game.actors[r.actor];
	const Object* wpn = heldWeapon(w, r);
	if (!wpn || r.ammo <= 0)
		return;
	r.ammo--;
	float from[3] = { r.pos[0] + sinf(r.rot[2]) * 30.0f, r.pos[1] + cosf(r.rot[2]) * 30.0f, r.pos[2] + 110.0f };
	float to[3] = { w.player.feet[0], w.player.feet[1], w.player.feet[2] + 90.0f };
	float d[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
	float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	// Aim wobbles less the better their Marksman
	float err = (100 - w.actorStat(ri, SKILL_MARKSMAN, true)) * 0.0015f;
	for (int k = 0; k < 3; k++)
		d[k] = d[k] / len + (frand() - 0.5f) * err;
	const std::string& ammo = wpn->subtype == WEAP_THROWN ? wpn->id : def.ammo;
	// (the player's rule: fProjectileMinSpeed .. MaxSpeed, or fThrownWeaponMin .. MaxSpeed, by the draw)
	bool thrown = wpn->subtype == WEAP_THROWN;
	float draw = 0.6f + 0.4f * frand();
	float lo = thrown ? w.game.gmstf("fthrownweaponminspeed", 300.0f) : w.game.gmstf("fprojectileminspeed", 400.0f);
	float hi = thrown ? w.game.gmstf("fthrownweaponmaxspeed", 1000.0f) : w.game.gmstf("fprojectilemaxspeed", 3000.0f);
	fireProjectile(ri, from, d, lo + (hi - lo) * draw, ammo, wpn->id, draw, "");
	playSound(ri, wpn->subtype == WEAP_CROSSBOW ? "crossbowShoot" : wpn->subtype == WEAP_BOW ? "bowShoot" : "SwishM");
}

void Session::npcCombat(int ri, float dt)
{
	Ref& r = w.refs[ri];
	r.waitingForCast = false;
	r.waitingForFlee = false;
	const ActorDef& def = w.game.actors[w.actorFormIndex(r)];
	const Object* wpn = heldWeapon(w, r);
	float dx = w.player.feet[0] - r.pos[0], dy = w.player.feet[1] - r.pos[1];
	float dist = sqrtf(dx * dx + dy * dy);
	if (dist > kHostileGiveUp || playerDead || !waterCreatureCanFight(w, ri))
	{
		if (dist > kHostileGiveUp && r.fleeing && r.combatFleeGoalActive && r.combatFleeGroundRoute)
			logf("combat: %s ground retreat leaves combat at %.1f %.1f %.1f, player %.0f away (ref %d)",
				r.id.c_str(), r.pos[0], r.pos[1], r.pos[2], dist, ri);
		r.ai = AI_IDLE;
		r.fleeing = false;
		if (Actor* a = w.actorOf(ri))
			a->showWeapon = false;
		return;
	}
	Actor* a = w.actorOf(ri);
	ActorSet* set = w.actorsOf(ri);
	Cell* cell = w.cellOf(ri);
	if (!cell)
		return;

	// Fleeing: badly hurt actors run for a while, then come back
	// OpenMW's vanillaRateFlee: Flee 100 and up always flees; else (1 - health share) x fAIFleeHealthMult + Flee x
	// fAIFleeFleeMult, plus the distance bias (iFightDistanceBase - fFightDistanceMultiplier x distance) when not 0;
	// it flees at 100 or more (the action choice is made again every second or so)
	const float fleeRating = fleeRatingOf(ri, dist);
	if (!r.fleeing && fleeRating >= 100.0f)
	{
		r.fleeing = true;
		r.combatFleeGoalActive = false;
		r.fleeTimer = 1.0f + frand();
		npcSayTopic(ri, "Flee");
		r.hitAt = -1.0f;
		r.castSpell = -1;
		logf("combat: %s flees", r.id.c_str());
	}
	if (r.fleeing)
	{
		float previousFleeTimer = r.fleeTimer;
		r.fleeTimer -= dt;
		if (r.combatFleeGoalActive && r.combatFleeGroundRoute && r.fleeTimer > 0.0f
			&& (int)previousFleeTimer > (int)r.fleeTimer)
			logf("combat: %s ground retreat at %.1f %.1f %.1f, goal %.0f away (ref %d)", r.id.c_str(),
				r.pos[0], r.pos[1], r.pos[2], hypotf(r.pos[0] - r.combatFleeGoal[0], r.pos[1] - r.combatFleeGoal[1]), ri);
		if (r.fleeTimer <= 0.0f)
		{
			// the choice again: still rated 100, keep running
			if (fleeRating >= 100.0f)
			{
				r.fleeTimer = 1.0f + frand();
				r.combatFleeGoalActive = false;
			}
			else
			{
				r.fleeing = false;
				r.combatFleeGoalActive = false;
			}
		}
		else
		{
			float away[3] = { r.pos[0] - dx / fmaxf(dist, 1.0f) * 600.0f, r.pos[1] - dy / fmaxf(dist, 1.0f) * 600.0f, r.pos[2] };
			if (r.combatFleeGoalActive) memcpy(away, r.combatFleeGoal, sizeof(away));
			bool atRetreat = r.combatFleeGoalActive && hypotf(away[0] - r.pos[0], away[1] - r.pos[1]) < 64.0f
				&& fabsf(away[2] - r.pos[2]) < 80.0f;
			float fleeEye[3] = { r.pos[0], r.pos[1], r.pos[2] + 100.0f };
			float targetEye[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
			// OpenMW ends a retreat at this distance only when the enemy is
			// out of sight. A visible enemy still requires movement to safety.
			bool safeDistance = w.distanceToPlayer(ri) > w.game.gmstf("ffleedistance", 3000.0f)
				&& !w.lineOfSight(fleeEye, targetEye);
			if (!atRetreat && !safeDistance)
			{
				npcMoveTo(ri, away, actorRunSpeed(ri), dt, true);
				if (a && !actorPlay(*set, *a, "RunForward", ANIM_LOOP))
					actorPlay(*set, *a, "WalkForward", ANIM_LOOP);
			}
			else
			{
				r.waitingForFlee = true;
				if (a && a->mode == ANIM_LOOP)
					actorPlay(*set, *a, "Idle", ANIM_IDLE);
			}
			w.syncActor(ri);
			return;
		}
	}

	// Face the player
	float want = atan2f(dx, dy);
	float diff = angleDiff(want, r.rot[2]);
	float turn = kTurnSpeed * dt;
	r.rot[2] += fmaxf(-turn, fminf(turn, diff));
	r.moved = true;

	bool ranged = isRanged(wpn) && r.ammo > 0;
	if (wpn && isRanged(wpn) && r.ammo <= 0)
		wpn = nullptr;                                     // out of arrows: fists
	float reach = def.creature ? kCombatDistance * 0.9f : weaponReach(wpn);
	bool attacking = r.hitAt >= 0.0f;
	float eyeA[3] = { r.pos[0], r.pos[1], r.pos[2] + 100.0f };
	float eyeB[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };

	// Spells now and then
	r.castTimer -= dt;
	if (!attacking && r.castTimer <= 0.0f && !def.combatSpells.empty())
	{
		r.castTimer = 3.0f + frand() * 3.0f;
		if (w.lineOfSight(eyeA, eyeB))
			npcCastSpell(ri);
		attacking = r.hitAt >= 0.0f;
	}

	// A caster with a usable target spell can hold a clear firing position as
	// an archer does. Chasing into melee between every spell left upper-floor
	// liches walking against a ledge despite being able to attack from there.
	bool spellRanged = !ranged && dist > reach && canCastRanged(w, ri) && w.lineOfSight(eyeA, eyeB);
	float keep = ranged || spellRanged ? kArcherMaxRange : reach * 0.9f;
	bool see = true;
	// (OpenMW's getHitContact wants line of sight for a blow too: none through a gate or a wall)
	if (!attacking && (ranged || spellRanged || dist <= keep))
		see = w.lineOfSight(eyeA, eyeB);
	// in reach only on about the same level (a player on the platform above can't be struck from below:
	// that's a chase, which stands still when it gets nowhere, not an idle that flips back each frame)
	bool level = ranged || spellRanged || fabsf(w.player.feet[2] - r.pos[2]) < 180.0f;
	if ((dist > keep || !see || !level) && !attacking)
	{
		// Chase: straight at the player, or along the path grid around walls. Can't get any closer (a
		// ledge, a gap the grid doesn't cover): stand rather than run in place, and run again once it moves.
		npcMoveTo(ri, w.player.feet, actorRunSpeed(ri), dt, false);
		// progress: how far it really got each second (sliding to and fro against a door or a wall, or the
		// player walking up to it, doesn't count)
		bool chaseSampled = false;
		r.chaseWindow += dt;
		if (r.chaseWindow >= 1.0f)
		{
			chaseSampled = true;
			float mx = r.pos[0] - r.chaseAnchor[0], my = r.pos[1] - r.chaseAnchor[1];
			r.chaseStill = mx * mx + my * my < 60.0f * 60.0f ? r.chaseStill + r.chaseWindow : 0.0f;
			r.chaseAnchor[0] = r.pos[0];
			r.chaseAnchor[1] = r.pos[1];
			r.chaseWindow = 0.0f;
		}
		// OpenMW switches to a flee action when a full attack path cannot be
		// built. Use a reachable point on this actor's own grid component; a
		// straight retreat through the same wall would leave it stuck again.
		bool seesPlayer = w.lineOfSight(eyeA, eyeB), canCastAtRange = seesPlayer && canCastRanged(w, ri);
		// A nonempty authored route can still run into a physical obstruction.
		// Sustained lack of movement makes that route unusable too; retaining its
		// points indefinitely otherwise prevents the normal unreachable-path action.
		bool failedRoute = r.path.empty() || r.chaseStill >= 4.0f;
		// The evidence of failure changes with the one-second movement sample.
		// Retry escape planning then; a blocked actor otherwise repeats the same
		// path searches every frame, even though neither it nor its goal moved.
		// Seeing a target at a similar height does not make a blocked body route
		// usable: a low rock or railing can leave the eye ray clear. Sustained
		// failed movement is sufficient evidence to try a reachable retreat.
		if (chaseSampled && r.chaseStill >= 2.0f && failedRoute && !canCastAtRange)
		{
			float best = dist + 100.0f; int chosen = -1;
			for (size_t index = 0; index < w.pathPoints.size(); ++index)
			{
				const PathPoint& point = w.pathPoints[index];
				if (point.cell != w.placeOf(ri) || fabsf(point.pos[2] - r.pos[2]) > 250.0f) continue;
				float leg = hypotf(point.pos[0] - r.pos[0], point.pos[1] - r.pos[1]);
				if (leg < 120.0f || leg > 1200.0f) continue;
				float score = hypotf(point.pos[0] - w.player.feet[0], point.pos[1] - w.player.feet[1]) - leg * 0.3f;
				if (score <= best) continue;
				std::vector<int> route;
				if (!w.findPath(r.pos, point.pos, route) || route.empty()) continue;
				const float* end = w.pathPoints[route.back()].pos;
				if (hypotf(end[0] - point.pos[0], end[1] - point.pos[1]) > 32.0f || fabsf(end[2] - point.pos[2]) > 64.0f) continue;
				// A retreat must begin in a direction the body actually fits. A
				// graph connection through the same obstacle is not an escape.
				const float* first = point.pos;
				for (int pathPoint : route)
					if (hypotf(w.pathPoints[pathPoint].pos[0] - r.pos[0], w.pathPoints[pathPoint].pos[1] - r.pos[1]) > 20.0f)
					{ first = w.pathPoints[pathPoint].pos; break; }
				float fx = first[0] - r.pos[0], fy = first[1] - r.pos[1], length = hypotf(fx, fy);
				if (length < 1.0f || !bodyWayClear(w, ri, *cell, fx / length, fy / length, fminf(length, 200.0f))) continue;
				best = score; chosen = (int)index;
			}
			float retreat[3] = {};
			bool groundRetreat = false;
			u8 movement = r.type == "CREA" && r.actor >= 0 ? w.game.actors[r.actor].afloat : 0;
			// Amphibious creatures can switch to the free-swimming stepper
			// partway through a trial. This planner handles ground-only motion.
			bool groundOnly = (movement & 0x30) == 0;
			if (chosen < 0 && groundOnly && !w.cells[w.placeOf(ri)].interior)
			{
				// Wilderness may have no authored grid. A failed chase can still
				// retreat along nearby terrain, provided the whole body fits and
				// every floor sample obeys the usual step and drop limits.
				float away = atan2f(r.pos[0] - w.player.feet[0], r.pos[1] - w.player.feet[1]);
				auto groundRoute = [&](float x, float y, float length, float goal[3]) {
					// Check the actual stepper too: side rays can miss a low rock
					// that pushes the body away from the proposed straight route.
					float saved[3], boxMin[3], boxMax[3];
					memcpy(saved, r.pos, sizeof(saved)); memcpy(boxMin, r.boxMin, sizeof(boxMin)); memcpy(boxMax, r.boxMax, sizeof(boxMax));
					bool moved = r.moved;
					Actor* actor = w.actorOf(ri); bool swimming = actor && actor->swimming;
					float stride = fminf(12.0f, actorRunSpeed(ri) / 30.0f), remaining = length;
					bool clear = stride >= 1.0f;
					while (clear && remaining > 0.01f)
					{
						float step = fminf(stride, remaining);
						clear = npcStep(ri, *cell, x, y, step, r.pos[2]);
						remaining -= step;
					}
					clear = clear && hypotf(r.pos[0] - goal[0], r.pos[1] - goal[1]) <= 24.0f;
					if (clear) memcpy(goal, r.pos, sizeof(saved));
					memcpy(r.pos, saved, sizeof(saved)); memcpy(r.boxMin, boxMin, sizeof(boxMin)); memcpy(r.boxMax, boxMax, sizeof(boxMax));
					r.moved = moved; if (actor) actor->swimming = swimming;
					return clear;
				};
				for (float length : { 200.0f, 400.0f })
					for (int direction = 0; direction < 16; ++direction)
					{
						float angle = away + direction * 0.392699f, x = sinf(angle), y = cosf(angle);
						float goal[3] = { r.pos[0] + x * length, r.pos[1] + y * length, r.pos[2] };
						float score = hypotf(goal[0] - w.player.feet[0], goal[1] - w.player.feet[1]) - length * 0.3f;
						if (score <= best || !bodyWayClear(w, ri, *cell, x, y, length, &goal[2]) || !groundRoute(x, y, length, goal)) continue;
						best = score; groundRetreat = true;
						memcpy(retreat, goal, sizeof(retreat));
					}
			}
			if (chosen >= 0 || groundRetreat)
			{
				memcpy(r.combatFleeGoal, groundRetreat ? retreat : w.pathPoints[chosen].pos, sizeof(r.combatFleeGoal));
				r.combatFleeGroundRoute = groundRetreat;
				r.combatFleeGoalActive = r.fleeing = true; r.fleeTimer = 3.0f;
				r.path.clear(); r.repathTimer = r.stuckTimer = r.chaseStill = r.chaseWindow = 0.0f;
				logf("combat: %s cannot reach the player; retreats %s to %.0f %.0f %.0f (ref %d)",
					r.id.c_str(), groundRetreat ? "over reachable ground" : "along its grid",
					r.combatFleeGoal[0], r.combatFleeGoal[1], r.combatFleeGoal[2], ri);
				return;
			}
		}
		// A fighter trapped behind a wall can keep a route to a player who is already far away.
		// Give up after a sustained failed chase; sight or a nearby player can restart combat.
		bool strandedAbove = r.path.empty() && r.pos[2] - w.player.feet[2] > 400.0f;
		bool lostBehindWall = r.chaseStill >= 8.0f && !w.lineOfSight(eyeA, eyeB);
		// An actor perched far above the player with no path cannot descend even
		// while it can see the player. Stop the failed chase after a shorter pause.
		bool strandedGiveUp = strandedAbove && r.chaseStill >= 2.0f;
		if (dist > 1500.0f && (lostBehindWall || strandedGiveUp))
		{
			stopCombat(ri);
			r.chaseStranded = strandedGiveUp;
			r.path.clear();
			r.chaseStill = r.chaseWindow = 0.0f;
			if (a && a->mode == ANIM_LOOP)
				actorPlay(*set, *a, "Idle", ANIM_IDLE);
			return;
		}
		if (r.chaseStill >= 2.0f)
		{
			if (a && a->mode == ANIM_LOOP)
				actorPlay(*set, *a, "Idle", ANIM_IDLE);
		}
		else if (a && !actorPlay(*set, *a, "RunForward", ANIM_LOOP))
			actorPlay(*set, *a, "WalkForward", ANIM_LOOP);
	}
	else
	{
		r.waitingForCast = spellRanged && !attacking;
		r.chaseStill = 0.0f;
		r.chaseWindow = 0.0f;
		r.chaseAnchor[0] = r.pos[0];
		r.chaseAnchor[1] = r.pos[1];
		if (a && a->mode == ANIM_LOOP)
			actorPlay(*set, *a, "Idle", ANIM_IDLE);
		r.attackTimer -= dt;
		if (!attacking && !spellRanged && r.attackTimer <= 0.0f && fabsf(diff) < 0.6f && (!ranged || dist > kArcherMinRange * 0.5f))
		{
			float windup = 0.35f, length = 1.0f;
			if (a)
				a->showWeapon = wpn != nullptr;
			if (!def.creature && rand() % 100 < (int)w.game.gmstf("ivoiceattackodds", 10.0f))
				npcSayTopic(ri, "Attack");
			else if (def.creature && !def.sounds[5].empty())
				playSound(ri, def.sounds[5]);
			if (a && actorPlay(*set, *a, def.creature ? creatureAttackGroup(*set, *a, wpn) : attackGroup(wpn), ANIM_ONCE))
			{
				const AnimGroup& g = actorSkeleton(*set, a->skeleton).groups[a->group];
				windup = g.loopStart - g.start;
				length = g.stop - g.start;
			}
			r.hitAt = w.time + windup;
			r.shooting = ranged;
			r.castSpell = -1;
			r.attackTimer = length + 0.4f + frand() * 0.8f / fmaxf(0.5f, wpn ? wpn->speed : 1.0f);
		}
	}
	if (r.hitAt >= 0.0f && w.time >= r.hitAt)
	{
		r.hitAt = -1.0f;
		if (r.castSpell >= 0)
		{
			// The spell leaves their hands
			r.lastSpellCast = w.time;
			const SpellDef& sp = w.game.spells[def.combatSpells[r.castSpell]];
			r.castSpell = -1;
			static const int schoolSkill[6] = { 11, 13, 10, 12, 14, 15 };
			int school = spellSchool(sp);
			// (the player's rule, their Sound taken off before the fatigue term; Silence: no spell at all)
			float chance = sp.type == 5 ? 100.0f : (w.actorStat(ri, schoolSkill[school], true) * 2.0f + w.actorStat(ri, ATTR_WILLPOWER) / 5.0f
				+ w.actorStat(ri, ATTR_LUCK) / 10.0f - sp.cost - w.actorEffect(ri, 48)) * fatigueTerm(r.fatigue, r.fatigueMax);
			if (w.actorEffect(ri, 46) > 0.0f)
				chance = 0.0f;
			if (rand() % 100 >= (int)chance)
			{
				playSound(ri, "Spell Failure Destruction");
				logf("combat: %s's spell fizzles", r.id.c_str());
			}
			else
			{
				bool target = false;
				for (auto& e : sp.effects)
				{
					if (e.range == 0 && e.effect == 75)
						r.health = fminf(r.healthMax, r.health + (e.min + (e.max - e.min) * frand()) * (e.duration > 0 ? e.duration : 1));
					else if (e.range == 1 && dist <= reach + 60.0f)
						applyEffectToPlayer(e.effect == 86 ? SpellEffect{ 23, e.skill, e.attribute, e.min, e.max, e.duration, 1 } : e, sp.name, ri, (float)sp.cost,
							chance);
					else if (e.range == 2)
						target = true;
				}
				if (target)
				{
					float from[3] = { r.pos[0] + sinf(r.rot[2]) * 40.0f, r.pos[1] + cosf(r.rot[2]) * 40.0f, r.pos[2] + 110.0f };
					float d[3] = { eyeB[0] - from[0], eyeB[1] - from[1], eyeB[2] - 30.0f - from[2] };
					float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
					for (int k = 0; k < 3; k++)
						d[k] /= len;
					fireProjectile(ri, from, d, 1200.0f, "", "", 1.0f, sp.id);
				}
			}
			if (a)
				a->showWeapon = wpn != nullptr;
		}
		else if (r.shooting)
		{
			r.shooting = false;
			npcFire(ri);
		}
		else if (dist <= reach + 40.0f && fabsf(angleDiff(want, r.rot[2])) < 1.0f)
			npcStrike(ri);
		else if (a)
			attackFollowThrough(*set, *a, frand());      // a blow at nothing: a strength all the same
	}
	w.syncActor(ri);
}


// Moves an NPC `step` units along (dirX, dirY), following the floor and stopped by walls;
// false when blocked (no floor there)
bool Session::npcStep(int ri, Cell& cell, float dirX, float dirY, float step, float targetZ)
{
	Ref& r = w.refs[ri];
	const u8 afloat = r.type == "CREA" && r.actor >= 0 ? w.game.actors[r.actor].afloat : 0;
	bool flyer = (afloat & 0x20) != 0;
	bool swimmer = (afloat & 0x10) != 0 && cell.hasWater() && w.underWater(r.pos[2]);
	if (flyer || swimmer)
	{
		// Free movers collide with walls and the bed, but have no supporting ground to step onto.
		float body[3] = { r.pos[0] + dirX * step, r.pos[1] + dirY * step,
			r.pos[2] + 70.0f + fmaxf(-step, fminf(step, targetZ - r.pos[2])) };
		for (LoadedCell* loaded : w.loaded)
			if (collisionReaches(loaded->cell.collision, body[0], body[1], 40.0f))
				collisionPushSphere(loaded->cell.collision, body, 22.0f, true);
		float feetZ = body[2] - 70.0f, floorZ = -1e9f;
		for (LoadedCell* loaded : w.loaded)
		{
			if (!collisionReaches(loaded->cell.collision, body[0], body[1], kActorFootReach + 8.0f)) continue;
			float z;
			if (collisionFootFloor(loaded->cell.collision, body[0], body[1], kActorFootReach,
				feetZ + 40.0f, feetZ - 6000.0f, &z) && z > floorZ)
				floorZ = z;
		}
		if (floorZ > feetZ - 2.0f) feetZ = floorZ + 2.0f;
		if (swimmer && (afloat & 0x40) != 0 && floorZ > cell.waterZ - 24.0f)
			swimmer = false; // amphibious creature steps out onto the shore
		if (swimmer)
		{
			float highest = cell.waterZ - 24.0f;
			if (feetZ > highest) return false; // the water is too shallow to swim into
			feetZ = fminf(feetZ, highest);
		}
		if (flyer || swimmer)
		{
			body[2] = feetZ + 70.0f;
			float mx = body[0] - r.pos[0], my = body[1] - r.pos[1], mz = body[2] - 70.0f - r.pos[2];
			r.pos[0] = body[0];
			r.pos[1] = body[1];
			r.pos[2] = body[2] - 70.0f;
			r.fitBox();
			r.moved = true;
			w.syncActor(ri);
			return mx * mx + my * my + mz * mz > step * step * 0.1f;
		}
	}
	float body[3] = { r.pos[0] + dirX * step, r.pos[1] + dirY * step, r.pos[2] + 70.0f };
	// Outdoors the ground and walls past the cell's edge are the next cell's: every loaded cell whose collision
	// reaches the spot counts, as for the player and gravity (OpenMW moves actors in one physics world, whatever
	// cell they belong to). A follower stopped dead at the border before, with no floor ahead
	Cell* around[12] = { &cell };
	int aroundCount = 1;
	for (LoadedCell* l : w.loaded)
		if (&l->cell != &cell && aroundCount < 12 && collisionReaches(l->cell.collision, body[0], body[1], 40.0f))
			around[aroundCount++] = &l->cell;
	// Put the body above a short rising step before testing its side faces.
	// Otherwise the sphere hits a 50-80 unit riser head-on and slides along it
	// forever, even though the floor just beyond is within a normal step.
	// Wilderness has no authored stair points. A supported short rock rise
	// still needs the same lift before testing its side faces.
	if (!w.cells[w.placeOf(ri)].interior || (!r.path.empty() && w.pathPoints[r.path.front()].pos[2] > r.pos[2] + 24.0f))
	{
		float stepFloor = -1e9f;
		for (int k = 0; k < aroundCount; k++)
		{
			float z;
			if (collisionFootFloor(around[k]->collision, body[0], body[1], kActorFootReach,
				r.pos[2] + 80.0f, r.pos[2] - 48.0f, &z) && z > stepFloor)
				stepFloor = z;
		}
		if (stepFloor > r.pos[2] + 24.0f && stepFloor <= r.pos[2] + 80.0f)
			body[2] = stepFloor + 70.0f;
	}
	for (int k = 0; k < aroundCount; k++)
		collisionPushSphere(around[k]->collision, body, 22.0f, true);   // about a person's half width (Morrowind's boxes: 20..29)
	float fz = -1e9f;
	// people swim in deep water, the head out (creatures keep to their depth)
	float swimZ = cell.hasWater() && r.type == "NPC_" ? cell.waterZ - kNpcSwimDepth : -1e9f;
	// the floor under the feet, not under one point: the highest of the middle and four spots around it
	// (as the player's), so a crack or a hatch's corner under the middle isn't a drop
	bool found = false;
	for (int k = 0; k < aroundCount; k++)
	{
		float z;
		if (collisionFootFloor(around[k]->collision, body[0], body[1], kActorFootReach,
			fmaxf(r.pos[2], body[2] - 70.0f) + 40.0f, r.pos[2] - 300.0f, &z)
			&& z > fz)
		{
			fz = z;
			found = true;
		}
	}
	if (!found)
	{
		if (swimZ < -1e8f || r.pos[2] > swimZ + 1.0f)
			return false;
		fz = swimZ;
	}
	fz = fmaxf(fz, swimZ);
	// A step goes down stairs and slopes, not over an edge: dropping more than a stair's height in one
	// step (the prison ship's guard walked into the stairwell opening and ended up inside the stairs)
	// (a follower held up outdoors, going where the player went, steps down a ledge as the player did: OpenMW's
	// actors fall off one where they walk)
	// A small outdoor rock lip can be just higher than an indoor stair. Actors
	// must be able to step back down from that support, rather than remain
	// trapped in a wilderness cell without a path grid. Larger ledges retain
	// their refusal; a follower on the player's recorded trail keeps its limit.
	bool outdoors = !w.cells[w.placeOf(ri)].interior;
	float maxDrop = outdoors ? (r.trailUntil > w.time ? 250.0f : 80.0f) : 48.0f;
	if (fz < r.pos[2] - maxDrop && fz > swimZ + 0.5f)
	{
		return false;
	}
	// A drop of more than a stair that lands well under the heights the player walked at that spot is a dead-end ledge below
	// the way (OpenMW's navigation mesh would not route a follower into it), not a short cut: they keep to the way instead
	if (fz < r.pos[2] - 48.0f && fz > swimZ + 0.5f && r.trailUntil > w.time)
	{
		float th = trailHeightNear(body[0], body[1]);
		if (th > -1e8f && fz < th - 45.0f)
			return false;
	}
	// A sideways overlap correction can push the endpoint through a thin wall.
	// As for the player, the upper body must reach its resolved position without
	// crossing a surface. Start above the 80-unit step so normal stairs still fit.
	for (float height : { 102.0f, 118.0f })
	{
		float from[3] = { r.pos[0], r.pos[1], r.pos[2] + height };
		float to[3] = { body[0], body[1], fz + height }, t;
		for (int k = 0; k < aroundCount; k++)
			if (collisionRaycast(around[k]->collision, from, to, &t))
				return false;
	}
	if (Actor* a = w.actorOf(ri))
		a->swimming = fz <= swimZ + 0.5f;
	float moved[3] = { body[0] - r.pos[0], body[1] - r.pos[1], fz - r.pos[2] };
	r.pos[0] = body[0];
	r.pos[1] = body[1];
	r.pos[2] = fz;
	r.fitBox();
	r.moved = true;
	return moved[0] * moved[0] + moved[1] * moved[1] > step * step * 0.1f;
}

// Peaceful NPCs: face the player while talking to them; otherwise stroll to random spots within
// their wander distance of home, pausing between walks
// Talking to the player (or saying a line): stand, face them, no walk cycle (whatever the NPC was
// doing: wandering, a travel / follow / escort package). True when that's what they do this frame.
bool Session::npcTalkStand(int ri, float dt)
{
	Ref& r = w.refs[ri];
	if (!((dlg.open && dlg.ref == ri) || !sayDone(ri)))
		return false;
	float want = atan2f(w.player.feet[0] - r.pos[0], w.player.feet[1] - r.pos[1]);
	float diff = angleDiff(want, r.rot[2]);
	r.rot[2] += fmaxf(-kTurnSpeed * 0.5f * dt, fminf(kTurnSpeed * 0.5f * dt, diff));
	r.moved = true;
	Actor* a = w.actorOf(ri);
	if (a && (r.wandering || a->mode == ANIM_LOOP))
	{
		logf("ai: %s stops to talk", r.id.c_str());
		actorPlay(*w.actorsOf(ri), *a, "Idle", ANIM_IDLE);
	}
	r.wandering = false;
	r.wanderTimer = fmaxf(r.wanderTimer, 4.0f);
	w.syncActor(ri);
	return true;
}

void Session::npcWander(int ri, float dt)
{
	Ref& r = w.refs[ri];
	const ActorDef& def = w.game.actors[r.actor];
	Actor* a = w.actorOf(ri);
	ActorSet* set = w.actorsOf(ri);
	Cell* cell = w.cellOf(ri);
	if (!cell)
		return;
	(void)a;
	(void)set;
	int range = r.aiPackage == AIPKG_WANDER && r.aiRange >= 0 ? r.aiRange : def.wander;
	// a walk / run cycle left over from a fight, a flight or a finished package (combat ends when the
	// player goes away, StopCombat, ...): standing, not going anywhere
	if (!r.wandering && a && a->mode == ANIM_LOOP)
		actorPlay(*set, *a, "Idle", ANIM_IDLE);
	if (range <= 0)
		return;
	if (!r.wandering)
	{
		r.wanderTimer -= dt;
		if (r.wanderTimer > 0.0f)
			return;
		// Somewhere to stroll to: a path grid point (Morrowind's walkable spots) within their wander
		// distance of home that they can walk to, straight or along the grid (not one across a wall
		// they would only walk into); else a spot in the open at least a few steps away
		std::vector<int> spots;
		for (size_t i = 0; i < w.pathPoints.size(); i++)
		{
			const PathPoint& pp = w.pathPoints[i];
			if (pp.cell < 0 || !w.cells[pp.cell].live)
				continue;
			float hx = pp.pos[0] - r.home[0], hy = pp.pos[1] - r.home[1];
			float px = pp.pos[0] - r.pos[0], py = pp.pos[1] - r.pos[1];
			if (hx * hx + hy * hy <= (float)range * range && px * px + py * py > 150.0f * 150.0f
				&& fabsf(pp.pos[2] - r.pos[2]) < 200.0f)
				spots.push_back(i);
		}
		r.path.clear();
		bool picked = false, anySpot = !spots.empty();
		for (int tries = 0; tries < 4 && !spots.empty() && !picked; tries++)
		{
			int k = rand() % spots.size();
			const PathPoint& pp = w.pathPoints[spots[k]];
			spots.erase(spots.begin() + k);
			float from[3] = { r.pos[0], r.pos[1], r.pos[2] + 50.0f }, to[3] = { pp.pos[0], pp.pos[1], pp.pos[2] + 50.0f };
			if (!w.lineOfSight(from, to) && !w.findPath(r.pos, pp.pos, r.path))
				continue;
			r.wanderTo[0] = pp.pos[0];
			r.wanderTo[1] = pp.pos[1];
			picked = true;
		}
		if (!picked && !anySpot)
		{
			float ang = frand() * 6.2831853f, d = fmaxf(150.0f, frand() * range);
			r.wanderTo[0] = r.home[0] + sinf(ang) * d;
			r.wanderTo[1] = r.home[1] + cosf(ang) * d;
			picked = true;
		}
		if (!picked)
		{
			// nowhere reachable just now: look again in a while
			r.wanderTimer = 5.0f + frand() * 8.0f;
			return;
		}
		r.wandering = true;
		// give up on a walk after a while: the way's length at walking pace, and some
		float way = 0.0f, at[2] = { r.pos[0], r.pos[1] };
		for (int pi : r.path)
		{
			way += hypotf(w.pathPoints[pi].pos[0] - at[0], w.pathPoints[pi].pos[1] - at[1]);
			at[0] = w.pathPoints[pi].pos[0];
			at[1] = w.pathPoints[pi].pos[1];
		}
		way += hypotf(r.wanderTo[0] - at[0], r.wanderTo[1] - at[1]);
		r.wanderTimer = 8.0f + way / 70.0f;
		r.wanderCheck = 1.0f;
		r.wanderFrom[0] = r.pos[0];
		r.wanderFrom[1] = r.pos[1];
		if (a)
			actorPlay(*set, *a, "Idle", ANIM_IDLE);    // turn first, then walk
	}
	// The next grid point on the way (passed ones dropped), else the spot itself
	float goal[2] = { r.wanderTo[0], r.wanderTo[1] };
	while (!r.path.empty())
	{
		const PathPoint& p = w.pathPoints[r.path.front()];
		float px = p.pos[0] - r.pos[0], py = p.pos[1] - r.pos[1];
		if (px * px + py * py > 50.0f * 50.0f)
		{
			goal[0] = p.pos[0];
			goal[1] = p.pos[1];
			break;
		}
		r.path.erase(r.path.begin());
	}
	float dx = goal[0] - r.pos[0], dy = goal[1] - r.pos[1];
	float dist = sqrtf(dx * dx + dy * dy);
	r.wanderTimer -= dt;
	bool arrived = (r.path.empty() && dist < 60.0f) || r.wanderTimer <= 0.0f;
	if (!arrived)
	{
		float want = atan2f(dx, dy);
		float diff = angleDiff(want, r.rot[2]);
		r.rot[2] += fmaxf(-kTurnSpeed * 0.5f * dt, fminf(kTurnSpeed * 0.5f * dt, diff));
		// Turn in place until facing the spot, then walk (fWalkSpeed-ish pace), still turning a
		// little on the way. Walking while turning hard is what made them circle spots beside them.
		if (fabsf(diff) < 0.35f)
		{
			bool moved = npcStep(ri, *cell, dx / dist, dy / dist, fminf(110.0f * dt, dist), r.pos[2]);
			// Keep retrying the path, but animate a stride only when collision
			// actually lets it advance. A blocked wander may follow a blocked duel.
			if (moved && a && a->mode != ANIM_LOOP)
				actorPlay(*set, *a, "WalkForward", ANIM_LOOP);
			else if (!moved && a && a->mode == ANIM_LOOP)
				actorPlay(*set, *a, "Idle", ANIM_IDLE);
			if (!moved && r.path.empty())
				arrived = true;
			// Stuck against something: covered under a third of a second's walk in a second
			r.wanderCheck -= dt;
			if (r.wanderCheck <= 0.0f)
			{
				float mx = r.pos[0] - r.wanderFrom[0], my = r.pos[1] - r.wanderFrom[1];
				if (mx * mx + my * my < 40.0f * 40.0f)
					arrived = true;
				r.wanderCheck = 1.0f;
				r.wanderFrom[0] = r.pos[0];
				r.wanderFrom[1] = r.pos[1];
			}
		}
		else if (a && a->mode == ANIM_LOOP)
			actorPlay(*set, *a, "Idle", ANIM_IDLE);
		r.moved = true;
	}
	if (arrived)
	{
		r.wandering = false;
		r.path.clear();
		r.wanderTimer = 5.0f + frand() * 12.0f;
		if (a)
			actorPlay(*set, *a, "Idle", ANIM_IDLE);
	}
	w.syncActor(ri);
}

// ---- Voices: what people say on their own (the voice topics' lines that fit them)

bool Session::npcSayTopic(int ri, const char* voiceTopic)
{
	const Ref& r = w.refs[ri];
	if (r.dead || r.type != "NPC_" || !sayDone(ri) || w.distanceToPlayer(ri) > 2000.0f)
		return false;
	const Topic* t = w.game.topic(voiceTopic);
	if (!t)
		return false;
	const Info* info = dialogueVoiced(w, *t, ri);
	if (!info || info->sound.empty())
		return false;
	say(ri, info->sound, info->text);
	return true;
}

// ---- Gravity for people and creatures

static const float kActorGravity = 627.0f;      // as the player's (player.cpp)

// Outdoors: the cell under the feet, or a neighbouring cell within support reach,
// exists but is not loaded. An actor can walk across its owning cell's boundary.
static bool actorFloorMaybeUnloaded(World& w, const Ref& r)
{
	if (w.current < 0 || w.cells[w.current].interior)
		return false;
	const float kReach = 2048.0f;
	int gx = (int)floorf(r.pos[0] / 8192.0f), gy = (int)floorf(r.pos[1] / 8192.0f);
	int under = w.gridCell(gx, gy);
	if (under >= 0 && !w.cells[under].live)
		return true;
	float fx = r.pos[0] - gx * 8192.0f, fy = r.pos[1] - gy * 8192.0f;      // 0..8192 inside their cell
	for (int dx = -1; dx <= 1; dx++)
		for (int dy = -1; dy <= 1; dy++)
		{
			if (!dx && !dy)
				continue;
			if ((dx < 0 && fx > kReach) || (dx > 0 && fx < 8192.0f - kReach) || (dy < 0 && fy > kReach)
				|| (dy > 0 && fy < 8192.0f - kReach))
				continue;
			int g = w.gridCell(gx + dx, gy + dy);
			if (g >= 0 && !w.cells[g].live)
				return true;
		}
	return false;
}

void Session::actorGravity(float dt)
{
	for (int i : w.loadedActors)
	{
		Ref& r = w.refs[i];
		if ((r.type != "NPC_" && r.type != "CREA") || !r.visible() || r.actor < 0)
			continue;
		// Creatures fall like anyone, but not the ones that fly, nor the ones that swim while they're in water
		// (as in OpenMW, where every actor falls unless it flies or is held up by water)
		bool creature = r.type == "CREA";
		u8 afloat = w.game.actors[r.actor].afloat;
		bool flyer = creature && !r.dead && (afloat & 0x20);
		if (creature && !r.dead && (afloat & 0x10) && w.underWater(r.pos[2]))
			continue;
		// The floor under them: every quarter second while standing, every frame while falling. Under the
		// feet, as a step measures it (npcStep): the middle alone dropped a walker on a slope by up to 15 units
		// every quarter second, and the next step lifted them back
		if (!r.falling)
		{
			r.floorCheck -= dt;
			if (r.floorCheck > 0.0f)
				continue;
			r.floorCheck = 0.25f + (i % 8) * 0.01f;
		}
		r.waitingForFloor = false;
		float best = -1e9f;
		for (LoadedCell* l : w.loaded)
		{
			float z;
			if (collisionFootFloor(l->cell.collision, r.pos[0], r.pos[1], kActorFootReach, r.pos[2] + 40.0f, r.pos[2] - 6000.0f,
					&z) && z > best)
				best = z;
		}
		if (flyer)
		{
			// A resting flyer still needs the same small floor-overlap correction
			// as npcStep when streamed terrain arrives. Keep its flight altitude
			// otherwise; this is collision recovery, not downward gravity.
			float rise = best - r.pos[2];
			if (rise > 0.5f && rise <= 40.0f)
			{
				r.pos[2] = best + 2.0f;
				r.fitBox();
				r.moved = true;
				w.syncActor(i);
			}
			continue;
		}
		// deep water holds people up (swimming); creatures that walk wade through it
		float swimZ = -1e9f;
		for (LoadedCell* l : w.loaded)
			if (l->cell.hasWater() && !creature)
				swimZ = fmaxf(swimZ, l->cell.waterZ - kNpcSwimDepth);
		bool swim = swimZ > -1e8f && swimZ > best;
		if (swim)
			best = swimZ;
		if (Actor* a = w.actorOf(i))
			a->swimming = swim && !r.dead && r.pos[2] <= swimZ + 40.0f;
		if (best < -1e8f)
		{
			r.falling = false;          // nothing at all below: the land isn't there, leave them be
			continue;
		}
		if (!r.falling)
		{
			if (best > r.pos[2] - 40.0f)
			{
				// Settle onto support or resolve a small overlap when streamed geometry returns.
				// The existing floor probe bounds an upward correction to 40 units.
				float dz = best - r.pos[2];
				if ((dz < -0.5f || (dz > 0.5f && dz <= 40.0f)) && !r.dead)
				{
					r.pos[2] = best;
					r.fitBox();
					r.moved = true;
					w.syncActor(i);
				}
				continue;
			}
			// The floor they stand on may be in a cell not loaded (yet, or any more) next to theirs: the Gnisis
			// strider platform's collision comes from the cell north of the caravaner's. OpenMW keeps an actor
			// still while the cell under it isn't loaded; so here when the drop is over 400 and one of the 8
			// neighbours within reach of the actor is missing
			if (r.pos[2] - best > 400.0f && actorFloorMaybeUnloaded(w, r))
			{
				r.waitingForFloor = true;
				continue;
			}
			r.falling = true;
			r.fallVz = 0.0f;
			r.fallTop = r.pos[2];
			if (r.pos[2] - best > 200.0f)
				logf("world: %s falls from %.0f (floor %.0f)", r.id.c_str(), r.pos[2], best);
		}
		r.fallVz = fmaxf(r.fallVz - kActorGravity * dt, -3000.0f);
		float z = r.pos[2] + r.fallVz * dt;
		bool landed = z <= best;
		if (landed)
			z = best;
		r.pos[2] = z;
		r.fitBox();
		r.moved = true;
		w.syncActor(i);
		if (!landed)
			continue;
		r.falling = false;
		// The player's fall damage, with their own Acrobatics
		float h = r.fallTop - z;
		if (r.dead || swim)
			continue;                   // water breaks a fall
		float acro = w.actorStat((int)i, 20, true);
		float x = fallDamage(h, acro, 0.0f);
		if (x > 0.0f)
		{
			float ft = fatigueTermOf(r.fatigue, r.fatigueMax);
			logf("world: %s lands after %.0f units, %.1f damage", r.id.c_str(), h, x * (1.0f - 0.25f * ft));
			r.health -= x * (1.0f - 0.25f * ft);
			if (r.health <= 0.0f)
				killNpc(i, false);
			else if (x > acro * ft)
				knockDown(i, false);
		}
	}
}

// ---- Summoned allies

// The nearest actor fighting the player: walk up and strike it (creature attack damage) every second
// or so; with nobody to fight, follow the player
void Session::allyFight(int ri, float dt)
{
	Ref& r = w.refs[ri];
	int foe = -1;
	float best = 1500.0f;
	w.forLoadedActors([&](int i) {
		const Ref& o = w.refs[i];
		if (i == ri || o.dead || o.ally || o.ai != AI_COMBAT)
			return;
		float dx = o.pos[0] - r.pos[0], dy = o.pos[1] - r.pos[1], d = sqrtf(dx * dx + dy * dy);
		if (d < best)
		{
			best = d;
			foe = i;
		}
	});
	if (foe < 0)
	{
		npcPackage(ri, dt);
		return;
	}
	Actor* a = w.actorOf(ri);
	ActorSet* set = w.actorsOf(ri);
	const Ref& f = w.refs[foe];
	if (best > 120.0f)
	{
		npcMoveTo(ri, f.pos, actorRunSpeed(ri), dt, true);
		r.moved = true;
		if (a && a->mode != ANIM_LOOP)
			actorPlay(*set, *a, "RunForward", ANIM_LOOP);
	}
	else
	{
		float diff = angleDiff(atan2f(f.pos[0] - r.pos[0], f.pos[1] - r.pos[1]), r.rot[2]);
		r.rot[2] += fmaxf(-kTurnSpeed * dt, fminf(kTurnSpeed * dt, diff));
		r.attackTimer -= dt;
		if (r.attackTimer <= 0.0f)
		{
			r.attackTimer = 1.2f;
			const ActorDef& def = w.game.actors[r.actor];
			float dmg = 5.0f;
			if (!def.attack.empty())
				dmg = def.attack[0].first + frand() * (def.attack[0].second - def.attack[0].first);
			if (a)
				actorPlay(*set, *a, creatureAttackGroup(*set, *a, nullptr), ANIM_ONCE);
			damageNpc(foe, dmg, false);
		}
	}
	w.syncActor(ri);
}

// StartCombat on another actor (not the player): OpenMW gives it a combat package with that actor as the target. It
// walks up to its foe and swings (hit chance, damage and armor as for a blow on the player, no block or crit), the
// foe takes up the fight against it, and a death ends it. The player's own fights come first (AI_COMBAT: npcCombat)
void Session::npcDuel(int ri, float dt)
{
	Ref& r = w.refs[ri];
	const int fi = r.duelFoe;
	if (fi < 0 || fi >= (int)w.refs.size() || w.refs[fi].dead || w.refs[fi].actor < 0 || !w.sameSpace(fi, ri))
	{
		r.duelFoe = -1;
		r.hitAt = -1.0f;
		r.chaseStill = r.chaseWindow = 0.0f;
		if (Actor* a = w.actorOf(ri))
		{
			a->showWeapon = false;
			if (a->mode == ANIM_LOOP) actorPlay(*w.actorsOf(ri), *a, "Idle", ANIM_IDLE);
		}
		return;
	}
	Ref& f = w.refs[fi];
	const ActorDef& def = w.game.actors[w.actorFormIndex(r)];
	const ActorDef& fdef = w.game.actors[w.actorFormIndex(f)];
	const Object* wpn = heldWeapon(w, r);
	if (wpn && (wpn->type != "WEAP" || isRanged(wpn)))
		wpn = nullptr;
	Actor* a = w.actorOf(ri);
	ActorSet* set = w.actorsOf(ri);
	if (f.duelFoe < 0 && f.ai != AI_COMBAT)
		f.duelFoe = ri;                                  // whoever is struck back at takes up the fight
	float dx = f.pos[0] - r.pos[0], dy = f.pos[1] - r.pos[1], dist = sqrtf(dx * dx + dy * dy);
	float diff = angleDiff(atan2f(dx, dy), r.rot[2]);
	r.rot[2] += fmaxf(-kTurnSpeed * dt, fminf(kTurnSpeed * dt, diff));
	r.moved = true;
	if (a)
		a->showWeapon = wpn != nullptr;
	float reach = def.creature ? kCombatDistance * 0.9f : weaponReach(wpn);
	bool attacking = r.hitAt >= 0.0f;
	float eye[3] = {r.pos[0], r.pos[1], r.pos[2] + 100.0f};
	float foeEye[3] = {f.pos[0], f.pos[1], f.pos[2] + 100.0f};
	bool sameLevel = fabsf(f.pos[2] - r.pos[2]) < 180.0f;
	bool seeFoe = w.lineOfSight(eye, foeEye);
	if (!attacking && (dist > reach * 0.9f || !sameLevel || !seeFoe))
	{
		npcMoveTo(ri, f.pos, actorRunSpeed(ri), dt, false);
		// Actor-versus-actor fights need the same progress check as chasing
		// the player. A foe across the plaza crater can be visible but have no
		// reachable route. Keep trying the route while standing, then resume
		// the run animation when actual movement returns.
		r.chaseWindow += dt;
		if (r.chaseWindow >= 1.0f)
		{
			float mx = r.pos[0] - r.chaseAnchor[0], my = r.pos[1] - r.chaseAnchor[1];
			r.chaseStill = mx * mx + my * my < 40.0f * 40.0f ? r.chaseStill + r.chaseWindow : 0.0f;
			r.chaseAnchor[0] = r.pos[0]; r.chaseAnchor[1] = r.pos[1]; r.chaseWindow = 0.0f;
		}
		if (r.chaseStill >= 2.0f)
		{
			if (a && a->mode == ANIM_LOOP) actorPlay(*set, *a, "Idle", ANIM_IDLE);
		}
		else if (a && !actorPlay(*set, *a, "RunForward", ANIM_LOOP))
			actorPlay(*set, *a, "WalkForward", ANIM_LOOP);
	}
	else
	{
		r.chaseStill = r.chaseWindow = 0.0f;
		r.chaseAnchor[0] = r.pos[0]; r.chaseAnchor[1] = r.pos[1];
		if (a && a->mode == ANIM_LOOP)
			actorPlay(*set, *a, "Idle", ANIM_IDLE);
		r.attackTimer -= dt;
		if (!attacking && r.attackTimer <= 0.0f && fabsf(diff) < 0.6f)
		{
			float windup = 0.35f, length = 1.0f;
			if (a && actorPlay(*set, *a, def.creature ? creatureAttackGroup(*set, *a, wpn) : attackGroup(wpn), ANIM_ONCE))
			{
				const AnimGroup& g = actorSkeleton(*set, a->skeleton).groups[a->group];
				windup = g.loopStart - g.start;
				length = g.stop - g.start;
			}
			r.hitAt = w.time + windup;
			r.attackTimer = length + 0.4f + frand() * 0.8f / fmaxf(0.5f, wpn ? wpn->speed : 1.0f);
		}
	}
	if (r.hitAt >= 0.0f && w.time >= r.hitAt)
	{
		r.hitAt = -1.0f;
		if (dist <= reach + 40.0f && sameLevel && seeFoe && fabsf(angleDiff(atan2f(dx, dy), r.rot[2])) < 1.0f)
		{
			float charge = frand();
			r.fatigue -= w.game.gmstf("ffatigueattackbase", 2.0f) + (wpn ? wpn->weight : 0.0f) * charge * w.game.gmstf("fweaponfatiguemult", 0.25f);
			float chance = roundf(attackTermOf(w.actorStat(ri, weaponSkill(wpn), true), w.actorStat(ri, ATTR_AGILITY), w.actorStat(ri, ATTR_LUCK),
				r.fatigue, r.fatigueMax, w.actorEffect(ri, 117), w.actorEffect(ri, 47))
				- npcDefense(fi, f.knockTimer > 0.0f || w.actorEffect(fi, 45) > 0.0f));
			BlowRoll roll = rollBlow(chance, false, false);
			if (a)
				attackFollowThrough(*set, *a, roll.lands ? charge : 0.0f);
			if (!roll.lands)
				playSound(ri, charge > 0.6f ? "SwishL" : "SwishM");
			else
			{
				blowSound(fi, roll);
				bool fatigueOnly = false;
				float dmg;
				if (def.creature && (wpn || !def.attack.empty()))
					dmg = creatureDamage(def, wpn, charge) * roll.damage;
				else if (wpn)
					dmg = weaponDamage(wpn, npcAttackKind(wpn), charge, w.actorStat(ri, ATTR_STRENGTH)) * roll.damage;
				else    // fists tire (health only on someone down)
				{
					float lo = w.game.gmstf("fminhandtohandmult", 0.1f), hi = w.game.gmstf("fmaxhandtohandmult", 0.5f);
					dmg = w.actorStat(ri, SKILL_HAND_TO_HAND, true) * (lo + (hi - lo) * charge);
					if (f.knockTimer > 0.0f)
						dmg *= w.game.gmstf("fhandtohandhealthper", 0.1f);
					else
						fatigueOnly = true;
				}
				if (!fatigueOnly)
				{
					if (f.knockTimer > 0.0f && w.actorEffect(fi, 45) <= 0.0f)
						dmg *= w.game.gmstf("fcombatkodamagemult", 1.5f);
					dmg = fmaxf(1.0f, applyArmor(dmg, fdef.armor + w.actorEffect(fi, 3)));
				}
				logf("combat: %s hits %s for %.1f%s", r.id.c_str(), f.id.c_str(), dmg, fatigueOnly ? " fatigue" : "");
				if (!fatigueOnly && f.health - dmg <= 0.0f)
				{
					f.health = 0.0f;
					killNpc(fi, false);              // (a duel's death is nobody's murder)
				}
				else
					damageNpc(fi, dmg, fatigueOnly);
			}
		}
		else if (a)
			attackFollowThrough(*set, *a, frand());
		if (f.dead)
		{
			r.duelFoe = -1;
			if (a)
				a->showWeapon = false;
		}
	}
	w.syncActor(ri);
}

// ---- AI packages

// A package that ran its hours or got where it was going is over: GetAIPackageDone reports 1, and OpenMW drops it, so
// the actor stands with no package (GetCurrentAIPackage -1) unless the script asked for it to repeat. The package
// still counts as the current one until the next tick (aiSettle), so a script polling both sees the pair once
static void aiFinish(World& w, Ref& r)
{
	r.aiDone = true;
	if (r.aiRepeat)
		r.aiStart = w.gameHour;
}

// The tick after a package finished: it is gone, nothing runs in its place
static void aiSettle(Ref& r)
{
	if (!r.aiDone || r.aiRepeat || r.aiPackage <= AIPKG_NONE || r.aiPackage == AIPKG_IDLE)
		return;
	r.aiPackage = AIPKG_IDLE;
	r.aiTarget.clear();
	r.aiCell.clear();
	r.aiDest[0] = r.aiDest[1] = r.aiDest[2] = 0.0f;
	r.aiDuration = 0.0f;
	r.path.clear();
	r.wandering = false;
}

// The player's recent footsteps: a point every 120 units walked, numbered as they come. A follower that is held up
// (the player out of sight behind a rock, or a ledge in the straight way) goes along them, the way the player went
// (OpenMW steers with a navigation mesh; the wilds have none here)
// Keep a walked route across the resident exterior neighbourhood. The former
// 48 steps expired around 5,760 units: a slower follower could lose the safe
// way round a hill while still active within the 6,000-unit actor range.
static const int kTrailMax = 256;
static float sTrail[kTrailMax][3];
static unsigned sTrailNum[kTrailMax];
static int sTrailCount = 0, sTrailHead = 0;      // points kept, and the slot of the next one
static unsigned sTrailNext = 1;
static float sTrailStamp = -1.0f;

static int trailSlot(int back)                   // 0: the newest
{
	return (sTrailHead - 1 - back + 2 * kTrailMax) % kTrailMax;
}

static void trailRecord(const World& w)
{
	if (w.time == sTrailStamp)
		return;
	sTrailStamp = w.time;
	const float* p = w.player.feet;
	if (sTrailCount > 0)
	{
		const float* last = sTrail[trailSlot(0)];
		float dx = p[0] - last[0], dy = p[1] - last[1], d2 = dx * dx + dy * dy;
		if (d2 < 120.0f * 120.0f)
			return;
		if (d2 > 700.0f * 700.0f)      // a jump (door, teleport): not a way anyone can follow
			sTrailCount = 0;
	}
	memcpy(sTrail[sTrailHead], p, sizeof(float) * 3);
	sTrailNum[sTrailHead] = sTrailNext++;
	sTrailHead = (sTrailHead + 1) % kTrailMax;
	sTrailCount = std::min(sTrailCount + 1, kTrailMax);
}

// The footstep with this number (null when it is gone, or not made yet)
static const float* trailFind(unsigned num)
{
	if (sTrailCount == 0 || num >= sTrailNext || num + sTrailCount < sTrailNext)
		return nullptr;
	int slot = trailSlot((int)(sTrailNext - 1 - num));
	return sTrailNum[slot] == num ? sTrail[slot] : nullptr;
}

// The height of the player's way at (x, y): the nearest point of the line through the recent footsteps, within 150 units across
// (-1e9 when it is further, or there are no footsteps)
static float trailHeightNear(float x, float y)
{
	float bestD = 150.0f * 150.0f, bestZ = -1e9f;
	for (int k = 0; k + 1 < sTrailCount; k++)
	{
		const float* a = sTrail[trailSlot(k)];
		const float* b = sTrail[trailSlot(k + 1)];
		float ex = b[0] - a[0], ey = b[1] - a[1], len2 = ex * ex + ey * ey;
		float t = len2 > 1.0f ? ((x - a[0]) * ex + (y - a[1]) * ey) / len2 : 0.0f;
		t = fmaxf(0.0f, fminf(1.0f, t));
		float dx = a[0] + ex * t - x, dy = a[1] + ey * t - y, d2 = dx * dx + dy * dy;
		if (d2 < bestD)
		{
			bestD = d2;
			bestZ = a[2] + (b[2] - a[2]) * t;
		}
	}
	return bestZ;
}

// The follower's goal toward `who` (the player). Held up (out of sight, or no headway for a second), it walks the
// player's footsteps from the one nearest it, skipping on to the farthest of the next two it can see once past one; else straight
static const float* followGoal(World& w, Ref& r, const float* who, float dt)
{
	r.trailTimer -= dt;
	bool on = r.trailUntil > w.time;
	if (r.trailTimer > 0.0f)
		return on ? r.trailGoal : who;
	r.trailTimer = 0.3f;
	float a[3] = { r.pos[0], r.pos[1], r.pos[2] + 50.0f }, b[3] = { who[0], who[1], who[2] + 50.0f };
	if (!on)
	{
		// Held up: no headway for a second, even with a path grid route, or
		// the player out of sight for as long with no path grid route.
		bool seen = w.lineOfSight(a, b);
		r.trailBlind = seen ? 0.0f : r.trailBlind + 0.3f;
		if (r.chaseStill < 1.0f && (!r.path.empty() || r.trailBlind < 1.0f))
			return who;
		r.trailBlind = 0.0f;
		r.trailUntil = w.time + 10.0f;
		r.trailSeq = 0;
		on = true;
	}
	// the next footstep to walk to: the one after the nearest, or after the last reached
	unsigned want = 0;
	if (r.trailSeq == 0)
	{
		float best = 600.0f * 600.0f;
		for (int k = 0; k < sTrailCount; k++)
		{
			const float* p = sTrail[trailSlot(k)];
			float dx = p[0] - r.pos[0], dy = p[1] - r.pos[1], d2 = dx * dx + dy * dy;
			// nearest counting height twice over: a footstep on the slope the follower stands above is the one to
			// walk to, not one beyond the ledge below that happens to be nearer on the map
			float dz = (p[2] - r.pos[2]) * 2.0f, d3 = d2 + dz * dz;
			if (d3 < best)
			{
				best = d3;
				want = sTrailNum[trailSlot(k)] + (d2 > 70.0f * 70.0f ? 0 : 1);
			}
		}
	}
	else
	{
		const float* cur = trailFind(r.trailSeq);
		float dx = cur ? cur[0] - r.pos[0] : 0.0f, dy = cur ? cur[1] - r.pos[1] : 0.0f;
		float reach = r.chaseStill >= 1.0f ? 200.0f : 70.0f;       // held up near it counts as there
		want = cur && dx * dx + dy * dy > reach * reach ? r.trailSeq : r.trailSeq + 1;
	}
	const float* p = trailFind(want);
	if (!p)
	{
		r.trailUntil = 0.0f;         // the footsteps run out: on to the player
		r.trailSeq = 0;
		return who;
	}
	bool reached = r.trailSeq != 0 && want != r.trailSeq;      // the last one is behind it: look ahead
	r.trailSeq = want;
	for (unsigned n = want + 1; n <= want + 2 && reached; n++)
	{
		const float* q = trailFind(n);
		float c[3] = { q ? q[0] : 0.0f, q ? q[1] : 0.0f, q ? q[2] + 50.0f : 0.0f };
		if (q && w.lineOfSight(a, c) && fabsf(q[2] - r.pos[2]) < 60.0f)
		{
			p = q;
			r.trailSeq = n;
		}
	}
	memcpy(r.trailGoal, p, sizeof(r.trailGoal));
	return r.trailGoal;
}

// Travel to a spot, follow someone, escort the player to a spot (waiting when they fall behind), or
// walk up to something and use it. Duration counts game hours; then GetAIPackageDone reports 1.
void Session::npcPackage(int ri, float dt)
{
	Ref& r = w.refs[ri];
	Actor* a = w.actorOf(ri);
	ActorSet* set = w.actorsOf(ri);
	aiSettle(r);
	trailRecord(w);
	if (r.aiDuration > 0.0f && r.aiActive && w.gameHour - r.aiStart >= r.aiDuration)
		aiFinish(w, r);
	// Where they're headed: the destination, or whoever they follow / escort / activate
	const float* who = nullptr;
	if (r.aiTarget == "player")
		who = w.player.feet;
	else if (!r.aiTarget.empty())
	{
		int t = w.findRef(r.aiTarget);
		if (t >= 0 && w.active(t))
			who = w.refs[t].pos;
	}
	bool anyDest = r.aiDest[0] != 0.0f || r.aiDest[1] != 0.0f || r.aiDest[2] != 0.0f;
	bool hasDest = anyDest;
	// The destination is in another cell: until there, they keep with whoever they follow / escort
	// (going through doors with the player)
	bool elsewhere = !r.aiCell.empty() && lower(w.cells[w.placeOf(ri)].name) != r.aiCell;
	if (elsewhere)
		hasDest = false;
	auto near = [&](const float* p, float d) {
		float dx = p[0] - r.pos[0], dy = p[1] - r.pos[1];
		return dx * dx + dy * dy < d * d;
	};
	const float* goal = nullptr;
	float speed = actorWalkSpeed(ri);   // walking pace (OpenMW: by their Speed)
	bool running = false;               // only a follower far behind runs (OpenMW's AiFollow; the rest walk)
	switch (r.aiPackage)
	{
	case AIPKG_TRAVEL:
	{
		// (OpenMW leaves a destination more than 7168 units away alone: no walking, never done)
		float gap[3] = { r.aiDest[0] - r.pos[0], r.aiDest[1] - r.pos[1], r.aiDest[2] - r.pos[2] };
		if (gap[0] * gap[0] + gap[1] * gap[1] + gap[2] * gap[2] > 7168.0f * 7168.0f)
			break;
		// A large actor can stop against terrain or a cell seam a step short of the exact point.
		if (near(r.aiDest, 96.0f))
			aiFinish(w, r);
		else
			goal = r.aiDest;
		break;
	}
	case AIPKG_FOLLOW:
	{
		// A scripted follower starts once it sees who it follows within follow distance + 384 (looked for twice a second)
		if (!r.aiActive)
		{
			if (who && near(who, 640.0f) && (int)(w.time * 2.0f) != (int)((w.time - dt) * 2.0f))
			{
				float eyeA[3] = { r.pos[0], r.pos[1], r.pos[2] + 100.0f }, eyeB[3] = { who[0], who[1], who[2] + 100.0f };
				if (w.lineOfSight(eyeA, eyeB))
				{
					r.aiActive = true;
					r.aiStart = w.gameHour;
				}
			}
			break;
		}
		// Arrived: in an interior, the cell it was told; outdoors, none (OpenMW)
		const LevelCell& here = w.cells[w.placeOf(ri)];
		if (anyDest && near(r.aiDest, 256.0f) && (here.interior ? lower(here.name) == r.aiCell : r.aiCell.empty()))
		{
			aiFinish(w, r);
			if (!r.aiRepeat)
				break;
		}
		// A follower directly below an upper landing is still separated from its leader.
		// Horizontal closeness alone made it stop on the lower stair despite a usable grid route.
		if (who && (!near(who, 256.0f) || fabsf(who[2] - r.pos[2]) > 96.0f))
		{
			goal = r.aiTarget == "player" ? followGoal(w, r, who, dt) : who;
			// running to catch up: from 450 units away, until within 325 (a dead zone, as in OpenMW, so they don't flip)
			bool wasRunning = a && a->mode == ANIM_LOOP && a->group == actorFindGroup(actorSkeleton(*set, a->skeleton), "RunForward");
			if (!near(who, wasRunning ? 325.0f : 450.0f))
			{
				speed = actorRunSpeed(ri);
				running = true;
			}
		}
		break;
	}
	case AIPKG_ESCORT:
		if (hasDest && near(r.aiDest, 128.0f))
			aiFinish(w, r);
		// Lead the way, but wait when the escorted one falls behind (OpenMW: stop past half extent + 450, go on again
		// within half extent + 250)
		else if (hasDest && (!who || near(who, r.escortWaiting ? 300.0f : 500.0f)))
		{
			r.escortWaiting = false;
			goal = r.aiDest;
		}
		else if (hasDest && who && !elsewhere)
			r.escortWaiting = true;
		else if (elsewhere && who && !near(who, 180.0f))
			goal = r.aiTarget == "player" ? followGoal(w, r, who, dt) : who;
		break;
	case AIPKG_ACTIVATE:
	{
		// Goes up to it and uses it again and again, never done by that (OpenMW): only when it's gone or disabled
		int t = w.findRef(r.aiTarget);
		if (t < 0 || !w.refs[t].visible())
		{
			aiFinish(w, r);
			break;
		}
		if (who)
		{
			float dz = who[2] - r.pos[2], dx = who[0] - r.pos[0], dy = who[1] - r.pos[1];
			float reach = w.game.gmstf("imaxactivatedist", 192.0f);
			if (dx * dx + dy * dy + dz * dz <= reach * reach)
			{
				if (w.refs[t].script >= 0)
					w.scripts[w.refs[t].script].activated = true;
			}
			else
				goal = who;
		}
		break;
	}
	}
	if (goal)
	{
		npcMoveTo(ri, goal, speed, dt, true);
		r.moved = true;
		// no headway for 2 s (a travel point beyond a wall): stand rather than walk in place; walk again
		// once it gets somewhere
		r.chaseWindow += dt;
		if (r.chaseWindow >= 1.0f)
		{
			float mx = r.pos[0] - r.chaseAnchor[0], my = r.pos[1] - r.chaseAnchor[1];
			r.chaseStill = mx * mx + my * my < 40.0f * 40.0f ? r.chaseStill + r.chaseWindow : 0.0f;
			r.chaseAnchor[0] = r.pos[0];
			r.chaseAnchor[1] = r.pos[1];
			r.chaseWindow = 0.0f;
		}
		if (r.chaseStill >= 2.0f)
		{
			if (a && a->mode == ANIM_LOOP)
				actorPlay(*set, *a, "Idle", ANIM_IDLE);
		}
		else if (a)
			actorPlay(*set, *a, running ? "RunForward" : "WalkForward", ANIM_LOOP);
	}
	else
	{
		if (a && a->mode == ANIM_LOOP)
			actorPlay(*set, *a, "Idle", ANIM_IDLE);
		// Following / escorting: face whoever it is while standing
		if (who && (r.aiPackage == AIPKG_FOLLOW || r.aiPackage == AIPKG_ESCORT) && r.aiActive)
		{
			float diff = angleDiff(atan2f(who[0] - r.pos[0], who[1] - r.pos[1]), r.rot[2]);
			r.rot[2] += fmaxf(-kTurnSpeed * 0.5f * dt, fminf(kTurnSpeed * 0.5f * dt, diff));
			r.moved = true;
		}
	}
	w.syncActor(ri);
}

// ---- Sneaking

bool Session::npcAware(int ri)
{
	// OpenMW: in combat, or the awareness check passes (not sneaking, and not invisible, a check that always passes)
	return w.refs[ri].ai == AI_COMBAT || awarenessCheck(ri);
}

// Four times a second everyone nearby may notice the player. Walking openly they see the player
// in front of them; sneaking, it is the player's Sneak against their eyes (farther and from
// behind is harder to notice).
void Session::updateDetection(float dt)
{
	detectTimer -= dt;
	if (detectTimer > 0.0f)
		return;
	detectTimer = 0.25f;
	// OpenMW: an observer in line of sight who passes the awareness check (formulas.cpp) sees the player; the check's
	// roll is kept 5 seconds. Sneaking, the Sneak skill trains every fSneakUseDelay seconds while someone within
	// fSneakUseDist has the player in sight and nobody has noticed
	bool sneaking = w.player.sneaking;
	bool detected = false, avoidedNotice = false;
	float useDist = w.game.gmstf("fsneakusedist", 500.0f);
	float eye[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
	w.forLoadedActors([&](int i) {
		Ref& r = w.refs[i];
		if (r.actor < 0 || r.dead || !r.visible())
			return;
		r.awarenessTimer += 0.25f;
		if (r.awarenessTimer >= 5.0f)
		{
			r.awarenessTimer = 0.0f;
			r.awarenessRoll = -1;
		}
		float d = w.distanceToPlayer(i);
		if (d > 2000.0f)
			return;
		float head[3] = { r.pos[0], r.pos[1], r.pos[2] + 110.0f };
		if (!w.lineOfSight(head, eye))
			return;
		if (awarenessCheck(i))
		{
			r.lastSeen = w.time;
			if (d < useDist)
				detected = true;
		}
		else if (d < useDist)
			avoidedNotice = true;
	});
	hidden = sneaking && !detected;
	sneakSkillTimer += 0.25f;
	if (sneakSkillTimer >= w.game.gmstf("fsneakusedelay", 1.0f))
	{
		sneakSkillTimer = 0.0f;
		if (sneaking && avoidedNotice && !detected)
			useSkill(SKILL_SNEAK, 0);
	}
}

// ---- Player

// Test runs: the player's weapon lands a blow on that reference (HIT:id)
void Session::testHit(const std::string& id)
{
	int ri = testFindRef(id);
	if (!w.active(ri) || w.refs[ri].actor < 0)
	{
		logf("test: %s not loaded", id.c_str());
		return;
	}
	const Object* wpn = playerWeapon();
	playerHitsNpc(ri, 5.0f, weaponSkill(wpn), false, false);
	logf("test: hit %s with %s", id.c_str(), wpn ? wpn->id.c_str() : "hands");
}

// The player's blow or arrow reaches an NPC (hit chance already rolled)
// Upstream 6b4162e: companions forgive friendly hits while fighting another
// foe, and the first three outside combat. NPC spells do not blame the player.
bool Session::friendlyHit(int ref)
{
	Ref& actor = w.refs[ref];
	if (!w.followsPlayer(ref)) return false;
	if (actor.duelFoe >= 0) return true;
	return ++actor.friendlyHits < 4;
}

void Session::playerHitsNpc(int target, float damage, int skill, bool fatigueOnly, bool ranged)
{
	{
		// HitOnMe: which weapon hit it (scripts ask, e.g. the Heart of Lorkhan and Sunder / Keening)
		const Object* wpn = playerWeapon();
		w.refs[target].hitBy = wpn ? lower(wpn->id) : "";
		w.refs[target].hitAttemptBy = wpn ? lower(wpn->id) : "";
		w.refs[target].attacked = true;
	}
	Ref& t = w.refs[target];
	const ActorDef& def = w.game.actors[t.actor];
	const PlayerStats& s = w.stats;
	// harness GOD: one blow (armor and resistances still apply), but not where the script runs the fight
	// (the Heart of Lorkhan resets its health and counts Sunder and Keening hits)
	bool scripted = t.script >= 0 && w.scripts[t.script].script && w.scripts[t.script].script->scriptedHits;
	if (testGod && testGodBlows && !fatigueOnly && !scripted)
		damage = fmaxf(damage, t.health * 4.0f + 50.0f);
	// OpenMW: a blow on someone not in combat who fails to notice the player (the awareness check) is a critical
	// strike in melee (fCombatCriticalStrikeMult), and x fCombatKODamageMult at range; on someone knocked down, x
	// fCombatKODamageMult either way
	bool unaware = !npcAware(target);
	bool sneakAttack = unaware && !ranged;
	// (knocked down, not just paralyzed: Paralyze holds them with the same timer, but OpenMW counts only a knockdown)
	bool knockedDown = w.refs[target].knockTimer > 0.0f && w.actorEffect(target, 45) <= 0.0f;

	// Being attacked makes them fight back; attacking someone peaceful is assault (the guards
	// don't mind you killing mudcrabs, or whoever attacked you first). A companion forgives the
	// first blows in melee (OpenMW: the 4th friendly hit is no longer forgiven, shots never are; dialogue's Friendly Hit
	// counts them)
	bool wasPeaceful = t.ai != AI_COMBAT;
	bool forgiven = false;
	if (wasPeaceful && !ranged)
		forgiven = friendlyHit(target);
	if (!forgiven)
	{
		makeHostile(target);
		if (wasPeaceful && isCrimeVictim(target))
			crimeSeen(CRIME_ASSAULT, 0, target), reportCrime(target, kBountyAssault);
	}

	// The weapon's on-strike enchantment: before the block and the damage (OpenMW; Soul Trap then works on a killing
	// blow, and a blocked blow still casts). Arrows cast theirs in projectile.cpp
	if (!ranged && !fatigueOnly)
		strikeEnchantment(target);
	// Upstream 88ac98a: a lethal enchantment already finished this hit. A dead
	// shield user must not block over its death pose or receive a second death.
	if (t.dead)
		return;

	// Their shield, if they see it coming
	const Object* shield = w.game.object(def.shield);
	float toPlayer = atan2f(w.player.feet[0] - t.pos[0], w.player.feet[1] - t.pos[1]);
	float npcBlockAngle = angleDiff(toPlayer, t.rot[2]) * 57.2958f;
	// (OpenMW's blockMeleeAttack: not down or paralyzed, the shield out; being unaware or mid-swing doesn't stop it)
	if (shield && !ranged && t.knockTimer <= 0.0f
		&& npcBlockAngle >= w.game.gmstf("fcombatblockleftangle", -90.0f) && npcBlockAngle <= w.game.gmstf("fcombatblockrightangle", 20.0f)
		&& shieldBlocks(w.actorStat(target, SKILL_BLOCK, true), w.actorStat(target, ATTR_AGILITY), w.actorStat(target, ATTR_LUCK), t.fatigue,
			t.fatigueMax, true, s.skills[skill], s.attributes[ATTR_AGILITY], s.attributes[ATTR_LUCK], s.fatigue,
			s.fatigueMax, fmaxf(0.0f, attackCharge)))
	{
		if (Actor* a = w.actorOf(target))
			actorPlay(*w.actorsOf(target), *a, "Block", ANIM_ONCE);
		// the block tires them: fFatigueBlockBase + the player's weapon weight x swing x fWeaponFatigueBlockMult
		// (their load isn't kept: OpenMW adds load x fFatigueBlockMult)
		const Object* pw = playerWeapon();
		t.fatigue -= w.game.gmstf("ffatigueblockbase", 0.0f)
			+ (pw ? pw->weight * fmaxf(0.0f, attackCharge) * w.game.gmstf("fweaponfatigueblockmult", 0.0f) : 0.0f);
		float wt = kArmorSlotBaseWeight[ARMO_SHIELD];
		playSound(target, shield->weight <= wt * w.game.gmstf("flightmaxmod", 0.6f) + 0.0005f ? "Light Armor Hit"
			: shield->weight <= wt * w.game.gmstf("fmedmaxmod", 0.9f) + 0.0005f ? "Medium Armor Hit" : "Heavy Armor Hit");
		float at[3] = { t.pos[0], t.pos[1], t.pos[2] + 95.0f };
		impactEffect("Parry", impactWeaponClass(playerWeapon()), at);
		logf("combat: %s blocked", t.id.c_str());
		return;
	}
	// OpenMW's order: Resist Normal Weapons, then the critical / knockdown multipliers (they stack), then armor.
	// Ghosts, daedra ...: ordinary weapons do less; silver, magical or enchanted ones get through, and so do fists
	// (resistNormalWeapon judges only a weapon); arrows are judged in projectile.cpp
	const Object* wpnNow = playerWeapon();
	float normalResist = normalWeaponResist(target);
	if (normalResist != 0.0f && wpnNow && !ranged)
	{
		bool special = (wpnNow->flags & 3) || wpnNow->magic;         // 1 magical, 2 silver
		if (!special)
			damage *= 1.0f - fminf(1.0f, normalResist / 100.0f);
		if (!special && normalResist >= 100.0f)
			notify(w.game.gmst("smagictargetresistsweapons", "Your weapon has no effect."));
	}
	if (sneakAttack)
	{
		damage *= w.game.gmstf("fcombatcriticalstrikemult", 4.0f);
		notify(w.game.gmst("stargetcriticalstrike", "Critical Strike!"));
		if (!fatigueOnly)
			playSound(target, "critical damage");
		logf("combat: critical strike on %s", t.id.c_str());
	}
	if (ranged && unaware)
		damage *= w.game.gmstf("fcombatkodamagemult", 1.5f);
	if (knockedDown)
		damage *= w.game.gmstf("fcombatkodamagemult", 1.5f);
	const float rawDamage = fatigueOnly ? 0.0f : damage;       // knockdown judges the blow before armor
	// (+ Shield); OpenMW: armor leaves at least 1, but a blow that Resist Normal Weapons took down to nothing does none
	// (Creeper's "immune to normal weapons": an ordinary dagger does not scratch him)
	if (!fatigueOnly)
		damage = damage > 0.0f ? fmaxf(1.0f, applyArmor(damage, def.armor + w.actorEffect(target, 3))) : 0.0f;
	damage *= difficultyScale(false);
	logf("combat: player hits %s for %.1f%s", t.id.c_str(), damage, fatigueOnly ? " fatigue" : "");
	if (!ranged)
	{
		std::string mat = def.blood == 2 ? "DmgDwemer" : def.blood == 1 ? "DmgSkeleton"
			: t.idLower.find("ghost") != std::string::npos ? "DmgGhost" : "Dmg";
		float at[3] = { t.pos[0], t.pos[1], t.pos[2] + 85.0f };
		impactEffect(mat, impactWeaponClass(playerWeapon()), at, false);
	}
	{
		char n[16];
		snprintf(n, sizeof(n), "%.0f", damage);
		addIndicator(n, fatigueOnly && t.fatigue > 0.0f ? 0x33cc4c : 0xff334c);
	}
	// A blow of the player's on someone whose script has OnPCHitMe sets it (OpenMW: the script clears it itself)
	if (t.script >= 0)
		if (float* hitMe = w.scripts[t.script].local("onpchitme"))
			*hitMe = 1.0f;
	damageNpc(target, damage, fatigueOnly);
	if (t.dead)
		return;
	float agi = w.actorStat(target, ATTR_AGILITY);
	if (rawDamage > 0.0f && rawDamage >= agi * w.game.gmstf("fknockdownmult", 0.6f) && rand() % 100 >= knockdownOdds(agi))
		knockDown(target, false);
	(void)ranged;
}

int Session::playerMeleeTarget()
{
	// Nearest living NPC in front of the player within reach
	float reach = weaponReach(playerWeapon()) + 30.0f;
	float fx = sinf(w.player.yaw), fy = cosf(w.player.yaw);
	int target = -1;
	float best = reach;
	w.forLoadedActors([&](int i) {
		const Ref& r = w.refs[i];
		if (r.actor < 0 || r.dead || !r.visible())
			return;
		float dx = r.pos[0] - w.player.feet[0], dy = r.pos[1] - w.player.feet[1];
		float dist = sqrtf(dx * dx + dy * dy);
		if (dist > best || fabsf(r.pos[2] - w.player.feet[2]) > 150.0f)
			return;
		if (dist > 1.0f && (dx * fx + dy * fy) / dist < 0.75f)
			return;
		// not through a wall or a door (OpenMW's melee hit needs line of sight): chest to chest, or eye to head (over a
		// counter: a trader behind a bar is hit from across it, the chest line clipped the bar's top)
		float from[3] = { w.player.feet[0], w.player.feet[1], w.player.feet[2] + 100.0f };
		float to[3] = { r.pos[0], r.pos[1], r.pos[2] + 100.0f };
		float eye[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
		float head[3] = { r.pos[0], r.pos[1], r.pos[2] + 110.0f };
		if (!w.lineOfSight(from, to) && !w.lineOfSight(eye, head))
			return;
		best = dist;
		target = i;
	});
	return target;
}

float Session::playerSwing(float charge, const PlayerInput& in)
{
	// A lockpick or probe in hand works on the lock / trap under the crosshair instead
	if (InventoryItem* tool = werewolf ? nullptr : playerToolItem())
	{
		useTool(*tool);
		return charge;
	}
	InventoryItem* wit = playerWeaponItem();
	const Object* wpn = wit ? w.game.object(wit->id) : nullptr;
	PlayerStats& s = w.stats;
	// fFatigueAttackBase + load x fFatigueAttackMult + weapon weight x swing x fWeaponFatigueMult
	s.fatigue = fmaxf(0.0f, s.fatigue - (w.game.gmstf("ffatigueattackbase", 2.0f)
		+ playerLoad * w.game.gmstf("ffatigueattackmult", 0.0f)
		+ (wpn ? wpn->weight : 0.0f) * charge * w.game.gmstf("fweaponfatiguemult", 0.25f)));
	playSound(-1, charge > 0.66f ? "SwishL" : charge > 0.33f ? "SwishM" : "SwishS");

	float reach = weaponReach(wpn) + 30.0f;
	int target = playerMeleeTarget();
	if (target < 0)
	{
		float cp = cosf(w.player.pitch);
		float from[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
		float to[3] = { from[0] + sinf(w.player.yaw) * cp * reach,
			from[1] + cosf(w.player.yaw) * cp * reach,
			from[2] + sinf(w.player.pitch) * reach };
		if (physicsStrike(from, to, charge)) return charge;
		if (!impactSounds.empty())
		{
			float at[3];
			std::string material;
			if (impactWorldHit(from, to, at, material))
				impactEffect(material, impactWeaponClass(wpn), at);
		}
		logf("combat: swing hits nothing");
		return charge;
	}

	Ref& t = w.refs[target];
	const ActorDef& def = w.game.actors[t.actor];
	const int* pa = s.attributes;
	int skill = weaponSkill(wpn);
	// OpenMW's getHitChance: attack term (Fortify Attack, Blind) less their evasion, which is 0 while they are unaware,
	// knocked down or paralyzed; rounded
	bool aware = npcAware(target);
	float chance = roundf(attackTermOf(s.skills[skill], pa[ATTR_AGILITY], pa[ATTR_LUCK], s.fatigue, s.fatigueMax,
		w.effectTotal(117), w.effectTotal(47)) - npcDefense(target, !aware || t.knockTimer > 0.0f));
	if (testGod && testGodBlows)
		chance = 100.0f;
	// GBAC leaves sneak attacks (vanilla's x4) and plain weapons on the immune to vanilla
	bool sneakAttack = !aware;
	bool immune = normalWeaponResist(target) >= 100.0f && wpn && !((wpn->flags & 3) || wpn->magic);
	BlowRoll roll = rollBlow(chance, false, sneakAttack || immune);
	bool hit = roll.lands;
	t.hitAttemptBy = wpn ? lower(wpn->id) : "";
	logf("combat: swing at %s, chance %d%%, %s", t.id.c_str(), (int)chance,
		!hit ? "miss" : roll.kind == 0 ? "glance" : roll.kind == 2 && combatMode == COMBAT_GBAC ? "crit" : "hit");
	if (!hit)
	{
		addIndicator("Miss (" + std::to_string((int)fmaxf(0.0f, chance)) + "%)", 0xffffff);
		// uber quest tests give the player skills and Fortify Attack enough that no blow can miss: one that does is a
		// broken hit chance (or a test whose setup fell short)
		if (testLegit)
			monitorOnce(("legitmiss:" + t.id).c_str(), "the player's blow at %s missed (chance %d%%) in a LEGIT run", t.id.c_str(), (int)chance);
		if (wit && !(testGod && testGodBlows))
			wearItem(wit, 0.0f);          // a miss still wears the weapon by 1 (OpenMW's reduceWeaponCondition)
		bool wasPeaceful = t.ai != AI_COMBAT;
		makeHostile(target);
		if (wasPeaceful && isCrimeVictim(target))
			crimeSeen(CRIME_ASSAULT, 0, target), reportCrime(target, kBountyAssault);
		return 0.0f;      // (a miss follows through as the weakest blow: OpenMW)
	}
	useSkill(skill, 0, roll.skill);
	blowSound(target, roll);
	if (!npcShieldsBurn(target))
		return charge;
	if (wpn)
	{
		float dmg = weaponDamage(wpn, attackKind, charge, pa[ATTR_STRENGTH]);
		if (wpn->health > 0)
			dmg *= (float)itemCondition(*wit) / wpn->health;
		wearItem(playerWeaponItem(), dmg * w.game.gmstf("fweapondamagemult", 0.1f));
		playerHitsNpc(target, dmg * roll.damage, skill, false, false);
	}
	else    // unarmed: a werewolf's claws always hurt health
	{
		// Hand-to-hand x (fMinHandToHandMult + (fMax - fMin) x swing): fatigue damage; on someone down or paralyzed,
		// health damage x fHandtoHandHealthPer (OpenMW's getHandToHandDamage)
		float lo = w.game.gmstf("fminhandtohandmult", 0.1f), hi = w.game.gmstf("fmaxhandtohandmult", 0.5f);
		float dmg = s.skills[SKILL_HAND_TO_HAND] * (lo + (hi - lo) * charge);
		if (werewolf)
		{
			auto claw = w.globals.find("werewolfclawmult");
			float clawMult = claw == w.globals.end() ? 25.0f : claw->second;
			playerHitsNpc(target, dmg * clawMult * w.game.gmstf("fhandtohandhealthper", 0.1f)
				* roll.damage, SKILL_HAND_TO_HAND, false, false);
		}
		else if (t.knockTimer > 0.0f)
			playerHitsNpc(target, dmg * w.game.gmstf("fhandtohandhealthper", 0.1f) * roll.damage, SKILL_HAND_TO_HAND, false, false);
		else
			playerHitsNpc(target, dmg * (t.fatigue > 0.0f ? 1.0f : roll.damage), SKILL_HAND_TO_HAND, true, false);
	}
	(void)in;
	return charge;
}

// Bow, crossbow or thrown weapon: the projectile leaves along the view
void Session::playerFire(float charge)
{
	const Object* wpn = playerWeapon();
	const Object* ammo = playerAmmo();
	if (!wpn || !ammo)
		return;
	// (no fatigue spent: OpenMW charges it only for melee blows)
	float cp = cosf(w.player.pitch);
	float dir[3] = { sinf(w.player.yaw) * cp, cosf(w.player.yaw) * cp, sinf(w.player.pitch) };
	float from[3] = { w.player.feet[0] + dir[0] * 20.0f, w.player.feet[1] + dir[1] * 20.0f, playerEyeZ(w.player) - 12.0f };
	bool thrown = wpn->subtype == WEAP_THROWN;
	float lo = thrown ? w.game.gmstf("fthrownweaponminspeed", 300.0f) : w.game.gmstf("fprojectileminspeed", 400.0f);
	float hi = thrown ? w.game.gmstf("fthrownweaponmaxspeed", 1000.0f) : w.game.gmstf("fprojectilemaxspeed", 3000.0f);
	std::string ammoId = lower(ammo->id), wpnId = lower(wpn->id);
	fireProjectile(-1, from, dir, lo + (hi - lo) * charge, ammoId, wpnId, charge, "");
	w.removeItem(ammo->id, 1);
	// The last of the stack: equip the next of the same kind, if any
	if (!playerAmmo())
		for (auto& it : w.inventory)
			if (lower(it.id) == ammoId && it.count > 0)
				it.equipped = true;
	playSound(-1, wpn->subtype == WEAP_CROSSBOW ? "crossbowShoot" : wpn->subtype == WEAP_BOW ? "bowShoot" : "SwishM");
	logf("combat: player fires %s (%.0f%%)", ammoId.c_str(), charge * 100.0f);
}

void Session::combatUpdate(const PlayerInput& in, float dt, bool menu)
{
	PlayerStats& s = w.stats;
	playerMoveForward = in.moveY;
	hurtFlash = fmaxf(0.0f, hurtFlash - dt * 2.0f);
	if (playerDead)
		return;

	// Fatigue comes back: fFatigueReturnBase + fFatigueReturnMult x endurance per second
	if (testFatiguePin >= 0.0f)
		s.fatigue = fminf(s.fatigueMax, testFatiguePin);     // (a spec test holds the level it set)
	else if (s.fatigue < s.fatigueMax && !testNoFatigueRegen)
		s.fatigue = fminf(s.fatigueMax, s.fatigue + (w.game.gmstf("ffatiguereturnbase", 2.5f)
			+ w.game.gmstf("ffatiguereturnmult", 0.02f) * s.attributes[ATTR_ENDURANCE]) * dt);

	updateDetection(dt);

	// X: the first press draws the weapon (or raises the fists); holding winds up, release strikes
	// (a longer wind-up hits harder). Ranged weapons need ammunition equipped.
	bool canFight = !menu && w.controlsEnabled && w.fightingEnabled && w.player.knockTimer <= 0.0f;
	const Object* wpn = playerWeapon();
	bool tool = !werewolf && playerToolItem() != nullptr;
	sheatheTimer += dt;
	auto ready = [&]() {
		magicReadied = false;
		weaponDrawn = true;
		std::string g = vmGroup(wpn, tool);
		vm.play(VM_EQUIP, (g + "Eq").c_str());
		drawTimer = fmaxf(0.3f, vm.groupLength((g + "Eq").c_str()));
		// The weapon's own "up" sound by its type (OpenMW's weapon type table); raised fists make none
		if (wpn)
		{
			static const char* up[] = { "Shortblade", "Longblade", "Longblade", "Blunt", "Blunt", "Blunt", "Spear", "Blunt", "Blunt",
				"Bow", "Crossbow", "Blunt" };
			int t = wpn->subtype;
			playSound(-1, std::string("Item Weapon ") + up[t >= 0 && t <= 11 ? t : 3] + " Up");
		}
	};
	// Ready Weapon (Xbox layout: X): out if it's away; away if it's out (below)
	// (a cast is one upper-body state for its whole animation: no drawing, sheathing or blow until it ends)
	bool casting = castLock > 0.0f || vm.action == VM_CAST;
	bool putAway = in.sheathe || (in.readyToggle && (weaponDrawn || magicReadied));
	// An explicit sheath cancels the raised blow before releasing Use can
	// strike. In particular, an ally may have killed the aimed-at enemy.
	if (putAway && weaponDrawn && !casting)
		attackCharge = -1.0f;
	if (canFight && !casting && in.readyToggle && !weaponDrawn && !magicReadied)
	{
		sheatheTimer = 0.0f;
		ready();
	}
	// The next blow waits for the last one's follow-through, and for a cast to end (OpenMW: one attack animation at a time)
	bool busy = attackCharge < 0.0f && (vm.action == VM_FOLLOW || casting);
	bool magicUse = !quickCasting && magicReadied;
	if (canFight && in.attack && !busy && !magicUse && !putAway)
	{
		sheatheTimer = 0.0f;
		if (!weaponDrawn)
			ready();
		if (drawTimer > 0.0f)
			drawTimer -= dt;
		else if (isRanged(wpn) && !playerAmmo())
		{
			if (attackCharge < -0.5f)
				notify("You have no ammunition equipped.");
			attackCharge = -0.9f;
		}
		else
		{
			if (attackCharge < 0.0f)
			{
				attackCharge = 0.0f;
				attackKind = isRanged(wpn) ? 0 : in.moveY > 0.3f ? 2 : fabsf(in.moveX) > 0.3f ? 1 : 0;
				if (isRanged(wpn))
					playSound(-1, wpn->subtype == WEAP_CROSSBOW ? "crossbowPull" : wpn->subtype == WEAP_BOW ? "bowPull" : "SwishS");
				vm.speed = fmaxf(0.5f, wpn ? wpn->speed : 1.0f);
				vm.play(VM_WINDUP, (std::string(vmGroup(wpn, tool)) + (isRanged(wpn) ? "Shoot" : attackKind == 2 ? "Thrust"
					: attackKind == 1 ? "Slash" : "Chop")).c_str(), true);
			}
			attackCharge = fminf(1.0f, attackCharge + dt / (0.8f / fmaxf(0.5f, wpn ? wpn->speed : 1.0f)));
			vm.charge = attackCharge;
		}
	}
	else if (attackCharge >= 0.0f && canFight && !vm.windupReached())
	{
		// let go too soon: the wind-up plays on to its min attack mark first
	}
	else if (attackCharge >= 0.0f)
	{
		if (canFight)
		{
			swingCount++;
			if (isRanged(wpn))
			{
				playerFire(fmaxf(0.1f, attackCharge));
				vm.play(VM_FOLLOW, (std::string(vmGroup(wpn, tool)) + "ShootF").c_str());
				blowStrength = 1.0f;
			}
			else
			{
				// the follow-through by how hard the blow was (small / medium / large)
				float strength = playerSwing(fmaxf(0.1f, attackCharge), in);
				blowStrength = strength;        // (the body seen from outside follows through the same way)
				vm.playFollow((std::string(vmGroup(wpn, tool)) + (attackKind == 2 ? "ThrustF" : attackKind == 1 ? "SlashF"
					: "ChopF")).c_str(), strength);
			}
		}
		else if (vm.action == VM_WINDUP)
			vm.action = VM_IDLE;          // a menu or knockdown cut the wind-up short: the arms must not stay drawn back
		attackCharge = -1.0f;
	}
	else if (attackCharge < -0.5f && !in.attack)
		attackCharge = -1.0f;
	// Put the weapon away after a while without fighting, or when a menu opens
	if (weaponDrawn && !casting && (putAway || sheatheTimer > 20.0f || (menu && screen != SCR_NONE)) && attackCharge < 0.0f)
	{
		weaponDrawn = false;
		vm.play(VM_UNEQUIP, (std::string(vmGroup(wpn, tool)) + "Uneq").c_str());
	}
	else if (magicReadied && !casting && (putAway || (quickCasting && sheatheTimer > 20.0f) || (menu && screen != SCR_NONE)))
	{
		magicReadied = false;
		vm.group = "Spell";
		vm.play(VM_UNEQUIP, "SpellUneq");
	}

	float headTrack = w.game.gmstf("fmaxheadtrackdistance", 400.0f);
	w.forLoadedActors([&](int i) {
		Ref& r = w.refs[i];
		if (r.actor < 0 || r.dead || !r.visible())
			return;
		if (!r.effects.empty() && !menu)
			updateActorEffects(i, dt);
		if (r.dead)
			return;
		if (w.bounty <= 0)
			r.alarmed = false;            // the crime is paid for: calm again (OpenMW's crime id)
		// (the player's rule: fFatigueReturnBase + fFatigueReturnMult x their Endurance a second)
		if (r.fatigue < r.fatigueMax)
			r.fatigue = fminf(r.fatigueMax, r.fatigue + (w.game.gmstf("ffatiguereturnbase", 2.5f)
				+ w.game.gmstf("ffatiguereturnmult", 0.02f) * w.actorStat((int)i, ATTR_ENDURANCE)) * dt);
		// Recovery belongs to the actor, not its current combat package.
		// StopCombat can run in the last fraction of a knockout (Tohan's duel);
		// ending the package must not leave the timer and held pose forever.
		if (r.knockTimer > 0.0f)
		{
			if (!menu)
			{
				r.knockTimer = fmaxf(0.0f, r.knockTimer - dt);
				if (r.knockTimer <= 0.0f)
					if (Actor* pose = w.actorOf(i)) actorPlay(*w.actorsOf(i), *pose, "Idle", ANIM_IDLE);
			}
			return;
		}
		if (!aiEnabled)
			return;
		// People near the player turn their heads to them (fMaxHeadTrackDistance), within what a neck turns
		if (r.type == "NPC_")
			if (Actor* ac = w.actorOf(i))
			{
				float target = 0.0f;
				if (w.distanceToPlayer(i) < headTrack)
				{
					float diff = angleDiff(atan2f(w.player.feet[0] - r.pos[0], w.player.feet[1] - r.pos[1]), r.rot[2]);
					if (fabsf(diff) < 1.6f)
						target = -fmaxf(-1.0f, fminf(1.0f, diff));
				}
				ac->headYaw += (target - ac->headYaw) * fminf(1.0f, dt * 4.0f);
				if (fabsf(ac->headYaw) < 0.001f)
					ac->headYaw = 0.0f;
			}
		if (r.ai == AI_IDLE)
		{
			// A timed wander runs out (the other packages count theirs in npcPackage)
			aiSettle(r);
			if (r.aiPackage == AIPKG_WANDER && r.aiDuration > 0.0f && w.gameHour - r.aiStart >= r.aiDuration)
				aiFinish(w, r);
			// The aggressive attack on sight (when they notice the player)
			// Morrowind's attack on sight: fight + iFightDistanceBase - fFightDistanceMultiplier x distance
			// (+ (50 - disposition) x fFightDispMult for people) reaching 100 (fight 90: within 2000 units,
			// a rat's 85: 1000, a mudcrab's 83: 600), once they've noticed the player
			// (OpenMW's getFightTerm: fight + int(the distance and disposition terms); creatures count disposition 50;
			// then line of sight and the awareness check)
			float pursuitDist = w.distanceToPlayer(i);
			float rating = fightTermOf(i, pursuitDist);        // (formulas.cpp)
			bool calm = r.calmUntil > w.time || w.actorEffect(i, w.game.actors[r.actor].creature ? 50 : 49) > 0.0f;
			float head[3] = { r.pos[0], r.pos[1], r.pos[2] + 110.0f }, eye[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
			// After giving up a ledge chase, a melee fighter on the upper ground
			// must not reacquire the same unreachable player on the next frame just
			// because the view across the gap remains clear. Closing the distance or
			// reaching the same level allows ordinary aggression again.
			bool unreachableMelee = r.chaseStranded && r.type == "NPC_" && r.path.empty() && pursuitDist > 1500.0f
				&& r.pos[2] - w.player.feet[2] > 400.0f && !isRanged(heldWeapon(w, r))
				&& w.game.actors[r.actor].combatSpells.empty();
			if (r.duelFoe >= 0 && !menu)
				npcDuel(i, dt);
			else if (!r.ally && !unreachableMelee && rating >= 100.0f && !menu && !calm && npcAware(i)
				&& w.lineOfSight(head, eye) && waterCreatureCanFight(w, i))
			{
				r.aggressor = true;
				makeHostile(i);
			}
			else if (npcTalkStand(i, dt))
				;
			else if (w.bounty > 0 && lower(w.game.actors[r.actor].cls) == "guard" && !menu && guardCheck(i, dt))
				;
			else if (r.ally && !menu)
				allyFight(i, dt);
			else if (r.aiPackage > AIPKG_WANDER)
				npcPackage(i, dt);
			else if (w.distanceToPlayer(i) < kActorViewDistance + 500.0f)
				npcWander(i, dt);         // as far as they're drawn: a far one left mid-walk would walk in place
			else if (Actor* fa = w.actorOf(i))
			{
				if (fa->mode == ANIM_LOOP)
				{
					actorPlay(*w.actorsOf(i), *fa, "Idle", ANIM_IDLE);
					r.wandering = false;
				}
			}
			if (!menu && (rand() % 10000) < w.game.gmstf("fvoiceidleodds", 10.0f) * dt
				&& w.distanceToPlayer(i) < 1200.0f)
				npcSayTopic(i, "Idle");
			return;
		}
		if (!menu)
			npcCombat(i, dt);
	});
	// The 3DS may keep only the current exterior cell's geometry in memory. Quest scripts can
	// order NPCs in neighboring cells to travel at the same time (the Ristaag trackers do this).
	// Advance those unseen travel packages coarsely so GetAiPackageDone can progress while
	// the actor's cell is not rendered; loaded actors still use normal collision and pathing.
	if (!menu && aiEnabled && w.current >= 0 && !w.cells[w.current].interior)
	{
		offCellTravelTimer += dt;
		if (offCellTravelTimer >= 0.5f)
		{
			float elapsed = fminf(offCellTravelTimer, 2.0f);
			offCellTravelTimer = 0.0f;
			const LevelCell& here = w.cells[w.current];
			for (size_t i = 0; i < w.refs.size(); i++)
			{
				Ref& r = w.refs[i];
				if (r.actor < 0 || r.dead || !r.visible() || r.aiPackage != AIPKG_TRAVEL || r.aiDone
					|| r.cell < 0 || w.active((int)i))
					continue;
				int cell = w.placeOf((int)i);
				if (cell < 0 || w.cells[cell].interior || abs(w.cells[cell].gx - here.gx) > 1
					|| abs(w.cells[cell].gy - here.gy) > 1)
					continue;
				float dx = r.aiDest[0] - r.pos[0], dy = r.aiDest[1] - r.pos[1], dz = r.aiDest[2] - r.pos[2];
				float distance = sqrtf(dx * dx + dy * dy + dz * dz);
				if (distance > 7168.0f)
					continue;
				if (distance <= 96.0f)
				{
					aiFinish(w, r);
					continue;
				}
				float step = fminf(distance, actorWalkSpeed((int)i) * elapsed);
				r.pos[0] += dx / distance * step;
				r.pos[1] += dy / distance * step;
				r.pos[2] += dz / distance * step;
				r.rot[2] = atan2f(dx, dy);
				r.fitBox();
				r.moved = true;
				if (distance - step <= 96.0f)
					aiFinish(w, r);
			}
		}
	}
	if (!menu)
		updateProjectiles(dt);
}

// ---- Crime

// A crime against one's own faction ends the membership
void Session::crimeAgainstFaction(const std::string& faction)
{
	std::string f = lower(faction);
	if (f.empty() || w.pcRankIn(f) < 0 || w.pcExpelled.count(f))
		return;
	w.pcExpelled.insert(f);
	notify("You have been expelled from the " + w.game.factionName(f) + ".");
	logf("crime: expelled from %s", f.c_str());
}

void Session::crimeSeen(int kind, int value, int victim)
{
	float radius = w.game.gmstf("falarmradius", 2000.0f);
	static const char* disp[5] = { "fdispstealing", "fdisppickpocketmod", "idisptresspass", "idispattackmod", "idispkilling" };
	static const float dispDef[5] = { -0.5f, -25.0f, -20.0f, -50.0f, -50.0f };
	static const char* fight[5] = { "ffightstealing", "ifightpickpocket", "ifighttrespass", "ifightattack", "ifightkilling" };
	static const float fightDef[5] = { 50.0f, 25.0f, 25.0f, 100.0f, 50.0f };
	float dispTerm = w.game.gmstf(disp[kind], dispDef[kind]) * (kind == CRIME_THEFT ? (float)value : 1.0f);
	float fightTerm = w.game.gmstf(fight[kind], fightDef[kind]);
	for (int i : w.loadedActors)
	{
		Ref& r = w.refs[i];
		if (r.type != "NPC_" || r.dead || r.ally || r.actor < 0 || !w.active(i) || w.time - r.lastSeen > 1.0f
			|| w.distanceToPlayer(i) > radius || r.ai == AI_COMBAT)
			continue;
		const ActorDef& def = w.game.actors[r.actor];
		if (lower(def.cls) == "guard")
			continue;                        // guards arrest instead
		int base = r.fight >= 0 ? r.fight : def.fight;
		// OpenMW's reportCrime: the urge to attack scales with the witness's Alarm / 100 (a pickpocket victim
		// with Alarm 0 counts as 100, other pickpocket witnesses as 0); an assault's witnesses use
		// iFightAttacking, its victim iFightAttack
		float alarmTerm = 0.01f * (float)(r.alarm >= 0 ? r.alarm : def.alarm);
		if (kind == CRIME_PICKPOCKET)
			alarmTerm = i == victim ? (alarmTerm == 0.0f ? 1.0f : alarmTerm) : 0.0f;
		float kindFight = kind == CRIME_ASSAULT && i != victim ? w.game.gmstf("ifightattacking", 50.0f) : fightTerm;
		float term = fmaxf(0.0f, fminf(kindFight * alarmTerm, 100.0f - base));
		if (i == victim || base + term >= 100.0f)
		{
			if (base + term >= 100.0f)
			{
				logf("crime: %s attacks (fight %d + %.0f)", r.id.c_str(), base, term);
				makeHostile(i);
			}
		}
		r.fight = base + (int)term;
		r.disposition += (int)dispTerm;
	}
}

bool Session::isCrimeVictim(int ri) const
{
	if (ri < 0 || ri >= (int)w.refs.size()) return false;
	const Ref& r = w.refs[ri];
	// Transformed werewolves and actors engaged in a scripted fight are not
	// peaceful crime victims (OpenMW's canCommitCrimeAgainst). Keep aggressor
	// separate: an ordinary assault must still become murder on a later hit.
	return r.actor >= 0 && !r.dead && !w.game.actors[r.actor].creature
		&& !r.werewolf && !r.aggressor && r.duelFoe < 0;
}

void Session::reportCrime(int victim, int amount)
{
	// A crime someone saw goes on record only if someone within the alarm radius reports it: an NPC
	// with AI Alarm 100 (guards and the like; most commoners have 0). OpenMW's reading.
	float radius = w.game.gmstf("falarmradius", 2000.0f);
	int reporter = -1;
	for (int i : w.loadedActors)
	{
		const Ref& r = w.refs[i];
		if (r.type != "NPC_" || r.dead || r.ally || r.actor < 0 || !w.active(i) || w.distanceToPlayer(i) > radius)
			continue;
		if ((r.alarm >= 0 ? r.alarm : w.game.actors[r.actor].alarm) >= 100)
		{
			reporter = i;
			break;
		}
	}
	if (reporter < 0)
	{
		logf("crime: +%d seen, nobody to report it", amount);
		return;
	}
	if (victim >= 0 && w.refs[victim].actor >= 0 && !w.game.actors[w.refs[victim].actor].creature)
		crimeAgainstFaction(w.game.actors[w.refs[victim].actor].faction);
	w.bounty += amount;
	w.globals["pccrimelevel"] = (float)w.bounty;
	notify("Crime reported. Your bounty is " + std::to_string(w.bounty) + " gold.");
	logf("crime: +%d, bounty %d", amount, w.bounty);
}

// OpenMW's applyOnStrikeEnchantment: on every blow that lands, before the block and the damage (so Soul Trap works on
// a killing blow, and a blocked blow still casts); an arrow, bolt or thrown weapon casts its own (no charge kept on it)
void Session::strikeEnchantment(int target, const Object* missile)
{
	if (missile)
	{
		auto sp = missile->ench.empty() ? w.game.spells.end() : w.game.spells.find(missile->ench);
		if (sp == w.game.spells.end() || sp->second.type != ENCH_STRIKE)
			return;
		for (auto& e : sp->second.effects)
			if (e.range == 0)
				applyEffectToPlayer(e, missile->name);
			else
				applyEffectToActor(target, e, true, 0.0f, 100.0f, missile->name);
	if (target >= 0)
	{
		const Ref& struck = w.refs[target];
		float at[3] = { struck.pos[0], struck.pos[1], struck.pos[2] + 60.0f };
		areaBurst(sp->second, 1, at, target, -1);
	}
		logf("combat: %s strikes with %s", missile->id.c_str(), sp->second.id.c_str());
		return;
	}
	InventoryItem* wit = playerWeaponItem();
	const SpellDef* en = wit ? w.enchantmentOf(*wit) : nullptr;
	if (!en || en->type != ENCH_STRIKE)
		return;
	float charge = w.chargeOf(*wit);
	const float cost = enchantCastCost(en->cost);
	if (charge < cost)
		return;
	wit->charge = charge - cost;
	useSkill(9, 3);                       // Enchant: an enchantment cast on a strike (SKDT use 3)
	const Object* o = w.game.object(wit->id);
	for (auto& e : en->effects)
		if (e.range == 0)
			applyEffectToPlayer(e, o ? o->name : en->id);
		else
			applyEffectToActor(target, e, true, cost, 100.0f, o ? o->name : en->id);
	logf("combat: %s strikes with %s (charge %.0f)", wit->id.c_str(), en->id.c_str(), wit->charge);
}

// An NPC's or creature's enchanted weapon (or arrow) on a blow at the player: its effects land on the player (Reflect
// can send them back), its self effects on the attacker. NPCs' items keep no charge here: it always casts
void Session::npcStrikeEnchantment(int ri, const Object* item)
{
	if (!item || item->ench.empty())
		return;
	auto sp = w.game.spells.find(item->ench);
	if (sp == w.game.spells.end() || sp->second.type != ENCH_STRIKE)
		return;
	for (auto& e : sp->second.effects)
		if (e.range == 0)
			applyEffectToActor(ri, e, false, 0.0f, 100.0f, item->name);
		else
			applyEffectToPlayer(e, item->name, ri);
	float at[3] = { w.player.feet[0], w.player.feet[1], w.player.feet[2] + 60.0f };
	areaBurst(sp->second, 1, at, -1, ri);
	logf("combat: %s's %s strikes the player with %s", w.refs[ri].id.c_str(), item->id.c_str(), sp->second.id.c_str());
}

// Pickpocketing (OpenMW's reading of Morrowind): the thief's and the victim's
// (Sneak + Agility / 5 + Luck / 10) x fatigue, the victim's raised by what the item is worth
int Session::pickpocketBar(int victim, float valueTerm)
{
	const Ref& v = w.refs[victim];
	const PlayerStats& s = w.stats;
	float x = (0.2f * s.attributes[ATTR_AGILITY] + 0.1f * s.attributes[ATTR_LUCK] + s.skills[SKILL_SNEAK])
		* fatigueTerm(s.fatigue, s.fatigueMax);
	float y = (valueTerm + 0.2f * w.actorStat(victim, ATTR_AGILITY) + 0.1f * w.actorStat(victim, ATTR_LUCK) + w.actorStat(victim, SKILL_SNEAK, true))
		* fatigueTerm(v.fatigue, v.fatigueMax);
	float t = 2.0f * x - y;
	float pcSneak = (float)s.skills[SKILL_SNEAK];
	float minChance = w.game.gmstf("ipickminchance", 5), maxChance = w.game.gmstf("ipickmaxchance", 75);
	if (t < pcSneak / minChance)
		return (int)(pcSneak / minChance);
	return (int)fminf(maxChance, t);
}

bool Session::pickpocketCaught(float valueTerm)
{
	if (containerRef < 0 || w.refs[containerRef].actor < 0)
		return false;
	int roll = persuadeRoll >= 0 ? persuadeRoll : rand() % 100;       // (tests fix the die)
	return roll > pickpocketBar(containerRef, valueTerm);
}

// Seen by someone awake who noticed the player just now
int Session::crimeWitness(int except)
{
	for (int i : w.loadedActors)
	{
		const Ref& r = w.refs[i];
		if (i != except && r.type == "NPC_" && !r.dead && !r.ally && w.active(i) && w.time - r.lastSeen < 1.0f
			&& w.distanceToPlayer(i) < 2000.0f)
			return i;
	}
	return -1;
}

InventoryItem* Session::playerToolItem()
{
	for (auto& it : w.inventory)
		if (it.equipped)
			if (const Object* o = w.game.object(it.id))
				if (o->type == "LOCK" || o->type == "PROB")
					return &it;
	return nullptr;
}

// Security: a lockpick on a locked door / container, a probe on a trapped one (Morrowind's formula:
// (Security + Agility / 5 + Luck / 10) x quality x fatigue, less the lock level for picks). Each try
// uses the tool up a little; picking someone else's lock where an NPC sees it is trespassing
void Session::useTool(InventoryItem& tool)
{
	const Object* o = w.game.object(tool.id);
	if (!o || target < 0)
		return;
	Ref& r = w.refs[target];
	bool pick = o->type == "LOCK";
	if (r.type != "DOOR" && r.type != "CONT")
		return;
	if (pick ? r.lockLevel <= 0 : (r.trap.empty() || r.disarmed))
		return;
	float x;
	if (pick)
		x = lockChance(r.lockLevel, o->quality);
	else
	{
		auto trapSpell = w.game.spells.find(r.trap);
		x = trapChance(trapSpell != w.game.spells.end() ? (float)trapSpell->second.cost : 0.0f, o->quality);
	}
	if (x <= 0.0f)
	{
		notify(w.game.gmst(pick ? "slockimpossible" : "strapimpossible", "Too complex."));
		return;
	}
	// A use of the tool
	if (tool.condition < 0)
		tool.condition = o->uses > 0 ? o->uses : 25;
	bool ok = (float)(persuadeRoll >= 0 ? persuadeRoll : rand() % 100) <= x;      // (tests fix the die)
	logf("security: %s on %s (level %d), chance %d%%, %s", o->id.c_str(), r.id.c_str(), r.lockLevel, (int)x,
		ok ? "done" : "failed");
	if (ok)
	{
		if (pick)
		{
			r.lockLevel = 0;
			playSound(target, "Open Lock");
		}
		else
		{
			r.disarmed = true;
			playSound(target, "Disarm Trap");
		}
		notify(w.game.gmst(pick ? "slocksuccess" : "strapsuccess", "Success!"));
		useSkill(SKILL_SECURITY, pick ? 1 : 0);      // SKDT: 0 disarming a trap, 1 picking a lock
	}
	else
	{
		playSound(target, pick ? "Open Lock Fail" : "Disarm Trap Fail");
		notify(w.game.gmst(pick ? "slockfail" : "strapfail", "Failed."));
	}
	if (pick && w.ownedByOther(target))
	{
		int witness = crimeWitness();
		if (witness >= 0)
			crimeSeen(CRIME_TRESPASS, 0, -1), reportCrime(witness, crimeBounty(CRIME_TRESPASS, 0));
	}
	if (--tool.condition <= 0)
	{
		notify(o->name + " is used up.");
		w.removeItem(tool.id, 1);
	}
}

bool Session::springTrap(int ref)
{
	Ref& r = w.refs[ref];
	if (r.trap.empty() || r.disarmed)
		return false;
	r.disarmed = true;
	auto sp = w.game.spells.find(r.trap);
	logf("trap: %s springs %s", r.id.c_str(), r.trap.c_str());
	if (sp == w.game.spells.end())
		return false;
	playSound(ref, "Disarm Trap Fail");          // (OpenMW's sound for the trap going off)
	for (auto& e : sp->second.effects)
		applyEffectToPlayer(e, sp->second.name);
	return true;
}

void Session::takeOwned(int from, const std::string& item, int count)
{
	const Object* o = w.game.object(item);
	if (from >= 0)
		w.markStolen(item, count, w.refs[from].type == "NPC_" ? w.refs[from].idLower
			: !w.refs[from].owner.empty() ? w.refs[from].owner : w.refs[from].ownerFaction);
	else
		w.markStolen(item, count, "");
	int witness = crimeWitness();
	logf("theft: %s x%d from %s%s", item.c_str(), count, from >= 0 ? w.refs[from].id.c_str() : "?",
		witness >= 0 ? (", seen by " + w.refs[witness].id).c_str() : ", unseen");
	if (witness < 0)
		return;
	int value = o ? o->value * count : count;
	if (!npcSayTopic(witness, "Thief"))
		say(witness, "", w.game.gmst("scaughtstealingmessage", "Hey he's stealing my stuff!"));
	// Stealing from one's own faction (its goods, or a member's)
	if (from >= 0)
	{
		const Ref& src = w.refs[from];
		crimeAgainstFaction(src.ownerFaction);
		for (auto& a : w.game.actors)
			if (!src.owner.empty() && lower(a.id) == src.owner)
				crimeAgainstFaction(a.faction);
	}
	crimeSeen(CRIME_THEFT, value > 0 ? value : 1, -1);
	reportCrime(-1, crimeBounty(CRIME_THEFT, value > 0 ? value : 1));
}

// A guard who knows about the player's bounty comes over to arrest them (or, after they
// resisted, attacks)
bool Session::guardCheck(int ri, float dt)
{
	Ref& g = w.refs[ri];
	float d = w.distanceToPlayer(ri);
	if (d > 1500.0f)
		return false; // continue the ordinary package when no pursuit is active
	// The last guard to stop the player is fighting them (Resist Arrest's StartCombat): OpenMW's startCombat sends the
	// other guards after the player too
	if (arrestingGuard >= 0 && arrestingGuard != ri && w.refs[arrestingGuard].ai == AI_COMBAT && !w.refs[arrestingGuard].dead)
		w.arrestDeclined = w.bounty;
	if (w.arrestDeclined == w.bounty)
	{
		makeHostile(ri);
		return true;
	}
	float dx = w.player.feet[0] - g.pos[0], dy = w.player.feet[1] - g.pos[1];
	if (d > 170.0f)
	{
		if (g.wandering)
		{
			g.wandering = false;
			g.path.clear();
			g.repathTimer = 0.0f;
		}
		g.rot[2] = atan2f(dx, dy);
		float before[3] = {g.pos[0], g.pos[1], g.pos[2]};
		npcMoveTo(ri, w.player.feet, actorWalkSpeed(ri), dt, false);
		if (Actor* a = w.actorOf(ri))
		{
			bool moved = fabsf(g.pos[0] - before[0]) + fabsf(g.pos[1] - before[1]) + fabsf(g.pos[2] - before[2]) > 0.001f;
			if (moved) actorPlay(*w.actorsOf(ri), *a, "WalkForward", ANIM_LOOP);
			else if (a->mode == ANIM_LOOP) actorPlay(*w.actorsOf(ri), *a, "Idle", ANIM_IDLE);
		}
		w.syncActor(ri);
	}
	else
	{
		if (Actor* a = w.actorOf(ri))
			actorPlay(*w.actorsOf(ri), *a, "Idle", ANIM_IDLE);
		if (screen == SCR_NONE && messages.empty())
		{
			arrestingGuard = ri;
			g.alarmed = true;
		// OpenMW's AiPursue: the guard opens the conversation, and Greeting 0's crime lines decide: pay the fine, go to
		// jail or resist (its Choice), or, during character creation, let the theft go (PayFine takes the stolen goods
		// back and clears the bounty). The fixed arrest screen only when no greeting fits
			forceGreeting(ri);
			if (screen != SCR_DIALOGUE)
				openScreen(SCR_ARREST);
		}
	}
	return true;
}

// ---- Bartering and repairs

// Haggling (OpenMW's reading of Morrowind): how far the offer is from the price (d, percent) against the
// player's and the merchant's Mercantile, Luck and Personality (and disposition), each by fatigue
bool Session::haggleAccepted(int price, int offer)
{
	Ref& m = w.refs[barterRef];
	if (m.actor < 0 || price <= 0)
		return true;
	// OpenMW's haggle: an offer at least as good for the merchant as theirs is taken without a roll
	if (barterSell ? offer <= price : offer >= price)
		return true;
	const ActorDef& def = w.game.actors[m.actor];
	bool ok = false;
	int d = 0;
	float x = 0.0f;
	int roll = 0;
	if (!def.creature)                   // creatures never haggle
	{
		x = haggleChance(barterRef, price, offer, barterSell, &d);        // (formulas.cpp)
		roll = (persuadeRoll >= 0 ? persuadeRoll : rand() % 100) + 1;       // (tests fix the die)
		ok = roll <= x;
	}
	if (!def.creature)
		m.disposition += (int)w.game.gmstf(ok ? "ibartersuccessdisposition" : "ibarterfaildisposition", ok ? 1.0f : -1.0f);
	logf("barter: price %d offer %d: d %d, x %.0f, roll %d -> %s", price, offer, d, x, roll, ok ? "accepted" : "refused");
	if (ok)
	{
		// Mercantile, scaled by how good the bargain was: floor(100 x the difference / the larger price)
		float scale = barterSell ? floorf(100.0f * (offer - price) / offer) : floorf(100.0f * (price - offer) / price);
		if (scale > 0.0f)
			useSkill(24, 0, scale);
	}
	return ok;
}

bool Session::isMerchant(int ri)
{
	const Ref& r = w.refs[ri];
	return r.actor >= 0 && !r.dead && (w.game.actors[r.actor].services & SERVICE_BARTER) != 0;
}

bool Session::merchantTrades(int ri, const Object* o)
{
	if (!o || o->value <= 0 || o->id == "gold_001" || lower(o->id) == "gold_001")
		return false;
	unsigned services = w.game.actors[w.refs[ri].actor].services;
	const std::string& t = o->type;
	unsigned need = t == "WEAP" ? SERVICE_WEAPON : t == "ARMO" ? SERVICE_ARMOR : t == "CLOT" ? SERVICE_CLOTHING
		: t == "BOOK" ? SERVICE_BOOKS : t == "INGR" ? SERVICE_INGREDIENTS : t == "LOCK" ? SERVICE_PICKS
		: t == "PROB" ? SERVICE_PROBES : t == "LIGH" ? SERVICE_LIGHTS : t == "APPA" ? SERVICE_APPARATUS
		: t == "REPA" ? SERVICE_REPAIR_ITEMS : t == "ALCH" ? SERVICE_POTIONS : t == "MISC" ? SERVICE_MISC : 0;
	return (services & need) != 0;
}

int Session::barterPrice(int ri, int value, bool buying)
{
	if (value == 0)
		return 0;                       // OpenMW: a free thing stays free
	const Ref& r = w.refs[ri];
	const PlayerStats& s = w.stats;
	float disp = (float)w.disposition(ri);
	float pc = (disp - 50.0f + fminf(100.0f, s.skills[SKILL_MERCANTILE]) + fminf(10.0f, 0.1f * s.attributes[ATTR_LUCK])
		+ fminf(10.0f, 0.2f * s.attributes[ATTR_PERSONALITY])) * fatigueTerm(s.fatigue, s.fatigueMax);
	float npc = (fminf(100.0f, w.actorStat(ri, SKILL_MERCANTILE, true)) + fminf(10.0f, 0.1f * w.actorStat(ri, ATTR_LUCK))
		+ fminf(10.0f, 0.2f * w.actorStat(ri, ATTR_PERSONALITY))) * fatigueTerm(r.fatigue, r.fatigueMax);
	float term = buying ? 0.01f * (100.0f - 0.5f * (pc - npc)) : 0.01f * (50.0f - 0.5f * (npc - pc));
	int price = (int)(value * term);
	return price < 1 ? 1 : price;
}

// A smith's price for mending an item (OpenMW's formula): the missing condition over
// max condition / value, times fRepairMult, then bartered like a purchase
int Session::repairPrice(int ri, const InventoryItem& it)
{
	const Object* o = w.game.object(it.id);
	if (!o || o->health <= 0)
		return 0;
	float p = fmaxf(1.0f, (float)o->value);
	float r = fmaxf(1.0f, (float)(int)(o->health / p));
	int x = (int)((o->health - itemCondition(it)) / r);
	x = (int)(w.game.gmstf("frepairmult", 1.0f) * x);
	return barterPrice(ri, x < 1 ? 1 : x, true);
}

// ---- First-person view model

// Which arms / weapon / shield the view model shows and how it reacts (hits, blocks, knockdown)
void Session::viewModelUpdate(const PlayerInput& in, float dt)
{
	if (playerDead)
	{
		body.updateDead(w, dt);
		return;
	}
	if (!vm.ready)
		return;
	const Object* wpn = playerWeapon();
	InventoryItem* toolItem = werewolf ? nullptr : playerToolItem();
	if (magicReadied)
		vm.group = "Spell";
	else if (!(vm.action == VM_UNEQUIP && vm.group == "Spell"))
		vm.group = vmGroup(wpn, toolItem != nullptr);
	std::string shield;
	if (!werewolf)
		for (auto& it : w.inventory)
			if (it.equipped && w.game.object(it.id) && w.game.object(it.id)->type == "ARMO"
				&& w.game.object(it.id)->subtype == ARMO_SHIELD)
				shield = it.id;
	bool oneHanded = vm.group == "1h" || vm.group == "HH";
	bool casting = vm.action == VM_CAST;
	bool show = weaponDrawn || (vm.action == VM_UNEQUIP && vm.group != "Spell");
	vm.rebuild(w, show && !casting ? (wpn ? wpn->id : toolItem ? toolItem->id : "") : "", show && !casting && oneHanded ? shield : "");
	if (weaponDrawn && w.player.knockTimer > 0.0f && vm.action != VM_KNOCKDOWN)
		vm.play(VM_KNOCKDOWN, "KnockDown");
	if (blockUntil > w.time && vm.action == VM_IDLE && !shield.empty())
		vm.play(VM_BLOCK, "Block");
	if (!weaponDrawn && !magicReadied && vm.action == VM_IDLE)
		vm.action = VM_NONE;
	if ((weaponDrawn || magicReadied) && vm.action == VM_NONE)
		vm.action = VM_IDLE;
	bool moving = fabsf(in.moveX) + fabsf(in.moveY) > 0.2f;
	vm.update(dt, moving, !w.player.sneaking);
	// The body seen from outside: dressed as the player is, doing what they do
	if (in.togglePov && !menuOpen())
	{
		if (vanityMode)
			toggleVanityMode();
		else
			thirdPerson = !thirdPerson;
		thirdDistance = 0.0f;
		body.acting = BODY_NONE;              // a blow or cast under way when the view changes starts afresh
	}
	previewFace = screen == SCR_RACE;          // character creation: the face being chosen
	if (thirdPerson || previewFace || screen == SCR_INVENTORY)
	{
		bool showWeapon = weaponDrawn || (vm.action == VM_UNEQUIP && vm.group != "Spell") || screen == SCR_INVENTORY;
		body.rebuild(w, showWeapon);
		float moveSpeed = w.player.sneaking ? w.player.runSpeed * w.player.sneakFactor
			: in.fast ? w.player.runSpeed : w.player.walkSpeed;
		float speed = sqrtf(in.moveX * in.moveX + in.moveY * in.moveY) * moveSpeed * w.player.loadSpeed;
		// The arms do what the first-person ones do: a blow by the weapon's NPC group (a lockpick or probe swings as a
		// one-handed weapon), a cast by its first effect's range, as NPCs do (npcCastSpell)
		BodyAct act;
		std::string transition;
		act.group = !wpn && toolItem ? "Attack1h" : attackGroup(wpn);
		act.action = vm.action == VM_WINDUP ? BODY_WINDUP : vm.action == VM_FOLLOW ? BODY_STRIKE : BODY_NONE;
		if (vm.action == VM_EQUIP || vm.action == VM_UNEQUIP)
		{
			act.action = vm.action == VM_EQUIP ? BODY_EQUIP : BODY_UNEQUIP;
			transition = vm.group + (vm.action == VM_EQUIP ? "Eq" : "Uneq");
			act.group = transition.c_str();
		}
		if (vm.action == VM_CAST)
		{
			int range = castDef.effects.empty() ? 0 : castDef.effects[0].range;
			act.action = BODY_CAST;
			act.group = range == 2 ? "CastTarget" : range == 1 ? "CastTouch" : "CastSelf";
		}
		act.charge = vm.charge;
		act.speed = vm.speed;
		act.strength = blowStrength;
		act.stance = vm.group == "Bow" || vm.group == "Throw" ? "1h" : vm.group == "Xbow" ? "2c" : vm.group.c_str();
		body.update(w, dt, speed, w.player.swimming, w.player.sneaking, showWeapon || magicReadied, act);
	}
}
