#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "audio.h"
#include "linear.h"
#include "log.h"
#include "renderer.h"
#include "remote_assist.h"
#include "screens.h"
#include "session.h"

// ---- names

static const char* kAttrKeys[8] = { "sattributestrength", "sattributeintelligence", "sattributewillpower",
	"sattributeagility", "sattributespeed", "sattributeendurance", "sattributepersonality", "sattributeluck" };

static const char* kAttrFallback[8] = { "Strength", "Intelligence", "Willpower", "Agility", "Speed",
	"Endurance", "Personality", "Luck" };

static const char* kSkillKeys[27] = { "sskillblock", "sskillarmorer", "sskillmediumarmor", "sskillheavyarmor",
	"sskillbluntweapon", "sskilllongblade", "sskillaxe", "sskillspear", "sskillathletics", "sskillenchant",
	"sskilldestruction", "sskillalteration", "sskillillusion", "sskillconjuration", "sskillmysticism",
	"sskillrestoration", "sskillalchemy", "sskillunarmored", "sskillsecurity", "sskillsneak", "sskillacrobatics",
	"sskilllightarmor", "sskillshortblade", "sskillmarksman", "sskillmercantile", "sskillspeechcraft",
	"sskillhandtohand" };

static const char* kSpecKeys[3] = { "sspecializationcombat", "sspecializationmagic", "sspecializationstealth" };

static u32 compassColor(int hue, int saturation, int brightness, int alpha)
{
	float h = (hue % 360) / 60.0f, s = saturation / 100.0f, v = brightness / 100.0f;
	float c = v * s, x = c * (1.0f - fabsf(fmodf(h, 2.0f) - 1.0f)), m = v - c;
	float r = 0, g = 0, b = 0;
	if (h < 1) r = c, g = x;
	else if (h < 2) r = x, g = c;
	else if (h < 3) g = c, b = x;
	else if (h < 4) g = x, b = c;
	else if (h < 5) r = x, b = c;
	else r = c, b = x;
	return C2D_Color32((u8)roundf((r + m) * 255), (u8)roundf((g + m) * 255),
		(u8)roundf((b + m) * 255), (u8)roundf(alpha * 2.55f));
}

std::string attrName(const World& w, int i)
{
	return i >= 0 && i < 8 ? w.game.gmst(kAttrKeys[i], kAttrFallback[i]) : "?";
}

std::string skillName(const World& w, int i)
{
	return i >= 0 && i < 27 ? w.game.gmst(kSkillKeys[i], kSkillKeys[i] + 6) : "?";
}

std::string specName(const World& w, int i)
{
	return i >= 0 && i < 3 ? w.game.gmst(kSpecKeys[i]) : "?";
}

void header(const std::string& title, const std::string& note)
{
	uiCaption(title, note);
}

int buttonRow(const std::vector<std::string>& labels, int& focus, float y, float h)
{
	const UiInput& in = uiIn();
	int n = labels.size();
	if (n == 0)
		return -1;
	if (in.down & KEY_RIGHT) focus = (focus + 1) % n;
	if (in.down & KEY_LEFT) focus = (focus + n - 1) % n;
	if (focus >= n) focus = n - 1;
	float bw = (312.0f - (n - 1) * 4.0f) / n;
	int hit = -1;
	for (int i = 0; i < n; i++)
		if (uiButton(4 + i * (bw + 4), y, bw, h, labels[i], i == focus))
			hit = i;
	return hit;
}

// ---- item grids (Morrowind's inventory look)

UiGridItem gridItem(const Object* o, const std::string& id, int count, bool equipped)
{
	u32 flags = (equipped ? UIGRID_EQUIPPED : 0) | (o && o->magic ? UIGRID_MAGIC : 0);
	return { o ? o->iconIx : -1, count, flags, o ? o->name : id };
}

// Morrowind's inventory filters: All, Weapon, Apparel, Magic, Misc
const char* kTabs[5] = { "All", "Weapon", "Apparel", "Magic", "Misc" };

bool inTab(const Object* o, int tab)
{
	if (tab == 0 || !o)
		return true;
	bool weapon = o->type == "WEAP", apparel = o->type == "ARMO" || o->type == "CLOT";
	bool magic = o->magic || o->type == "ALCH" || o->scroll;
	switch (tab)
	{
	case 1: return weapon;
	case 2: return apparel;
	case 3: return magic;
	default: return !weapon && !apparel && !magic;
	}
}

// The selected item's name, and its weight and value on the right
void itemInfo(const Object* o, float y, const std::string& extra)
{
	if (!o)
		return;
	char buf[64];
	snprintf(buf, sizeof(buf), "Wt %.1f  Val %d", o->weight, o->value);
	std::string right = extra.empty() ? std::string(buf) : extra;
	float rw = uiTextWidth(right, 0.42f);
	std::string name = o->name;
	while (name.size() > 3 && uiTextWidth(name, 0.5f) > 300 - rw)
		name = name.substr(0, name.size() - 4) + "...";
	uiText(6, y, 0.5f, col::header, name);
	uiTextRight(314, y + 2, 0.42f, col::textDim, right);
}

// ---- top screen overlay

static const GameData::ExitRoute* nearestExit(const Session& s, float* distance = nullptr)
{
	const World& w = s.w;
	if (w.current < 0 || !w.cells[w.current].interior) return nullptr;
	auto found = w.game.exitRoutes.find(w.cells[w.current].file);
	if (found == w.game.exitRoutes.end()) return nullptr;
	const GameData::ExitRoute* best = nullptr;
	float bestDist = 1e30f;
	for (auto& route : found->second)
	{
		if (s.exitGuideCell == w.cells[w.current].file && !s.exitGuideDestination.empty()
			&& route.exit != s.exitGuideDestination) continue;
		float dx = route.pos[0] - w.player.feet[0], dy = route.pos[1] - w.player.feet[1];
		float d = sqrtf(dx * dx + dy * dy);
		if (d < bestDist) { best = &route; bestDist = d; }
	}
	if (distance) *distance = bestDist;
	return best;
}

// A player's explicit quest waypoint is projected only when its ground is in a loaded outdoor
// cell. This keeps distant or uncertain positions on the bottom map, not floating over the 3D view.
static const MapNote* nearbyQuestPin(World& w, float* ground)
{
	if (w.trackedQuest.empty() || w.current < 0 || w.cells[w.current].interior) return nullptr;
	const MapNote* best = nullptr;
	float bestD2 = 1000.0f * 1000.0f;
	for (MapNote& note : w.mapNotes)
	{
		if (note.quest != w.trackedQuest || !note.cell.empty()) continue;
		float dx = note.x - w.player.feet[0], dy = note.y - w.player.feet[1];
		float d2 = dx * dx + dy * dy;
		if (d2 >= bestD2) continue;
		float z = note.groundZ;
		if (z <= -1e29f)
			for (LoadedCell* cell : w.loaded)
			{
				float hit;
				if (collisionFloor(cell->cell.collision, note.x, note.y, w.player.feet[2] + 2048.0f,
					w.player.feet[2] - 2048.0f, &hit) && hit > z) z = hit;
			}
		if (z > -1e29f) note.groundZ = z;
		if (z > -1e29f) { best = &note; bestD2 = d2; *ground = z; }
	}
	return best;
}

static const MapNote* nearestTrackedPin(Session& s, float* distance)
{
	World& w = s.w;
	if (w.trackedQuest.empty() || w.current < 0) return nullptr;
	bool exterior = !w.cells[w.current].interior && s.mapNoteScope() == "@exterior";
	std::string scope = s.mapNoteScope();
	const MapNote* best = nullptr;
	float bestD2 = 1e30f;
	for (const MapNote& note : w.mapNotes)
	{
		if (note.quest != w.trackedQuest) continue;
		bool inScope = exterior ? note.cell.empty() || note.cell == scope : note.cell == scope;
		if (!inScope) continue;
		float dx = note.x - w.player.feet[0], dy = note.y - w.player.feet[1];
		float d2 = dx * dx + dy * dy;
		if (d2 >= bestD2) continue;
		bestD2 = d2;
		best = &note;
	}
	if (best) *distance = sqrtf(bestD2);
	return best;
}

// Manual pins take precedence. A chosen generated lead guides across the exterior
// or inside its own room; without a choice, only nearby leads guide automatically.
static const Session::QuestHint* nearestQuestLead(Session& s, float* distance)
{
	World& w = s.w;
	if (w.trackedQuest.empty() || w.current < 0) return nullptr;
	s.refreshQuestHints();
	bool exterior = !w.cells[w.current].interior;
	if (w.trackedLeadQuest == w.trackedQuest && w.trackedLeadStage == w.getJournal(w.trackedQuest)
		&& w.trackedLeadIndex >= 0 && w.trackedLeadIndex < (int)s.questHints.size())
	{
		const Session::QuestHint& chosen = s.questHints[w.trackedLeadIndex];
		if (w.trackedLeadId == chosen.id && w.trackedLeadCell == chosen.cell
			&& (exterior ? chosen.cell.empty() : lower(chosen.cell) == lower(w.cellName())))
		{
			*distance = hypotf(chosen.pos[0] - w.player.feet[0], chosen.pos[1] - w.player.feet[1]);
			return &chosen;
		}
	}
	const Session::QuestHint* best = nullptr;
	float bestD2 = 1200.0f * 1200.0f;
	for (const Session::QuestHint& hint : s.questHints)
	{
		if (exterior ? !hint.cell.empty() : lower(hint.cell) != lower(w.cellName())) continue;
		float dx = hint.pos[0] - w.player.feet[0], dy = hint.pos[1] - w.player.feet[1];
		float d2 = dx * dx + dy * dy;
		if (d2 >= bestD2 || fabsf(hint.pos[2] - w.player.feet[2]) > 600.0f) continue;
		best = &hint;
		bestD2 = d2;
	}
	if (best) *distance = sqrtf(bestD2);
	return best;
}

// Keep the world overlay small: choose at most three nearby spell detections, then project
// those same refs independently for each stereo eye. A short cache avoids scanning the
// loaded cells and casting visibility rays twice per rendered frame.
static void scanDetectMarkers(Session& s)
{
	s.detectMarkerCount = 0;
	s.detectMarkerCell = s.w.current;
	s.detectMarkersNextScan = s.w.time + 0.25f;
	if (!s.detectMarkersEnabled || s.w.current < 0) return;
	const float spellRange[3] = { s.w.effectTotal(64) * 22.0f, s.w.effectTotal(65) * 22.0f,
		s.w.effectTotal(66) * 22.0f };
	if (spellRange[0] <= 0 && spellRange[1] <= 0 && spellRange[2] <= 0) return;
	const float limits[3] = { 256.0f, 512.0f, 1024.0f };
	const float limit = limits[std::max(0, std::min(2, s.detectMarkerRange))];
	struct Candidate { float d2; int ref, kind; };
	std::vector<Candidate> near;
	s.w.forLoadedRefs([&](int i) {
		const Ref& r = s.w.refs[i];
		if (!r.visible() || r.pickedUp) return;
		float dx = r.pos[0] - s.w.player.feet[0], dy = r.pos[1] - s.w.player.feet[1];
		float dz = r.pos[2] - s.w.player.feet[2];
		float d2 = dx * dx + dy * dy + dz * dz;
		if (d2 > limit * limit) return;
		int kind = 0;
		if (spellRange[0] > 0 && d2 < spellRange[0] * spellRange[0]
			&& r.actor >= 0 && !r.dead && s.w.game.actors[r.actor].creature) kind = 1;
		bool enchanted = r.obj && !r.obj->ench.empty();
		bool key = r.idLower.compare(0, 4, "key_") == 0 || r.idLower.find("_key") != std::string::npos;
		if ((!enchanted && spellRange[1] > 0) || (!key && spellRange[2] > 0))
			for (const ContentItem& item : r.contents)
			{
				if (!enchanted && spellRange[1] > 0)
				{
					const Object* o = s.w.game.object(item.second);
					enchanted = o && !o->ench.empty();
				}
				if (!key && spellRange[2] > 0)
				{
					std::string id = lower(item.second);
					key = id.compare(0, 4, "key_") == 0 || id.find("_key") != std::string::npos;
				}
				if (enchanted && key) break;
			}
		if (!kind && spellRange[1] > 0 && d2 < spellRange[1] * spellRange[1] && enchanted) kind = 2;
		if (!kind && spellRange[2] > 0 && d2 < spellRange[2] * spellRange[2] && key) kind = 3;
		if (kind) near.push_back({ d2, i, kind });
	});
	std::sort(near.begin(), near.end(), [](const Candidate& a, const Candidate& b) { return a.d2 < b.d2; });
	float eye[3] = { s.w.player.feet[0], s.w.player.feet[1], playerEyeZ(s.w.player) };
	for (const Candidate& c : near)
	{
		if (s.detectMarkerCount == 3) break;
		const Ref& r = s.w.refs[c.ref];
		float point[3] = { r.pos[0], r.pos[1], r.hasBox ? (r.boxMin[2] + r.boxMax[2]) * 0.5f : r.pos[2] + 24.0f };
		bool hidden = false;
		if (s.detectMarkersOccluded)
			for (LoadedCell* cell : s.w.loaded)
			{
				float hit;
				if (collisionRaycast(cell->cell.collision, eye, point, &hit) && hit < 0.92f)
				{ hidden = true; break; }
			}
		if (!hidden) s.detectMarkers[s.detectMarkerCount++] = { c.ref, c.kind };
	}
}

// A small native HUDMarkers-style overlay. Work only from loaded references and keep the
// raycast budget to the two nearest visible candidates, once every 0.4 seconds.
static void scanNearbyMarkers(Session& s)
{
	s.nearbyMarkerCount = 0;
	s.nearbyMarkerCell = s.w.current;
	s.nearbyMarkersNextScan = s.w.time + 0.4f;
	if (s.w.current < 0 || (!s.nearbyActors && !s.nearbyDoors && !s.nearbyLoot && !s.nearbyHarvest)) return;
	const float limit = s.nearbyRange ? 512.0f : 256.0f;
	struct Candidate { float d2; int ref, kind; };
	std::vector<Candidate> near;
	s.w.forLoadedRefs([&](int i) {
		const Ref& r = s.w.refs[i];
		if (!r.visible() || r.pickedUp) return;
		int kind = 0;
		if (s.nearbyActors && r.actor >= 0 && !r.dead) kind = 4;
		else if (s.nearbyDoors && r.obj && r.obj->type == "DOOR") kind = 5;
		else if (s.nearbyHarvest && r.obj && ((r.obj->type == "CONT"
			&& (r.obj->organic || r.idLower.rfind("rock_", 0) == 0))
			|| r.obj->type == "INGR")) kind = 7;
		else if (s.nearbyLoot && r.obj && r.obj->iconIx >= 0)
		{
			const std::string& type = r.obj->type;
			if (type == "MISC" || type == "WEAP" || type == "ARMO" || type == "CLOT"
				|| type == "ALCH" || type == "BOOK" || type == "LIGH"
				|| type == "APPA" || type == "LOCK" || type == "PROB" || type == "REPA") kind = 6;
		}
		if (!kind) return;
		float dx = r.pos[0] - s.w.player.feet[0], dy = r.pos[1] - s.w.player.feet[1];
		float dz = r.pos[2] - s.w.player.feet[2];
		float d2 = dx * dx + dy * dy + dz * dz;
		if (d2 > limit * limit || d2 < 24.0f * 24.0f) return;
		near.push_back({ d2, i, kind });
	});
	std::sort(near.begin(), near.end(), [](const Candidate& a, const Candidate& b) { return a.d2 < b.d2; });
	float eye[3] = { s.w.player.feet[0], s.w.player.feet[1], playerEyeZ(s.w.player) };
	float cy = cosf(s.w.player.yaw), sy = sinf(s.w.player.yaw);
	float cp = cosf(s.w.player.pitch), sp = sinf(s.w.player.pitch);
	int casts = 0;
	for (const Candidate& c : near)
	{
		if (s.nearbyMarkerCount == 2) break;
		const Ref& r = s.w.refs[c.ref];
		float point[3] = { r.pos[0], r.pos[1], r.hasBox ? (r.boxMin[2] + r.boxMax[2]) * 0.5f : r.pos[2] + 24.0f };
		float dx = point[0] - eye[0], dy = point[1] - eye[1];
		float forward = dx * sy + dy * cy;
		float dz = point[2] - eye[2];
		float depth = forward * cp + dz * sp;
		if (depth <= 16.0f) continue;
		float sx = 200.0f + (dx * cy - dy * sy) * 207.85f / depth;
		float syScreen = 120.0f - (dz * cp - forward * sp) * 207.85f / depth;
		if (sx < 30 || sx > 370 || syScreen < 35 || syScreen > 200) continue;
		bool duplicate = false;
		for (int j = 0; j < s.detectMarkerCount; j++)
			if (s.detectMarkers[j].ref == c.ref) duplicate = true;
		if (duplicate) continue;
		if (++casts > 6) break;
		bool hidden = false;
		for (LoadedCell* cell : s.w.loaded)
		{
			float hit;
			if (collisionRaycast(cell->cell.collision, eye, point, &hit) && hit < 0.92f)
			{
				// Mineable rocks are baked into cell collision. A ray to their centre
				// meets the rock's own front face before it reaches that centre.
				bool targetSurface = c.kind == 7 && r.obj && r.obj->type == "CONT" && r.hasBox;
				if (targetSurface)
					for (int k = 0; k < 3; k++)
					{
						float at = eye[k] + (point[k] - eye[k]) * hit;
						if (at < r.boxMin[k] - 8.0f || at > r.boxMax[k] + 8.0f)
							targetSurface = false;
					}
				if (!targetSurface) { hidden = true; break; }
			}
		}
		if (!hidden) s.nearbyMarkers[s.nearbyMarkerCount++] = { c.ref, c.kind };
	}
}

// Nine-pixel silhouettes keep nearby labels distinguishable without reading them or loading icon textures.
static void drawNearbyIcon(float x, float y, int kind, u32 color)
{
	if (kind == 4) // person
	{
		uiRect(x + 3, y, 3, 3, color);
		uiRect(x + 1, y + 4, 7, 2, color);
		uiRect(x + 2, y + 6, 5, 3, color);
	}
	else if (kind == 5) // doorway
	{
		uiRect(x + 1, y, 7, 1, color);
		uiRect(x + 1, y + 1, 1, 8, color);
		uiRect(x + 7, y + 1, 1, 8, color);
		uiRect(x + 5, y + 5, 1, 1, color);
	}
	else if (kind == 6) // loose item
	{
		uiRect(x + 4, y, 1, 1, color);
		uiRect(x + 3, y + 1, 3, 1, color);
		uiRect(x + 2, y + 2, 5, 1, color);
		uiRect(x + 1, y + 3, 7, 3, color);
		uiRect(x + 2, y + 6, 5, 1, color);
		uiRect(x + 3, y + 7, 3, 1, color);
		uiRect(x + 4, y + 8, 1, 1, color);
	}
	else if (kind == 7) // plant or ore
	{
		uiRect(x + 4, y + 3, 1, 6, color);
		uiRect(x + 2, y + 1, 4, 2, color);
		uiRect(x + 1, y + 3, 3, 2, color);
		uiRect(x + 5, y + 4, 3, 2, color);
	}
}

void Session::drawSubtitles()
{
	if (!subtitlesEnabled && subtitleSpoken) return; // Text-only/missing voice lines stay readable.
	if (w.time >= subtitleUntil || subtitle.empty()) return;
	std::vector<std::string> lines = uiWrap(subtitle, 380, 0.5f);
	float lh = uiLineHeight(0.5f);
	float top = 236 - lines.size() * lh;
	uiRect(4, top - 2, 392, lines.size() * lh + 4, C2D_Color32(0, 0, 0, 220));
	for (size_t i = 0; i < lines.size(); i++)
		uiTextCentered(200, top + i * lh, 0.5f, col::header, lines[i]);
}

void Session::drawTop()
{
	if (screen == SCR_GUIDEBOOK) { drawGuidebookTop(); return; }
	questCompassHudArtDrawn = false;
	questCompassHudPlacesDrawn = 0;
	questCompassHudY = questCompassHudWidth = 0.0f;
	if (screen == SCR_INVENTORY)
	{
		uiTextCentered(200, 6, 0.5f, col::header, w.stats.name);
		drawSubtitles();
		return;
	}
	// Blind obscures the world in both eyes; inventory and the HUD remain
	// usable so the player can remove the item or cast a cure.
	drawPrecipitation();
	float blind = fmaxf(0.0f, fminf(100.0f, w.effectTotal(47)));
	if (blind > 0.0f)
		uiRect(0, 0, 400, 240, C2D_Color32(0, 0, 0, (u8)lroundf(blind * 2.55f)));
	if (!hudVisible && !menuOpen())
	{
		if (fade > 0.0f)
			uiRect(0, 0, 400, 240, C2D_Color32(0, 0, 0, (u8)(fminf(fade, 1.0f) * 255)));
		drawSubtitles();
		return;
	}
	const UiInput& in = uiIn();
	(void)in;
	// (aimShift: in 3D, the crosshair and the label sit at the depth of what's aimed at)
	float ax = aimShift;
	if (!indicators.empty())
	{
		// both eyes draw them; the time moves on once a frame (the left eye's pass)
		static u64 last = 0;
		u64 now = osGetTime();
		float dt = last && hudEye == 0 ? fminf(0.1f, (now - last) / 1000.0f) : 0.0f;
		if (hudEye == 0)
			last = now;
		drawIndicators(dt);
	}
	if (!menuOpen())
	{
		// Tiny circular aim dot, with a dark rim for pale skies and bright interiors.
		uiCircle(200 + ax, 120, 2.5f, C2D_Color32(0, 0, 0, 210));
		uiCircle(200 + ax, 120, 1.5f, C2D_Color32(255, 255, 255, 245));
	}
	if (!menuOpen() && exitGuideEnabled)
	{
		float distance;
		const GameData::ExitRoute* route = nearestExit(*this, &distance);
		if (route && distance <= (exitGuideLongRange ? 999.0f : 40.0f))
		{
			float dx = route->pos[0] - w.player.feet[0], dy = route->pos[1] - w.player.feet[1];
			float dz = route->pos[2] + 32.0f - playerEyeZ(w.player);
			float cy = cosf(w.player.yaw), sy = sinf(w.player.yaw);
			float cp = cosf(w.player.pitch), sp = sinf(w.player.pitch);
			float forward = dx * sy + dy * cy;
			float depth = forward * cp + dz * sp;
			float side = dx * cy - dy * sy;
			float up = dz * cp - forward * sp;
			if (depth > 8.0f)
			{
				const float focal = 207.85f; // 240px high top screen, vertical FOV 60 degrees
				float sx = 200.0f + side * focal / depth + rendererStereoPixels(depth, hudStereoEye) - hudBaseOffset;
				float syScreen = 120.0f - up * focal / depth;
				if (sx >= 18 && sx <= 382 && syScreen >= 25 && syScreen <= 209)
				{
					uiRect(sx - 2, syScreen - 2, 5, 5, C2D_Color32(0, 0, 0, 190));
					uiRect(sx - 1, syScreen - 1, 3, 3, col::header);
					uiTextCentered(sx, syScreen + 4, 0.35f, col::header, "Exit");
				}
			}
		}
	}
	if (!menuOpen() && detectMarkersEnabled)
	{
		detectMarkersDrawn = 0;
		if (w.current != detectMarkerCell || w.time >= detectMarkersNextScan)
			scanDetectMarkers(*this);
		for (int i = 0; i < detectMarkerCount; i++)
		{
			const DetectMarker& marker = detectMarkers[i];
			if (marker.ref < 0 || marker.ref >= (int)w.refs.size()) continue;
			const Ref& r = w.refs[marker.ref];
			if (!r.visible()) continue;
			float dx = r.pos[0] - w.player.feet[0], dy = r.pos[1] - w.player.feet[1];
			float dz = (r.hasBox ? (r.boxMin[2] + r.boxMax[2]) * 0.5f : r.pos[2] + 24.0f) - playerEyeZ(w.player);
			float cy = cosf(w.player.yaw), sy = sinf(w.player.yaw);
			float cp = cosf(w.player.pitch), sp = sinf(w.player.pitch);
			float forward = dx * sy + dy * cy;
			float depth = forward * cp + dz * sp;
			if (depth <= 16.0f) continue;
			float side = dx * cy - dy * sy, up = dz * cp - forward * sp;
			float sx = 200.0f + side * 207.85f / depth + rendererStereoPixels(depth, hudStereoEye) - hudBaseOffset;
			float syScreen = 120.0f - up * 207.85f / depth;
			if (sx < 18 || sx > 382 || syScreen < 25 || syScreen > 209) continue;
			detectMarkersDrawn++;
			u32 color = marker.kind == 1 ? C2D_Color32(230, 120, 60, 255)
				: marker.kind == 2 ? C2D_Color32(120, 150, 255, 255) : C2D_Color32(250, 230, 90, 255);
			uiRect(sx - 4, syScreen - 4, 9, 9, C2D_Color32(0, 0, 0, 190));
			if (detectMarkerStyle == 1)
			{
				uiRect(sx, syScreen - 3, 1, 1, color);
				uiRect(sx - 1, syScreen - 2, 3, 1, color);
				uiRect(sx - 2, syScreen - 1, 5, 3, color);
				uiRect(sx - 1, syScreen + 2, 3, 1, color);
				uiRect(sx, syScreen + 3, 1, 1, color);
			}
			else if (detectMarkerStyle == 2)
			{
				uiRect(sx - 2, syScreen - 3, 5, 1, color);
				uiRect(sx - 3, syScreen - 2, 1, 5, color);
				uiRect(sx + 3, syScreen - 2, 1, 5, color);
				uiRect(sx - 2, syScreen + 3, 5, 1, color);
			}
			else uiRect(sx - 2, syScreen - 2, 5, 5, color);
		}
	}
	if (!menuOpen() && (nearbyActors || nearbyDoors || nearbyLoot || nearbyHarvest))
	{
		if (w.current != nearbyMarkerCell || w.time >= nearbyMarkersNextScan)
			scanNearbyMarkers(*this);
		for (int i = 0; i < nearbyMarkerCount; i++)
		{
			const DetectMarker& marker = nearbyMarkers[i];
			if (marker.ref < 0 || marker.ref >= (int)w.refs.size()) continue;
			if (marker.ref == target) continue; // the crosshair already names this object
			const Ref& r = w.refs[marker.ref];
			if (!r.visible()) continue;
			float dx = r.pos[0] - w.player.feet[0], dy = r.pos[1] - w.player.feet[1];
			float dz = (r.hasBox ? (r.boxMin[2] + r.boxMax[2]) * 0.5f : r.pos[2] + 24.0f) - playerEyeZ(w.player);
			float cy = cosf(w.player.yaw), sy = sinf(w.player.yaw);
			float cp = cosf(w.player.pitch), sp = sinf(w.player.pitch);
			float forward = dx * sy + dy * cy;
			float depth = forward * cp + dz * sp;
			if (depth <= 16.0f) continue;
			float side = dx * cy - dy * sy, up = dz * cp - forward * sp;
			float sx = 200.0f + side * 207.85f / depth + rendererStereoPixels(depth, hudStereoEye) - hudBaseOffset;
			float syScreen = 120.0f - up * 207.85f / depth;
			if (sx < 30 || sx > 370 || syScreen < 35 || syScreen > 200) continue;
			std::string name = marker.kind == 4 && r.actor >= 0 ? w.game.actors[w.refs[marker.ref].actor].name
				: r.obj ? r.obj->name : "";
			if (name.empty()) name = marker.kind == 5 ? "Door" : marker.kind == 6 ? "Item"
				: marker.kind == 7 ? "Plant" : "Actor";
			while (name.size() > 3 && uiTextWidth(name, 0.37f) > 108.0f)
				name = name.substr(0, name.size() - 4) + "...";
			float width = uiTextWidth(name, 0.37f) + 25.0f;
			float left = sx - width * 0.5f;
			u32 tint = marker.kind == 4 ? col::header : marker.kind == 5 ? col::link
				: marker.kind == 7 ? C2D_Color32(137, 205, 121, 255) : col::text;
			uiRect(left - 1, syScreen - 19, width + 2, 16, col::border);
			uiRect(left, syScreen - 18, width, 14, col::panel);
			drawNearbyIcon(left + 4, syScreen - 16, marker.kind, tint);
			uiText(left + 17, syScreen - 18, 0.37f, tint, name);
			uiRect(sx - 5, syScreen - 5, 11, 11, col::border);
			uiRect(sx - 4, syScreen - 4, 9, 9, col::panel);
			drawNearbyIcon(sx - 4, syScreen - 4, marker.kind, tint);
		}
	}
	if (!menuOpen())
	{
		float ground;
		if (const MapNote* note = nearbyQuestPin(w, &ground))
		{
			float dx = note->x - w.player.feet[0], dy = note->y - w.player.feet[1];
			float dz = ground + 80.0f - playerEyeZ(w.player);
			float cy = cosf(w.player.yaw), sy = sinf(w.player.yaw);
			float cp = cosf(w.player.pitch), sp = sinf(w.player.pitch);
			float forward = dx * sy + dy * cy;
			float depth = forward * cp + dz * sp;
			if (depth > 16.0f)
			{
				float side = dx * cy - dy * sy, up = dz * cp - forward * sp;
				float sx = 200.0f + side * 207.85f / depth + rendererStereoPixels(depth, hudStereoEye) - hudBaseOffset;
				float syScreen = 120.0f - up * 207.85f / depth;
				if (sx >= 18 && sx <= 382 && syScreen >= 25 && syScreen <= 209)
				{
					uiRect(sx - 3, syScreen - 3, 7, 7, C2D_Color32(0, 0, 0, 180));
					uiRect(sx - 1, syScreen - 1, 3, 3, col::link);
					uiTextCentered(sx, syScreen + 4, 0.35f, col::link, "Quest");
				}
			}
		}
	}
	if (target >= 0 && !menuOpen())
	{
		// (a long name, "Hut Door - Ald-ruhn, Tiras Sadus: General Merchandise", wraps over lines inside the screen)
		std::vector<std::string> lines = targetPopupLines(target);
		float lh = uiLineHeight(0.55f), tw = 0.0f;
		for (auto& l : lines)
			tw = fmaxf(tw, uiTextWidth(l, 0.55f));
		float h = lines.size() * lh + 2;
		uiRect(200 + ax - tw / 2 - 6, 132, tw + 12, h + 2, col::border);
		uiRect(200 + ax - tw / 2 - 5, 133, tw + 10, h, col::panel);
		for (size_t i = 0; i < lines.size(); i++)
			uiTextCentered(200 + ax, 134 + i * lh, 0.55f, w.ownedByOther(target) ? col::health : col::text, lines[i]);
	}
	// Notices, each wrapped to the screen's width ("Release Identification has been removed from your inventory."
	// ran off it)
	float y = 4;
	notesRight = 0.0f;
	// (while a menu pauses the world, short of the "Paused" label in the top right corner)
	float notesW = worldPaused() ? 384 - uiTextWidth("Paused", 0.5f) - 16 : 384;
	if (pcLinkHudVisible && remoteAssistLinkState() != 0) notesW = fminf(notesW, 310.0f);
	for (auto& n : notes)
		for (auto& line : uiWrap(n.text, notesW, 0.5f))
		{
			float tw = uiTextWidth(line, 0.5f);
			uiRect(4, y, tw + 8, 16, C2D_Color32(0, 0, 0, 150));
			uiText(8, y, 0.5f, col::header, line);
			notesRight = fmaxf(notesRight, 8 + tw);
			y += 18;
		}
	// Reproduce the selected pack's bearing scale from its converted place table.
	// The 3DS width keeps the original composition but leaves room for notices.
	if (w.current >= 0 && compassLocationCell != w.current)
	{
		compassLocationCell = w.current;
		compassLocationName = w.cellName();
		compassLocationUntil = w.time + 5.0f;
	}
	if (screen == SCR_NONE && hudVisible && questCompassEnabled && notes.empty() && w.current >= 0)
	{
		loadMapLocationStyles();
		// Keep the bearing strip centered and scale every mark with it. Text stays
		// near its previous size so cardinal directions remain readable on hardware.
		const float compassScale = 0.72f * compassAppearance.scale / 100.0f;
		const float barW = roundf(fminf(380.0f, 330.0f * compassScale)), barH = roundf(23.0f * compassScale);
		const float barX = (400.0f - barW) * 0.5f;
		const float barY = compassAppearance.bottom ? 218.0f - barH : 8.0f;
		const float labelY = compassAppearance.bottom ? barY - 16.0f : barY + barH + 1.0f;
		const float textScale = fminf(1.35f, fmaxf(0.90f, compassScale / 0.84f));
		const u32 barTint = C2D_Color32(255, 255, 255, (u8)roundf(compassAppearance.barAlpha * 2.55f));
		const u32 placeTint = compassColor(compassAppearance.iconHue, compassAppearance.iconSaturation,
			compassAppearance.iconBrightness, compassAppearance.markerAlpha);
		const u32 questTint = compassColor(compassAppearance.questHue, compassAppearance.questSaturation,
			compassAppearance.questBrightness, compassAppearance.markerAlpha);
		questCompassHudY = barY;
		questCompassHudWidth = barW;
		const float centerX = barX + barW * 0.5f;
		questCompassHudArtDrawn = uiArt("art/compass/compass_bar.t3x", 600, 40,
			barX, barY, barW, barH, barTint);
		if (!questCompassHudArtDrawn)
		{
			uiRect(barX, barY, barW, barH, C2D_Color32(22, 16, 10, (u8)(compassAppearance.barAlpha * 255 / 100)));
		}
		const float halfFov = 3.14159265f * 0.6f; // source mod's FOV_RANGE
		auto bearingX = [&](float angle) {
			float diff = angle - w.player.yaw;
			while (diff > 3.14159265f) diff -= 6.2831853f;
			while (diff < -3.14159265f) diff += 6.2831853f;
			return fabsf(diff) <= halfFov ? centerX + diff / halfFov * (barW * 0.5f - 5.0f * compassScale) : -1.0f;
		};
		const u32 dim = C2D_Color32(180, 167, 143, 210);
		for (int i = 0; i < 16; ++i)
		{
			if ((i & 1) == 0) continue; // the eight compass labels occupy these bearings
			float x = bearingX(i * 3.14159265f / 8.0f);
			if (x < barX + 6 * compassScale || x > barX + barW - 6 * compassScale) continue;
			if (!uiArt("art/compass/notch.t3x", 2, 10, x - compassScale,
				barY + 9 * compassScale, 2 * compassScale, 7 * compassScale))
				uiRect(x, barY + 10 * compassScale, 1, 6 * compassScale, dim);
		}
		const char* letters[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
		for (int i = 0; i < 8; ++i)
		{
			float x = bearingX(i * 3.14159265f / 4.0f);
			if (x >= barX + 11 * compassScale && x <= barX + barW - 11 * compassScale)
				uiTextCentered(x, barY + 2, ((i & 1) ? 0.39f : 0.46f) * textScale,
					(i & 1) ? dim : col::header, letters[i]);
		}
		if (!uiArt("art/compass/notch_major.t3x", 2, 24, centerX - compassScale,
			barY + 2 * compassScale, 2 * compassScale, 13 * compassScale))
			uiRect(centerX, barY + 2 * compassScale, 1, 5 * compassScale, col::link);
		if (!w.cells[w.current].interior && compassAppearance.markerAlpha > 0)
		{
			struct PlaceBearing { const CompassPlace* place; float x, size, rank; };
			PlaceBearing bearings[72];
			int bearingCount = 0;
			for (const CompassPlace& place : compassPlaces)
			{
				float dx = place.x - w.player.feet[0], dy = place.y - w.player.feet[1];
				float dist = sqrtf(dx * dx + dy * dy);
				float near = place.style == 1 ? 5000.0f : 1000.0f;
				float far = place.style == 1 ? 40000.0f : 25000.0f;
				if (dist < near || dist > far) continue;
				float x = bearingX(atan2f(dx, dy));
				float size = roundf((place.style == 1 ? 22.0f : 14.0f) * compassScale);
				if (x < barX + size * 0.5f || x > barX + barW - size * 0.5f) continue;
				if (bearingCount < 72)
					bearings[bearingCount++] = { &place, x, size, dist / far };
			}
			std::sort(bearings, bearings + bearingCount, [](const PlaceBearing& a, const PlaceBearing& b) {
				return a.rank < b.rank;
			});
			float drawnX[5] = {}, drawnSize[5] = {};
			int drawn = 0;
			const CompassPlace* centered = nullptr;
			float centeredOffset = 0.07f;
			for (int i = 0; i < bearingCount && drawn < 5; ++i)
			{
				const CompassPlace& place = *bearings[i].place;
				float x = bearings[i].x, size = bearings[i].size;
				bool crowded = false;
				for (int j = 0; j < drawn; ++j)
					if (fabsf(x - drawnX[j]) < (size + drawnSize[j]) * 0.5f + 4.0f * compassScale) crowded = true;
				if (crowded) continue;
				std::string file = "art/compass/";
				if (place.style == 1) file += "cities/";
				file += place.icon + ".t3x";
				if (!uiArt(file, place.style == 1 ? 64 : 32, place.style == 1 ? 64 : 32,
					x - size * 0.5f, barY + (barH - size) * 0.5f, size, size, placeTint))
					uiRect(x - 2 * compassScale, barY + 9 * compassScale,
						5 * compassScale, 5 * compassScale, placeTint);
				drawnX[drawn] = x;
				drawnSize[drawn++] = size;
				questCompassHudPlacesDrawn++;
				float diff = fabsf(atan2f(place.x - w.player.feet[0], place.y - w.player.feet[1]) - w.player.yaw);
				if (diff > 3.14159265f) diff = 6.2831853f - diff;
				if (diff < centeredOffset)
				{
					centeredOffset = diff;
					centered = &place;
				}
			}
			if (centered && compassAppearance.cityNames)
				uiTextCentered(centerX, labelY, 0.42f, placeTint, centered->name);
		}
		float distance = 0.0f;
		const MapNote* note = nearestTrackedPin(*this, &distance);
		const QuestHint* lead = note ? nullptr : nearestQuestLead(*this, &distance);
		if ((note || lead) && compassAppearance.markerAlpha > 0)
		{
			float dx = (note ? note->x : lead->pos[0]) - w.player.feet[0];
			float dy = (note ? note->y : lead->pos[1]) - w.player.feet[1];
			float x = bearingX(atan2f(dx, dy));
			if (x >= 0.0f)
			{
				const float marker = roundf(18 * compassScale);
				if (!uiArt("art/compass/quest_marker.t3x", 64, 64,
					x - marker * 0.5f, barY + (barH - marker) * 0.5f, marker, marker, questTint))
				{
					uiRect(x - 4 * compassScale, barY + 7 * compassScale,
						8 * compassScale, 3 * compassScale, questTint);
					uiRect(x - compassScale, barY + 4 * compassScale,
						2 * compassScale, 9 * compassScale, questTint);
				}
			}
		}
		bool discovery = compassAppearance.discovery && w.time < compassDiscoveryUntil && !compassDiscoveryName.empty();
		bool location = compassAppearance.locationLabel && w.time < compassLocationUntil && !compassLocationName.empty();
		if (discovery || location)
		{
			const std::string& name = discovery ? compassDiscoveryName : compassLocationName;
			const float y = compassAppearance.bottom ? 52.0f : barY + barH + 25.0f;
			float width = fminf(380.0f, uiTextWidth(name, 0.43f) + 20.0f);
			uiRect(200 - width * 0.5f, y - 2, width, discovery ? 34 : 18, C2D_Color32(0, 0, 0, 145));
			if (discovery) uiTextCentered(200, y, 0.36f, col::textDim, "Discovered");
			uiTextCentered(200, y + (discovery ? 14 : 0), 0.43f, col::header, name);
		}
	}
	// Sneaking and nobody has noticed: Morrowind's sneak eye by the crosshair
	if (hidden && !menuOpen())
	{
		auto eye = w.game.art.hud.find("sneak");
		if (eye == w.game.art.hud.end() || !uiArt(eye->second.file, eye->second.w, eye->second.h, 170, 158, 20, 20))
			uiTextCentered(200, 158, 0.45f, col::header, "(hidden)");
	}
	// Minimal wind-up line at the bottom-left, clear of the central enemy bar and aim.
	if (attackCharge >= 0.0f && !menuOpen())
	{
		float y = 234;
		if (w.time < subtitleUntil && !subtitle.empty())
			y = fminf(y, 230 - uiWrap(subtitle, 380, 0.5f).size() * uiLineHeight(0.5f));
		uiRect(7, y - 1, 46, 4, C2D_Color32(0, 0, 0, 190));
		uiRect(8, y, 44, 2, col::select);
		uiRect(8, y, roundf(44 * fmaxf(0.0f, fminf(1.0f, attackCharge))), 2, col::header);
	}
	// Health of whoever was hit last
	if (enemyRef >= 0 && w.time < enemyUntil && w.active(enemyRef))
	{
		const Ref& e = w.refs[enemyRef];
		uiRect(150, 222, 100, 10, C2D_Color32(0, 0, 0, 170));
		uiRect(151, 223, 98 * fmaxf(0.0f, e.health) / fmaxf(1.0f, e.healthMax), 8, col::health);
	}
	if (hurtFlash > 0.0f)
		uiRect(0, 0, 400, 240, C2D_Color32(200, 0, 0, (u8)(hurtFlash * 90)));
	// The selected item's or spell's tooltip
	if (menuOpen() && !tip.empty())
	{
		const float scale = 0.45f, lh = uiLineHeight(scale);
		float tw = 0.0f;
		for (auto& l : tip)
			tw = fmaxf(tw, uiTextWidth(l.first, l.second == col::header ? 0.52f : scale));
		tw = fminf(tw, 380.0f);
		float th = tip.size() * lh + 8, x = 200 - tw / 2 - 8, y = 120 - th / 2;
		uiRect(x - 1, y - 1, tw + 18, th + 2, col::border);
		uiRect(x, y, tw + 16, th, C2D_Color32(0, 0, 0, 215));
		for (size_t i = 0; i < tip.size(); i++)
			uiTextCentered(200, y + 4 + i * lh, tip[i].second == col::header ? 0.52f : scale, tip[i].second, tip[i].first);
	}
	// set by the bottom screen each frame; kept until both eyes have drawn it (clearing it after the first
	// pass left the tooltip in one eye only)
	if (hudEye == hudEyes - 1)
		tip.clear();
	// A menu has stopped the world (both eyes draw it: it comes from the screen, not from a timer)
	if (worldPaused())
	{
		float pw = uiTextWidth("Paused", 0.5f);
		uiRect(396 - pw - 12, 4, pw + 10, 16, C2D_Color32(0, 0, 0, 150));
		uiTextRight(392, 4, 0.5f, col::header, "Paused");
	}
	// A small top-screen signal remains visible while playing or in menus.
	// It never shows the receiver address or the pairing token.
	int link = pcLinkHudVisible ? remoteAssistLinkState() : 0;
	if (link)
	{
		float y = worldPaused() ? 24.0f : 4.0f;
		u32 tint = link == 2 ? C2D_Color32(82, 217, 142, 255)
			: link == 1 ? C2D_Color32(255, 189, 84, 255) : C2D_Color32(238, 99, 92, 255);
		const char* label = link == 2 ? "LIVE" : link == 1 ? "LINK" : "PC!";
		uiRect(346, y, 50, 16, C2D_Color32(0, 0, 0, 170));
		uiRect(351, y + 5, 6, 6, tint);
		uiTextRight(391, y + 1, 0.34f, tint, label);
	}
	// Breath under water: a bar that empties, then drowning
	if (breath >= 0.0f)
	{
		float full = w.game.gmstf("fholdbreathtime", 20.0f);
		uiRect(150, 8, 100, 8, C2D_Color32(0, 0, 0, 150));
		uiRect(151, 9, 98 * fmaxf(0.0f, breath) / fmaxf(1.0f, full), 6, C2D_Color32(120, 170, 230, 220));
		uiTextCentered(200, 18, 0.4f, breath > 0.0f ? col::text : col::health, breath > 0.0f ? "Breath" : "Drowning!");
	}
	if (fade > 0.0f)
		uiRect(0, 0, 400, 240, C2D_Color32(0, 0, 0, (u8)(fminf(fade, 1.0f) * 255)));
	if (wantName)
		uiTextCentered(200, 110, 0.6f, col::header, "Enter your name");
	drawSubtitles();
}

// ---- bottom screen

void Session::drawBottom(bool cachedHudChrome)
{
	if (!cachedHudChrome)
		uiRect(0, 0, 320, 240, C2D_Color32(10, 8, 6, 255));
	if (!messages.empty())
	{
		drawMessage();
		return;
	}
	switch (screen)
	{
	case SCR_NONE: if (hudVisible) drawHud(cachedHudChrome); break;
	case SCR_DIALOGUE: drawDialogue(); break;
	case SCR_BOOK: drawBook(); break;
	case SCR_CONTAINER: drawContainer(); break;
	case SCR_INVENTORY: drawInventory(); break;
	case SCR_JOURNAL: drawJournal(); break;
	case SCR_STATS: drawStats(); break;
	case SCR_RACE: drawRace(); break;
	case SCR_CLASS_METHOD: drawClassMethod(); break;
	case SCR_CLASS_LIST: drawClassList(); break;
	case SCR_CLASS_QUIZ: drawClassQuiz(); break;
	case SCR_CLASS_RESULT: drawClassResult(); break;
	case SCR_CLASS_CREATE: drawClassCreate(); break;
	case SCR_BIRTH: drawBirth(); break;
	case SCR_REVIEW: drawReview(); break;
	case SCR_REST: drawRest(); break;
	case SCR_LEVELUP: drawLevelUp(); break;
	case SCR_END: drawEnd(); break;
	case SCR_BARTER: drawBarter(); break;
	case SCR_DEATH: drawDeath(); break;
	case SCR_TRAVEL: drawTravel(); break;
	case SCR_MAP: drawMap(); break;
	case SCR_MAGIC: drawMagic(); break;
	case SCR_SPELLS: drawSpells(); break;
	case SCR_ARREST: drawArrest(); break;
	case SCR_TRAINING: drawTraining(); break;
	case SCR_PERSUADE: drawPersuade(); break;
	case SCR_ALCHEMY: drawAlchemy(); break;
	case SCR_SPELLMAKE: drawSpellmaking(); break;
	case SCR_ENCHANT: drawEnchanting(); break;
	case SCR_RECHARGE: drawRecharge(); break;
	case SCR_OPTIONS: drawOptions(); break;
	case SCR_DISPLAY_LOOK: drawDisplayLook(); break;
	case SCR_PC_LINK: drawPcLink(); break;
	case SCR_CONTROLS: drawControls(); break;
	case SCR_MODS: drawMods(); break;
	case SCR_PLUGINS: drawPlugins(); break;
	case SCR_PACKS: drawPacks(); break;
	case SCR_PACK_ORDER: drawPackOrder(); break;
	case SCR_CONSOLE: drawConsole(); break;
	case SCR_PHYSICS: drawPhysics(); break;
	case SCR_VOICE: drawVoice(); break;
	case SCR_MARKERS: drawMarkers(); break;
	case SCR_NEARBY_MARKERS: drawNearbyMarkers(); break;
	case SCR_QUEST_TARGETS: drawQuestTargets(); break;
	case SCR_EXITS: drawExitRoutes(); break;
	case SCR_COMPLETIONIST: drawCompletionist(); break;
	case SCR_PERFECTIONIST: drawPerfectionist(); break;
	case SCR_REPAIR: drawRepair(); break;
	case SCR_SAVES: drawSaves(); break;
	case SCR_GAMEMENU: drawGameMenu(); break;
	case SCR_GUIDEBOOK: drawGuidebook(); break;
	default: break;
	}
}

// The four quick keys as small slots above the buttons (Up, Right, Down, Left): the item's icon or the spell's
// first letters; a tap uses the slot as its D-pad press does
void Session::drawQuickStrip()
{
	static const char* dirs[4] = { "U", "R", "D", "L" };
	for (int k = 0; k < 4; k++)
	{
		float x = 190 + k * 19, y = 192;
		const std::string& q = w.stats.quickKeys[k];
		bool isSpell = q.compare(0, 6, "magic:") == 0 && q.compare(0, 11, "magic:item:") != 0;
		std::string id = q.compare(0, 4, "inv:") == 0 ? q.substr(4) : q.compare(0, 11, "magic:item:") == 0 ? q.substr(11)
			: q.compare(0, 6, "magic:") == 0 ? q.substr(6) : q;
		const Object* o = q.empty() || isSpell ? nullptr : w.game.object(id);
		uiRect(x, y, 16, 16, col::panel);
		if (!q.empty() && !(o && uiIcon(o->iconIx, x, y, 16.0f)))
		{
			std::string name = isSpell ? (w.game.spells.count(id) ? w.game.spells[id].name : id) : o ? o->name : id;
			uiTextCentered(x + 8, y + 8 - uiLineHeight(0.34f) / 2, 0.34f, isSpell ? col::link : col::textDim, name.substr(0, 3));
		}
		uiFrame(x, y, 16, 16);
		uiText(x + 1, y - 1, 0.3f, col::textOver, dirs[k]);
		if (uiHit(x, y, 16, 16) && w.controlsEnabled && !playerDead)
			useQuickKey(k);
	}
}

void Session::drawHudHeading() const
{
	const PlayerStats& s = w.stats;
	std::string sub;
	for (auto& r : w.game.races)
		if (lower(r.id) == lower(s.race))
			sub = r.name;
	if (const ClassDef* c = w.playerClass())
		sub += " " + c->name;
	header(s.name, sub);
}

unsigned Session::hudTabs() const
{
	const bool enabled[] = {
		bool(w.menusEnabled & MENU_INVENTORY), (w.menusEnabled & MENU_MAGIC) || !w.game.chargen,
		!w.journal.empty(), !w.game.map.file.empty() && ((w.menusEnabled & MENU_MAP) || !w.game.chargen),
		bool(w.menusEnabled & MENU_STATS), !wantName
	};
	unsigned mask = 0;
	for (unsigned i = 0; i < 6; ++i)
		if (enabled[i]) mask |= 1u << i;
	return mask;
}

int Session::drawHudTabs(unsigned enabled) const
{
	static const std::string labels[] = { "Items", "Magic", "Journal", "Map", "Stats", "Saves" };
	int hit = -1;
	for (int i = 0; i < 6; ++i)
		if (uiButton(2 + i * 53, 208, 51, 28, labels[i], false, enabled & (1u << i)))
			hit = i;
	return hit;
}

void Session::drawHud(bool cachedChrome)
{
	if (!cachedChrome) drawHudHeading();
	const PlayerStats& s = w.stats;

	// Health, magicka, fatigue (Morrowind's colours), the numbers inside the bars
	float cur[3] = { s.health, s.magicka, s.fatigue }, max[3] = { s.healthMax, s.magickaMax, s.fatigueMax };
	u32 colors[3] = { col::health, col::magicka, col::fatigue };
	for (int i = 0; i < 3; i++)
	{
		float y = 27 + i * 15;
		uiBar(6, y, 174, 12, max[i] > 0 ? cur[i] / max[i] : 0, colors[i]);
		char buf[32];
		snprintf(buf, sizeof(buf), "%d/%d", (int)cur[i], (int)max[i]);
		uiTextCentered(93, y + 6 - uiLineHeight(0.36f) / 2, 0.36f, col::textPressed, buf);
	}

	// Weapon and spell, as the boxes by Morrowind's bars
	const InventoryItem* weapon = nullptr;
	for (auto& it : w.inventory)
		if (it.equipped)
			if (const Object* o = w.game.object(it.id))
				if (o->type == "WEAP")
					weapon = &it;
	const Object* wo = !werewolf && weapon ? w.game.object(weapon->id) : nullptr;
	float by = 75;
	uiRect(6, by, 36, 36, col::panel);
	if (!(wo && uiIcon(wo->iconIx, 8, by + 2)))
		uiTextCentered(24, by + 18 - uiLineHeight(0.36f) / 2, 0.36f, col::textDim,
			wo ? wo->name.substr(0, 3) : werewolf ? "Claw" : "Fist");
	uiFrame(6, by, 36, 36);
	uiText(48, by + 1, 0.42f, col::text, wo ? wo->name : werewolf ? "Werewolf claws" : "Hand-to-hand");
	const bool itemSpell = s.selectedSpell.compare(0, 5, "item:") == 0;
	const Object* magicItem = itemSpell ? w.game.object(s.selectedSpell.substr(5)) : nullptr;
	auto spellIt = w.game.spells.find(s.selectedSpell);
	const SpellDef* readySpell = spellIt == w.game.spells.end() ? nullptr : &spellIt->second;
	std::string spell = magicItem ? magicItem->name : readySpell ? readySpell->name : "";
	int spellIcon = magicItem ? magicItem->iconIx : -1;
	if (readySpell && !readySpell->effects.empty())
	{
		auto effect = w.game.magicEffects.find(readySpell->effects[0].effect);
		if (effect != w.game.magicEffects.end()) spellIcon = effect->second.iconIx;
	}
	if (uiHit(47, by + 18, 12, 17)) cycleSpell(-1);
	if (uiHit(167, by + 18, 12, 17)) cycleSpell(1);
	uiText(48, by + 18, 0.40f, col::link, "<");
	if (spellIcon >= 0) uiIcon(spellIcon, 61, by + 18, 16);
	float spellX = spellIcon >= 0 ? 80 : 62;
	while (spell.size() > 3 && uiTextWidth(spell, 0.40f) > 164 - spellX)
		spell = spell.substr(0, spell.size() - 4) + "...";
	uiText(spellX, by + 18, 0.40f, spell.empty() ? col::textDim : col::link, spell.empty() ? "No spell" : spell);
	uiText(168, by + 18, 0.40f, col::link, ">");

	// Messages
	float y = 116;
	for (auto& n : notes)
	{
		for (auto& line : uiWrap(n.text, 174, 0.42f))
		{
			if (y > 164)
				break;
			uiText(6, y, 0.42f, col::text, line);
			y += uiLineHeight(0.42f);
		}
	}

	// Minimap: tap it for the map
	bool mapOk = !w.game.map.file.empty() && ((w.menusEnabled & MENU_MAP) || !w.game.chargen);
	drawMapView(186, 26, 128, 128, 1.0f, false, w.current >= 0 && w.cells[w.current].interior);
	if (mapOk && uiHit(186, 26, 128, 128))
		openScreen(SCR_MAP);
	uiTextCentered(250, 156, 0.38f, col::textDim, w.cellName().size() > 26 ? w.cellName().substr(0, 25) + "..." : w.cellName());
	if (showCellBorders && w.current >= 0 && !w.cells[w.current].interior)
	{
		int gx = (int)floorf(w.player.feet[0] / 8192.0f), gy = (int)floorf(w.player.feet[1] / 8192.0f);
		uiTextCentered(250, 169, 0.35f, col::link, "Cell " + std::to_string(gx) + ", " + std::to_string(gy));
	}

	const bool physicsHud = heldPhysics >= 0 || physicsCanMove(target);
	if (target >= 0 && !physicsHud)
	{
		// two lines for a long name, a little smaller and higher, and the attack hint below them moves down
		float s = 0.45f;
		std::vector<std::string> use = targetPromptLines(target, &s);
		promptRows = (int)use.size();
		float lh = uiLineHeight(s);
		for (size_t i = 0; i < use.size(); i++)
			uiText(6, (use.size() > 1 ? 166 : 172) + i * lh, s, col::link, use[i]);
	}
	else
		promptRows = 1;
	if (w.fightingEnabled && !physicsHud)
	{
		bool xbox = g_controlLayout == CONTROLS_XBOX;
		std::string hint = w.stats.selectedSpell.empty() ? (xbox ? "R: attack (hold to wind up)" : "X: attack (hold to wind up)")
			: std::string(xbox ? "R: attack   L: cast " : "X: attack   Y: cast ") + w.game.spells[w.stats.selectedSpell].name;
		// Leave the quick key strip (from x 190) clear
		while (hint.size() > 3 && uiTextWidth(hint, 0.38f) > 180)
			hint = hint.substr(0, hint.size() - 4) + "...";
		uiText(6, promptRows > 1 ? 192 : 190, 0.38f, col::textDim, hint);
	}
	drawQuickStrip();
	uiTextCentered(250, 168, 0.38f, col::textDim, dateText());
	bool exitPanelShown = false;
	if (exitGuideEnabled && w.bounty <= 0)
	{
		float distance;
		if (const GameData::ExitRoute* route = nearestExit(*this, &distance))
		{
			exitPanelShown = true;
			std::string label = "Exit: " + route->exit + "  " + std::to_string((int)distance) + "u";
			if (uiButton(188, 176, 124, 15, label))
			{
				exitRouteList = UiList();
				openScreen(SCR_EXITS);
			}
		}
	}
	questCompassShown = false;
	questCompassDistance = 0.0f;
	if (!exitPanelShown && questCompassEnabled)
	{
		float distance = 0.0f;
		const MapNote* note = nearestTrackedPin(*this, &distance);
		const QuestHint* lead = note ? nullptr : nearestQuestLead(*this, &distance);
		if (note || lead)
		{
			float x = note ? note->x : lead->pos[0], y = note ? note->y : lead->pos[1];
			bool local = note ? !note->cell.empty() : !lead->cell.empty();
			float dx = x - w.player.feet[0], dy = y - w.player.feet[1];
			float forward = dx * sinf(w.player.yaw) + dy * cosf(w.player.yaw);
			float side = dx * cosf(w.player.yaw) - dy * sinf(w.player.yaw);
			std::string direction = distance < 64.0f ? "Here" : forward < -0.5f * distance ? "Back"
				: side > 0.5f * distance ? "Right" : side < -0.5f * distance ? "Left" : "Ahead";
			questCompassShown = true;
			questCompassDistance = distance;
			if (uiButton(188, 176, 124, 15, std::string(note ? "Quest " : "Lead ") + direction + " " + std::to_string((int)distance) + "u"))
			{
				openScreen(SCR_MAP);
				mapLocal = local;
				if (mapLocal && localSize > 0.0f && localMapCell == (w.cells[w.current].interior ? w.current : -2))
				{
				mapCX = (x - localMin[0]) / localSize * 256.0f;
				mapCY = (localMin[1] + localSize - y) / localSize * 256.0f;
					mapViewSet = true;
				}
				else if (!mapLocal && w.game.map.unitsPerPixel > 0.0f)
				{
					const MapDef& map = w.game.map;
					mapCX = (x - map.originX) / map.unitsPerPixel;
					mapCY = map.height - (y - map.originY) / map.unitsPerPixel;
					mapViewSet = true;
				}
			}
		}
	}
	detectPanelShown = false;
	if (!exitPanelShown && !questCompassShown && detectPanelEnabled && detectMarkersEnabled && detectMarkerCount > 0)
	{
		int ref = detectMarkers[0].ref;
		if (ref >= 0 && ref < (int)w.refs.size() && w.refs[ref].visible())
		{
			std::string label = targetLabel(ref) + "  " + std::to_string((int)w.distanceToPlayer(ref)) + "u";
			detectPanelShown = true;
			if (uiButton(188, 176, 124, 15, label)) openScreen(SCR_MARKERS);
		}
	}
	if (heldPhysics >= 0)
	{
		if (uiButton(6, 176, 74, 18, "Drop")) physicsRelease(false);
		if (uiButton(84, 176, 74, 18, "Throw")) physicsRelease(true);
	}
	else if (physicsCanMove(target))
	{
		if (uiButton(6, 176, 74, 18, "Grab")) physicsGrab(target);
	}
	if (w.bounty > 0)
		uiTextRight(314, 181, 0.4f, col::health, "Bounty " + std::to_string(w.bounty));
	char perf[64];
	snprintf(perf, sizeof(perf), "%.0f fps", fps);
	uiTextRight(314, 194, 0.34f, col::textDim, perf);

	if (!cachedChrome)
	{
		static const Screen screens[] = { SCR_INVENTORY, SCR_MAGIC, SCR_JOURNAL, SCR_MAP, SCR_STATS, SCR_SAVES };
		const int hit = drawHudTabs(hudTabs());
		if (hit == 5)
		{
			forgetSavesList();
			saveList = savesList(dataDir);
		}
		if (hit >= 0) openScreen(screens[hit]);
	}
}

// START: the game menu (Morrowind's Esc menu)
void Session::toggleGameMenu()
{
	if (screen == SCR_GUIDEBOOK)
	{
		guidebook.remember();guidebook.saveState();uiTransientArtFree();
		closeScreen();openScreen(SCR_GAMEMENU);return;
	}
	if (screen == SCR_GAMEMENU)
		closeScreen();
	else if (screen == SCR_NONE && messages.empty() && !dlg.open && !wantName)
	{
		openScreen(SCR_GAMEMENU);
		playSound(-1, "Menu Click");
	}
}

void Session::drawGameMenu()
{
	header("Menu", w.cellName());
	const UiInput& in = uiIn();
	// OpenMW's getRestEnabled: EnableRest has run, or character creation has finished (CharGenState -1)
	auto cg = w.globals.find("chargenstate");
	bool rest = (w.menusEnabled & MENU_REST) || !w.game.chargen || (cg != w.globals.end() && cg->second == -1.0f);
	std::vector<std::string> labels = { "Return to game", "Save / Load", w.game.gmst("srestmenuxbox", "Rest / Wait"),
		w.game.gmst("soptions", "Options"), "Mobile Guidebook", "Save and quit" };
	bool enabled[6] = { true, !wantName, rest, true, true, pendingMenus.empty() };
	int n = labels.size();
	if (in.down & KEY_DOWN) focus = (focus + 1) % n;
	if (in.down & KEY_UP) focus = (focus + n - 1) % n;
	int hit = -1;
	for (int i = 0; i < n; i++)
		if (uiButton(38, 29 + i * 34, 244, 29, labels[i], i == focus, enabled[i]))
			hit = i;
	if (hit == 0 || (in.down & KEY_B))
		closeScreen();
	else if (hit == 1)
	{
		forgetSavesList();
		saveList = savesList(dataDir);
		closeScreen();
		openScreen(SCR_SAVES);
	}
	else if (hit == 2)
	{
		closeScreen();
		openRest(false);
	}
	else if (hit == 3)
	{
		closeScreen();
		focus = 0;
		openScreen(SCR_OPTIONS);
	}
	else if (hit == 5)
	{
		save();
		wantQuit = true;
	}
	else if (hit == 4) openGuidebook();
}

// Options: 3D, difficulty, effects and music volume (D-pad up / down picks, left / right or a tap on the
// bar sets); kept in settings.txt
void Session::drawOptions()
{
	header(w.game.gmst("soptions", "Options"));
	const UiInput& in = uiIn();
	if (uiButton(244, 3, 72, 20, "Display") || (in.down & KEY_X))
	{
		closeScreen(); openScreen(SCR_DISPLAY_LOOK); return;
	}
	// focus: 0..2 bars, 3..5 toggles, 11..12 heavy load/casting, 6..10 bottom buttons
	if (in.down & KEY_DOWN) focus = focus >= 11 ? 6 : focus >= 6 ? 0 : focus >= 3 ? 11 : focus + 1;
	else if (in.down & KEY_UP) focus = focus == 0 ? 6 : focus >= 11 ? 3 : focus >= 6 ? 11 : focus >= 3 ? 2 : focus - 1;
	else if (focus >= 11 && (in.down & (KEY_LEFT | KEY_RIGHT))) focus = focus == 11 ? 12 : 11;
	else if (focus >= 3 && focus <= 5 && (in.down & KEY_RIGHT)) focus = focus == 5 ? 3 : focus + 1;
	else if (focus >= 3 && focus <= 5 && (in.down & KEY_LEFT)) focus = focus == 3 ? 5 : focus - 1;
	bool changed = false;
	const char* names[3] = { "Difficulty", "Effects volume", "Music volume" };
	int* vals[3] = { &difficulty, &effectsVolume, &musicVolume };
	const int lo[3] = { -100, 0, 0 }, hi[3] = { 100, 100, 150 }, step[3] = { 10, 10, 10 };
	for (int i = 0; i < 3; i++)
	{
		float y = 32 + i * 38;
		uiText(20, y, 0.45f, i == focus ? col::header : col::text,
			names[i] + std::string(": ") + std::to_string(*vals[i]) + (i == 2 ? "% (max 150%)" : ""));
		float bx = 20, bw = 280, by = y + 18;
		uiRect(bx, by, bw, 8, col::panel);
		uiFrame(bx, by, bw, 8);
		float f = (float)(*vals[i] - lo[i]) / (hi[i] - lo[i]);
		uiRect(bx + f * bw - 4, by - 5, 8, 18, col::header);
		int v = *vals[i];
		if (i == focus && (in.down & KEY_LEFT)) v -= step[i];
		if (i == focus && (in.down & KEY_RIGHT)) v += step[i];
		if (in.touching && in.touchY >= by - 8 && in.touchY <= by + 16 && in.touchX >= bx - 6 && in.touchX <= bx + bw + 6)
		{
			focus = i;
			v = lo[i] + (int)roundf(fmaxf(0.0f, fminf(1.0f, (in.touchX - bx) / bw)) * (hi[i] - lo[i]) / step[i]) * step[i];
		}
		v = v < lo[i] ? lo[i] : v > hi[i] ? hi[i] : v;
		if (v != *vals[i])
		{
			*vals[i] = v;
			changed = true;
		}
	}
	const char* stereo = stereoMode == STEREO_OFF ? "3D: Off" : "3D: On";
	if (uiButton(4, 150, 100, 24, stereo, focus == 3) || (focus == 3 && (in.down & KEY_A)))
	{
		stereoMode = stereoMode == STEREO_OFF ? STEREO_ON : STEREO_OFF;
		changed = true;
	}
	// Combat: vanilla, or Glancing Blows and Crits (misses glance, crits; the same average damage)
	const char* rules = combatMode == COMBAT_GBAC ? "Glance+Crit" : "Vanilla hits";
	if (uiButton(110, 150, 100, 24, rules, focus == 4) || (focus == 4 && (in.down & KEY_A)))
	{
		combatMode = combatMode == COMBAT_GBAC ? COMBAT_VANILLA : COMBAT_GBAC;
		notify(combatMode == COMBAT_GBAC ? "Glancing blows and crits: misses glance for half damage, strong hits can crit."
			: "Vanilla combat.");
		changed = true;
	}
	// Hit & Miss Indicators: damage numbers and misses by the crosshair
	if (uiButton(216, 150, 100, 24, hitIndicators ? "Numbers: On" : "Numbers: Off", focus == 5)
		|| (focus == 5 && (in.down & KEY_A)))
	{
		hitIndicators = !hitIndicators;
		notify(hitIndicators ? "Hit and miss numbers on." : "Hit and miss numbers off.");
		changed = true;
	}
	if (uiButton(4, 180, 154, 22, overloadedCrawl ? "Heavy load: Crawl" : "Heavy load: Stop", focus == 11)
		|| (focus == 11 && (in.down & KEY_A)))
	{
		overloadedCrawl = !overloadedCrawl;
		notify(overloadedCrawl ? "Overencumbered movement: very slow."
			: "Overencumbered movement: stopped.");
		changed = true;
	}
	if (uiButton(162, 180, 154, 22, quickCasting ? "Quick casting: On" : "Quick casting: Off", focus == 12)
		|| (focus == 12 && (in.down & KEY_A)))
	{
		quickCasting = !quickCasting;
		notify(quickCasting ? "Magic button casts directly."
			: "Magic button readies hands; attack casts. Press magic again to lower hands.");
		changed = true;
	}
	if (changed)
	{
		audioSetScales(effectsVolume / 100.0f, musicVolume / 100.0f);
		saveSettings();
	}
	if (titleMode)
	{
		// The title can edit the same settings, but the world-dependent Mods and Bug It pages
		// are available once a game is loaded.
		int b = -1;
		const char* row[3] = { "Controls", "Credits", "Back" };
		for (int i = 0; i < 3; ++i)
			if (uiButton(4 + i * 105, 208, 102, 28, row[i], focus == 6 + i)) b = i;
		if (focus >= 6 && focus <= 8 && (in.down & KEY_RIGHT)) focus = focus == 8 ? 6 : focus + 1;
		else if (focus >= 6 && focus <= 8 && (in.down & KEY_LEFT)) focus = focus == 6 ? 8 : focus - 1;
		if (b == 0) { titleControlsFromMain = false; closeScreen(); openScreen(SCR_CONTROLS); }
		else if (b == 1)
		{
			if (playMovie("mw_credits")) closeScreen();
			else notify("The credits movie is missing from this data pack.");
		}
		else if (b == 2 || (in.down & KEY_B)) closeScreen();
		return;
	}
	// Controls, Mods, Bug It, Credits, Close
	int b = -1;
	const char* row[5] = { "Controls", "Mods", "Bug It", "Credits", "Close" };
	for (int i = 0; i < 5; i++)
		if (uiButton(4 + i * 63, 208, 60, 28, i == 4 ? w.game.gmst("sclose", "Close") : row[i], focus == 6 + i)
			|| (focus == 6 + i && (in.down & KEY_A)))
			b = i;
	if (focus >= 6 && focus <= 10 && (in.down & KEY_RIGHT)) focus = focus == 10 ? 6 : focus + 1;
	else if (focus >= 6 && focus <= 10 && (in.down & KEY_LEFT)) focus = focus == 6 ? 10 : focus - 1;
	if (b == 0)
	{
		closeScreen();
		openScreen(SCR_CONTROLS);
	}
	else if (b == 1)
	{
		modsCatalogPage = true; modsMorePage = false;
		closeScreen();
		openScreen(SCR_MODS);
	}
	else if (b == 2)
	{
		closeScreen();
		openScreen(SCR_PC_LINK);
	}
	else if (b == 3)
	{
		// Morrowind's credits are its movie (Video\mw_credits.bik): data converted without it keeps Options open and
		// says so, rather than dropping back into the game as if the button did nothing
		if (playMovie("mw_credits"))
			closeScreen();
		else
			notify("The credits movie is missing: Video\\mw_credits.bik was not converted with the game data.");
	}
	else if (b == 4 || (in.down & KEY_B))
		closeScreen();
}

void Session::drawDisplayLook()
{
	header("Display / Look");
	const UiInput& in = uiIn();
	if (in.down & KEY_DOWN) focus = (focus + 1) % 6;
	if (in.down & KEY_UP) focus = (focus + 5) % 6;
	bool changed = false;
	int* values[] = { &g_lookSpeed, &gammaPercent };
	const int lo[] = {25, 80}, hi[] = {300, 180};
	const char* labels[] = {"Look speed", "Gamma"};
	for (int i = 0; i < 2; ++i)
	{
		float y = 32 + i * 38;
		uiText(12, y, 0.43f, col::header, std::string(labels[i]) + ": " + std::to_string(*values[i]) + "%");
		int value = *values[i];
		if (focus == i && (in.down & KEY_LEFT)) value -= 5;
		if (focus == i && (in.down & KEY_RIGHT)) value += 5;
		const int tx = in.touching ? in.touchX : in.tapX;
		const int ty = in.touching ? in.touchY : in.tapY;
		if ((in.touching || in.tapped) && ty >= y + 12 && ty < y + 31)
		{
			focus = i;
			value = lo[i] + (int)roundf(fmaxf(0.0f, fminf(1.0f, (tx - 16) / 288.0f)) * (hi[i] - lo[i]) / 5) * 5;
		}
		value = std::max(lo[i], std::min(hi[i], value));
		if (value != *values[i]) { *values[i] = value; changed = true; }
		uiRect(16, y + 17, 288, 6, col::panel); uiFrame(16, y + 17, 288, 6);
		uiRect(16 + 288.0f * (value - lo[i]) / (hi[i] - lo[i]) - 3, y + 13, 6, 14, col::header);
	}
	bool* toggles[] = { &g_invertY, &subtitlesEnabled, &dynamicView };
	const char* names[] = {"Invert vertical look", "Subtitles", "Dynamic exterior view"};
	for (int i = 0; i < 3; ++i)
		if (uiButton(12, 112 + i * 28, 296, 24,
			std::string(names[i]) + (*toggles[i] ? ": On" : ": Off"), focus == i + 2))
		{ *toggles[i] = !*toggles[i]; changed = true; }
	if (changed) saveSettings();
	if (uiButton(12, 208, 296, 28, "Back", focus == 5) || (in.down & KEY_B))
	{ closeScreen(); openScreen(SCR_OPTIONS); }
}

static void modListScrollBar(int& first, int total, int visible, float y, float height);
static void modListSwipe(int& first, float& drag, int total, int visible, float y, float height, float rowHeight);

void Session::drawMods()
{
	header("Mods");
	const UiInput& in = uiIn();
	if (modsCatalogPage && !modsMorePage)
	{
		const int total = (int)modCatalog.size(), visible = 5;
		if (in.down & KEY_DOWN) focus = (focus + 1) % (total + 2);
		else if (in.down & KEY_UP) focus = (focus + total + 1) % (total + 2);
		if ((in.down & (KEY_DOWN | KEY_UP)) && focus < total)
		{
			modCatalogSelected = focus;
			modCatalogScroll = std::max(focus - visible + 1, std::min(modCatalogScroll, focus));
		}
		modListSwipe(modCatalogScroll, modCatalogDrag, total, visible, 45, 135, 27);
		modListScrollBar(modCatalogScroll, total, visible, 45, 135);
		if (total) modCatalogSelected = std::max(modCatalogScroll, std::min(modCatalogSelected, modCatalogScroll + visible - 1));
		uiText(10, 27, 0.37f, col::textDim, std::to_string(total) + " mods  |  Drag list or scroll bar");
		for (int i = modCatalogScroll; i < total && i < modCatalogScroll + visible; ++i)
		{
			const ModCatalogEntry& entry = modCatalog[i];
			bool enabled = entry.enabled;
			if (entry.kind == "plugin" && !entry.id.empty()) enabled = !w.disabledEspIds.count(entry.id);
			float y = 45 + (i - modCatalogScroll) * 27;
			if (uiButton(8, y, 270, 26, "", focus == i) || (focus == i && (in.down & KEY_A)))
				modCatalogSelected = focus = i;
			std::string name = entry.name;
			while (!name.empty() && uiTextWidth(name + "..", 0.35f) > 258) name.pop_back();
			if (name != entry.name) name += "..";
			uiText(13, y + 1, 0.35f, col::text, name);
			std::string status = enabled ? (entry.kind == "lua" ? "Native/API partial; source present" : entry.converted ? "On - converted plugin" : "Selected; conversion missing")
				: entry.converted ? "Off - installed" : "Off - source stored";
			if (enabled && entry.kind == "plugin" && entry.converted && !w.game.espSwitches) status = "Included - merged plugin";
			uiText(13, y + 14, 0.28f, col::textDim, status);
		}
		if (modCatalogSelected >= 0 && modCatalogSelected < total)
			uiTextBox(scroll, 10, 182, 300, 23, modCatalog[modCatalogSelected].name, 0.31f, false);
		else if (!total) uiText(12, 62, 0.4f, col::textDim, "No mod inventory in this pack.");
		if (uiButton(8, 208, 184, 28, "Mod settings", focus == total) || (focus == total && (in.down & KEY_A)))
		{ modsCatalogPage = false; focus = 0; }
		else if (uiButton(216, 208, 96, 28, "Back", focus == total + 1)
			|| (focus == total + 1 && (in.down & KEY_A)) || (in.down & KEY_B))
		{ closeScreen(); openScreen(SCR_OPTIONS); }
		return;
	}
	if (modsMorePage)
	{
		if (in.down & KEY_DOWN) focus = (focus + 1) % 5;
		else if (in.down & KEY_UP) focus = (focus + 4) % 5;
		uiText(12, 30, 0.43f, col::text, "Additional mods");
		uiText(12, 48, 0.39f, col::textDim, "Switches apply now and survive reloads.");
		if (uiButton(12, 68, 296, 32, "Completionist", focus == 0) || (focus == 0 && (in.down & KEY_A)))
		{
			closeScreen();
			openScreen(SCR_COMPLETIONIST);
		}
		if (uiButton(12, 105, 296, 32, "Perfectionist", focus == 1) || (focus == 1 && (in.down & KEY_A)))
		{
			closeScreen();
			openScreen(SCR_PERFECTIONIST);
		}
		bool havePfmr = w.game.espSwitches || w.game.script("rem_magickaregen_startup") != nullptr;
		std::string pfmrLabel = w.game.espSwitches ? "PFMR Magicka Regen: Plugins..." : havePfmr ? (w.pfmrEnabled ? "PFMR Magicka Regen: On" : "PFMR Magicka Regen: Off") : "PFMR Magicka Regen: Not installed";
		if (uiButton(12, 143, 296, 32, pfmrLabel, focus == 2, havePfmr)
			|| (focus == 2 && havePfmr && (in.down & KEY_A)))
		{
			if (w.game.espSwitches) { closeScreen(); openScreen(SCR_PLUGINS); return; }
			setPfmrEnabled(!w.pfmrEnabled);
			saveSettings();
		}
		bool haveImpact = !impactSounds.empty();
		std::string impactLabel = haveImpact ? (impactEffectsEnabled ? "Impact Effects: On" : "Impact Effects: Off") : "Impact Effects: Not installed";
		if (uiButton(12, 180, 296, 32, impactLabel, focus == 3, haveImpact)
			|| (focus == 3 && haveImpact && (in.down & KEY_A)))
		{
			impactEffectsEnabled = !impactEffectsEnabled;
			saveSettings();
		}
		if (uiButton(112, 215, 96, 24, "Back", focus == 4) || (focus == 4 && (in.down & KEY_A)) || (in.down & KEY_B)) modsMorePage = false;
		return;
	}
	if (in.down & KEY_DOWN) focus = (focus + 1) % 12;
	else if (in.down & KEY_UP) focus = (focus + 11) % 12;
	uiText(12, 27, 0.42f, col::text, "Mod settings");
	if (uiButton(150, 24, 74, 16, "Plugins", focus == 10)
		|| (focus == 10 && (in.down & KEY_A)) || (in.down & KEY_Y))
	{ closeScreen(); openScreen(SCR_PLUGINS); return; }
	if (uiButton(230, 24, 78, 16, "More...", focus == 11) || (focus == 11 && (in.down & KEY_A)))
	{ modsMorePage = true; focus = 0; return; }
	if (uiButton(12, 42, 296, 28, w.game.espSwitches ? "Accurate Attack: Plugins..." : w.accurateAttackEnabled ? "Accurate Attack: On" : "Accurate Attack: Off", focus == 0)
		|| (focus == 0 && (in.down & KEY_A)))
	{
		if (w.game.espSwitches) { closeScreen(); openScreen(SCR_PLUGINS); return; }
		w.accurateAttackEnabled = !w.accurateAttackEnabled;
		w.refreshStats();
		saveSettings();
	}
	if (uiButton(12, 74, 296, 28, w.game.espSwitches ? "Balmora Storage Home: Plugins..." : w.storageHomeEnabled ? "Balmora Storage Home: On" : "Balmora Storage Home: Off", focus == 1)
		|| (focus == 1 && (in.down & KEY_A)))
	{
		if (w.game.espSwitches) { closeScreen(); openScreen(SCR_PLUGINS); return; }
		if (w.storageHomeEnabled && w.current >= 0 && w.cellIndex("Balmora, Storage Home") == w.current)
			notify("Leave the Storage Home before switching it off.");
		else
		{
			w.storageHomeEnabled = !w.storageHomeEnabled;
			for (Ref& r : w.refs) if (r.modHome)
				r.modHidden = !w.storageHomeEnabled || r.modOtherHidden;
			w.refreshHidden();
			saveSettings();
		}
	}
	if (uiButton(12, 106, 296, 28, w.game.espSwitches ? "Restore Magicka Rat: Plugins..." : w.ratVendorEnabled ? "Restore Magicka Rat: On" : "Restore Magicka Rat: Off", focus == 2)
		|| (focus == 2 && (in.down & KEY_A)))
	{
		if (w.game.espSwitches) { closeScreen(); openScreen(SCR_PLUGINS); return; }
		w.ratVendorEnabled = !w.ratVendorEnabled;
		for (Ref& r : w.refs) if (r.modRat)
			r.modHidden = !w.ratVendorEnabled || r.modOtherHidden;
		w.refreshHidden();
		saveSettings();
	}
	bool haveExitRoutes = !w.game.exitRoutes.empty();
	if (uiButton(12, 138, 296, 28, haveExitRoutes ? exitGuideEnabled ? "Interior Exit Guide: On" : "Interior Exit Guide: Off"
		: "Interior Exit Guide: needs a rebuilt pack", focus == 3, haveExitRoutes)
		|| (focus == 3 && haveExitRoutes && (in.down & KEY_A)))
	{
		exitGuideEnabled = !exitGuideEnabled;
		saveSettings();
	}
	if (uiButton(8, 174, 96, 28, "Physics", focus == 4) || (focus == 4 && (in.down & KEY_A)))
	{
		closeScreen();
		openScreen(SCR_PHYSICS);
	}
	else if (uiButton(112, 174, 96, 28, "Voice", focus == 5) || (focus == 5 && (in.down & KEY_A)))
	{
		closeScreen();
		openScreen(SCR_VOICE);
	}
	else if (uiButton(216, 174, 96, 28, "Packs", focus == 6) || (focus == 6 && (in.down & KEY_A)))
	{
		closeScreen();
		openScreen(SCR_PACKS);
	}
	else if (uiButton(8, 208, 96, 28, "Console", focus == 7) || (focus == 7 && (in.down & KEY_A)))
	{
		closeScreen();
		openScreen(SCR_CONSOLE);
	}
	else if (uiButton(112, 208, 96, 28, "Markers", focus == 8) || (focus == 8 && (in.down & KEY_A)))
	{
		closeScreen();
		openScreen(SCR_MARKERS);
	}
	else if (uiButton(216, 208, 96, 28, "Back", focus == 9) || (focus == 9 && (in.down & KEY_A)) || (in.down & KEY_B))
	{
		modsCatalogPage = true; focus = 0;
	}
}

void Session::drawMarkers()
{
	header("Detect Markers");
	const UiInput& in = uiIn();
	if (in.down & KEY_DOWN) focus = (focus + 1) % 7;
	else if (in.down & KEY_UP) focus = (focus + 6) % 7;
	if (uiButton(12, 42, 296, 28, detectMarkersEnabled ? "3D Detect markers: On" : "3D Detect markers: Off", focus == 0)
		|| (focus == 0 && (in.down & KEY_A)))
	{
		detectMarkersEnabled = !detectMarkersEnabled;
		detectMarkersNextScan = -1.0f;
		if (!detectMarkersEnabled) detectMarkerCount = detectMarkersDrawn = 0;
		saveSettings();
	}
	if (uiButton(12, 74, 296, 28, detectMarkersOccluded ? "Hide behind walls: On" : "Hide behind walls: Off", focus == 1)
		|| (focus == 1 && (in.down & KEY_A)))
	{
		detectMarkersOccluded = !detectMarkersOccluded;
		detectMarkersNextScan = -1.0f;
		saveSettings();
	}
	const int ranges[3] = { 256, 512, 1024 };
	if (uiButton(12, 106, 296, 28, "Maximum range: " + std::to_string(ranges[detectMarkerRange]) + "u", focus == 2)
		|| (focus == 2 && (in.down & KEY_A)))
	{
		detectMarkerRange = (detectMarkerRange + 1) % 3;
		detectMarkersNextScan = -1.0f;
		saveSettings();
	}
	if (uiButton(12, 138, 296, 28, detectPanelEnabled ? "Nearest target panel: On" : "Nearest target panel: Off", focus == 3)
		|| (focus == 3 && (in.down & KEY_A)))
	{
		detectPanelEnabled = !detectPanelEnabled;
		saveSettings();
	}
	if (uiButton(12, 174, 296, 28, "Nearby HUD labels", focus == 4) || (focus == 4 && (in.down & KEY_A)))
	{
		closeScreen();
		openScreen(SCR_NEARBY_MARKERS);
	}
	const char* shapes[3] = { "Square", "Diamond", "Ring" };
	if (uiButton(12, 208, 96, 28, std::string("Icon: ") + shapes[detectMarkerStyle], focus == 6)
		|| (focus == 6 && (in.down & KEY_A)))
	{
		detectMarkerStyle = (detectMarkerStyle + 1) % 3;
		saveSettings();
	}
	if (uiButton(112, 208, 96, 28, "Back", focus == 5) || (focus == 5 && (in.down & KEY_A)) || (in.down & KEY_B))
	{
		closeScreen();
		openScreen(SCR_MODS);
	}
}

void Session::drawNearbyMarkers()
{
	header("Nearby HUD Labels");
	const UiInput& in = uiIn();
	if (in.down & KEY_DOWN) focus = (focus + 1) % 6;
	else if (in.down & KEY_UP) focus = (focus + 5) % 6;
	uiText(12, 27, 0.38f, col::textDim, "Up to two visible points of interest.");
	auto toggle = [&](int row, const char* label, bool& enabled) {
		if (uiButton(12, 41 + row * 31, 296, 27, std::string(label) + (enabled ? ": On" : ": Off"), focus == row)
			|| (focus == row && (in.down & KEY_A)))
		{
			enabled = !enabled;
			nearbyMarkersNextScan = -1.0f;
			if (!nearbyActors && !nearbyDoors && !nearbyLoot && !nearbyHarvest) nearbyMarkerCount = 0;
			saveSettings();
		}
	};
	toggle(0, "People and creatures", nearbyActors);
	toggle(1, "Doors", nearbyDoors);
	toggle(2, "Loose items", nearbyLoot);
	toggle(3, "Plants, ingredients and ore", nearbyHarvest);
	if (uiButton(12, 165, 296, 27, std::string("Range: ") + (nearbyRange ? "512u" : "256u"), focus == 4)
		|| (focus == 4 && (in.down & KEY_A)))
	{
		nearbyRange = 1 - nearbyRange;
		nearbyMarkersNextScan = -1.0f;
		saveSettings();
	}
	uiText(12, 196, 0.34f, col::textDim, "Hidden behind walls; scanned every 0.4s.");
	if (uiButton(112, 208, 96, 28, "Back", focus == 5) || (focus == 5 && (in.down & KEY_A)) || (in.down & KEY_B))
	{
		closeScreen();
		openScreen(SCR_MARKERS);
	}
}

void Session::drawExitRoutes()
{
	header("Exit Routes", w.cellName());
	const UiInput& in = uiIn();
	const std::vector<GameData::ExitRoute>* routes = nullptr;
	if (w.current >= 0 && w.cells[w.current].interior)
	{
		auto found = w.game.exitRoutes.find(w.cells[w.current].file);
		if (found != w.game.exitRoutes.end()) routes = &found->second;
	}
	std::vector<std::string> destinations;
	if (routes)
	{
		for (const GameData::ExitRoute& route : *routes)
			if (std::find(destinations.begin(), destinations.end(), route.exit) == destinations.end())
				destinations.push_back(route.exit);
		std::sort(destinations.begin(), destinations.end());
	}
	uiText(8, 28, 0.38f, col::textDim, "Choose an outdoor destination; the nearest door is shown.");
	std::vector<std::string> rows;
	for (const std::string& name : destinations)
	{
		float best = 1e30f;
		int hops = 0;
		for (const GameData::ExitRoute& route : *routes)
			if (route.exit == name)
			{
				float d = hypotf(route.pos[0] - w.player.feet[0], route.pos[1] - w.player.feet[1]);
				if (d < best) { best = d; hops = route.hops; }
			}
		std::string row = name + "  " + std::to_string((int)best) + "u / " + std::to_string(hops) + " door";
		while (row.size() > 4 && uiTextWidth(row, 0.42f) > 298.0f) row.pop_back();
		rows.push_back(row);
	}
	if (rows.empty()) uiTextCentered(160, 102, 0.42f, col::textDim, "No route from this interior.");
	else
	{
		int picked = uiList(exitRouteList, 5, 51, 310, 150, rows, 0.42f, true);
		if (picked >= 0 && picked < (int)destinations.size())
		{
			exitGuideCell = w.cells[w.current].file;
			exitGuideDestination = destinations[picked];
			float distance;
			if (const GameData::ExitRoute* chosen = nearestExit(*this, &distance))
				notify(chosen->path);
			closeScreen();
			return;
		}
	}
	if (uiButton(4, 208, 100, 28, exitGuideLongRange ? "Range: Long" : "Range: Short"))
	{
		exitGuideLongRange = !exitGuideLongRange;
		saveSettings();
	}
	if (uiButton(108, 208, 100, 28, "Nearest"))
	{
		exitGuideCell.clear();
		exitGuideDestination.clear();
		notify("Guiding to the nearest exit door.");
	}
	if (uiButton(212, 208, 104, 28, "Back") || (in.down & KEY_B)) closeScreen();
}

void Session::drawPhysics()
{
	header("Loose Item Physics");
	const UiInput& in = uiIn();
	if (in.down & KEY_DOWN) focus = (focus + 1) % 4;
	else if (in.down & KEY_UP) focus = (focus + 3) % 4;
	if (uiButton(12, 42, 296, 28, physicsEnabled ? "Move items: On" : "Move items: Off", focus == 0)
		|| (focus == 0 && (in.down & KEY_A)))
	{
		physicsEnabled = !physicsEnabled;
		if (!physicsEnabled && heldPhysics >= 0) physicsRelease(false);
		saveSettings();
	}
	if (uiButton(12, 74, 296, 28, physicsObjectCollisions ? "Item and actor contacts: On" : "Item and actor contacts: Off", focus == 1)
		|| (focus == 1 && (in.down & KEY_A)))
	{
		physicsObjectCollisions = !physicsObjectCollisions;
		saveSettings();
	}
	if (uiButton(12, 106, 296, 28, physicsBreakables ? "Potion breakage: On" : "Potion breakage: Off", focus == 2)
		|| (focus == 2 && (in.down & KEY_A)))
	{
		physicsBreakables = !physicsBreakables;
		saveSettings();
	}
	uiText(12, 143, 0.40f, col::text, "Aim at an item. Tap Grab, Drop, or Throw.");
	uiText(12, 161, 0.40f, col::textDim, "Owned items may be reported if someone sees you.");
	uiText(12, 181, 0.40f, col::textDim, "Light mode skips collisions between loose items.");
	if (uiButton(112, 208, 96, 28, "Back", focus == 3) || (focus == 3 && (in.down & KEY_A)) || (in.down & KEY_B))
	{
		closeScreen();
		openScreen(SCR_MODS);
	}
}

void Session::drawVoice()
{
	header("Dialogue Voices");
	const UiInput& in = uiIn();
	if (in.down & KEY_DOWN) focus = (focus + 1) % 5;
	else if (in.down & KEY_UP) focus = (focus + 4) % 5;
	bool available = w.game.hasVoicedDialoguePack;
	if (uiButton(12, 42, 296, 28, available ? w.voicedDialogueEnabled ? "Voiced dialogue: On" : "Voiced dialogue: Off"
		: "Needs converted voice files", focus == 0, available)
		|| (focus == 0 && available && (in.down & KEY_A)))
	{
		w.voicedDialogueEnabled = !w.voicedDialogueEnabled;
		saveSettings();
	}
	if (uiButton(12, 74, 296, 28, w.voiceGreetingsOnly ? "Greetings only: On" : "Greetings only: Off", focus == 1)
		|| (focus == 1 && (in.down & KEY_A)))
	{
		w.voiceGreetingsOnly = !w.voiceGreetingsOnly;
		saveSettings();
	}
	if (uiButton(12, 106, 296, 28, w.voiceSkipAdmire ? "Skip Admire voices: On" : "Skip Admire voices: Off", focus == 2)
		|| (focus == 2 && (in.down & KEY_A)))
	{
		w.voiceSkipAdmire = !w.voiceSkipAdmire;
		saveSettings();
	}
	if (uiButton(12, 138, 296, 28, w.voiceStopOnClose ? "Stop voice on close: On" : "Stop voice on close: Off", focus == 3)
		|| (focus == 3 && (in.down & KEY_A)))
	{
		w.voiceStopOnClose = !w.voiceStopOnClose;
		saveSettings();
	}
	uiText(12, 181, 0.37f, col::textDim, "Uses voices from your converted data pack.");
	if (uiButton(112, 208, 96, 28, "Back", focus == 4) || (focus == 4 && (in.down & KEY_A)) || (in.down & KEY_B))
	{
		closeScreen();
		openScreen(SCR_MODS);
	}
}

// A narrow, touch-draggable scroll bar shared by the two mod lists. Arrows move one row.
static void modListScrollBar(int& first, int total, int visible, float y, float height)
{
	const UiInput& in = uiIn();
	int last = std::max(0, total - visible);
	first = std::max(0, std::min(first, last));
	const float x = 282, width = 30, arrow = 22;
	if (uiButton(x, y, width, arrow, "Up", false, first > 0))
		first--;
	if (uiButton(x, y + height - arrow, width, arrow, "Dn", false, first < last))
		first++;
	float trackY = y + arrow + 2, trackH = height - 2 * arrow - 4;
	uiRect(x + 3, trackY, width - 6, trackH, col::panelLight);
	if (last > 0)
	{
		float thumbH = std::max(14.0f, trackH * visible / total);
		float travel = trackH - thumbH;
		if (in.touching && in.touchX >= x && in.touchX < x + width
			&& in.touchY >= trackY && in.touchY < trackY + trackH && travel > 0)
			first = std::max(0, std::min(last,
				(int)std::round((in.touchY - trackY - thumbH * 0.5f) * last / travel)));
		uiRect(x + 5, trackY + travel * first / last, width - 10, thumbH, col::border);
	}
	else
		uiRect(x + 5, trackY, width - 10, trackH, col::border);
}

static void modListSwipe(int& first, float& drag, int total, int visible,
	float y, float height, float rowHeight)
{
	const UiInput& in = uiIn();
	if (!in.touching)
	{
		drag = 0;
		return;
	}
	if (in.touchX < 8 || in.touchX >= 278 || in.touchY < y || in.touchY >= y + height)
		return;
	drag -= in.dragDY;
	int rows = (int)(drag / rowHeight);
	if (rows)
	{
		first = std::max(0, std::min(std::max(0, total - visible), first + rows));
		drag -= rows * rowHeight;
	}
	if ((first == 0 && drag < 0) || (first == std::max(0, total - visible) && drag > 0))
		drag = 0;
}

void Session::drawPacks()
{
	header("External Data Packs");
	const UiInput& in = uiIn();
	int total = (int)packChoices.size();
	bool moved = false;
	if (in.down & KEY_DOWN) { focus = (focus + 1) % (total + 2); moved = true; }
	else if (in.down & KEY_UP) { focus = (focus + total + 1) % (total + 2); moved = true; }
	if (moved && focus < total)
	{
		packChoiceScroll = std::min(packChoiceScroll, focus);
		packChoiceScroll = std::max(packChoiceScroll, focus - 5);
	}
	modListSwipe(packChoiceScroll, packChoiceDrag, total, 6, 61, 138, 23);
	modListScrollBar(packChoiceScroll, total, 6, 61, 138);
	uiText(10, 29, 0.37f, col::textDim, "Choose a converted pack; restart to load it.");
	std::string loaded = loadedPack.empty() ? "Default" : loadedPack;
	std::string next = selectedPack.empty() ? "Default" : selectedPack;
	uiText(10, 43, 0.36f, col::textDim, "Loaded: " + loaded + "   Next: " + next);
	for (int i = packChoiceScroll; i < total && i < packChoiceScroll + 6; i++)
	{
		std::string label = packChoices[i].empty() ? "Default data" : packChoices[i];
		if (selectedPack == packChoices[i]) label += "  [selected]";
		if (uiButton(8, 61 + (i - packChoiceScroll) * 23, 270, 22, label, focus == i)
			|| (focus == i && (in.down & KEY_A)))
		{
			if (saveSelectedPack(packChoices[i]))
			{
				selectedPack = packChoices[i];
				notify("Data pack selected. Restart MW3DS to load it.");
			}
			else notify("Could not save the data pack choice on the SD card.");
		}
	}
	if (uiButton(8, 208, 96, 28, "View Order", focus == total)
		|| (focus == total && (in.down & KEY_A)))
	{
		closeScreen();
		openScreen(SCR_PACK_ORDER);
	}
	else if (uiButton(216, 208, 96, 28, "Back", focus == total + 1)
		|| (focus == total + 1 && (in.down & KEY_A)) || (in.down & KEY_B))
	{
		closeScreen();
		openScreen(SCR_MODS);
	}
}

void Session::drawPackOrder()
{
	header("Pack Order");
	const UiInput& in = uiIn();
	int total = (int)packOrder.size();
	int last = std::max(0, total - 8);
	if (in.down & KEY_UP) packOrderScroll = std::max(0, packOrderScroll - 1);
	if (in.down & KEY_DOWN) packOrderScroll = std::min(last, packOrderScroll + 1);
	float listY = packOmittedLua ? 58.0f : 48.0f;
	modListSwipe(packOrderScroll, packOrderDrag, total, 8, listY, 144, 18);
	modListScrollBar(packOrderScroll, total, 8, listY, 144);
	uiText(10, 29, 0.38f, col::textDim, "Built on PC; reorder plugins there.");
	if (packOmittedLua > 0)
		uiText(10, 41, 0.33f, col::textDim,
			std::to_string(packOmittedLua) + " OpenMW Lua entries omitted (unsupported).");
	if (total == 0)
		uiText(12, 65, 0.43f, col::text, "No load-order manifest in this pack.");
	for (int i = packOrderScroll; i < total && i < packOrderScroll + 8; i++)
	{
		std::string line = std::to_string(i + 1) + ". " + packOrder[i];
		std::string full = line;
		while (line.size() > 4 && uiTextWidth(line + "..", 0.38f) > 262)
			line.pop_back();
		if (line != full) line += "..";
		uiText(12, listY + (i - packOrderScroll) * 18, 0.38f, col::text, line);
	}
	if (uiButton(8, 208, 96, 28, "Prev", focus == 0) || (focus == 0 && (in.down & KEY_A)))
		packOrderScroll = std::max(0, packOrderScroll - 8);
	else if (uiButton(112, 208, 96, 28, "Next", focus == 1) || (focus == 1 && (in.down & KEY_A)))
		packOrderScroll = std::min(last, packOrderScroll + 8);
	else if (uiButton(216, 208, 96, 28, "Back", focus == 2) || (focus == 2 && (in.down & KEY_A)) || (in.down & KEY_B))
	{
		closeScreen();
		openScreen(SCR_PACKS);
	}
	if (in.down & KEY_LEFT) focus = focus == 0 ? 2 : focus - 1;
	if (in.down & KEY_RIGHT) focus = focus == 2 ? 0 : focus + 1;
}

void Session::drawConsole()
{
	const char* luaName = consoleLuaMode == 1 ? "Player" : consoleLuaMode == 2 ? "Global"
		: consoleLuaMode == 3 ? "Selected" : "Menu";
	header(consoleLuaMode ? std::string("Console / Lua ") + luaName : "Console");
	const UiInput& in = uiIn();
	if (in.down & KEY_DOWN) focus = (focus + 1) % 3;
	else if (in.down & KEY_UP) focus = (focus + 2) % 3;
	if ((in.down & KEY_X) && !consoleHistory.empty())
	{
		consoleHistoryCursor = std::max(0, consoleHistoryCursor - 1);
		consoleInput = consoleHistory[consoleHistoryCursor];
		wantText = TEXT_CONSOLE;
	}
	else if ((in.down & KEY_Y) && !consoleHistory.empty())
	{
		consoleHistoryCursor = std::min((int)consoleHistory.size() - 1, consoleHistoryCursor + 1);
		consoleInput = consoleHistory[consoleHistoryCursor];
		wantText = TEXT_CONSOLE;
	}
	uiText(10, 28, 0.39f, col::textDim, "X/Y history  L/R scroll  Type opens keyboard");
	std::vector<std::string> lines;
	for (const std::string& row : consoleLines)
		for (const std::string& line : uiWrap(row, 278, 0.39f))
			lines.push_back(line);
	int maxScroll = std::max(0, (int)lines.size() - 9);
	if (in.down & KEY_L) consoleScroll = std::min(maxScroll, consoleScroll + 7);
	if (in.down & KEY_R) consoleScroll = std::max(0, consoleScroll - 7);
	consoleScroll = std::min(consoleScroll, maxScroll);
	int first = maxScroll - consoleScroll;
	for (int i = first; i < (int)lines.size() && i < first + 9; i++)
		uiText(12, 49 + (i - first) * 16, 0.39f, col::text, lines[i]);
	if (uiButton(9, 208, 94, 28, "Type", focus == 0) || (focus == 0 && (in.down & KEY_A)))
		wantText = TEXT_CONSOLE;
	else if (uiButton(111, 208, 94, 28, "Help", focus == 1) || (focus == 1 && (in.down & KEY_A)))
		executeConsole("help");
	else if (uiButton(213, 208, 98, 28, "Back", focus == 2) || (focus == 2 && (in.down & KEY_A)) || (in.down & KEY_B))
	{
		closeScreen();
		openScreen(SCR_MODS);
	}
}

// What each button does
void Session::drawPlugins()
{
	header("Plugins", "Restart required");
	const UiInput& in = uiIn();
	const int total = (int)w.game.plugins.size();
	if (in.down & KEY_DOWN) focus = (focus + 1) % (total + 2);
	else if (in.down & KEY_UP) focus = (focus + total + 1) % (total + 2);
	if ((in.down & (KEY_DOWN | KEY_UP)) && focus < total)
	{
		espChoiceScroll = std::min(espChoiceScroll, focus);
		espChoiceScroll = std::max(espChoiceScroll, focus - 4);
	}
	int loaded = 0, next = 0;
	for (const auto& plugin : w.game.plugins)
	{
		loaded += !w.disabledEspIds.count(plugin.id);
		next += !espPendingDisabled.count(plugin.id);
	}
	uiText(10, 27, 0.36f, col::textDim, "Now: " + std::to_string(loaded) + " on   Next start: " + std::to_string(next) + " on");
	uiText(10, 40, 0.33f, col::textDim, espPendingDisabled != espSavedDisabled
		? "Unsaved choices; Back discards them." : espSavedDisabled != w.disabledEspIds
		? "Choices saved. Restart MW3DS to apply." : "Choose plugins, then save for the next start.");
	if (!w.game.espSwitches)
		uiTextBox(scroll, 12, 70, 296, 90, "This pack does not support plugin switches. Rebuild it with modular plugins on the PC.", 0.45f, false);
	else if (!total)
		uiText(12, 75, 0.44f, col::textDim, "No switchable plugins in this pack.");
	else
	{
		modListSwipe(espChoiceScroll, espChoiceDrag, total, 5, 55, 115, 23);
		modListScrollBar(espChoiceScroll, total, 5, 55, 115);
		for (int i = espChoiceScroll; i < total && i < espChoiceScroll + 5; ++i)
		{
			const auto& plugin = w.game.plugins[i];
			const bool was = !w.disabledEspIds.count(plugin.id), enabled = !espPendingDisabled.count(plugin.id);
			const float y = 55 + (i - espChoiceScroll) * 23;
			bool hit = uiButton(8, y, 270, 22, "", focus == i) || (focus == i && (in.down & KEY_A));
			std::string name = plugin.name;
			while (!name.empty() && uiTextWidth(name + "..", 0.36f) > 190)
			{
				size_t last = name.size() - 1;
				while (last && ((unsigned char)name[last] & 0xc0) == 0x80) --last;
				name.resize(last);
			}
			if (name != plugin.name) name += "..";
			uiText(13, y + 4, 0.34f, col::textDim, was == enabled ? enabled ? "On" : "Off" : enabled ? "Off > On" : "On > Off");
			uiText(78, y + 4, 0.36f, col::text, name);
			if (hit) { focus = i; setEspChoice(plugin.id, !enabled); }
		}
	}
	if (!espChoiceError.empty()) uiTextBox(scroll, 10, 174, 300, 28, espChoiceError, 0.34f, false);
	const bool dirty = w.game.espSwitches && espPendingDisabled != espSavedDisabled;
	if (uiButton(8, 208, 184, 28, "Save for restart", focus == total, dirty)
		|| (focus == total && dirty && (in.down & KEY_A)))
	{
		if (saveEspChoices()) notify("Plugin choices saved. Restart MW3DS to apply them.");
	}
	else if (uiButton(216, 208, 96, 28, "Back", focus == total + 1)
		|| (focus == total + 1 && (in.down & KEY_A)) || (in.down & KEY_B))
	{ closeScreen(); openScreen(SCR_MODS); }
}

void Session::drawControls()
{
	const UiInput& in = uiIn();
	if (in.down & KEY_RIGHT) focus = (focus + 1) % 3;
	else if (in.down & KEY_LEFT) focus = (focus + 2) % 3;
	bool xbox = g_controlLayout == CONTROLS_XBOX;
	header(xbox ? "Controls (Xbox layout)" : "Controls (classic layout)");
	static const char* kXbox[][2] = {
		{ "Circle Pad / C-Stick", "Move / look" }, { "A", "Activate: talk, open, take" },
		{ "R (hold, release)", "Wind up, strike" }, { "X", "Ready / put away the weapon" }, { "L", "Cast the selected spell" },
		{ "ZL + L / R", "Previous / next spell" },
		{ "Y", "Jump (swim up in water)" }, { "B (hold)", "Run / walk" }, { "ZL (hold)", "Sneak" },
		{ "D-Pad", "Quick keys" }, { "SELECT", "First / third person" }, { "START", "Menu: save, rest, options" },
		{ "Touch screen", "Inventory, magic, map, stats" } };
	static const char* kClassic[][2] = {
		{ "Circle Pad", "Move" }, { "C-Stick / D-Pad", "Look" }, { "A", "Activate: talk, open, take" },
		{ "X (hold, release)", "Ready weapon, wind up, strike" }, { "ZL + X", "Put the weapon away" }, { "Y", "Cast the selected spell" },
		{ "ZL + L / R", "Previous / next spell" },
		{ "B", "Jump (swim up in water)" }, { "ZR (hold)", "Run / walk" }, { "L (hold)", "Sneak" },
		{ "ZL + D-Pad", "Quick keys" }, { "SELECT", "First / third person" }, { "START", "Menu: save, rest, options" },
		{ "Touch screen", "Inventory, magic, map, stats" } };
	float y = 30;
	int n = xbox ? sizeof(kXbox) / sizeof(kXbox[0]) : sizeof(kClassic) / sizeof(kClassic[0]);
	for (int i = 0; i < n; i++)
	{
		const char* const* l = xbox ? kXbox[i] : kClassic[i];
		std::string button = l[0];
		if (g_faceButtonsSwapped)
		{
			char& ch = button[0];
			if (button.size() == 1 || (button.size() > 1 && button[1] == ' '))
				ch = ch == 'A' ? 'B' : ch == 'B' ? 'A' : ch == 'X' ? 'Y' : ch == 'Y' ? 'X' : ch;
			if (button.rfind("ZL + X", 0) == 0) button[5] = 'Y';
		}
		uiText(14, y, 0.42f, col::header, button);
		const char* action = l[1];
		if (!quickCasting)
		{
			if ((xbox && i == 2) || (!xbox && i == 3)) action = "Attack / cast readied magic";
			if ((xbox && i == 4) || (!xbox && i == 5)) action = "Ready / put away magic";
		}
		uiText(140, y, 0.42f, col::text, action);
		y += 12.5f;
	}
	// Toggle the action layout and physical face labels independently.
	if (uiButton(4, 208, 98, 28, xbox ? "Use classic" : "Use Xbox", focus == 0) || (in.down & KEY_Y))
	{
		g_controlLayout = xbox ? CONTROLS_CLASSIC : CONTROLS_XBOX;
		saveSettings();
	}
	else if (uiButton(110, 208, 98, 28, g_faceButtonsSwapped ? "AB/XY swapped" : "AB/XY normal", focus == 1))
	{
		g_faceButtonsSwapped = !g_faceButtonsSwapped;
		saveSettings();
	}
	else if (uiButton(216, 208, 100, 28, w.game.gmst("sclose", "Close"), focus == 2) || (in.down & KEY_B))
	{
		closeScreen();
		if (!titleMode || !titleControlsFromMain) openScreen(SCR_OPTIONS);
		titleControlsFromMain = false;
	}
}

// Save a new game, replace one of your saves, or load any save.
void Session::drawSaves()
{
	header("Saves", "Newest first");
	int pick = uiSaveList(list, saveList, 4, 24, 312, 176, !deletingSave && !overwritingSave);
	if (saveList.empty())
		uiTextCentered(160, 100, 0.5f, col::textDim, "No saves yet");
	// Saving mid-chargen would lose the menus the scripts queued, so wait until they're done
	bool canSave = pendingMenus.empty() && !wantName;
	bool canLoad = list.selected >= 0 && list.selected < (int)saveList.size();
	// (the starting points that come with the game stay)
	bool canDelete = canLoad && !saveList[list.selected].bundled;
	bool canOverwrite = canSave && canDelete;
	if (deletingSave || overwritingSave)
	{
		bool overwrite = overwritingSave;
		if (overwrite ? !canOverwrite : !canDelete)
			deletingSave = overwritingSave = false;
		else
		{
			// Keep the confirmation over the selected row, with No focused by default.
			uiRect(20, 70, 280, 100, C2D_Color32(0, 0, 0, 255));
			uiPanel(20, 70, 280, 100);
			uiTextBox(scroll, 26, 76, 268, 50,
				(overwrite ? "Overwrite " : "Delete ") + saveList[list.selected].title + "?"
				+ (overwrite ? "\nThis replaces the selected save." : ""), 0.5f, false);
			if (uiIn().down & (KEY_LEFT | KEY_RIGHT))
				focus = 1 - focus;
			int yn = -1;
			static const char* kAnswer[2] = { "Yes", "No" };
			for (int i = 0; i < 2; i++)
				if (uiButton(34 + i * 132, 132, 120, 28, kAnswer[i], i == focus))
					yn = i;
			if (yn == 0)
			{
				std::string path = saveList[list.selected].path;
				if (overwrite)
				{
					if (w.saveGame(path.c_str())) notify("Selected save overwritten.");
					else notify("Could not overwrite the selected save.");
				}
				else
				{
					if (remove(path.c_str()) == 0)
					{
						remove((path + ".meta").c_str());
						forgetSave(path);
						logf("saves: deleted %s", path.c_str());
						notify("Save deleted.");
					}
					else notify("Could not delete the selected save.");
				}
				saveList = savesList(dataDir);
				list.selected = std::min(list.selected, (int)saveList.size() - 1);
				if (overwrite)
					for (size_t i = 0; i < saveList.size(); ++i)
						if (saveList[i].path == path) { list.selected = (int)i; break; }
			}
			if (yn >= 0 || (uiIn().down & KEY_B))
			{
				deletingSave = overwritingSave = false;
				focus = 0;
			}
		}
		return;
	}
	int b = buttonRow({ canSave ? "New" : "(finish)", "Overwrite", "Load", "Delete", "Back" }, focus);
	if (b == 3 && canDelete)
	{
		deletingSave = true;
		focus = 1;               // (No)
	}
	else if (b == 1 && canOverwrite)
	{
		overwritingSave = true;
		focus = 1;
	}
	else if (b == 1 && canLoad && saveList[list.selected].bundled)
		notify("Starting points cannot be overwritten.");
	else if (b == 0 && canSave)
	{
		std::string path = saveNewPath();
		if (w.saveGame(path.c_str()))
			notify("Game saved.");
		saveList = savesList(dataDir);
		for (size_t i = 0; i < saveList.size(); ++i)
			if (saveList[i].path == path) { list.selected = (int)i; break; }
	}
	else if ((b == 2 || (pick >= 0 && (uiIn().down & KEY_A))) && canLoad)
	{
		reloadPath = saveList[list.selected].path;
		wantReload = true;
		closeScreen();
	}
	else if (b == 4 || (uiIn().down & KEY_B))
		closeScreen();
}

void Session::drawMessage()
{
	MessageState& m = messages.front();
	uiPanel(8, 8, 304, 224);
	const UiInput& in = uiIn();
	int n = m.buttons.size();
	if (m.text != messageShown)
	{
		messageShown = m.text;
		messageScroll = UiScroll();
	}
	// The text above a row of buttons when it fits there; else the buttons go to a column on the right and the
	// text gets the whole height on the left, scrolling a line at a time (drag it, or the circle pad) with a bar
	// that shows how much more there is
	float lh = uiLineHeight(0.5f);
	std::vector<std::string> lines = uiWrap(m.text, 284, 0.5f);
	float bh = 26.0f;
	messageSidebar = lines.size() * lh > 224 - n * (bh + 4) - 4 - 12;
	float tx = 14, tw = 292, ty = 12, th = 224 - n * (bh + 4) - 4 - 12;
	// (a column button's label wraps onto a second line rather than being cut short)
	const float bx = 188, bw = 118, bs = 0.42f;
	std::vector<std::vector<std::string>> labels(n);
	std::vector<float> by(n), bhs(n);
	if (messageSidebar)
	{
		tw = 166;
		th = 216;
		lines = uiWrap(m.text, tw - 8, 0.5f);
		float y = 16, blh = uiLineHeight(bs);
		for (int i = 0; i < n; i++)
		{
			labels[i] = uiWrap(m.buttons[i], bw - 10, bs);
			if (labels[i].size() > 2)
				labels[i].resize(2);
			by[i] = y;
			// Nine-choice teleport menus must keep Cancel on the touch screen.
			bool compact = n >= 9;
			bhs[i] = fmaxf(compact ? 20.0f : 24.0f, labels[i].size() * blh + (compact ? 4 : 8));
			y += bhs[i] + (compact ? 2 : 4);
		}
	}
	int rows = std::max(1, (int)(th / lh)), total = (int)lines.size();
	int maxTop = std::max(0, total - rows);
	if (in.touching && in.touchX >= tx && in.touchX < tx + tw && in.touchY >= ty && in.touchY < ty + th)
		messageScroll.scroll -= in.dragDY;
	messageScroll.scroll += uiStickScroll();
	messageScroll.scroll = fmaxf(0.0f, fminf(messageScroll.scroll, maxTop * lh));
	int first = std::min(maxTop, (int)(messageScroll.scroll / lh + 0.5f));
	for (int i = 0; i < rows && first + i < total; i++)
		uiText(tx + 4, ty + i * lh, 0.5f, col::text, lines[first + i]);
	if (maxTop > 0)
	{
		float bx = tx + tw + 2, trackH = rows * lh;
		uiRect(bx, ty, 3, trackH, col::panelLight);
		uiRect(bx, ty + trackH * first / total, 3, fmaxf(6.0f, trackH * rows / total), col::header);
	}
	messageTop = first;
	messageLeft = std::max(0, total - first - rows);
	if (in.down & (KEY_DOWN | KEY_RIGHT)) focus = (focus + 1) % n;
	if (in.down & (KEY_UP | KEY_LEFT)) focus = (focus + n - 1) % n;
	if (focus >= n) focus = 0;
	int hit = -1;
	for (int i = 0; i < n; i++)
	{
		bool pick;
		if (messageSidebar)
		{
			pick = uiButton(bx, by[i], bw, bhs[i], "", i == focus);
			float blh = uiLineHeight(bs), top = by[i] + (bhs[i] - labels[i].size() * blh) / 2;
			for (size_t k = 0; k < labels[i].size(); k++)
				uiTextCentered(bx + bw / 2, top + k * blh, bs, i == focus ? col::textOver : col::text, labels[i][k]);
		}
		else
			pick = uiButton(20, 224 - n * (bh + 4) + i * (bh + 4), 280, bh, m.buttons[i], i == focus);
		if (pick)
			hit = i;
	}
	if (hit >= 0)
	{
		playSound(-1, "Menu Click");
		if (m.fromScript)
			buttonPressed = hit;
		messages.erase(messages.begin());
		focus = 0;
	}
}

// ---- dialogue

// ---- tooltips

std::string Session::effectLine(const SpellEffect& e, bool showRange)
{
	std::string s = effectLabel(e.effect, e.skill, e.attribute);
	auto me = w.game.magicEffects.find(e.effect);
	int flags = me != w.game.magicEffects.end() ? me->second.flags : 0;
	char buf[64];
	if (!(flags & 0x8) && (e.min || e.max))
	{
		const char* unit = e.max == 1 ? " pt" : " pts";
		if (e.min == e.max)
			snprintf(buf, sizeof(buf), " %d%s", e.min, unit);
		else
			snprintf(buf, sizeof(buf), " %d to %d%s", e.min, e.max, unit);
		s += buf;
	}
	if (!(flags & 0x4) && e.duration > 1)
	{
		snprintf(buf, sizeof(buf), " for %d secs", e.duration);
		s += buf;
	}
	if (e.area > 0)
	{
		snprintf(buf, sizeof(buf), " in %d ft", e.area);
		s += buf;
	}
	if (showRange)
		s += e.range == 0 ? " on Self" : e.range == 1 ? " on Touch" : " on Target";
	return s;
}

void Session::spellTip(const SpellDef& sp)
{
	tip.clear();
	tip.emplace_back(sp.name, col::header);
	static const char* kSchool[6] = { "Alteration", "Conjuration", "Destruction", "Illusion", "Mysticism", "Restoration" };
	int school = spellSchool(sp);
	if (sp.type == 0 && school >= 0 && school < 6)
		tip.emplace_back(std::string("School: ") + kSchool[school], col::textDim);
	for (auto& e : sp.effects)
		tip.emplace_back(effectLine(e, true), col::text);
}

void Session::itemTip(const Object* o, const InventoryItem* it)
{
	tip.clear();
	if (!o)
		return;
	tip.emplace_back(o->name, col::header);
	char buf[96];
	std::string typeLabel = w.game.gmst("stype", "Type");
	if (typeLabel.empty() || typeLabel.back() != ':')
		typeLabel += ":";
	// Its kind, as OpenMW's tooltips name it: a weapon's skill, one or two handed for the melee ones ("Type: Long
	// Blade, Two Handed"); armor's weight class (Light / Medium / Heavy Armor)
	if (o->type == "WEAP" && o->subtype >= 0 && o->subtype <= WEAP_BOLT)
	{
		static const int kSkill[14] = { 22, 5, 5, 4, 4, 4, 7, 6, 6, 23, 23, 23, 23, 23 };
		std::string kind = typeLabel + " " + skillName(w, kSkill[o->subtype]);
		if (o->subtype < WEAP_BOW)
			kind += ", " + (o->subtype == 0 || o->subtype == 1 || o->subtype == 3 || o->subtype == 7
				? w.game.gmst("sonehanded", "One Handed") : w.game.gmst("stwohanded", "Two Handed"));
		tip.emplace_back(kind, col::textDim);
	}
	else if (o->type == "ARMO" && o->subtype >= 0 && o->subtype < 11)
	{
		tip.emplace_back(typeLabel + " " + skillName(w, armorSkill(o)), col::textDim);    // Light / Medium / Heavy Armor
	}
	if (o->type == "WEAP")
	{
		bool ranged = o->subtype >= WEAP_BOW && o->subtype <= WEAP_BOLT;
		if (ranged)
			snprintf(buf, sizeof(buf), "Attack: %d - %d", o->chop[0], o->chop[1]), tip.emplace_back(buf, col::text);
		else
		{
			snprintf(buf, sizeof(buf), "Chop: %d - %d", o->chop[0], o->chop[1]), tip.emplace_back(buf, col::text);
			snprintf(buf, sizeof(buf), "Slash: %d - %d", o->slash[0], o->slash[1]), tip.emplace_back(buf, col::text);
			snprintf(buf, sizeof(buf), "Thrust: %d - %d", o->thrust[0], o->thrust[1]), tip.emplace_back(buf, col::text);
		}
	}
	else if (o->type == "ARMO")
	{
		snprintf(buf, sizeof(buf), "Armor Rating: %d", o->armor);
		tip.emplace_back(buf, col::text);
	}
	if ((o->type == "WEAP" || o->type == "ARMO") && o->health > 0)
	{
		int cond = it && it->condition >= 0 ? it->condition : o->health;
		snprintf(buf, sizeof(buf), "Condition: %d/%d", cond, o->health);
		tip.emplace_back(buf, col::text);
	}
	if (o->type == "LOCK" || o->type == "PROB" || o->type == "REPA")
	{
		int uses = it && it->condition >= 0 ? it->condition : o->uses;
		snprintf(buf, sizeof(buf), "Quality: %.2f   Uses: %d", o->quality, uses);
		tip.emplace_back(buf, col::text);
	}
	if (o->type == "APPA")
	{
		snprintf(buf, sizeof(buf), "Quality: %.2f", o->quality);
		tip.emplace_back(buf, col::text);
	}
	snprintf(buf, sizeof(buf), "Weight: %.1f   Value: %d", o->weight, o->value);
	tip.emplace_back(buf, col::text);
	if (it && !it->soul.empty())
	{
		std::string soul = it->soul;
		for (auto& a : w.game.actors)
			if (lower(a.id) == it->soul)
				soul = a.name;
		tip.emplace_back("Soul: " + soul, col::text);
	}
	// potions: their effects; ingredients: as many as Alchemy reveals (fWortChanceValue each)
	if (o->type == "ALCH")
		for (auto& e : o->effects)
			tip.emplace_back(effectLine(e, false), col::text);
	if (o->type == "INGR")
	{
		int known = (int)(w.stats.skills[16] / w.game.gmstf("fwortchancevalue", 15.0f));
		for (size_t k = 0; k < o->ingredient.size(); k++)
			tip.emplace_back((int)k < known ? effectLabel(o->ingredient[k].effect, o->ingredient[k].skill, o->ingredient[k].attribute)
				: std::string("?"), (int)k < known ? col::text : col::textDim);
	}
	if (o->type == "BOOK" && o->bookSkill >= 0)
		tip.emplace_back(o->scroll ? "Scroll" : "Book", col::textDim);
	// enchantment: how it's cast, its charge and effects
	auto en = o->ench.empty() ? w.game.spells.end() : w.game.spells.find(o->ench);
	if (en != w.game.spells.end())
	{
		const SpellDef& sp = en->second;
		static const char* kHow[4] = { "Cast Once", "Cast When Strikes", "Cast When Used", "Constant Effect" };
		int t = sp.type - ENCH_ONCE;
		tip.emplace_back(t >= 0 && t < 4 ? kHow[t] : "Enchanted", col::header);
		for (auto& e : sp.effects)
			tip.emplace_back(effectLine(e, t != 3), col::text);
		if (t == 1 || t == 2)
		{
			float charge = it ? w.chargeOf(*it) : (float)sp.charge;
			snprintf(buf, sizeof(buf), "Charge: %d/%d", (int)charge, sp.charge);
			tip.emplace_back(buf, col::text);
		}
	}
	if (fullHelp)
	{
		tip.emplace_back("ID: " + o->id, col::textDim);
		if (!o->script.empty())
			tip.emplace_back("Script: " + o->script, col::textDim);
	}
}

// The crosshair name for the top screen: wrapped within 340 pixels, so "Hut Door - Ald-ruhn, Tiras Sadus: General
// Merchandise" shows whole (it ran off both edges of the 400-pixel screen)
std::vector<std::string> Session::targetPopupLines(int ref)
{
	std::vector<std::string> lines = uiWrap(targetLabel(ref), 340.0f, 0.55f);
	if (fullHelp)
	{
		const Ref& r = w.refs[ref];
		lines.push_back("ID: " + r.id);
		if (!r.owner.empty()) lines.push_back("Owner: " + r.owner);
		if (!r.ownerFaction.empty()) lines.push_back("Faction: " + r.ownerFaction);
		if (r.script >= 0 && r.script < (int)w.scripts.size() && w.scripts[r.script].script)
			lines.push_back("Script: " + w.scripts[r.script].script->name);
	}
	return lines;
}

// What A does to what is aimed at, for the bottom screen: short of the date under the map (from x 190), so within 180
// pixels, over two lines at most, the second cut with ".." when even that is not enough
std::vector<std::string> Session::targetPromptLines(int ref, float* scale)
{
	const Ref& t = w.refs[ref];
	// (a creature alive: "Talk to" one with words of its own, else only its name, as OpenMW shows it)
	bool talks = t.type == "CREA" && t.actor >= 0 && ((w.game.actors[t.actor].services & 0x3FFFF) || w.game.speakers.count(t.idLower));
	std::string verb = t.dead ? "Search " : t.type == "NPC_" || talks ? "Talk to " : t.type == "CREA" ? "" : t.type == "DOOR" ? "Open " : "Use ";
	std::string use = "A: " + verb + targetLabel(ref);
	// one line at the usual size; else two, a little smaller, and smaller still before anything is cut
	float s = 0.45f;
	std::vector<std::string> lines = uiWrap(use, 180.0f, s);
	for (float step : { 0.42f, 0.36f })
		if (lines.size() > 1)
		{
			s = step;
			lines = uiWrap(use, 180.0f, s);
			if (lines.size() <= 2)
				break;
		}
	if (scale)
		*scale = s;
	if (lines.size() > 2)
	{
		std::string rest;
		for (size_t i = 1; i < lines.size(); i++)
			rest += (i > 1 ? " " : "") + lines[i];
		lines.resize(2);
		lines[1] = rest;
	}
	while (lines.size() == 2 && lines[1].size() > 3 && uiTextWidth(lines[1], s) > 180.0f)
		lines[1] = lines[1].substr(0, lines[1].size() - 4) + "...";
	return lines;
}
