// The world map and the interiors' local map
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "audio.h"
#include "linear.h"
#include "log.h"
#include "renderer.h"
#include "screens.h"
#include "session.h"
#include "datapath.h"

static constexpr int kLocalNoteMarkerBase = 1 << 24;
static constexpr int kQuestHintMarkerBase = 1 << 25;

void Session::loadMapLocationStyles()
{
	if (mapLocationStylesLoaded) return;
	mapLocationStylesLoaded = true;
	if (!w.dataDir) return;
	std::string path = std::string(w.dataDir) + "/location-styles.tsv";
	FILE* file = fopen(path.c_str(), "rb");
	if (!file) return;
	char row[200];
	while (fgets(row, sizeof(row), file) && mapLocationStyles.size() < 128)
	{
		if (row[0] == '#') continue;
		char* tab = strchr(row, '\t');
		if (!tab || tab - row < 1 || tab - row > 80) continue;
		*tab++ = '\0';
		char* coords = strchr(tab, '\t');
		if (coords) *coords++ = '\0';
		else tab[strcspn(tab, "\r\n")] = '\0';
		u8 style = strcmp(tab, "city") == 0 ? 1 : strcmp(tab, "settlement") == 0 ? 2
			: strcmp(tab, "landmark") == 0 ? 3 : strcmp(tab, "ruin") == 0 ? 4
			: strcmp(tab, "temple") == 0 ? 5 : strcmp(tab, "cave") == 0 ? 6 : 0;
		if (!style) continue;
		mapLocationStyles[lower(row)] = style;
		if (!coords) continue; // older packs still supply world-map categories
		char icon[40] = {};
		float x = 0, y = 0;
		if (sscanf(coords, "%f\t%f\t%39[a-z0-9_]", &x, &y, icon) != 3) continue;
		CompassPlace place;
		place.name = row;
		place.icon = icon;
		place.x = x;
		place.y = y;
		place.style = style;
		compassPlaces.push_back(std::move(place));
	}
	fclose(file);
}

void Session::loadTransportRoutes()
{
	if (transportRoutesLoaded) return;
	transportRoutesLoaded = true;
	transportRoutes.clear();
	if (!w.dataDir) return;
	std::string path = std::string(w.dataDir) + "/transport-routes.tsv";
	FILE* file = fopen(path.c_str(), "rb");
	if (!file) return;
	char row[1024];
	while (fgets(row, sizeof(row), file) && transportRoutes.size() < 128)
	{
		if (row[0] == '#') continue;
		std::string fields[7];
		char* cursor = row;
		bool valid = true;
		for (int k = 0; k < 6; k++)
		{
			char* tab = strchr(cursor, '\t');
			if (!tab) { valid = false; break; }
			fields[k].assign(cursor, tab - cursor);
			cursor = tab + 1;
		}
		if (!valid || fields[1].size() > 64 || fields[2].size() > 64) continue;
		fields[6] = cursor;
		TransportRoute route;
		route.kind = fields[0] == "strider" ? 0 : fields[0] == "boat" ? 1
			: fields[0] == "guild" ? 2 : fields[0] == "gondola" ? 3 : -1;
		if (route.kind < 0) continue;
		route.from = fields[1]; route.to = fields[2];
		float* pos[4] = { &route.fromX, &route.fromY, &route.toX, &route.toY };
		for (int k = 0; k < 4; k++)
		{
			char* end = nullptr;
			*pos[k] = strtof(fields[3 + k].c_str(), &end);
			if (end == fields[3 + k].c_str() || !std::isfinite(*pos[k]) || fabsf(*pos[k]) > 1e7f)
				valid = false;
		}
		if (valid) transportRoutes.push_back(std::move(route));
	}
	fclose(file);
}

void Session::planTransportRoute(int targetLabel)
{
	mapRouteTarget = targetLabel;
	mapRouteLegs.clear();
	mapRouteStart.clear();
	mapRouteEnd.clear();
	mapRouteReady = false;
	mapRouteWalkStart = mapRouteWalkEnd = 0.0f;
	if (w.current < 0 || w.cells[w.current].interior || targetLabel < 0
		|| targetLabel >= (int)w.game.map.labels.size()) return;
	const MapLabel& target = w.game.map.labels[targetLabel];
	if (!w.mapKnown.count(lower(target.text))) return;
	loadTransportRoutes();
	struct Edge { int to, route; bool reverse; };
	struct Node { std::string key, name; float x, y; std::vector<Edge> edges; };
	std::vector<Node> nodes;
	auto nodeFor = [&](const std::string& name, float x, float y) {
		std::string key = lower(name);
		for (size_t i = 0; i < nodes.size(); i++)
			if (nodes[i].key == key) return (int)i;
		nodes.push_back({ key, name, x, y, {} });
		return (int)nodes.size() - 1;
	};
	for (size_t k = 0; k < transportRoutes.size(); k++)
	{
		const TransportRoute& route = transportRoutes[k];
		if (!w.mapKnown.count(lower(route.from)) || !w.mapKnown.count(lower(route.to))) continue;
		int from = nodeFor(route.from, route.fromX, route.fromY);
		int to = nodeFor(route.to, route.toX, route.toY);
		nodes[from].edges.push_back({ to, (int)k, false });
		nodes[to].edges.push_back({ from, (int)k, true });
	}
	if (nodes.empty()) return;
	int start = -1;
	float startDist = 1e30f;
	for (size_t i = 0; i < nodes.size(); i++)
	{
		float distance = hypotf(nodes[i].x - w.player.feet[0], nodes[i].y - w.player.feet[1]);
		if (distance < startDist) { startDist = distance; start = (int)i; }
	}
	std::vector<int> from(nodes.size(), -1), routeTo(nodes.size(), -1);
	std::vector<bool> reverseTo(nodes.size(), false);
	std::vector<int> queue{ start };
	from[start] = start;
	for (size_t head = 0; head < queue.size(); head++)
		for (const Edge& edge : nodes[queue[head]].edges)
			if (from[edge.to] < 0)
			{
				from[edge.to] = queue[head];
				routeTo[edge.to] = edge.route;
				reverseTo[edge.to] = edge.reverse;
				queue.push_back(edge.to);
			}
	int end = -1;
	float endDist = 1e30f;
	for (size_t i = 0; i < nodes.size(); i++)
		if (from[i] >= 0)
		{
			float distance = hypotf(nodes[i].x - target.x, nodes[i].y - target.y);
			if (distance < endDist) { endDist = distance; end = (int)i; }
		}
	if (end < 0) return;
	mapRouteReady = true;
	mapRouteStart = nodes[start].name;
	mapRouteEnd = nodes[end].name;
	mapRouteWalkStart = startDist;
	mapRouteWalkEnd = endDist;
	for (int node = end; node != start; node = from[node])
		mapRouteLegs.push_back({ routeTo[node], reverseTo[node] });
	std::reverse(mapRouteLegs.begin(), mapRouteLegs.end());
}

void Session::planLocalWalkRoute(int marker)
{
	mapWalkPoints.clear();
	mapWalkName.clear();
	mapWalkDistance = 0.0f;
	mapWalkGrid = false;
	mapWalkCell = mapWalkMarker = -1;
	if (w.current < 0 || marker < 0) return;
	const bool outside = !w.cells[w.current].interior;
	float target[3] = {};
	if (marker >= kQuestHintMarkerBase)
	{
		int index = marker - kQuestHintMarkerBase;
		if (index < 0 || index >= (int)questHints.size()
			|| (outside ? !questHints[index].cell.empty() : lower(questHints[index].cell) != lower(w.cellName()))) return;
		std::copy(questHints[index].pos, questHints[index].pos + 3, target);
		mapWalkName = "Lead: " + questHints[index].label;
	}
	else if (marker >= kLocalNoteMarkerBase)
	{
		int index = marker - kLocalNoteMarkerBase;
		if (index < 0 || index >= (int)w.mapNotes.size() || w.mapNotes[index].cell != mapNoteScope()) return;
		target[0] = w.mapNotes[index].x;
		target[1] = w.mapNotes[index].y;
		target[2] = w.player.feet[2];
		mapWalkName = w.mapNotes[index].text;
	}
	else
	{
		if (marker >= (int)w.refs.size() || w.placeOf(marker) != w.current || !w.refs[marker].hasDest) return;
		std::copy(w.refs[marker].pos, w.refs[marker].pos + 3, target);
		mapWalkName = w.refs[marker].destCell;
	}
	float from[3] = { w.player.feet[0], w.player.feet[1], w.player.feet[2] };
	float eyeFrom[3] = { from[0], from[1], from[2] + 50.0f };
	float eyeTarget[3] = { target[0], target[1], target[2] + 50.0f };
	float straight = hypotf(target[0] - from[0], target[1] - from[1]);
	mapWalkPoints.push_back({ from[0], from[1] });
	if (!(straight < (outside ? 120.0f : 350.0f)
		&& fabsf(target[2] - from[2]) < 60.0f && w.lineOfSight(eyeFrom, eyeTarget)))
	{
		mapWalkGrid = true;
		std::vector<int> path;
		if (!w.findPath(from, target, path) || path.empty() || path.size() > 64)
		{
			mapWalkPoints.clear();
			return;
		}
		for (int point : path)
		{
			if (point < 0 || point >= (int)w.pathPoints.size()
				|| (outside ? w.pathPoints[point].cell < 0
					|| w.cells[w.pathPoints[point].cell].interior
					|| !w.cells[w.pathPoints[point].cell].live
					: w.pathPoints[point].cell != w.current))
			{
				mapWalkPoints.clear();
				return;
			}
			const float* pos = w.pathPoints[point].pos;
			mapWalkPoints.push_back({ pos[0], pos[1] });
		}
		const float* first = w.pathPoints[path.front()].pos;
		const float* last = w.pathPoints[path.back()].pos;
		float eyeFirst[3] = { first[0], first[1], first[2] + 50.0f };
		float eyeLast[3] = { last[0], last[1], last[2] + 50.0f };
		float endDistance = hypotf(last[0] - target[0], last[1] - target[1]);
		// A door's collision blocks a ray to its centre. Reaching its interaction distance is enough.
		bool endClear = w.lineOfSight(eyeLast, eyeTarget)
			|| (marker < kLocalNoteMarkerBase && endDistance <= 160.0f);
		if (hypotf(first[0] - from[0], first[1] - from[1]) > 600.0f
			|| endDistance > 600.0f
			|| !w.lineOfSight(eyeFrom, eyeFirst) || !endClear)
		{
			mapWalkPoints.clear();
			return;
		}
	}
	mapWalkPoints.push_back({ target[0], target[1] });
	for (size_t k = 1; k < mapWalkPoints.size(); k++)
		mapWalkDistance += hypotf(mapWalkPoints[k].x - mapWalkPoints[k - 1].x,
			mapWalkPoints[k].y - mapWalkPoints[k - 1].y);
	mapWalkCell = w.current;
	mapWalkMarker = marker;
}

void Session::refreshQuestHints()
{
	const int stage = w.trackedQuest.empty() ? 0 : w.getJournal(w.trackedQuest);
	const std::string key = std::string(w.dataDir ? w.dataDir : "") + "|" + w.trackedQuest + "|" + std::to_string(stage);
	if (key == questHintsKey) return;
	if (mapWalkMarker >= kQuestHintMarkerBase)
	{
		mapWalkPoints.clear();
		mapWalkCell = mapWalkMarker = -1;
	}
	questHintsKey = key;
	questHints.clear();
	questHintsDataReady = false;
	if (w.trackedQuest.empty() || stage <= 0 || !w.dataDir) return;
	char path[512];
	snprintf(path, sizeof(path), "%s/quest-targets.tsv", w.dataDir);
	FILE* file = fopen(path, "rb");
	if (!file) return;
	questHintsDataReady = true;
	char row[512];
	while (fgets(row, sizeof(row), file) && questHints.size() < 8)
	{
		if (row[0] == '#') continue;
		std::vector<std::string> fields;
		std::string line(row);
		for (size_t begin = 0, end; ; begin = end + 1)
		{
			end = line.find('\t', begin);
			fields.push_back(line.substr(begin, end == std::string::npos ? end : end - begin));
			if (end == std::string::npos) break;
		}
		if (fields.size() < 8 || fields.size() > 23 || (fields.size() - 8) % 3 != 0)
			continue; // v1/v2 packs remain readable; v3 has up to five condition triples
		bool valid = true;
		if (fields[0] != w.trackedQuest || atoi(fields[1].c_str()) != stage) continue;
		if (fields[3].size() > 96 || fields[4].size() > 96) continue;
		QuestHint hint;
		hint.id = fields[3];
		hint.cell = fields[4];
		hint.nextStage = atoi(fields[2].c_str());
		for (int k = 0; k < 3; k++)
		{
			char* end = nullptr;
			hint.pos[k] = strtof(fields[5 + k].c_str(), &end);
			if (end == fields[5 + k].c_str() || !std::isfinite(hint.pos[k]) || fabsf(hint.pos[k]) > 1e7f)
				valid = false;
		}
		if (!valid) continue;
		if (const Object* object = w.game.object(hint.id)) hint.label = object->name;
		else for (const ActorDef& actor : w.game.actors)
			if (lower(actor.id) == hint.id) { hint.label = actor.name; break; }
		if (hint.label.empty())
		{
			hint.label = hint.id;
			std::replace(hint.label.begin(), hint.label.end(), '_', ' ');
			if (!hint.label.empty()) hint.label[0] = toupper((unsigned char)hint.label[0]);
		}
		// These counts are shared by every OR branch of the next stage. They are
		// progress context, never a reason to hide a possible lead.
		for (size_t base = 8; base + 2 < fields.size(); base += 3)
		{
			if ((fields[base] != "DX" && fields[base] != "IX" && fields[base] != "JX" && fields[base] != "GLB")
				|| fields[base + 1].empty() || fields[base + 1].size() > 96)
				continue;
			int needed = atoi(fields[base + 2].c_str());
			if (needed <= 0 || needed > 1000) continue;
			QuestProgress progress;
			progress.type = fields[base] == "GLB" ? 'G' : fields[base][0];
			progress.id = lower(fields[base + 1]);
			progress.needed = needed;
			if (progress.type == 'J')
			{
				auto journal = w.game.journals.find(progress.id);
				if (journal != w.game.journals.end()) progress.name = journal->second.title;
			}
			else
			{
				if (const Object* object = w.game.object(progress.id)) progress.name = object->name;
				else for (const ActorDef& actor : w.game.actors)
					if (lower(actor.id) == progress.id) { progress.name = actor.name; break; }
			}
			if (progress.name.empty())
			{
				progress.name = progress.id;
				std::replace(progress.name.begin(), progress.name.end(), '_', ' ');
			}
			hint.progress.push_back(std::move(progress));
		}
		questHints.push_back(std::move(hint));
	}
	fclose(file);
}

int Session::questHintCount(const QuestProgress& progress) const
{
	if (progress.type == 'I') return w.itemCount(progress.id);
	if (progress.type == 'G')
	{
		auto it = w.globals.find(progress.id);
		if (it != w.globals.end()) return (int)it->second;
		auto source = w.game.globals.find(progress.id);
		return source == w.game.globals.end() ? 0 : (int)source->second.value;
	}
	if (progress.type == 'J')
	{
		auto it = w.journalIndex.find(progress.id);
		return it == w.journalIndex.end() ? 0 : it->second;
	}
	if (progress.type == 'D')
	{
		auto it = w.deadCounts.find(progress.id);
		return it == w.deadCounts.end() ? 0 : it->second;
	}
	return 0;
}

std::string Session::mapNoteScope() const
{
	if (w.current < 0) return "";
	const auto& cell = w.cells[w.current];
	std::string name = lower(cell.name);
	return cell.interior || name.rfind("mournhold,", 0) == 0 ? "cell:" + name : "@exterior";
}

bool Session::ensureMapTexture()
{
	const MapDef& m = w.game.map;
	if (mapLoaded || mapFailed || m.file.empty())
		return mapLoaded;
	char path[256];
	snprintf(path, sizeof(path), "%s/%s", w.dataDir, m.file.c_str());
	if (texImportFile(&mapTex, path))
	{
		C3D_TexSetFilter(&mapTex, GPU_LINEAR, GPU_NEAREST);
		mapLoaded = true;
	}
	if (!mapLoaded)
	{
		mapFailed = true;
		logf("map: cannot load %s", path);
	}
	return mapLoaded;
}

// One tile of the 2x-detail map, read when the zoomed-in view needs it
bool Session::ensureMapTile(int i)
{
	MapTileTex& t = mapTiles[i];
	if (t.loaded || t.failed)
		return t.loaded;
	char path[256];
	snprintf(path, sizeof(path), "%s/%s", w.dataDir, w.game.map.tiles[i].file.c_str());
	if (texImportFile(&t.tex, path))
		t.loaded = true;
	if (!t.loaded)
	{
		t.failed = true;
		logf("map: cannot load %s", path);
	}
	return t.loaded;
}

void Session::freeMapTiles()
{
	for (MapTileTex& t : mapTiles)
	{
		if (t.loaded)
		{
			LinearGuard guard;
			C3D_TexDelete(&t.tex);
		}
		t.loaded = false;
	}
}

bool Session::ensureMapPatch(int i, bool detail)
{
	if (mapPatchTex.empty())
		mapPatchTex.resize(w.game.map.patches.size());
	MapPatchTex& state = mapPatchTex[i];
	const MapPatchImage& patch = detail ? w.game.map.patches[i].detail : w.game.map.patches[i].base;
	C3D_Tex& tex = detail ? state.detail : state.base;
	bool& loaded = detail ? state.detailLoaded : state.baseLoaded;
	bool& failed = detail ? state.detailFailed : state.baseFailed;
	if (loaded || failed || patch.file.empty()) return loaded;
	std::string path = patch.file.rfind("map_v_media_", 0) == 0 ? shardedPath(w.dataDir, "land", patch.file)
		: std::string(w.dataDir) + "/" + patch.file;
	if (texImportFile(&tex, path.c_str())) loaded = true;
	else
	{
		failed = true;
		logf("map: cannot load LAND patch %s", path.c_str());
	}
	return loaded;
}

void Session::freeMapPatches()
{
	for (MapPatchTex& state : mapPatchTex)
	{
		LinearGuard guard;
		if (state.baseLoaded) C3D_TexDelete(&state.base);
		if (state.detailLoaded) C3D_TexDelete(&state.detail);
	}
	mapPatchTex.clear();
}

// An interior's local map: the square round everything in it, a little over (its west and south edges, its side)
static bool interiorMapArea(const Cell& cell, float* minX, float* minY, float* size)
{
	float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
	for (auto& b : cell.batches)
		for (int k = 0; k < 2; k++)
		{
			lo[k] = fminf(lo[k], b.bmin[k]);
			hi[k] = fmaxf(hi[k], b.bmax[k]);
		}
	if (lo[0] > hi[0])
		return false;
	*size = fmaxf(hi[0] - lo[0], hi[1] - lo[1]) * 1.04f + 64.0f;
	*minX = (lo[0] + hi[0] - *size) / 2.0f;
	*minY = (lo[1] + hi[1] - *size) / 2.0f;
	return true;
}

void Session::updateLocalMap()
{
	if (w.current < 0 || !w.cells[w.current].live)
		return;
	if (!w.cells[w.current].interior)
	{
		// Outdoors, only while the map screen shows it (a render costs a frame): a cell and a half round the
		// player from above everything loaded, again once they walk a quarter cell from its middle
		if (screen != SCR_MAP || !mapLocal)
			return;
		const float size = 12288.0f;
		const float* p = w.player.feet;
		if (localMapCell == -2 && fabsf(p[0] - (localMin[0] + localSize / 2)) < 2048.0f
			&& fabsf(p[1] - (localMin[1] + localSize / 2)) < 2048.0f)
			return;
		float lo = 1e9f, hi = -1e9f;
		for (LoadedCell* l : w.loaded)
			for (auto& b : l->cell.batches)
			{
				lo = fminf(lo, b.bmin[2]);
				hi = fmaxf(hi, b.bmax[2]);
			}
		if (lo > hi)
			return;
		if (rendererDrawLocalMap(w, p[0] - size / 2, p[1] - size / 2, size, hi + 10.0f, hi - lo + 100.0f))
		{
			mapSearchResults.clear();
			mapSearchFocusCell = -1;
			mapSearchFocusLabel.clear();
			localMapCell = -2;
			localMin[0] = p[0] - size / 2;
			localMin[1] = p[1] - size / 2;
			localSize = size;
			localTopZ = hi + 10.0f;
			logf("map: local map outdoors at %.0f %.0f", p[0], p[1]);
		}
		return;
	}
	// Again on another floor: what's above the player's head is left out
	if (localMapCell == w.current && fabsf(w.player.feet[2] - localTopZ + 220.0f) < 300.0f)
		return;
	float minX, minY, size;
	if (!interiorMapArea(w.here(), &minX, &minY, &size))
		return;
	float topZ = w.player.feet[2] + 220.0f;
	if (rendererDrawLocalMap(w, minX, minY, size, topZ, 4000.0f))
	{
		if (localMapCell != w.current)
		{
			mapSearchResults.clear();
			mapSearchFocusCell = -1;
			mapSearchFocusLabel.clear();
		}
		localMapCell = w.current;
		localMin[0] = minX;
		localMin[1] = minY;
		localSize = size;
		localTopZ = topZ;
	}
}

// Interior fog of war: the squares within reach of the player come out of it, the nearer the clearer (OpenMW's local
// map: an explore radius of 0.17 of a fog texture's width, 32 squares to an 8192-unit segment, so about 1350 units).
// Every frame, over the interior's local map area whether or not its picture has been drawn yet
void Session::revealLocalMap()
{
	if (w.current < 0 || !w.cells[w.current].live || !w.cells[w.current].interior)
		return;
	float localMin[2], localSize;
	if (!interiorMapArea(w.here(), &localMin[0], &localMin[1], &localSize))
		return;
	const int n = World::kMapFog;
	std::vector<u8>& fog = w.mapFog[lower(w.cells[w.current].name)];
	if (fog.size() != (size_t)(n * n))
		fog.assign(n * n, 15);
	const float radius = 0.17f * 31.0f * 8192.0f / 32.0f, square = localSize / n;
	float gx = (w.player.feet[0] - localMin[0]) / square, gy = (localMin[1] + localSize - w.player.feet[1]) / square;
	int reach = (int)ceilf(radius / square);
	for (int j = std::max(0, (int)gy - reach); j <= std::min(n - 1, (int)gy + reach); j++)
		for (int i = std::max(0, (int)gx - reach); i <= std::min(n - 1, (int)gx + reach); i++)
		{
			float dx = (i + 0.5f - gx) * square, dy = (j + 0.5f - gy) * square;
			float d2 = (dx * dx + dy * dy) / (radius * radius);
			if (d2 >= 1.0f)
				continue;
			u8 level = (u8)(d2 * 15.0f);
			u8& f = fog[j * n + i];
			if (level < f)
				f = level;
		}
}

// The player: Morrowind's compass arrow when the theme has it, else a red triangle
static void drawPlayerArrow(float sx, float sy, float yaw)
{
	if (uiPieceRotated("compass", sx, sy, 16, 16, yaw))
		return;
	float fx = sinf(yaw), fy = -cosf(yaw);
	u32 c = C2D_Color32(255, 60, 40, 255);
	C2D_DrawTriangle(sx + fx * 8, sy + fy * 8, c, sx - fx * 5 - fy * 5, sy - fy * 5 + fx * 5, c,
		sx - fx * 5 + fy * 5, sy - fy * 5 - fx * 5, c, 0.6f);
}

static void drawTransportLine(float x0, float y0, float x1, float y1, u32 color, float width = 0.7f)
{
	float dx = x1 - x0, dy = y1 - y0;
	float length = hypotf(dx, dy);
	if (length < 1.0f) return;
	float nx = -dy / length * width, ny = dx / length * width;
	C2D_DrawTriangle(x0 + nx, y0 + ny, color, x0 - nx, y0 - ny, color,
		x1 + nx, y1 + ny, color, 0.54f);
	C2D_DrawTriangle(x1 + nx, y1 + ny, color, x0 - nx, y0 - ny, color,
		x1 - nx, y1 - ny, color, 0.54f);
}

// A frame t pixels thick round x, y, w, h
static void ringRect(float x, float y, float w, float h, float t, u32 c)
{
	uiRect(x, y, w, t, c);
	uiRect(x, y + h - t, w, t, c);
	uiRect(x, y + t, t, h - 2 * t, c);
	uiRect(x + w - t, y + t, t, h - 2 * t, c);
}

// A map marker as Morrowind draws its door_icon texture: a hollow square, a bright ring between a dark rim outside
// and in, the middle clear, tinted with the font colour (OpenMW's MarkerWidget: normal, normal_over under the mouse)
static void drawMapMarker(float cx, float cy, float size, bool lit)
{
	float x = roundf(cx - size / 2), y = roundf(cy - size / 2), t = size >= 10.0f ? 2.0f : 1.0f;
	u32 c = lit ? col::textOver : col::text;
	u32 dim = C2D_Color32((u8)(((c >> 0) & 0xFF) / 3), (u8)(((c >> 8) & 0xFF) / 3), (u8)(((c >> 16) & 0xFF) / 3), 160);
	ringRect(x, y, size, size, 1.0f, dim);
	ringRect(x + 1, y + 1, size - 2, size - 2, t, c);
	ringRect(x + 1 + t, y + 1 + t, size - 2 - 2 * t, size - 2 - 2 * t, 1.0f, dim);
}

static bool drawQuestMarker(float cx, float cy, bool door, bool lit)
{
	float size = lit ? 19.0f : 16.0f;
	if (uiArt(door ? "art/compass/quest_marker1.t3x" : "art/compass/quest_marker.t3x",
		64, 64, roundf(cx - size / 2), roundf(cy - size / 2), size, size))
		return true;
	drawMapMarker(cx, cy, lit ? 14.0f : 12.0f, lit);
	return false;
}

// The selected compass pack's icons stay in private converted data. A missing
// icon falls back to a small native silhouette, or the ordinary map square.
static bool drawPlaceMarker(float cx, float cy, float size, bool lit, u8 style, const std::string& name)
{
	if (!style) { drawMapMarker(cx, cy, size, lit); return false; }
	std::string file = "art/compass/";
	int sourceSize = 32;
	if (style == 1)
	{
		file += "cities/";
		for (char ch : lower(name))
			if (ch >= 'a' && ch <= 'z') file += ch;
			else if (ch >= '0' && ch <= '9') file += ch;
			else if (ch == ' ') file += '_';
		sourceSize = 64;
	}
	else
		file += style == 2 ? "loc_settlement" : style == 3 ? "loc_diamond"
			: style == 4 ? "loc_diamond_hollow" : style == 5 ? "loc_temple" : "loc_cave";
	file += ".t3x";
	float artSize = fmaxf(size + 2.0f, style == 1 ? 15.0f : 11.0f);
	if (lit)
		uiRect(roundf(cx - artSize / 2) - 1, roundf(cy - artSize / 2) - 1,
			artSize + 2, artSize + 2, C2D_Color32(12, 9, 6, 220));
	if (uiArt(file, sourceSize, sourceSize, roundf(cx - artSize / 2), roundf(cy - artSize / 2), artSize, artSize))
		return true;
	u32 c = lit ? col::textOver : col::text;
	u32 shadow = C2D_Color32(12, 9, 6, 220);
	float r = size * 0.5f, x = roundf(cx), y = roundf(cy);
	uiRect(x - r - 1, y - r - 1, size + 2, size + 2, shadow);
	if (style == 1) // city: battlements
	{
		uiRect(x - r + 1, y - r + 3, size - 2, size - 4, c);
		uiRect(x - r + 1, y - r, 2, 3, c);
		uiRect(x - 1, y - r, 2, 3, c);
		uiRect(x + r - 3, y - r, 2, 3, c);
		uiRect(x - 1, y + 1, 2, r - 2, shadow);
	}
	else if (style == 2) // settlement: house
	{
		C2D_DrawTriangle(x, y - r + 1, c, x - r + 1, y, c, x + r - 1, y, c, 0.54f);
		uiRect(x - r + 2, y, size - 4, r - 1, c);
		uiRect(x - 1, y + 1, 2, r - 2, shadow);
	}
	else if (style == 3 || style == 4) // landmark: filled diamond; ruin: outline
	{
		if (style == 3)
		{
			C2D_DrawTriangle(x, y - r + 1, c, x - r + 1, y, c, x, y + r - 1, c, 0.54f);
			C2D_DrawTriangle(x, y - r + 1, c, x + r - 1, y, c, x, y + r - 1, c, 0.54f);
		}
		else
		{
			drawTransportLine(x, y - r + 1, x + r - 1, y, c, 0.8f);
			drawTransportLine(x + r - 1, y, x, y + r - 1, c, 0.8f);
			drawTransportLine(x, y + r - 1, x - r + 1, y, c, 0.8f);
			drawTransportLine(x - r + 1, y, x, y - r + 1, c, 0.8f);
		}
	}
	else if (style == 5) // temple: cross
	{
		uiRect(x - 1, y - r + 1, 3, size - 2, c);
		uiRect(x - r + 1, y - 1, size - 2, 3, c);
	}
	else // cave: roof and dark opening
	{
		C2D_DrawTriangle(x, y - r + 1, c, x - r + 1, y + r - 1, c, x + r - 1, y + r - 1, c, 0.54f);
		uiRect(x - 1, y + 1, 3, r - 1, shadow);
	}
	return false;
}

static void drawUnvisitedPlaceMarker(float cx, float cy)
{
	const u32 color = C2D_Color32(154, 146, 132, 210);
	ringRect(roundf(cx - 3), roundf(cy - 3), 7, 7, 1, color);
}

// A marker's name in a framed box above it (below when there's no room), kept inside the view
static void drawMapTip(const std::string& name, float mx, float my, float x, float y, float vw)
{
	float tw = uiTextWidth(name, 0.45f), lh = uiLineHeight(0.45f);
	float lx = fminf(fmaxf(mx - tw / 2 - 3, x + 2), x + vw - tw - 8);
	float ly = my - 8 - lh - 4 < y + 2 ? my + 8 : my - 8 - lh - 4;
	uiRect(lx, ly, tw + 6, lh + 4, C2D_Color32(0, 0, 0, 200));
	uiFrame(lx, ly, tw + 6, lh + 4);
	uiText(lx + 3, ly + 2, 0.45f, col::header, name);
}

// Detect Animal / Enchantment / Key: what's within the spell's range (magnitude in feet) shows as dots
void Session::drawDetected(const std::function<bool(float, float, float*, float*)>& toScreen)
{
	float animal = w.effectTotal(64) * 22.0f, magic = w.effectTotal(65) * 22.0f, keys = w.effectTotal(66) * 22.0f;
	if (animal <= 0.0f && magic <= 0.0f && keys <= 0.0f)
		return;
	auto isKey = [](const std::string& id) { return id.compare(0, 4, "key_") == 0 || id.find("_key") != std::string::npos; };
	auto enchanted = [&](const std::string& id) { const Object* o = w.game.object(id); return o && !o->ench.empty(); };
	w.forLoadedRefs([&](int i) {
		const Ref& r = w.refs[i];
		if (!r.visible() || r.pickedUp)
			return;
		float dx = r.pos[0] - w.player.feet[0], dy = r.pos[1] - w.player.feet[1];
		float d = sqrtf(dx * dx + dy * dy);
		u32 colour = 0;
		if (animal > 0.0f && d < animal && r.actor >= 0 && !r.dead && w.game.actors[r.actor].creature)
			colour = C2D_Color32(230, 120, 60, 255);
		bool holdsMagic = r.obj && !r.obj->ench.empty(), holdsKey = isKey(r.idLower);
		for (auto& c : r.contents)
		{
			holdsMagic |= enchanted(c.second);
			holdsKey |= isKey(c.second);
		}
		if (!colour && magic > 0.0f && d < magic && holdsMagic)
			colour = C2D_Color32(120, 150, 255, 255);
		if (!colour && keys > 0.0f && d < keys && holdsKey)
			colour = C2D_Color32(250, 230, 90, 255);
		float sx, sy;
		if (colour && toScreen(r.pos[0], r.pos[1], &sx, &sy))
		{
			uiRect(sx - 2, sy - 2, 4, 4, C2D_Color32(0, 0, 0, 200));
			uiRect(sx - 1, sy - 1, 2, 2, colour);
		}
	});
}

// A part of a map picture (srcW x srcH pixels from srcX, srcY of a texW x texH texture) at (sx, sy), scaled.
// Whole-number scales stay crisp (nearest); the others are smoothed.
static void drawMapPart(C3D_Tex* tex, int texW, int texH, int srcX, int srcY, int srcW, int srcH, float sx, float sy, float scale)
{
	if (srcW <= 0 || srcH <= 0)
		return;
	GPU_TEXTURE_FILTER_PARAM filter = fabsf(scale - roundf(scale)) < 0.001f ? GPU_NEAREST : GPU_LINEAR;
	C3D_TexSetFilter(tex, filter, filter);
	Tex3DS_SubTexture sub = { (u16)srcW, (u16)srcH, (float)srcX / texW, 1.0f - (float)srcY / texH,
		(float)(srcX + srcW) / texW, 1.0f - (float)(srcY + srcH) / texH };
	C2D_Image img = { tex, &sub };
	C2D_DrawImageAt(img, sx, sy, 0.5f, nullptr, scale, scale);
}

// The fog of war over an interior's local map as a 32 x 32 texture (black, its alpha the fog), drawn over the picture
// smoothed so the edge of what was seen fades. False when there's none for the cell.
bool Session::drawLocalFog(float ox, float oy, float picture)
{
	if (w.current < 0 || !w.cells[w.current].interior)
		return false;
	auto it = w.mapFog.find(lower(w.cells[w.current].name));
	const int n = World::kMapFog;
	if (it == w.mapFog.end() || it->second.size() != (size_t)(n * n))
		return false;
	if (!fogTexReady)
	{
		if (!C3D_TexInit(&fogTex, n, n, GPU_RGBA8))
			return false;
		C3D_TexSetWrap(&fogTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
		fogTexReady = true;
	}
	// The PICA's layout: 8 x 8 tiles in rows from the bottom of the picture, Morton order inside a tile; a texel is
	// ABGR (alpha in the low byte)
	u32* data = (u32*)fogTex.data;
	for (int row = 0; row < n; row++)
		for (int tx = 0; tx < n; tx++)
		{
			int ty = n - 1 - row;
			int m = (tx & 1) | ((ty & 1) << 1) | ((tx & 2) << 1) | ((ty & 2) << 2) | ((tx & 4) << 2) | ((ty & 4) << 3);
			int at = ((ty >> 3) * (n >> 3) + (tx >> 3)) * 64 + m;
			u8 a = (u8)(it->second[row * n + tx] * 17);
			data[at] = ((u32)8 << 24) | ((u32)7 << 16) | ((u32)6 << 8) | a;
		}
	C3D_TexFlush(&fogTex);
	C3D_TexSetFilter(&fogTex, GPU_LINEAR, GPU_LINEAR);
	Tex3DS_SubTexture sub = { (u16)n, (u16)n, 0.0f, 1.0f, 1.0f, 0.0f };
	C2D_Image img = { &fogTex, &sub };
	C2D_DrawImageAt(img, ox, oy, 0.5f, nullptr, picture / n, picture / n);
	return true;
}

// full: the map screen (pannable, the unvisited cells dark, detail tiles when zoomed in, markers whose names show
// under the finger); not full: the HUD's minimap, always round the player. local: the local map, else the world map
void Session::drawMapView(float x, float y, float vw, float vh, float zoom, bool full, bool local)
{
	if (full) transportRoutesDrawn = 0;
	if (full && !local) { mapStyledPlacesDrawn = mapArtPlacesDrawn = mapUnvisitedPlacesDrawn = 0; loadMapLocationStyles(); }
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, (u32)(240 - (y + vh)), (u32)(320 - (x + vw)), (u32)(240 - y), (u32)(320 - x));
	uiRect(x, y, vw, vh, C2D_Color32(12, 9, 6, 255));
	bool outside = w.current >= 0 && !w.cells[w.current].interior;
	const UiInput& in = uiIn();
	float ax = 0, ay = 0;
	bool arrow = false;
	if (full) mapQuestArtDrawn = 0;
	float searchSX = 0.0f, searchSY = 0.0f;
	bool showSearchFocus = false;
	// The markers in view: where, which (a ref / a label), the name it shows, its size, the square it's under
	struct Marker { float sx, sy, size; int id; std::string name; };
	std::vector<Marker> markers;
	if (!local && ensureMapTexture())
	{
		const MapDef& m = w.game.map;
		// Map pixels, north up (the picture's own pixels, 1 = unitsPerPixel world units)
		auto mapX = [&](float wx) { return (wx - m.originX) / m.unitsPerPixel; };
		auto mapY = [&](float wy) { return m.height - (wy - m.originY) / m.unitsPerPixel; };
		// (indoors the world map opens on its middle: the player isn't on it)
		float cx = outside ? mapX(w.player.feet[0]) : m.width / 2.0f, cy = outside ? mapY(w.player.feet[1]) : m.height / 2.0f;
		if (full)
		{
			if (!mapViewSet)
			{
				mapCX = cx;
				mapCY = cy;
				mapViewSet = true;
			}
			cx = mapCX;
			cy = mapCY;
		}
		// The view stays on the map (centred when the map is smaller than the view)
		float halfW = vw / zoom / 2, halfH = vh / zoom / 2;
		cx = halfW * 2 >= m.width ? m.width / 2.0f : fmaxf(halfW, fminf(cx, m.width - halfW));
		cy = halfH * 2 >= m.height ? m.height / 2.0f : fmaxf(halfH, fminf(cy, m.height - halfH));
		if (full)
		{
			mapCX = cx;
			mapCY = cy;
		}
		// Top left of the view, on a whole screen pixel
		float left = roundf((cx - halfW) * zoom) / zoom, top = roundf((cy - halfH) * zoom) / zoom;
		float right = left + vw / zoom, bottom = top + vh / zoom;
		// The detail tiles that show, when zoomed in past the base picture's own pixels
		bool detail = false;
		if (full && zoom > 1.0f && m.detailUnitsPerPixel > 0.0f && !m.tiles.empty())
		{
			float ds = m.unitsPerPixel / m.detailUnitsPerPixel;      // detail pixels to a map pixel
			float zd = zoom / ds;
			bool seen[4] = {}, all = true;
			int count = (int)std::min<size_t>(m.tiles.size(), 4);
			for (int i = 0; i < count; i++)
			{
				const MapTile& t = m.tiles[i];
				seen[i] = t.x < right * ds && t.x + t.w > left * ds && t.y < bottom * ds && t.y + t.h > top * ds;
				all &= !seen[i] || ensureMapTile(i);
			}
			if (all)
			{
				detail = true;
				for (int i = 0; i < count; i++)
				{
					if (!seen[i])
						continue;
					const MapTile& t = m.tiles[i];
					int ix0 = std::max((int)floorf(left * ds), t.x), ix1 = std::min((int)ceilf(right * ds), t.x + t.w);
					int iy0 = std::max((int)floorf(top * ds), t.y), iy1 = std::min((int)ceilf(bottom * ds), t.y + t.h);
					drawMapPart(&mapTiles[i].tex, t.texWidth, t.texHeight, t.ox + ix0 - t.x, t.oy + iy0 - t.y, ix1 - ix0, iy1 - iy0,
						x + (ix0 - left * ds) * zd, y + (iy0 - top * ds) * zd, zd);
				}
			}
			// Memory is tight: only two tiles stay loaded beyond the ones in view
			int loaded = 0;
			for (int i = 0; i < count; i++)
				loaded += mapTiles[i].loaded;
			for (int i = 0; i < count && loaded > 2; i++)
				if (mapTiles[i].loaded && !seen[i])
				{
					LinearGuard guard;
					C3D_TexDelete(&mapTiles[i].tex);
					mapTiles[i].loaded = false;
					loaded--;
				}
		}
		else if (zoom <= 1.0f)
			freeMapTiles();
		if (!detail)
		{
			int sx0 = (int)floorf(fmaxf(left, 0.0f)), sx1 = (int)ceilf(fminf(right, (float)m.width));
			int sy0 = (int)floorf(fmaxf(top, 0.0f)), sy1 = (int)ceilf(fminf(bottom, (float)m.height));
			drawMapPart(&mapTex, m.texWidth, m.texHeight, sx0, sy0, sx1 - sx0, sy1 - sy0, x + (sx0 - left) * zoom, y + (sy0 - top) * zoom, zoom);
		}
		// Each selected LAND profile contributes only its changed map pixels. The same
		// view clipping and scale apply to the HUD, full map, and 2x detail map.
		float ds = detail ? m.unitsPerPixel / m.detailUnitsPerPixel : 1.0f;
		float patchScale = zoom / ds;
		std::vector<bool> visiblePatches(m.patches.size(), false);
		for (size_t i = 0; i < m.patches.size(); i++)
		{
			const MapPatchImage& p = detail ? m.patches[i].detail : m.patches[i].base;
			if (p.file.empty()) continue;
			int ix0 = std::max(p.x, (int)floorf(left * ds));
			int iy0 = std::max(p.y, (int)floorf(top * ds));
			int ix1 = std::min(p.x + p.w, (int)ceilf(right * ds));
			int iy1 = std::min(p.y + p.h, (int)ceilf(bottom * ds));
			if (ix1 <= ix0 || iy1 <= iy0) continue;
			visiblePatches[i] = true;
			if (!ensureMapPatch((int)i, detail)) continue;
			C3D_Tex* tex = detail ? &mapPatchTex[i].detail : &mapPatchTex[i].base;
			drawMapPart(tex, p.texWidth, p.texHeight, ix0 - p.x, iy0 - p.y,
				ix1 - ix0, iy1 - iy0, x + (ix0 - left * ds) * patchScale,
				y + (iy0 - top * ds) * patchScale, patchScale);
		}
		// Keep only the regions visible in this view. A world with many switched
		// cells should not accumulate their textures as the player explores.
		if (!mapPatchTex.empty())
		{
			LinearGuard guard;
			for (size_t i = 0; i < mapPatchTex.size(); i++)
				if (!visiblePatches[i])
				{
				MapPatchTex& state = mapPatchTex[i];
				if (state.baseLoaded) C3D_TexDelete(&state.base);
				if (state.detailLoaded) C3D_TexDelete(&state.detail);
				state.baseLoaded = state.detailLoaded = false;
				}
		}
		auto toScreen = [&](float mx, float my, float* sx, float* sy) {
			*sx = x + (mapX(mx) - left) * zoom;
			*sy = y + (mapY(my) - top) * zoom;
			return *sx >= x && *sx < x + vw && *sy >= y && *sy < y + vh;
		};
		if (full)
		{
			// Morrowind's unexplored map: the cells never visited (or revealed by ShowMap) are dark
			const float cellPx = 8192.0f / m.unitsPerPixel;
			int gx0 = (int)floorf(m.originX / 8192.0f), gy0 = (int)floorf(m.originY / 8192.0f);
			int nx = (int)ceilf(m.width / cellPx), ny = (int)ceilf(m.height / cellPx);
			auto edgeX = [&](int gx) { return roundf(x + (mapX(gx * 8192.0f) - left) * zoom); };
			auto edgeY = [&](int gy) { return roundf(y + (mapY(gy * 8192.0f) - top) * zoom); };
			u32 fog = C2D_Color32(8, 7, 6, 225);
			for (int gy = gy0; !consoleFogOfWarOff && gy < gy0 + ny; gy++)
			{
				float y1 = edgeY(gy), y0 = edgeY(gy + 1);       // its south and north edges
				if (y1 < y || y0 > y + vh)
					continue;
				for (int gx = gx0; gx < gx0 + nx; gx++)
				{
					if (w.mapCellSeen(gx, gy))
						continue;
					int run = gx;
					while (run + 1 < gx0 + nx && !w.mapCellSeen(run + 1, gy))
						run++;
					float x0 = edgeX(gx), x1 = edgeX(run + 1);
					if (x1 > x && x0 < x + vw)
						uiRect(x0, y0, x1 - x0, y1 - y0, fog);
					gx = run;
				}
			}
			if (mapShowTransport)
			{
				loadTransportRoutes();
				const u32 colors[4] = { C2D_Color32(211, 170, 81, 185), C2D_Color32(98, 171, 183, 185),
					C2D_Color32(136, 134, 203, 185), C2D_Color32(177, 143, 100, 185) };
				for (const TransportRoute& route : transportRoutes)
				{
					if (!w.mapKnown.count(lower(route.from)) || !w.mapKnown.count(lower(route.to))) continue;
					float x0, y0, x1, y1;
					toScreen(route.fromX, route.fromY, &x0, &y0);
					toScreen(route.toX, route.toY, &x1, &y1);
					if (fmaxf(x0, x1) < x || fminf(x0, x1) > x + vw
						|| fmaxf(y0, y1) < y || fminf(y0, y1) > y + vh) continue;
					drawTransportLine(x0, y0, x1, y1, colors[route.kind]);
					transportRoutesDrawn++;
				}
			}
			// A planned route remains visible even when the general network layer is off.
			for (const MapRouteLeg& leg : mapRouteLegs)
			{
				if (leg.route < 0 || leg.route >= (int)transportRoutes.size()) continue;
				const TransportRoute& route = transportRoutes[leg.route];
				float x0, y0, x1, y1;
				toScreen(route.fromX, route.fromY, &x0, &y0);
				toScreen(route.toX, route.toY, &x1, &y1);
				if (fmaxf(x0, x1) < x || fminf(x0, x1) > x + vw
					|| fmaxf(y0, y1) < y || fminf(y0, y1) > y + vh) continue;
				drawTransportLine(x0, y0, x1, y1, C2D_Color32(248, 220, 114, 255), 1.8f);
			}
			// The places the player has been to or learned about, each a marker (OpenMW's global map: a marker a
			// named place, the bigger the more cells it covers; its name under the mouse)
			for (size_t k = 0; k < m.labels.size(); k++)
			{
				const MapLabel& l = m.labels[k];
				float sx, sy;
				bool visited = w.mapKnown.count(lower(l.text)) != 0;
				if (mapPlaceScope == 0 || (mapPlaceScope == 1 && !visited) || !toScreen(l.x, l.y, &sx, &sy))
					continue;
				float size = 8.0f + 2.0f * floorf(sqrtf((float)std::max(1, l.cells)) - 1.0f) + (zoom >= 3.0f ? 2.0f : 0.0f);
				markers.push_back({ sx, sy, visited ? size : 7.0f, (int)k,
					visited ? l.text : "Unvisited: " + l.text });
			}
			for (size_t k = 0; k < w.mapNotes.size(); k++)
			{
				const MapNote& note = w.mapNotes[k];
				float sx, sy;
				bool visible = note.quest.empty() ? mapShowNotes : mapShowQuestPins;
				if (visible && note.cell.empty() && toScreen(note.x, note.y, &sx, &sy))
					markers.push_back({ sx, sy, note.quest == w.trackedQuest && !note.quest.empty() ? 13.0f : 10.0f,
						(int)(m.labels.size() + k), note.text });
			}
			if (mapShowQuestPins)
				for (size_t k = 0; k < questHints.size(); k++)
				{
					const QuestHint& hint = questHints[k];
					float sx, sy;
					if (hint.cell.empty() && toScreen(hint.pos[0], hint.pos[1], &sx, &sy))
						markers.push_back({ sx, sy, 12.0f, kQuestHintMarkerBase + (int)k, "Lead: " + hint.label });
				}
		}
		if (outside)
		{
			if (mapShowDetect) drawDetected(toScreen);
			toScreen(w.player.feet[0], w.player.feet[1], &ax, &ay);
			arrow = true;
		}
	}
	else if (local && localMapCell == (outside ? -2 : w.current))
	{
		// The whole picture fits the view at the first zoom step; zoomed in, the map screen opens on the player and
		// pans (the HUD's follows the player)
		const float texSize = 256.0f;
		float s = fminf(vw, vh) / texSize * zoom, picture = texSize * s;
		float px = (w.player.feet[0] - localMin[0]) / localSize * texSize;
		float py = (localMin[1] + localSize - w.player.feet[1]) / localSize * texSize;
		float cx = px, cy = py;
		if (full)
		{
			if (!mapViewSet)
			{
				mapCX = px;
				mapCY = py;
				mapViewSet = true;
			}
			cx = mapCX;
			cy = mapCY;
		}
		float ox = picture <= vw ? x + (vw - picture) / 2.0f : fminf(x, fmaxf(x + vw - picture, x + vw / 2 - cx * s));
		float oy = picture <= vh ? y + (vh - picture) / 2.0f : fminf(y, fmaxf(y + vh - picture, y + vh / 2 - cy * s));
		ox = roundf(ox);
		oy = roundf(oy);
		if (full)
		{
			// (the view's centre as it ended up, kept on the picture)
			mapCX = picture <= vw ? texSize / 2 : (x + vw / 2 - ox) / s;
			mapCY = picture <= vh ? texSize / 2 : (y + vh / 2 - oy) / s;
		}
		// (the markers below don't need the picture)
		if (C3D_Tex* tex = rendererLocalMap())
		{
			Tex3DS_SubTexture sub = { 256, 256, 0.0f, 1.0f, 1.0f, 0.0f };
			C2D_Image img = { tex, &sub };
			C2D_DrawImageAt(img, ox, oy, 0.5f, nullptr, s, s);
		}
		// Doors, as Morrowind marks them; under the fog of war indoors, as OpenMW draws them (and no name shows)
		auto fog = !outside ? w.mapFog.find(lower(w.cells[w.current].name)) : w.mapFog.end();
		const int fn = World::kMapFog;
		if (mapShowDoors) w.forLoadedRefs([&](int i) {
			const Ref& r = w.refs[i];
			if (!r.hasDest || !r.visible() || r.destCell.empty())
				return;
			float tx = (r.pos[0] - localMin[0]) / localSize * texSize, ty = (localMin[1] + localSize - r.pos[1]) / localSize * texSize;
			float dx = roundf(ox + tx * s), dy = roundf(oy + ty * s);
			if (dx < x - 6 || dx > x + vw + 6 || dy < y - 6 || dy > y + vh + 6)
				return;
			if (fog != w.mapFog.end() && fog->second.size() == (size_t)(fn * fn))
			{
				int gi = std::max(0, std::min(fn - 1, (int)(tx / texSize * fn))), gj = std::max(0, std::min(fn - 1, (int)(ty / texSize * fn)));
				if (fog->second[gj * fn + gi] >= 12)
					return;
			}
			markers.push_back({ dx, dy, full ? 10.0f : 8.0f, i, r.destCell });
		});
		if (full)
		{
			std::string scope = mapNoteScope();
			for (size_t k = 0; k < w.mapNotes.size(); k++)
			{
				const MapNote& note = w.mapNotes[k];
				if (note.cell != scope || !(note.quest.empty() ? mapShowNotes : mapShowQuestPins)) continue;
				float tx = (note.x - localMin[0]) / localSize * texSize;
				float ty = (localMin[1] + localSize - note.y) / localSize * texSize;
				float dx = roundf(ox + tx * s), dy = roundf(oy + ty * s);
				if (dx >= x - 6 && dx <= x + vw + 6 && dy >= y - 6 && dy <= y + vh + 6)
					markers.push_back({ dx, dy, note.quest == w.trackedQuest && !note.quest.empty() ? 13.0f : 10.0f,
						kLocalNoteMarkerBase + (int)k, note.text });
			}
			if (mapShowQuestPins)
				for (size_t k = 0; k < questHints.size(); k++)
				{
					const QuestHint& hint = questHints[k];
					if (hint.cell.empty() ? !outside : lower(hint.cell) != lower(w.cellName())) continue;
					float dx = roundf(ox + (hint.pos[0] - localMin[0]) / localSize * texSize * s);
					float dy = roundf(oy + (localMin[1] + localSize - hint.pos[1]) / localSize * texSize * s);
					if (dx >= x - 6 && dx <= x + vw + 6 && dy >= y - 6 && dy <= y + vh + 6)
						markers.push_back({ dx, dy, 12.0f, kQuestHintMarkerBase + (int)k, "Lead: " + hint.label });
				}
		}
		if (mapShowDetect) drawDetected([&](float mx, float my, float* sx, float* sy) {
			*sx = ox + (mx - localMin[0]) / localSize * texSize * s;
			*sy = oy + (localMin[1] + localSize - my) / localSize * texSize * s;
			return *sx >= x && *sx < x + vw && *sy >= y && *sy < y + vh;
		});
		ax = ox + px * s;
		ay = oy + py * s;
		arrow = true;
		if (full && mapSearchFocusCell == (outside ? -2 : w.current) && !mapSearchFocusLabel.empty())
		{
			searchSX = ox + mapSearchFocusX * s;
			searchSY = oy + mapSearchFocusY * s;
			showSearchFocus = searchSX >= x + 6 && searchSX <= x + vw - 6
				&& searchSY >= y + 6 && searchSY <= y + vh - 6;
		}
		// the fog over the picture, the markers under it drawn first
		for (auto& mk : markers)
			if (mk.id < kLocalNoteMarkerBase)
				drawMapMarker(mk.sx, mk.sy, mk.size, false);
		drawLocalFog(ox, oy, picture);
		if (outside && showCellBorders)
		{
			// The local map is the 3DS terrain-border debug view: one line per 8192-unit exterior cell.
			for (int gx = (int)floorf(localMin[0] / 8192.0f);
				gx <= (int)floorf((localMin[0] + localSize) / 8192.0f); ++gx)
			{
				float sx = ox + (gx * 8192.0f - localMin[0]) / localSize * picture;
				if (sx >= x && sx <= x + vw)
					uiRect(sx, y, 1.0f, vh, col::link);
			}
			for (int gy = (int)floorf(localMin[1] / 8192.0f);
				gy <= (int)floorf((localMin[1] + localSize) / 8192.0f); ++gy)
			{
				float sy = oy + (localMin[1] + localSize - gy * 8192.0f) / localSize * picture;
				if (sy >= y && sy <= y + vh)
					uiRect(x, sy, vw, 1.0f, col::link);
			}
		}
		if (full && mapWalkCell == w.current && mapWalkPoints.size() >= 2)
			for (size_t k = 1; k < mapWalkPoints.size(); k++)
			{
				const MapWalkPoint& a = mapWalkPoints[k - 1];
				const MapWalkPoint& b = mapWalkPoints[k];
				float x0 = ox + (a.x - localMin[0]) / localSize * picture;
				float y0 = oy + (localMin[1] + localSize - a.y) / localSize * picture;
				float x1 = ox + (b.x - localMin[0]) / localSize * picture;
				float y1 = oy + (localMin[1] + localSize - b.y) / localSize * picture;
				if (fmaxf(x0, x1) < x || fminf(x0, x1) > x + vw
					|| fmaxf(y0, y1) < y || fminf(y0, y1) > y + vh) continue;
				drawTransportLine(x0, y0, x1, y1, C2D_Color32(248, 220, 114, 255), 1.8f);
			}
	}
	else
		uiTextCentered(x + vw / 2, y + vh / 2 - 8, 0.45f, col::textDim, outside && !local ? "No map" : "...");
	// A marker's name on the map screen: tap it, and it stays until the next tap (a finger dragged on the map pans it)
	int& pinned = local ? mapDoorTip : mapPlaceTip;
	if (full && in.tapped && in.tapY >= y && in.tapY < y + vh && in.tapX >= x && in.tapX < x + vw)
	{
		int tapped = -1;
		float best = 1e9f;
		for (auto& mk : markers)
		{
			float reach = fmaxf(11.0f, mk.size / 2 + 4);
			float ddx = in.tapX - mk.sx, ddy = in.tapY - mk.sy;
			if (fabsf(ddx) <= reach && fabsf(ddy) <= reach && ddx * ddx + ddy * ddy < best)
			{
				best = ddx * ddx + ddy * ddy;
				tapped = mk.id;
			}
		}
		pinned = tapped == pinned ? -1 : tapped;
		if (!local && pinned != mapRouteTarget)
		{
			mapRouteLegs.clear();
			mapRouteReady = false;
			mapRouteTarget = -1;
		}
		if (local && pinned != mapWalkMarker)
		{
			mapWalkPoints.clear();
			mapWalkCell = mapWalkMarker = -1;
		}
		if (tapped >= 0)
			playSound(-1, "Menu Click");
	}
	if (!local)
		for (auto& mk : markers)
		{
			if (mk.id >= kQuestHintMarkerBase)
			{
				int k = mk.id - kQuestHintMarkerBase;
				const Object* object = k >= 0 && k < (int)questHints.size() ? w.game.object(questHints[k].id) : nullptr;
				if (drawQuestMarker(mk.sx, mk.sy, object && object->type == "DOOR", mk.id == pinned))
					mapQuestArtDrawn++;
				continue;
			}
			int noteIndex = mk.id - (int)w.game.map.labels.size();
			bool trackedNote = !w.trackedQuest.empty() && noteIndex >= 0 && noteIndex < (int)w.mapNotes.size()
				&& w.mapNotes[noteIndex].quest == w.trackedQuest;
			u8 style = 0;
			if (mk.id >= 0 && mk.id < (int)w.game.map.labels.size())
			{
				if (!w.mapKnown.count(lower(w.game.map.labels[mk.id].text)))
				{
					drawUnvisitedPlaceMarker(mk.sx, mk.sy);
					mapUnvisitedPlacesDrawn++;
					continue;
				}
				auto found = mapLocationStyles.find(lower(w.game.map.labels[mk.id].text));
				if (found != mapLocationStyles.end()) style = found->second;
			}
			if (drawPlaceMarker(mk.sx, mk.sy, mk.size, mk.id == pinned || trackedNote || mk.id >= kQuestHintMarkerBase,
				style, mk.id >= 0 && mk.id < (int)w.game.map.labels.size() ? w.game.map.labels[mk.id].text : ""))
				mapArtPlacesDrawn++;
			if (style) mapStyledPlacesDrawn++;
		}
	else
		for (auto& mk : markers)
			if (mk.id == pinned || mk.id >= kLocalNoteMarkerBase)
			{
				if (mk.id >= kQuestHintMarkerBase)
				{
					int k = mk.id - kQuestHintMarkerBase;
					const Object* object = k >= 0 && k < (int)questHints.size() ? w.game.object(questHints[k].id) : nullptr;
					if (drawQuestMarker(mk.sx, mk.sy, object && object->type == "DOOR", mk.id == pinned))
						mapQuestArtDrawn++;
					continue;
				}
				int noteIndex = mk.id - kLocalNoteMarkerBase;
				bool trackedNote = !w.trackedQuest.empty() && noteIndex >= 0 && noteIndex < (int)w.mapNotes.size()
					&& w.mapNotes[noteIndex].quest == w.trackedQuest;
				drawMapMarker(mk.sx, mk.sy, mk.size, mk.id == pinned || trackedNote || mk.id >= kQuestHintMarkerBase);
			}
	if (arrow)
		drawPlayerArrow(ax, ay, w.player.yaw);
	if (showSearchFocus)
	{
		drawMapMarker(searchSX, searchSY, 14.0f, true);
		drawMapTip(mapSearchFocusLabel, searchSX, searchSY, x, y, vw);
	}
	for (auto& mk : markers)
		if (mk.id == pinned)
			drawMapTip(mk.name, mk.sx, mk.sy, x, y, vw);
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	uiFrame(x, y, vw, vh);
}

void Session::drawCompassSettings()
{
	const UiInput& in = uiIn();
	header("Compass", compassHelpPage ? "Guide" : "L/R: Pages");
	if (compassHelpPage)
	{
		uiPanel(8, 30, 304, 169);
		uiText(16, 39, 0.43f, col::header, "Directions and nearby places");
		uiTextBox(scroll, 16, 65, 288, 124,
			"Track a lead in Journal or pin a point on the map.\n\n"
			"Use Display, Labels and Colors to change the compass. Settings save automatically.", 0.43f, true);
		if (uiButton(8, 208, 304, 28, "Back to Compass", true) || (in.down & KEY_B))
		{
			compassHelpPage = false;
			focus = 0;
		}
		return;
	}
	if (in.down & KEY_L) { compassSettingsTab = (compassSettingsTab + 2) % 3; focus = 0; }
	if (in.down & KEY_R) { compassSettingsTab = (compassSettingsTab + 1) % 3; focus = 0; }
	const char* pages[] = { "Display", "Labels", "Colors" };
	for (int tab = 0; tab < 3; ++tab)
		if (uiButton(8 + tab * 104, 27, 100, 24, pages[tab], false))
		{
			compassSettingsTab = tab;
			focus = 0;
		}
	int count;
	const CompassAppearance::Field* fields = CompassAppearance::fields(count);
	std::vector<const CompassAppearance::Field*> rows;
	for (int i = 0; i < count; ++i)
		if (fields[i].page == compassSettingsTab) rows.push_back(&fields[i]);
	const int total = (int)rows.size() + 3;
	if (in.down & KEY_DOWN) focus = (focus + 1) % total;
	if (in.down & KEY_UP) focus = (focus + total - 1) % total;
	for (int row = 0; row < (int)rows.size(); ++row)
	{
		const CompassAppearance::Field& field = *rows[row];
		int& value = compassAppearance.*field.value;
		int before = value;
		float y = 56 + row * 24;
		if (field.max == 1)
		{
			std::string label = std::string(field.label) + ": "
				+ (field.value == &CompassAppearance::bottom ? (value ? "Lower edge" : "Upper edge") : value ? "On" : "Off");
			if (uiButton(12, y, 296, 23, label, focus == row)
				|| (focus == row && (in.down & (KEY_LEFT | KEY_RIGHT))))
			{
				value = !value;
				focus = row;
			}
		}
		else
		{
			std::string label = std::string(field.label) + ": " + std::to_string(value);
			uiText(12, y + 5, 0.34f, focus == row ? col::header : col::text, label);
			if (uiButton(132, y, 23, 23, "-", false)) { value -= field.step; focus = row; }
			if (uiButton(281, y, 27, 23, "+", false)) { value += field.step; focus = row; }
			if (focus == row && (in.down & KEY_LEFT)) value -= field.step;
			if (focus == row && (in.down & (KEY_RIGHT | KEY_A))) value += field.step;
			if (in.touching && in.touchX >= 158 && in.touchX <= 275 && in.touchY >= y && in.touchY < y + 23)
			{
				float fraction = fmaxf(0.0f, fminf(1.0f, (in.touchX - 160) / 112.0f));
				value = field.min + (int)roundf(fraction * (field.max - field.min) / field.step) * field.step;
				focus = row;
			}
			value = std::max(field.min, std::min(field.max, value));
			uiRect(160, y + 7, 112, 9, col::panelLight);
			uiRect(160, y + 7, 112.0f * (value - field.min) / (field.max - field.min), 9, col::header);
		}
		value = std::max(field.min, std::min(field.max, value));
		if (value != before) compassSettingsDirty = true;
	}
	if (compassSettingsTab == 1)
		uiText(12, 119, 0.39f, col::textDim, "Brief notices when you enter or discover a place.");
	if (uiButton(8, 208, 100, 28, "Defaults", focus == (int)rows.size()))
	{
		compassAppearance = CompassAppearance();
		compassSettingsDirty = true;
	}
	if (uiButton(112, 208, 100, 28, "Guide", focus == (int)rows.size() + 1))
	{
		compassHelpPage = true;
		scroll = UiScroll();
	}
	if (uiButton(216, 208, 96, 28, "Back", focus == (int)rows.size() + 2) || (in.down & KEY_B))
	{
		compassSettingsPage = false;
		focus = 9;
	}
	if (compassSettingsDirty && (!in.touching || !compassSettingsPage))
	{
		saveSettings();
		compassSettingsDirty = false;
	}
}

void Session::drawMap()
{
	if (compassSettingsPage) { drawCompassSettings(); return; }
	refreshQuestHints();
	if (mapWalkCell == w.current && mapWalkPoints.size() >= 2
		&& hypotf(mapWalkPoints.front().x - w.player.feet[0], mapWalkPoints.front().y - w.player.feet[1]) > 80.0f)
		planLocalWalkRoute(mapWalkMarker);
	static const float kMapZooms[kMapZoomSteps] = { 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
	const UiInput& in = uiIn();
	bool outside = w.current >= 0 && !w.cells[w.current].interior;
	// Mournhold's districts are separate Tribunal cells, not part of the
	// Vvardenfell/Solstheim world-map grid. Keep their useful local map visible
	// instead of showing an unexplored, unpositioned world map.
	bool mournhold = lower(w.cellName()).rfind("mournhold,", 0) == 0;
	if (mournhold && !mapLocal) { mapLocal = true; mapViewSet = false; }
	if (!mapViewSet && mapPinnedView && mapPinnedScope == (mapLocal ? mapNoteScope() : "world"))
	{
		if (!mapLocal && w.game.map.unitsPerPixel > 0)
		{
			const MapDef& m = w.game.map;
			mapCX = (mapPinnedX - m.originX) / m.unitsPerPixel;
			mapCY = m.height - (mapPinnedY - m.originY) / m.unitsPerPixel;
			mapViewSet = true;
		}
		else if (mapLocal && localSize > 0
			&& localMapCell == (outside ? -2 : w.current))
		{
			mapCX = (mapPinnedX - localMin[0]) / localSize * 256.0f;
			mapCY = (localMin[1] + localSize - mapPinnedY) / localSize * 256.0f;
			mapViewSet = true;
		}
		if (mapViewSet) mapZoomIdx = mapPinnedZoom;
	}
	auto travelTarget = [&](int marker, int* cell, int* cost) {
		const MapDef& m = w.game.map;
		if (!outside || mapLocal || marker < 0 || marker >= (int)m.labels.size()) return false;
		const MapLabel& place = m.labels[marker];
		if (!w.mapKnown.count(lower(place.text))) return false;
		int destination = w.gridCell((int)floorf(place.x / 8192.0f), (int)floorf(place.y / 8192.0f));
		if (destination < 0) return false;
		if (cell) *cell = destination;
		if (cost) *cost = (int)ceilf(30.0f + hypotf(place.x - w.player.feet[0],
			place.y - w.player.feet[1]) / 16384.0f * 4.0f);
		return true;
	};
	header(mapRoutePage ? (mapLocal ? "Walking Route" : "Transport Route")
		: mournhold ? "Mournhold Map" : mapLocal ? "Local Map" : "World Map", w.cellName());
	if (in.down & KEY_X) { mapTools = !mapTools; if (!mapTools) mapLayersPage = mapTravelPage = mapTravelConfirm = mapRoutePage = mapSearchPage = false; }
	if (mapTools)
	{
		if (mapSearchPage)
		{
			std::string heading = mapSearch.size() > 22 ? mapSearch.substr(0, 19) + "..." : mapSearch;
			uiText(12, 28, 0.42f, col::text, "Matches: " + heading + " (" + std::to_string(mapSearchResults.size()) + ")");
			if (uiButton(260, 24, 56, 24, "Back") || (in.down & KEY_B))
				mapSearchPage = false;
			for (int row = 0; row < 4; row++)
			{
				int i = mapSearchOffset + row;
				if (i >= (int)mapSearchResults.size()) break;
				std::string label = mapSearchResults[i].label;
				if (label.size() > 43) label = label.substr(0, 40) + "...";
				if (uiButton(12, 53 + row * 37, 296, 31, label))
				{
					mapCX = mapSearchResults[i].x;
					mapCY = mapSearchResults[i].y;
					if (mapLocal)
					{
						mapSearchFocusCell = w.cells[w.current].interior ? w.current : -2;
						mapSearchFocusX = mapCX;
						mapSearchFocusY = mapCY;
						mapSearchFocusLabel = mapSearchResults[i].label;
					}
					mapViewSet = true;
					mapSearchPage = mapTools = false;
				}
			}
			if (uiButton(12, 208, 96, 28, "Previous", false, mapSearchOffset > 0))
				mapSearchOffset -= 4;
			if (uiButton(112, 208, 96, 28, "Next", false, mapSearchOffset + 4 < (int)mapSearchResults.size()))
				mapSearchOffset += 4;
			if (uiButton(212, 208, 96, 28, "New search"))
			{
				mapSearchPage = false;
				wantText = TEXT_MAP_SEARCH;
			}
			return;
		}
		if (mapRoutePage)
		{
			std::string details;
			if (mapLocal)
			{
				if (mapWalkCell == w.current && mapWalkPoints.size() >= 2)
					details = "To " + mapWalkName + "\n\n"
						+ (mapWalkGrid ? "Path grid route: " : "Direct walk: ")
						+ std::to_string((int)roundf(mapWalkDistance)) + "u, "
						+ std::to_string(mapWalkPoints.size() - 2) + " intermediate points.\n\n"
						+ (outside ? "Use the gold line on the local map. Only nearby loaded outdoor cells are routed."
							: "Use the gold line on the local map. The route covers this interior only.");
				else
					details = mapDoorTip < 0 ? "Select a door, note or quest lead on this local map first."
						: outside ? "No route through the nearby loaded outdoor path grid. Move closer and try again."
							: "No walkable route in this interior's path grid. Try another door or waypoint.";
			}
			else if (!mapRouteReady)
				details = mapRouteTarget < 0 || mapRouteTarget >= (int)w.game.map.labels.size()
					? "Select a discovered place on the world map, then open Route.\n\n"
						"Only discovered transport stops are included."
					: "No known transport route connects discovered stops near this place.";
			else
			{
				const char* kinds[4] = { "Silt strider", "Boat", "Guild guide", "Gondola" };
				const std::string& target = w.game.map.labels[mapRouteTarget].text;
				details = "To " + target + "\n\nWalk to " + mapRouteStart + "  ("
					+ std::to_string((int)roundf(mapRouteWalkStart)) + "u)\n";
				for (size_t k = 0; k < mapRouteLegs.size(); k++)
				{
					const MapRouteLeg& leg = mapRouteLegs[k];
					const TransportRoute& route = transportRoutes[leg.route];
					details += std::to_string(k + 1) + ". " + kinds[route.kind] + ": "
						+ (leg.reverse ? route.to : route.from) + " to " + (leg.reverse ? route.from : route.to) + "\n";
				}
				if (mapRouteLegs.empty()) details += "No transport leg needed.\n";
				details += "Walk from " + mapRouteEnd + "  ("
					+ std::to_string((int)roundf(mapRouteWalkEnd)) + "u)\n\n"
					"Fewest known transport legs. Walk distances are straight-line estimates.";
			}
			uiPanel(4, 27, 312, 174);
			uiTextBox(scroll, 9, 33, 302, 162, details);
			if (uiButton(4, 208, 100, 28, "Show map", false, mapLocal
				? mapWalkCell == w.current && mapWalkPoints.size() >= 2 : mapRouteReady))
				mapTools = mapRoutePage = false;
			if (uiButton(110, 208, 100, 28, "Clear route"))
			{
				mapRouteLegs.clear();
				mapWalkPoints.clear();
				mapWalkCell = mapWalkMarker = -1;
				mapRouteReady = mapRoutePage = mapTools = false;
				mapRouteTarget = -1;
			}
			if (uiButton(216, 208, 100, 28, "Back") || (in.down & KEY_B))
			{
				mapRoutePage = false;
				focus = 8;
			}
			return;
		}
		if (mapTravelPage)
		{
			int destination = -1, cost = 0;
			int marker = mapTravelConfirm ? mapTravelPending : mapPlaceTip;
			bool placeReady = travelTarget(marker, &destination, &cost);
			bool fighting = false;
			for (int i : w.loadedActors)
			{
				const Ref& r = w.refs[i];
				if (r.ai == AI_COMBAT && !r.dead && !r.ally && w.distanceToPlayer(i) < 5000.0f)
				{
					fighting = true;
					break;
				}
			}
			bool cooling = mapTravelLastMs && osGetTime() - mapTravelLastMs < 3000;
			const char* reason = !placeReady ? "Tap a discovered world-map place first."
				: fighting ? "Travel is unavailable during combat."
				: cooling ? "Wait a moment before travelling again."
				: w.stats.magicka < cost ? "You need more Magicka for this trip." : nullptr;
			std::string name = placeReady ? w.game.map.labels[marker].text : "No place selected";
			if (name.size() > 40) name.resize(40);
			if (mapTravelConfirm)
			{
				uiText(12, 35, 0.47f, col::header, "Travel to " + name + "?");
				uiText(12, 68, 0.43f, col::text, "Cost: " + std::to_string(cost) + " Magicka");
				uiText(12, 91, 0.4f, col::textDim, "Travel arrives at a safe cell entry.");
				if (reason) uiText(12, 124, 0.4f, col::text, reason);
				if (uiButton(12, 169, 144, 28, "Travel", focus == 0, mapFastTravel && !reason))
				{
					const MapLabel& place = w.game.map.labels[marker];
					travelCell = destination;
					travelPos[0] = place.x;
					travelPos[1] = place.y;
					travelPos[2] = 0.0f;
					travelYaw = w.player.yaw;
					travelToSpawn = true;
					travelTakeFollowers = mapFastTravelFollowers;
					travelMagickaCost = cost;
					mapTravelLastMs = osGetTime();
					mapTravelConfirm = mapTravelPage = mapTools = false;
					closeScreen();
					return;
				}
				if (uiButton(164, 169, 144, 28, "Cancel", focus == 1) || (in.down & KEY_B))
				{
					mapTravelConfirm = false;
					mapTravelPending = -1;
					focus = 2;
				}
				if (in.down & KEY_LEFT) focus = 0;
				if (in.down & KEY_RIGHT) focus = 1;
				return;
			}
			if (in.down & KEY_DOWN) focus = (focus + 1) % 4;
			if (in.down & KEY_UP) focus = (focus + 3) % 4;
			uiText(12, 27, 0.4f, col::textDim, "Optional travel between discovered places.");
			uiText(12, 52, 0.4f, col::text, "Selected: " + name);
			if (uiButton(12, 75, 296, 27, mapFastTravel ? "Fast travel: On" : "Fast travel: Off", focus == 0))
			{
				mapFastTravel = !mapFastTravel;
				saveSettings();
			}
			if (uiButton(12, 108, 296, 27, mapFastTravelFollowers ? "Bring nearby followers: On" : "Bring nearby followers: Off", focus == 1))
			{
				mapFastTravelFollowers = !mapFastTravelFollowers;
				saveSettings();
			}
			uiText(12, 143, 0.4f, col::textDim, reason ? reason : "Cost: " + std::to_string(cost) + " Magicka");
			if (uiButton(12, 169, 296, 28, "Travel to selected place", focus == 2, mapFastTravel && !reason))
			{
				mapTravelPending = marker;
				mapTravelConfirm = true;
				focus = 0;
			}
			if (uiButton(12, 208, 296, 28, "Back", focus == 3) || (in.down & KEY_B))
			{
				mapTravelPage = false;
				focus = 7;
			}
			return;
		}
		if (mapLayersPage)
		{
			if (in.down & KEY_DOWN) focus = focus == 5 ? 9 : focus == 9 ? 6 : (focus + 1) % 9;
			if (in.down & KEY_UP) focus = focus == 6 ? 9 : focus == 9 ? 5 : (focus + 8) % 9;
			uiText(12, 24, 0.36f, col::textDim, "Choose map markers and the quest compass.");
			auto layer = [&](int row, const std::string& title, bool& enabled) {
				if (uiButton(12, 37 + row * 24, 296, 23, title + (enabled ? ": On" : ": Off"), focus == row))
				{
					enabled = !enabled;
					saveSettings();
				}
			};
			const char* placeScope = mapPlaceScope == 0 ? "Off" : mapPlaceScope == 1 ? "Discovered" : "All";
			if (uiButton(12, 37, 296, 23, std::string("Places: ") + placeScope, focus == 0))
			{
				mapPlaceScope = mapPlaceScope == 1 ? 0 : mapPlaceScope == 0 ? 2 : 1;
				mapPlaceTip = -1;
				mapSearchResults.clear();
				saveSettings();
			}
			layer(1, "Personal notes", mapShowNotes);
			layer(2, "Quest pins", mapShowQuestPins);
			layer(3, "Doors", mapShowDoors);
			layer(4, "Detect spell dots", mapShowDetect);
			if (uiButton(12, 157, 242, 23, std::string("Quest compass: ") + (questCompassEnabled ? "On" : "Off"), focus == 5))
			{
				questCompassEnabled = !questCompassEnabled;
				saveSettings();
			}
			if (uiButton(260, 157, 48, 23, "Edit", focus == 9))
			{
				compassSettingsPage = true;
				compassHelpPage = false;
				focus = 0;
			}
			layer(6, "Transport routes", mapShowTransport);
			if (uiButton(12, 208, 144, 28, "Center map", focus == 7, mapLocal || outside))
			{
				mapPinnedScope.clear();
				if (mapPinnedView) saveSettings();
				mapViewSet = false;
				mapTools = mapLayersPage = false;
			}
			if (uiButton(164, 208, 144, 28, "Back", focus == 8) || (in.down & KEY_B))
			{
				mapLayersPage = false;
				focus = 4;
			}
			return;
		}
		if (in.down & KEY_DOWN) focus = (focus + 1) % 9;
		if (in.down & KEY_UP) focus = (focus + 8) % 9;
		uiText(12, 31, 0.42f, col::textDim, mapLocal ? "Search nearby objects, notes and leads." : "Search places, notes and active quest leads.");
		uiText(12, 51, 0.38f, col::textDim, std::to_string(w.mapNotes.size()) + " / 128 notes");
		if (uiButton(12, 70, 296, 28, mapSearchResults.empty()
			? (mapLocal ? "Search local objects and notes" : "Search places, notes and leads")
			: "Search results (" + std::to_string(mapSearchResults.size()) + ")", focus == 0))
		{
			if (mapSearchResults.empty()) wantText = TEXT_MAP_SEARCH;
			else { mapSearchPage = true; mapSearchOffset = 0; }
		}
		bool localReady = mapLocal && localMapCell == (outside ? -2 : w.current);
		auto noteCenter = [&]() {
			if (mapLocal)
			{
				mapNoteX = localMin[0] + mapCX / 256.0f * localSize;
				mapNoteY = localMin[1] + localSize - mapCY / 256.0f * localSize;
				mapNoteCell = mapNoteScope();
			}
			else
			{
				const MapDef& m = w.game.map;
				mapNoteX = m.originX + mapCX * m.unitsPerPixel;
				mapNoteY = m.originY + (m.height - mapCY) * m.unitsPerPixel;
				mapNoteCell.clear();
			}
		};
		if (uiButton(12, 103, 296, 28, "Add note at map center", focus == 1, !mapLocal || localReady))
		{
			noteCenter();
			wantText = TEXT_MAP_NOTE;
		}
		int noteIndex = mapLocal ? mapDoorTip - kLocalNoteMarkerBase : mapPlaceTip - (int)w.game.map.labels.size();
		bool selectedNote = noteIndex >= 0 && noteIndex < (int)w.mapNotes.size()
			&& w.mapNotes[noteIndex].cell == (mapLocal ? mapNoteScope() : "");
		if (uiButton(12, 136, 296, 28, "Remove selected note", focus == 2, selectedNote))
		{
			w.mapNotes.erase(w.mapNotes.begin() + noteIndex);
			mapWalkPoints.clear();
			mapWalkCell = mapWalkMarker = -1;
			mapSearchResults.clear();
			if (mapLocal) mapDoorTip = -1;
			else mapPlaceTip = -1;
			notify("Map note removed. Save the game to keep this change.");
		}
		if (uiButton(12, 169, 96, 28, "Quest pin", focus == 3, (!mapLocal || localReady)
			&& !w.trackedQuest.empty() && w.mapNotes.size() < 128))
		{
			noteCenter();
			auto it = w.game.journals.find(w.trackedQuest);
			std::string name = it != w.game.journals.end() && !it->second.title.empty() ? it->second.title : w.trackedQuest;
			std::string label = "Quest: " + name;
			if (label.size() > 64) label.resize(64);
			MapNote note{ mapNoteX, mapNoteY, label, w.trackedQuest };
			note.cell = mapNoteCell;
			w.mapNotes.push_back(std::move(note));
			mapSearchResults.clear();
			mapTools = false;
			notify("Quest waypoint placed. Save the game to keep it.");
		}
		if (uiButton(112, 169, 96, 28, "Layers", focus == 4))
		{
			mapLayersPage = true;
			focus = 0;
		}
		if (uiButton(212, 169, 96, 28, "Back", focus == 5) || (in.down & KEY_B)) mapTools = false;
		if (uiButton(12, 208, 96, 28, mapPinnedView ? "Keep: On" : "Keep: Off", focus == 6))
		{
			mapPinnedView = !mapPinnedView;
			if (!mapPinnedView) mapPinnedScope.clear();
			saveSettings();
		}
		if (uiButton(112, 208, 96, 28, "Route", focus == 8,
			(outside && !mapLocal) || (mapLocal && localReady)))
		{
			if (mapLocal) planLocalWalkRoute(mapDoorTip);
			else planTransportRoute(mapPlaceTip);
			mapRoutePage = true;
			scroll = UiScroll();
		}
		if (uiButton(212, 208, 96, 28, "Travel", focus == 7))
		{
			mapTravelPage = true;
			mapTravelConfirm = false;
			focus = 0;
		}
		return;
	}
	// L / R step the zoom (about the view's centre); the D-pad and circle pad pan, so does a finger dragged on the map
	if ((in.down & KEY_L) && mapZoomIdx > 0)
		mapZoomIdx--;
	if ((in.down & KEY_R) && mapZoomIdx < kMapZoomSteps - 1)
		mapZoomIdx++;
	float zoom = kMapZooms[mapZoomIdx];
	if (mapViewSet)
	{
		// (the view's centre is in map pixels on the world map, in local map picture pixels on the local map)
		float unit = mapLocal ? 184.0f / 256.0f * zoom : zoom;
		const float panSpeed = 160.0f;                  // screen pixels a second
		float step = panSpeed * frameDt / unit;
		if (in.held & KEY_LEFT) mapCX -= step;
		if (in.held & KEY_RIGHT) mapCX += step;
		if (in.held & KEY_UP) mapCY -= step;
		if (in.held & KEY_DOWN) mapCY += step;
		if (in.touching && in.touchY >= 22 && in.touchY < 206)
		{
			mapCX -= in.dragDX / unit;
			mapCY -= in.dragDY / unit;
		}
	}
	drawMapView(0, 22, 320, 184, zoom, true, mapLocal);
	// The other map (Morrowind's World / Local button), zoom - and +, Close. The D-pad pans, so it doesn't move
	// the buttons' focus
	uiConsume(KEY_LEFT | KEY_RIGHT);
	if (uiButton(4, 208, 100, 28, mournhold ? "District" : mapLocal ? "World Map" : "Local Map", false, !mournhold))
	{
		playSound(-1, "Menu Click");
		mapLocal = !mapLocal;
		if (outside)
			mapLocalOutdoors = mapLocal;
		mapDoorTip = -1;
		mapPlaceTip = -1;
		mapSearchResults.clear();
		mapSearchPage = false;
		mapSearchFocusCell = -1;
		mapSearchFocusLabel.clear();
		mapViewSet = false;
	}
	if (uiButton(108, 208, 44, 28, "Tools")) { mapTools = true; mapLayersPage = false; focus = 0; }
	// (the - and + as bars: the font's glyphs sit off centre in a button)
	auto zoomButton = [&](float bx, bool plus, bool enabled) {
		bool hit = uiButton(bx, 208, 36, 28, "", false, enabled);
		u32 c = enabled ? col::text : col::textDim;
		uiRect(bx + 12, 221, 12, 2, c);
		if (plus)
			uiRect(bx + 17, 216, 2, 12, c);
		return hit;
	};
	if (zoomButton(156, false, mapZoomIdx > 0))
		mapZoomIdx--;
	if (zoomButton(196, true, mapZoomIdx < kMapZoomSteps - 1))
		mapZoomIdx++;
	if (uiButton(236, 208, 80, 28, w.game.gmst("sclose", "Close")) || (in.down & KEY_B))
		closeScreen();
}
