#include <algorithm>
#include <array>
#include <cctype>
#include <dirent.h>
#include <functional>
#include <sys/stat.h>
#include <tex3ds.h>
#include <citro2d.h>
#include <zlib.h>
#include "distant.h"
#include "actors.h"
#include "session.h"
#include "bugit.h"
#include "lua_scripts.h"
#include "remote_assist.h"
#include "visual_rng.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "audio.h"
#include "cJSON.h"
#include "linear.h"
#include "log.h"
#include "zfile.h"

static const float kReach = 192.0f;          // iMaxActivateDist
static VisualRng weatherRandom;

static bool safePackName(const std::string& name)
{
	if (name.empty() || name.size() > 48) return false;
	for (char ch : name)
		if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_') return false;
	return true;
}

static std::vector<std::string> availablePacks()
{
	std::vector<std::string> packs(1, ""); // default CIA or SD data
	const char* root = "sdmc:/3ds/chaotic-mw3ds-integration/packs";
	DIR* dir = opendir(root);
	if (!dir) return packs;
	while (struct dirent* entry = readdir(dir))
	{
		std::string name = entry->d_name;
		if (!safePackName(name)) continue;
		struct stat st;
		std::string packRoot = std::string(root) + "/" + name;
		std::string path = packRoot + "/data";
		if (stat((packRoot + "/INCOMPLETE.txt").c_str(), &st) == 0
			|| stat((path + "/INCOMPLETE.txt").c_str(), &st) == 0) continue;
		if (stat((path + "/game.json").c_str(), &st) == 0 && S_ISREG(st.st_mode)
			&& stat((path + "/load-order.json").c_str(), &st) == 0
			&& stat((path + "/game_objects_0.json").c_str(), &st) == 0
			&& stat((path + "/cells/skel_0.skl").c_str(), &st) == 0)
			packs.push_back(name);
		if (packs.size() >= 65) break;
	}
	closedir(dir);
	std::sort(packs.begin() + 1, packs.end());
	return packs;
}

bool Session::saveSelectedPack(const std::string& name)
{
	if (!name.empty() && !safePackName(name)) return false;
	mkdir("sdmc:/3ds/chaotic-mw3ds-integration", 0777);
	FILE* file = fopen("sdmc:/3ds/chaotic-mw3ds-integration/active-pack.txt", "wb");
	if (!file) return false;
	int wrote = fprintf(file, "%s\n", name.c_str());
	int closed = fclose(file);
	return wrote >= 0 && closed == 0;
}

static std::vector<std::string> readPackOrder(const char* dataDir, int* omittedLua)
{
	std::vector<std::string> names;
	*omittedLua = 0;
	std::string path = std::string(dataDir) + "/load-order.json";
	FILE* file = fopen(path.c_str(), "rb");
	if (!file) return names;
	if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return names; }
	long size = ftell(file);
	if (size < 2 || size > 65536 || fseek(file, 0, SEEK_SET) != 0) { fclose(file); return names; }
	std::string text((size_t)size, '\0');
	bool ok = fread(&text[0], 1, (size_t)size, file) == (size_t)size;
	fclose(file);
	if (!ok) return names;
	cJSON* json = cJSON_Parse(text.c_str());
	if (!json) return names;
	const cJSON* order = cJSON_GetObjectItem(json, "load_order");
	const cJSON* unsupported = cJSON_GetObjectItem(json, "omitted_openmw_lua");
	if (cJSON_IsArray(unsupported))
		*omittedLua = std::min(128, cJSON_GetArraySize(unsupported));
	const cJSON* item;
	cJSON_ArrayForEach(item, order)
		if (cJSON_IsString(item) && names.size() < 128 && strlen(item->valuestring) < 128)
			names.emplace_back(item->valuestring);
	cJSON_Delete(json);
	return names;
}

void Session::loadImpactEffects(const char* dir)
{
	impactSounds.clear();
	std::string path = std::string(dir) + "/impact-effects.json";
	FILE* file = fopen(path.c_str(), "rb");
	if (!file) return;
	if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return; }
	long size = ftell(file);
	if (size < 16 || size > 32768 || fseek(file, 0, SEEK_SET) != 0) { fclose(file); return; }
	std::string text((size_t)size, '\0');
	bool read = fread(&text[0], 1, (size_t)size, file) == (size_t)size;
	fclose(file);
	if (!read) return;
	cJSON* json = cJSON_Parse(text.c_str());
	if (!json) return;
	const cJSON* version = cJSON_GetObjectItem(json, "version");
	const cJSON* sounds = cJSON_GetObjectItem(json, "sounds");
	if (cJSON_IsNumber(version) && version->valueint == 1 && cJSON_IsObject(sounds))
	{
		int groups = 0;
		for (const cJSON* group = sounds->child; group && groups < 64; group = group->next, groups++)
		{
			if (!group->string || strlen(group->string) > 24 || !cJSON_IsArray(group)) continue;
			std::string key = lower(group->string);
			std::vector<std::string>& variants = impactSounds[key];
			const cJSON* sound;
			cJSON_ArrayForEach(sound, group)
			{
				if (variants.size() >= 32 || !cJSON_IsString(sound)) break;
				std::string name = sound->valuestring;
				if (name.size() < 12 || name.size() > 64 || name.compare(0, 7, "impact_") != 0
					|| name.compare(name.size() - 4, 4, ".snd") != 0) continue;
				bool safe = true;
				for (char ch : name)
					if (!(isalnum((unsigned char)ch) || ch == '_' || ch == '.')) safe = false;
				if (safe) variants.push_back(name);
			}
		}
	}
	cJSON_Delete(json);
	if (!impactSounds.empty()) logf("impact: %u sound groups ready", (unsigned)impactSounds.size());
}

void Session::loadModCatalog(const char* dataDir)
{
	modCatalog.clear();
	std::string path = std::string(dataDir) + "/mod-catalog.json";
	FILE* file = fopen(path.c_str(), "rb");
	if (file)
	{
		long size = -1;
		if (!fseek(file, 0, SEEK_END)) size = ftell(file);
		if (size >= 2 && size <= 512 * 1024 && !fseek(file, 0, SEEK_SET))
		{
			std::string text((size_t)size, '\0');
			if (fread(&text[0], 1, text.size(), file) == text.size())
			{
				cJSON* json = cJSON_Parse(text.c_str());
				const cJSON* version = cJSON_GetObjectItem(json, "version");
				const cJSON* rows = cJSON_GetObjectItem(json, "mods");
				const cJSON* row;
				if (cJSON_IsNumber(version) && version->valueint == 1 && cJSON_IsArray(rows))
					cJSON_ArrayForEach(row, rows)
					{
						auto field = [&](const char* key) -> std::string {
							const cJSON* value = cJSON_GetObjectItem(row, key);
							return cJSON_IsString(value) && strlen(value->valuestring) <= 512 ? value->valuestring : "";
						};
						ModCatalogEntry entry;
						entry.name = field("name"); entry.kind = field("kind"); entry.id = field("id"); entry.status = field("status");
						entry.enabled = cJSON_IsTrue(cJSON_GetObjectItem(row, "enabled"));
						entry.converted = cJSON_IsTrue(cJSON_GetObjectItem(row, "converted"));
						if (!entry.name.empty() && (entry.kind == "plugin" || entry.kind == "lua") && modCatalog.size() < 1024)
							modCatalog.push_back(std::move(entry));
					}
				cJSON_Delete(json);
			}
		}
		fclose(file);
	}
	// Older packs still show their installed plugins, without claiming absent Lua
	// sources are installed or converting the three base masters into mod switches.
	if (modCatalog.empty())
		for (const std::string& name : packOrder)
		{
			std::string key = lower(name);
			if (key == "morrowind.esm" || key == "tribunal.esm" || key == "bloodmoon.esm") continue;
			ModCatalogEntry entry; entry.name = name; entry.kind = "plugin";
			entry.enabled = entry.converted = true; entry.status = "Converted plugin records";
			for (const PluginDef& plugin : w.game.plugins) if (lower(plugin.name) == key) entry.id = plugin.id;
			modCatalog.push_back(std::move(entry));
		}
}

bool Session::start(const char* dataDir, const std::string& startCell, const char* savePathIn)
{
	completionCatalogLoaded = false;
	completionQuests.clear();
	completionCategories.clear();
	completionSelected = -1;
	completionCategory = 0;
	completionList = UiList();
	perfectionSelected = -1;
	perfectionList = UiList();
	perfectionHistorySelected = -1;
	perfectionHistoryPage = false;
	perfectionHistoryList = UiList();
	modsMorePage = false;
	compassSettingsPage = compassHelpPage = compassSettingsDirty = false;
	compassLocationCell = -1;
	compassLocationUntil = compassDiscoveryUntil = 0.0f;
	compassLocationName.clear();
	compassDiscoveryName.clear();
	modsCatalogPage = true;
	modCatalog.clear(); modCatalogScroll = modCatalogSelected = 0; modCatalogDrag = 0;
	questHintsKey.clear();
	questHints.clear();
	questHintsDataReady = false;
	mapLocationStyles.clear();
	mapLocationStylesLoaded = false;
	mapStyledPlacesDrawn = 0;
	mapPlaceTip = mapDoorTip = mapRouteTarget = mapTravelPending = -1;
	mapRouteReady = mapTravelConfirm = false;
	mapRouteLegs.clear();
	mapWalkPoints.clear();
	mapWalkCell = mapWalkMarker = -1;
	mapSearchResults.clear();
	mapSearchFocusCell = -1;
	consoleLuaMode = 0;
	consoleLuaSelected = -1;
	lastWorldTarget = -1;
	packOrder = readPackOrder(dataDir, &packOmittedLua);
	loadImpactEffects(dataDir);
	packOrderScroll = 0;
	packChoices = availablePacks();
	packChoiceScroll = 0;
	loadedPack.clear();
	const std::string prefix = "sdmc:/3ds/chaotic-mw3ds-integration/packs/";
	std::string dir = dataDir;
	if (dir.rfind(prefix, 0) == 0 && dir.size() > prefix.size() + 5 && dir.substr(dir.size() - 5) == "/data")
		loadedPack = dir.substr(prefix.size(), dir.size() - prefix.size() - 5);
	selectedPack = loadedPack;
	savePath = savePathIn;
	loadSettings();
	loadEspSettings();
	audioSetScales(effectsVolume / 100.0f, musicVolume / 100.0f);
	{
		GameData presentation;
		if (!gameLoadPresentation(presentation, dataDir, w.disabledEspIds)) return false;
		audioSelectFiles(presentation.audioFiles);
		rendererLoadCaustics(dataDir, presentation.ui.files);
	}
	std::string savedCell = savePath && startCell.empty() ? World::savedCell(savePath) : "";
	if (savePath && startCell.empty() && savedCell.empty())
	{
		logf("save: cannot read selected save %s; refusing to start a replacement character", savePath);
		return false;
	}
	if (!savedCell.empty())
	{
		w.deferExteriorNeighbors = true;
		if (!w.load(dataDir, savedCell))
			return false;
		const bool relocated = w.game.espSwitches && w.cellIndex(savedCell) < 0;
		if (relocated)
		{
			Scene scene = w.scene();
			if (w.fallbackStreetSpawn)
			{
				float eye[3] = {w.player.feet[0], w.player.feet[1], w.player.feet[2] + PLAYER_EYE_HEIGHT};
				playerSpawn(w.player, scene, eye, w.player.yaw, 0);
			}
			else playerSpawn(w.player, scene, w.here().spawn, w.here().yaw, 0);
			logf("save: saved cell %s unavailable; continuing in %s", savedCell.c_str(), w.cellName().c_str());
		}
		if ((w.cellIndex(savedCell) == w.current || relocated) && w.applySave(savePath, relocated))
		{
			werewolf = w.globals["_mw3ds_werewolf"] != 0.0f;
			startGameScripts();          // saves from before Main ran get it now
			w.deferExteriorNeighbors = false;
			w.exteriorMemorySampleAt = 0;
			// The saved position and yaw are known now; fill its visible neighbour
			// before the loading screen reveals an exterior border.
			w.streamExterior(true);
			playMusic(false);
			notify(relocated ? "Saved area unavailable. Your character was moved to " + w.cellName() + "." : "Game loaded.");
			return true;
		}
		logf("save: could not continue in %s, starting a new game", savedCell.c_str());
		w.freeAll();
		bool attack = w.accurateAttackEnabled, home = w.storageHomeEnabled, rat = w.ratVendorEnabled, pfmr = w.pfmrEnabled;
		auto disabledEspIds = std::move(w.disabledEspIds);
		w = World();
		bindWorldHooks();
		w.accurateAttackEnabled = attack;
		w.storageHomeEnabled = home;
		w.ratVendorEnabled = rat;
		w.pfmrEnabled = pfmr;
		w.disabledEspIds = std::move(disabledEspIds);
	}
	if (!w.load(dataDir, startCell))
		return false;
	werewolf = false;
	giveItems(w.game.startItems);
	startGameScripts();
	if (!w.isStartCell() || !w.game.chargen)
	{
		skipChargen();
		playMusic(false);
		return true;
	}
	// State the boat part of character creation leaves behind (script "CharGen")
	w.globals["chargenstate"] = 10.0f;
	if (!autotest)
		playMovie("mw_intro");
	// CharGen's DisablePlayerControls / Jumping / ViewSwitch / VanityMode / Fighting / Magic: the player lies still in
	// the hold until the walking guard's script (CharGenWalkNPC) gives the controls back after the movement message
	w.controlsEnabled = false;
	w.jumpingEnabled = false;
	w.controlsOff |= 2u | 4u;
	w.fightingEnabled = false;
	w.magicEnabled = false;
	w.menusEnabled = 0;
	Scene scene = w.scene();
	playerSpawn(w.player, scene, w.here().spawn, w.here().yaw, 0.0f);
	// Waking in the prison ship's hold (the level's start cell, where CharGen's PositionCell puts the
	// player): Jiub's script asks the name, the guards' scripts bring the race menu and the way out.
	// A level built before the ship was in (start cell: the census office) still opens both menus
	if (lower(w.cellName()).find("prison ship") == std::string::npos)
	{
		pendingMenus.push_back(SMENU_NAME);
		pendingMenus.push_back(SMENU_RACE);
	}
	// the intro movie's sound plays on the music channel; the music starts when it ends (stopMovie)
	if (!moviePlaying())
		playMusic(false);
	return true;
}

bool Session::playMovie(const std::string& name)
{
	std::string logical = lower(name);
	for (auto& ch : logical) if (ch == '\\') ch = '/';
	if (logical.rfind("video/", 0) == 0) logical.erase(0, 6);
	if (logical.size() >= 4 && logical.substr(logical.size() - 4) == ".bik") logical.resize(logical.size() - 4);
	std::string stem = logical;
	for (auto& ch : stem)
		if (!isalnum((unsigned char)ch) && ch != '_')
			ch = '_';
	stopMovie();
	const MovieDef* selected = nullptr;
	if (w.game.movieCatalog)
	{
		auto found = w.game.movieFiles.find(logical);
		if (found != w.game.movieFiles.end()) selected = &found->second;
		else
		{
			// Keep old PlayBink names such as bethesda_logo working when there
			// is one matching canonical name. Exact names win over aliases.
			for (const auto& candidate : w.game.movieFiles)
			{
				std::string alias = candidate.first;
				for (auto& ch : alias) if (!isalnum((unsigned char)ch) && ch != '_') ch = '_';
				if (alias != stem) continue;
				if (selected) { selected = nullptr; break; }
				selected = &candidate.second;
			}
		}
		if (!selected || selected->file.empty()) return false;
	}
	const std::string relative = selected ? selected->file : "movies/" + stem + ".mwv";
	const std::string path = std::string(w.dataDir) + "/" + relative;
	FILE* f = testNoMovies ? nullptr : fopen(path.c_str(), "rb");
	if (!f)
	{
		logf("movie: no %s", path.c_str());
		return false;
	}
	if (selected)
	{
		MarkScope mark("movie verification");
		unsigned char buffer[8192]; size_t count, total = 0;
		uLong crc = crc32(0L, Z_NULL, 0);
		while ((count = fread(buffer, 1, sizeof(buffer), f)) && total <= selected->bytes)
		{
			total += count; crc = crc32(crc, buffer, count);
		}
		if (ferror(f) || !feof(f) || total != selected->bytes || crc != selected->crc || fseek(f, 0, SEEK_SET)
			|| (!selected->sound.file.empty() && !audioFileReady(selected->sound.file, true)))
		{
			monitorOnce(("movie-integrity:" + logical).c_str(), "invalid selected movie or soundtrack %s", logical.c_str());
			fclose(f); return false;
		}
	}
	char magic[4];
	u32 hdr[4];
	if (fread(magic, 4, 1, f) != 1 || memcmp(magic, "MWV1", 4) != 0 || fread(hdr, 4, 4, f) != 4)
	{
		fclose(f);
		return false;
	}
	movieFile = f;
	movieFrames = hdr[0];
	movieFps100 = hdr[1] ? hdr[1] : 1000;
	movieW = hdr[2];
	movieH = hdr[3];
	movieFrame = -1;
	movieTime = 0.0f;
	std::string snd = selected ? selected->sound.file : "movie_" + stem + ".snd";
	const std::string spath = std::string(w.dataDir) + "/music/" + snd;
	struct stat st;
	if (!snd.empty() && stat(spath.c_str(), &st) == 0)
		audioMusicPlay({ snd }, 0.8f);
	else if (selected) audioMusicPlay({}, 0.0f);
	logf("movie: %s, %u frames", stem.c_str(), movieFrames);
	return true;
}

void Session::movieUpdate(float dt)
{
	if (!movieFile)
		return;
	movieTime += dt;
	int want = (int)(movieTime * movieFps100 / 100.0f);
	if (want >= (int)movieFrames)
	{
		stopMovie();
		return;
	}
	// catch up to the frame due (skipping any a slow frame left behind)
	while (movieFrame < want)
	{
		u32 size = 0;
		if (fread(&size, 4, 1, movieFile) != 1 || size > (1 << 20))
		{
			stopMovie();
			return;
		}
		movieFrame++;
		if (movieFrame < want)
		{
			fseek(movieFile, size, SEEK_CUR);
			continue;
		}
		CpuArray<u8> buf(size);
		if (fread(buf.data(), 1, size, movieFile) != size)
		{
			stopMovie();
			return;
		}
		LinearGuard guard;
		if (movieTexOk)
			deferredTexDelete(&movieTex);
		Tex3DS_Texture t = Tex3DS_TextureImport(buf.data(), size, &movieTex, nullptr, false);
		movieTexOk = t != nullptr;
		if (t)
		{
			Tex3DS_TextureFree(t);
			C3D_TexSetFilter(&movieTex, GPU_LINEAR, GPU_LINEAR);
		}
	}
}

void Session::movieDraw()
{
	if (!movieTexOk || !movieW || !movieH)
		return;
	Tex3DS_SubTexture sub = { (u16)movieW, (u16)movieH, 0.0f, 1.0f, (float)movieW / movieTex.width,
		1.0f - (float)movieH / movieTex.height };
	C2D_Image img = { &movieTex, &sub };
	float k = 240.0f / movieH;
	C2D_DrawImageAt(img, (400.0f - movieW * k) / 2.0f, 0.0f, 0.5f, nullptr, k, k);
}

void Session::stopMovie()
{
	if (movieFile)
	{
		fclose(movieFile);
		movieFile = nullptr;
		playMusic(false);
	}
	if (movieTexOk)
	{
		LinearGuard guard;
		deferredTexDelete(&movieTex);
		movieTexOk = false;
	}
}

// Start the game's global scripts once. SSCR records from expansions and plugins launch their
// own quest logic; a save made with an older pack may need newly added startup scripts. An
// instance that stopped itself remains in the save and must not be restarted on every load.
void Session::startGameScripts()
{
	auto startMissing = [&](const std::string& name) {
		for (auto& s : w.scripts)
			if (s.ref < 0 && s.item.empty() && s.script && lower(s.script->name) == lower(name))
				return;
		logf("script: startup %s", name.c_str());
		w.startGlobalScript(name);
	};
	startMissing("Main");
	startMissing("Startup");
	auto pv = w.globals.find("pcvampire");
	if (pv == w.globals.end() || pv->second == 0.0f)
		startMissing("VampireCheck");
	for (const std::string& name : w.game.startupScripts)
		startMissing(name);
	setPfmrEnabled(w.pfmrEnabled);
}

void Session::setPfmrEnabled(bool enabled)
{
	if (w.game.espSwitches) enabled = true; // The selected script records govern modular packs.
	else w.pfmrEnabled = enabled;
	if (!enabled)
	{
		w.stopGlobalScript("rem_magickaregen_startup");
		w.stopGlobalScript("rem_magickareg");
		w.stopGlobalScript("rem_magickaregenmenumode");
	}
	else if (w.game.script("rem_magickaregen_startup"))
		w.startGlobalScript("rem_magickaregen_startup");
}

// Starting somewhere other than the Census office: character creation counts as done, with
// the first playable class and birthsign, and the player stands outside a door into this cell
// (the office's exit door when there is one).
// Adds items to the inventory and wears / wields them (one weapon, clothes and armor)
// Morrowind's difficulty (OpenMW's reading): x = 1% of the slider; hits and harmful spells on the player
// scale by 1 + fDifficultyMult x (or / when easier), the player's own by the mirror of it
float Session::difficultyScale(bool toPlayer) const
{
	float term = 0.01f * difficulty, m = w.game.gmstf("fdifficultymult", 5.0f);
	float x = toPlayer ? (term > 0.0f ? m * term : term / m) : (term > 0.0f ? -term / m : m * -term);
	return fmaxf(0.0f, 1.0f + x);
}

// Third person: the camera orbits a point just above the head, 220 units back along the view, pulled in front of
// walls: looking up swings it down behind the player, looking down swings it up over them, and the player stays in the
// middle of the view (OpenMW's third-person camera: the focal point minus the view direction times the distance).
// The face preview looks at the player's face from in front
void Session::viewCamera(RenderCamera& cam)
{
	bool inventoryPreview = screen == SCR_INVENTORY;
	if (!thirdPerson && !previewFace && !inventoryPreview)
		return;
	const Player& p = w.player;
	float lookYaw = vanityMode && !playerDead && !previewFace && !inventoryPreview ? p.yaw + vanityAngle : p.yaw;
	float lookPitch = playerDead ? -0.18f : vanityMode && !previewFace && !inventoryPreview ? -0.15f : p.pitch;
	float fx = sinf(lookYaw), fy = cosf(lookYaw);
	float head[3] = { p.feet[0], p.feet[1], p.feet[2] + (playerDead ? fmaxf(55.0f, 110.0f - deathTimer * 35.0f)
		: inventoryPreview ? 90.0f : previewFace ? 118.0f : 120.0f) };
	float want = playerDead ? 260.0f : inventoryPreview ? 200.0f : previewFace ? 70.0f : 220.0f;
	float dir = previewFace || inventoryPreview ? 1.0f : -1.0f;       // previews face the player
	float cp = cosf(lookPitch), sp = sinf(lookPitch);
	float to[3] = { head[0] + dir * fx * cp * want, head[1] + dir * fy * cp * want, head[2] - sp * want };
	// walls between the head and the camera pull it in
	float best = 1.0f;
	for (LoadedCell* l : w.loaded)
	{
		float t;
		if (collisionRaycast(l->cell.collision, head, to, &t) && t < best)
			best = t;
	}
	float d = fmaxf(20.0f, want * best - 12.0f);
	thirdDistance = thirdDistance <= 0.0f ? d : (d < thirdDistance ? d : thirdDistance + (d - thirdDistance) * 0.1f);
	for (int k = 0; k < 3; k++)
		cam.pos[k] = head[k] + (to[k] - head[k]) * (thirdDistance / want);
	if (previewFace || inventoryPreview)
	{
		cam.yaw = p.yaw + 3.14159265f;
		cam.pitch = 0.0f;
	}
	else if (playerDead)
	{
		cam.yaw = p.yaw;
		cam.pitch = lookPitch;
	}
	else if (vanityMode)
	{
		cam.yaw = lookYaw;
		cam.pitch = lookPitch;
	}
}

bool Session::toggleVanityMode()
{
	if (vanityMode)
	{
		vanityMode = false;
		thirdPerson = vanityWasThirdPerson;
	}
	else
	{
		vanityWasThirdPerson = thirdPerson;
		vanityMode = thirdPerson = true;
		vanityAngle = 0.0f;
	}
	thirdDistance = 0.0f;
	return vanityMode;
}

void Session::giveItems(const std::vector<std::pair<int, std::string>>& items)
{
	for (auto& it : items)
	{
		const Object* o = w.game.object(it.second);
		if (!o)
			continue;
		w.addItem(it.second, it.first);
		bool wear = o->type == "CLOT" || o->type == "ARMO";
		if (o->type == "WEAP")
		{
			wear = true;
			for (auto& inv : w.inventory)
				if (inv.equipped && w.game.object(inv.id) && w.game.object(inv.id)->type == "WEAP")
					wear = false;
		}
		if (wear)
			for (auto& inv : w.inventory)
				if (inv.id == it.second)
					inv.equipped = true;
	}
}

// A new character's own spells: the PC Start spells their class and race make castable (autocalc)
void Session::givePlayerStartSpells()
{
	w.recomputeStats();
	int attrs[8], skills[27];
	for (int k = 0; k < 8; k++)
		attrs[k] = w.stats.attributes[k];
	for (int k = 0; k < 27; k++)
		skills[k] = w.stats.skills[k];
	int n = 0;
	for (auto& id : w.game.autoCalcSpells(attrs, skills, true))
	{
		std::string l = lower(id);
		if (std::find(w.stats.spells.begin(), w.stats.spells.end(), l) == w.stats.spells.end())
		{
			w.stats.spells.push_back(l);
			n++;
		}
	}
	logf("chargen: %d starting spells", n);
}

void Session::skipChargen()
{
	giveItems(w.game.skipChargenItems);
	w.globals["chargenstate"] = -1.0f;
	w.controlsEnabled = w.jumpingEnabled = w.fightingEnabled = w.magicEnabled = true;
	w.controlsOff = 0;
	w.menusEnabled = MENU_STATS | MENU_INVENTORY | MENU_MAGIC | MENU_MAP | MENU_REST;
	for (auto& c : w.game.classes)
		if (c.playable)
		{
			w.stats.cls = c.id;
			break;
		}
	if (!w.game.birthsigns.empty())
		w.stats.birthsign = w.game.birthsigns[0].id;
	w.recomputeStats();
	givePlayerStartSpells();

	// A level without character creation has its own starting spot; otherwise stand outside a door
	int door = -1;
	for (size_t i = 0; i < w.refs.size() && w.game.chargen; i++)
	{
		const Ref& r = w.refs[i];
		if (!r.hasDest || lower(r.destCell) != lower(w.cellName()) || r.cell == w.current)
			continue;
		if (door < 0 || r.idLower == "chargen exit door")
			door = i;
	}
	auto town = w.game.townSpawns.find(lower(w.cellName()));
	if (door < 0 && town != w.game.townSpawns.end())
	{
		// A town's street, in front of one of its doors (the converter picked it)
		const std::vector<float>& t = town->second;
		float eye[3] = { t[0], t[1], t[2] + PLAYER_EYE_HEIGHT };
		w.player.feet[0] = eye[0];
		w.player.feet[1] = eye[1];
		w.streamExterior(true);
		Scene scene = w.scene();
		playerSpawn(w.player, scene, eye, t[3], 0.0f);
	}
	else if (door >= 0)
	{
		const Ref& r = w.refs[door];
		float eye[3] = { r.destPos[0], r.destPos[1], r.destPos[2] + PLAYER_EYE_HEIGHT };
		w.player.feet[0] = eye[0];
		w.player.feet[1] = eye[1];
		w.streamExterior(true);
		Scene scene = w.scene();
		playerSpawn(w.player, scene, eye, r.destRot[2], 0.0f);
	}
	else
	{
		Scene scene = w.scene();
		playerSpawn(w.player, scene, w.here().spawn, w.here().yaw, 0.0f);
	}
	// What character creation's scripts leave behind, set on each object as its cell is read in (reading the Census Office's
	// references in here made its exit door the start, in the walled yard behind it): see World::postChargenRef
	w.postChargen = true;
	for (Ref& r : w.refs)
		w.postChargenRef(r);
	logf("start: %s, chargen skipped, feet %.0f %.0f %.0f", w.cellName().c_str(),
		w.player.feet[0], w.player.feet[1], w.player.feet[2]);
}

void Session::shutdown()
{
	stopMovie();
	if (waterChannel >= 0)
		audioStop(waterChannel);
	waterChannel = -1;
	for (auto& r : w.refs)
		if (r.voiceChannel >= 0)
			audioStop(r.voiceChannel);
	vm.free(w);
	body.free(w);
	for (const auto& texture : skyTextures) w.textures.release(texture.first);
	skyTextures.clear();
	w.freeAll();
	// what outlives a session in globals: freed now, before a loaded save's session reads its own (the
	// skeletons and sounds of two sessions at once ran out of memory loading a save). The distant land
	// stays: the next session reuses it (distantLoad), its ~20 MB read being the hard part of a reload.
	skeletonsFree();
	audioCacheClear();
	w.keepGame();
	if (mapLoaded)
	{
		LinearGuard guard;
		deferredTexDelete(&mapTex);
		mapLoaded = false;
	}
	freeMapTiles();
	freeMapPatches();
}

bool Session::save()
{
	if (!savePath)
		return false;
	bool ok = w.saveGame(savePath);
	notify(ok ? "Game saved." : "Saving failed.");
	return ok;
}

// Shore ambience: loops while the cell has water, louder the closer the player is to its level
void Session::updateAmbience()
{
	// Only open water counts: the whole world shares one water level, so Balmora's river is "sea"
	// too. The converter measured each cell's share of ground well under the water (a coast is a
	// third or more, a river a few percent); nearby cells over the threshold make the sound, fading
	// with distance.
	float sea = 0.0f;
	for (LoadedCell* l : w.loaded)
	{
		const LevelCell& c = w.cells[l->index];
		if (c.interior)
			continue;
		float dx = (c.gx + 0.5f) * 8192.0f - w.player.feet[0], dy = (c.gy + 0.5f) * 8192.0f - w.player.feet[1];
		float near = fmaxf(0.0f, 1.0f - sqrtf(dx * dx + dy * dy) / 12000.0f);
		sea = fmaxf(sea, fminf(1.0f, fmaxf(0.0f, (c.sea - 0.2f) / 0.3f)) * near);
	}
	bool want = sea > 0.02f && !w.game.waterSound.empty();
	if (!want)
	{
		if (waterChannel >= 0)
		{
			audioStop(waterChannel);
			waterChannel = -1;
		}
		return;
	}
	auto it = w.game.sounds.find(lower(w.game.waterSound));
	if (it == w.game.sounds.end())
		return;
	float height = w.player.feet[2] - w.here().waterZ;
	float volume = it->second.volume * sea * fmaxf(0.0f, fminf(1.0f, 1.0f - height / 900.0f)) * 0.7f;
	if (waterChannel < 0 || !audioPlaying(waterChannel))
		waterChannel = audioPlay(it->second.file, volume, 0.0f, true);
	else
		audioSetMix(waterChannel, volume, 0.0f);
}

// ---- Stereo 3D

// One eye's render time, smoothed over about a second (a stereo frame counts half per eye)
void Session::noteRenderCost(float cpuMs, float gpuMs, bool stereo, float eyeCmd)
{
	float cost = fmaxf(cpuMs, gpuMs) * (stereo ? 0.5f : 1.0f);
	renderCost += (cost - renderCost) * 0.05f;
	// GPU command buffer share of one eye: rises at once, falls slowly
	eyeCmdUse = eyeCmd > eyeCmdUse ? eyeCmd : eyeCmdUse + (eyeCmd - eyeCmdUse) * 0.02f;
}

// Distance to what the crosshair points at: the target when there is one, else the first wall / ground
// along the view (up to 3000)
float Session::aimDepth()
{
	const float kFar = 3000.0f;
	float cp = cosf(w.player.pitch);
	float dir[3] = { sinf(w.player.yaw) * cp, cosf(w.player.yaw) * cp, sinf(w.player.pitch) };
	float from[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
	float to[3] = { from[0] + dir[0] * kFar, from[1] + dir[1] * kFar, from[2] + dir[2] * kFar };
	float best = kFar;
	for (LoadedCell* l : w.loaded)
	{
		float t;
		if (collisionRaycast(l->cell.collision, from, to, &t))
			best = fminf(best, t * kFar);
	}
	if (target >= 0 && w.active(target))
	{
		const Ref& r = w.refs[target];
		float dx = r.pos[0] - from[0], dy = r.pos[1] - from[1];
		best = fminf(best, sqrtf(dx * dx + dy * dy));
	}
	return fmaxf(best, 20.0f);
}

// 0 or 1: whether this frame should be stereo: the player's choice (menu toggle, slider), whatever
// the frame rate; only a second eye that wouldn't fit the GPU command buffer waits
float Session::stereoTarget(float slider, float dt)
{
	(void)dt;
	if (slider <= 0.0f || stereoMode == STEREO_OFF || w.current < 0)
		return 0.0f;
	// A second eye has to fit in the frame's GPU command buffer next to the first (and the HUDs)
	if (!stereoCmdRoom && eyeCmdUse < 0.3f)
		stereoCmdRoom = true;
	else if (stereoCmdRoom && eyeCmdUse > 0.4f)
		stereoCmdRoom = false;
	return stereoCmdRoom ? 1.0f : 0.0f;
}

// Outdoors, the fog (and with it what is drawn) closes in while a frame's work runs past 30 fps
// and eases back out once there is room again; indoors the view stays whole
void Session::adaptView(float workMs, float frameMs)
{
	u64 tick = svcGetSystemTick();
	if (frameMs <= 0.0f)
		frameMs = adaptTick ? (float)(tick - adaptTick) * 1000.0f / SYSCLOCK_ARM11 : workMs;
	adaptTick = tick;
	// One long frame (a cell arriving) shouldn't shrink the view: each counts at most as a slow one
	workCost += (fminf(workMs, 45.0f) - workCost) * 0.1f;
	frameCost += (fminf(frameMs, 45.0f) - frameCost) * 0.1f;
	if (!dynamicView || w.current < 0 || w.cells[w.current].interior)
	{
		viewScale = 1.0f;
		return;
	}
	if (frameCost > 34.5f)
		viewScale = fmaxf(kMinViewScale, viewScale - 0.004f);
	else if (workCost < 27.0f)
		viewScale = fminf(1.0f, viewScale + 0.002f);
}

static const char* kSettingsPath = "sdmc:/3ds/chaotic-mw3ds-integration/settings.txt";
int g_controlLayout = CONTROLS_XBOX;
bool g_faceButtonsSwapped = false;
int g_lookSpeed = 100;
bool g_invertY = false;

void Session::captureBugReport()
{
	char path[180];
	char details[512];
	snprintf(details, sizeof(details), "active pack: %.80s\nscreen: %d\nworld time: %.1f\nplayer level: %d\nplayer yaw: %.3f\n",
		loadedPack.c_str(), (int)screen, w.time, w.stats.level, w.player.yaw);
	bool sent = false;
	if (!bugItReport(details, path, sizeof(path), &sent))
	{
		notifyBrief("Bug It could not save to the SD card. Check free space.");
		return;
	}
	logf("bug-it: report saved%s", sent ? (remoteAssistReverse() ? " and queued for PC" : " and sent to PC") : " on SD card");
	notifyBrief(sent ? (remoteAssistReverse() ? "Bug It saved on SD and queued for the PC." : "Bug It saved on SD and sent to the PC.")
		: std::string("Bug It saved on SD. ") + remoteAssistStatus());
}

// Keep the latest event at the bottom. The same scroll offset works in both
// the two-row preview and the expanded pane.
static void pcLinkLog(int& scroll, float& drag, int count, bool expanded)
{
	const UiInput& in = uiIn();
	const int visible = expanded ? 10 : 2;
	const int last = std::max(0, count - visible);
	const float top = expanded ? 46.0f : 172.0f;
	const float height = expanded ? 151.0f : 31.0f;
	const float rowHeight = 14.0f;
	scroll = std::max(0, std::min(scroll, last));
	uiRect(8, top, 304, height, col::border);
	uiRect(9, top + 1, 302, height - 2, col::panel);
	if (in.touching && in.touchX >= 10 && in.touchX < 293
		&& in.touchY >= top && in.touchY < top + height)
	{
		drag += in.dragDY;
		int rows = (int)(drag / rowHeight);
		if (rows)
		{
			scroll = std::max(0, std::min(last, scroll + rows));
			drag -= rows * rowHeight;
		}
	}
	else if (!in.touching) drag = 0.0f;
	const float railY = top + 3, railH = height - 6;
	uiRect(296, railY, 12, railH, col::panelLight);
	float thumbH = std::max(12.0f, railH * std::min(count, visible) / std::max(1, count));
	float travel = railH - thumbH;
	if (last && in.touching && in.touchX >= 293 && in.touchX < 312
		&& in.touchY >= top && in.touchY < top + height && travel > 0)
	{
		int first = (int)roundf((in.touchY - railY - thumbH * 0.5f) * last / travel);
		scroll = last - std::max(0, std::min(last, first));
	}
	uiRect(298, railY + (last ? travel * (last - scroll) / last : 0), 8, thumbH, col::header);
	int first = std::max(0, count - visible - scroll);
	for (int i = 0; i < visible && first + i < count; ++i)
	{
		std::string line = remoteAssistEvent(first + i);
		bool clipped = false;
		while (line.size() > 3 && uiTextWidth(line, 0.34f) > 278.0f)
		{
			line.pop_back();
			clipped = true;
		}
		if (clipped)
		{
			while (line.size() > 3 && uiTextWidth(line + "...", 0.34f) > 278.0f)
				line.pop_back();
			line += "...";
		}
		uiText(13, top + 2 + i * rowHeight, 0.34f, col::text, line);
	}
	if (!count) uiText(13, top + 4, 0.34f, col::textDim, "No activity yet.");
}

void Session::drawPcLink()
{
	const UiInput& in = uiIn();
	int count = remoteAssistEventCount();
	if (pcLinkLogExpanded)
	{
		uiCaption("Bug It / Activity");
		uiText(10, 29, 0.36f, col::textDim,
			std::to_string(count) + (count == 1 ? " event" : " events") + "  |  Swipe or use Up / Down");
		if (in.down & KEY_UP) pcLinkScroll = std::min(std::max(0, count - 10), pcLinkScroll + 1);
		if (in.down & KEY_DOWN) pcLinkScroll = std::max(0, pcLinkScroll - 1);
		if (in.down & KEY_LEFT) pcLinkScroll = std::min(std::max(0, count - 10), pcLinkScroll + 10);
		if (in.down & KEY_RIGHT) pcLinkScroll = std::max(0, pcLinkScroll - 10);
		pcLinkLog(pcLinkScroll, pcLinkDrag, count, true);
		if (uiButton(8, 207, 304, 29, "Back to Bug It", true) || (in.down & KEY_B))
		{
			pcLinkLogExpanded = false;
			pcLinkDrag = 0.0f;
			focus = 4;
		}
		return;
	}
	uiCaption("Bug It / PC Link");
	if (in.down & KEY_DOWN) focus = (focus + 1) % 7;
	else if (in.down & KEY_UP) focus = (focus + 6) % 7;
	else if (in.down & KEY_RIGHT && (focus == 0 || focus == 2)) focus++;
	else if (in.down & KEY_LEFT && (focus == 1 || focus == 3)) focus--;
	int link = remoteAssistLinkState();
	const char* state = link == 2 ? "CONNECTED" : link == 1 ? "WAITING"
		: link == 3 ? "NEEDS ATTENTION" : "OFFLINE";
	bool reverse = remoteAssistReverse();
	const char* detail = link == 2 ? "Remote active" : link == 1 ? "Waiting for PC"
		: link == 3 ? (reverse ? "Check 3DS Wi-Fi" : "Check PC receiver") : "Reports on SD";
	u32 stateColor = link == 2 ? C2D_Color32(82, 217, 142, 255)
		: link == 1 ? C2D_Color32(255, 189, 84, 255)
		: link == 3 ? C2D_Color32(238, 99, 92, 255) : col::textDim;
	uiRect(8, 29, 304, 40, col::border);
	uiRect(9, 30, 302, 38, col::panel);
	uiRect(16, 37, 8, 8, stateColor);
	uiText(30, 32, 0.40f, col::header, "PC LINK");
	uiTextRight(302, 33, 0.34f, stateColor, state);
	char server[48] = {};
	bool serverReady = remoteAssistServer(server, sizeof(server));
	bool configured = remoteAssistConfigured();
	uiText(30, 50, 0.34f, col::textDim, reverse && serverReady ? server : detail);
	if (uiButton(211, 48, 96, 18, pcLinkHudVisible ? "HUD: On" : "HUD: Off", focus == 6))
	{
		pcLinkHudVisible = !pcLinkHudVisible;
		saveSettings();
	}
	if (uiButton(8, 76, 194, 33, "Save Bug It report", focus == 0))
	{
		pcLinkUnstuckConfirm = false;
		captureBugReport();
	}
	if (uiButton(208, 76, 104, 33, pcLinkUnstuckConfirm ? "Confirm move" : "Unstuck", focus == 1))
	{
		if (!pcLinkUnstuckConfirm)
		{
			pcLinkUnstuckConfirm = true;
			notifyBrief("Tap Unstuck again to find nearby safe ground.");
		}
		else
		{
			pcLinkUnstuckConfirm = false;
			bool ready = unstuckFromBugIt();
			if (ready) closeScreen();
			notifyBrief(ready ? "Checking nearby safe ground..." : "No recovery area is available.");
		}
	}
	bool linkEnabled = remoteAssistEnabled();
	if (uiButton(8, 116, 146, 28, linkEnabled ? (reverse ? "Show 3DS address" : "Test PC") : "Connect to PC", focus == 2,
		configured))
	{
		if (!linkEnabled)
			notifyBrief(remoteAssistSetEnabled(true) ? "PC link enabled; waiting for paired PC." : "Could not enable PC link. Check SD settings.");
		else
			notifyBrief(reverse ? (serverReady ? std::string("Connect PC to ") + server : std::string(remoteAssistStatus())) :
				remoteAssistTestConnection() ? "PC connection passed." : remoteAssistStatus());
	}
	if (uiButton(160, 116, 152, 28, linkEnabled ? "Disconnect PC" : (reverse ? "Change paired PC" : "Change PC address"),
		focus == 3, configured))
	{
		if (linkEnabled)
			notifyBrief(remoteAssistSetEnabled(false) ? "PC link disconnected." : "Could not disconnect PC link. Check SD settings.");
		else
			wantText = TEXT_PC_LINK_HOST;
	}
	uiText(10, 152, 0.38f, col::header, "ACTIVITY");
	uiText(96, 154, 0.33f, col::textDim, std::to_string(count) + (count == 1 ? " event" : " events"));
	if (uiButton(220, 147, 92, 22, "View all", focus == 4))
	{
		pcLinkLogExpanded = true;
		pcLinkDrag = 0.0f;
		return;
	}
	pcLinkLog(pcLinkScroll, pcLinkDrag, count, false);
	if (uiButton(8, 208, 304, 28, "Back", focus == 5) || (in.down & KEY_B))
	{
		pcLinkUnstuckConfirm = false;
		pcLinkLogExpanded = false;
		pcLinkScroll = 0;
		closeScreen();
		openScreen(SCR_OPTIONS);
	}
}

bool Session::unstuckFromBugIt()
{
	if (w.current < 0 || w.current >= (int)w.cells.size()) return false;
	// Region names repeat across many exterior grid cells. Never resolve recovery
	// through testGoto(name), which could choose a different cell or an unsafe spawn.
	travelCell = w.current;
	travelToSpawn = false;
	travelRecovery = true;
	memcpy(travelPos, w.player.feet, sizeof(travelPos));
	travelYaw = w.player.yaw;
	return true;
}

void Session::loadEspSettings()
{
	if (!readEspChoices(w.disabledEspIds)) w.disabledEspIds.clear();
}

bool Session::readEspChoices(std::unordered_set<std::string>& choices) const
{
	choices.clear();
	const std::string name = loadedPack.empty() ? "default" : loadedPack;
	if (!safePackName(name)) return false;
	const std::string path = "sdmc:/3ds/chaotic-mw3ds-integration/disabled-esps-" + name + ".txt";
	FILE* file = fopen(path.c_str(), "rb");
	if (!file) file = fopen((path + ".bak").c_str(), "rb");
	if (!file) return true;
	char line[80];
	while (fgets(line, sizeof(line), file))
	{
		if (!strchr(line, '\n') && !feof(file))
		{
			int ch;
			while ((ch = fgetc(file)) != '\n' && ch != EOF) {}
			continue;
		}
		size_t length = strcspn(line, "\r\n");
		const std::string id(line, length);
		if (validEspId(id)) choices.insert(id);
		if (choices.size() > 4096) { fclose(file); return false; }
	}
	const bool ok = !ferror(file);
	fclose(file);
	return ok;
}

bool Session::setEspChoice(const std::string& id, bool enabled)
{
	espChoiceError.clear();
	if (!w.game.espSwitches) { espChoiceError = "Rebuild this pack to switch plugins."; return false; }
	if (std::none_of(w.game.plugins.begin(), w.game.plugins.end(), [&](const PluginDef& p) { return p.id == id; }))
	{ espChoiceError = "This plugin is not in the loaded pack."; return false; }
	auto next = espPendingDisabled;
	if (enabled) next.erase(id); else next.insert(id);
	espChoiceError = w.game.pluginDependencyError(next);
	if (!espChoiceError.empty()) return false;
	espPendingDisabled = std::move(next);
	return true;
}

bool Session::saveEspChoices()
{
	espChoiceError.clear();
	const std::string name = loadedPack.empty() ? "default" : loadedPack;
	if (!w.game.espSwitches || !safePackName(name) || espPendingDisabled.size() > 4096)
	{ espChoiceError = "This pack cannot save plugin choices."; return false; }
	espChoiceError = w.game.pluginDependencyError(espPendingDisabled);
	if (!espChoiceError.empty()) return false;
	for (const auto& id : espPendingDisabled) if (!validEspId(id))
	{ espChoiceError = "A plugin choice has an invalid ID."; return false; }
	const std::string path = "sdmc:/3ds/chaotic-mw3ds-integration/disabled-esps-" + name + ".txt";
	const std::string temporary = path + ".tmp", backup = path + ".bak";
	auto exists = [](const std::string& file) { FILE* input = fopen(file.c_str(), "rb");
		if (!input) return false; fclose(input); return true; };
	if (!exists(path) && exists(backup) && rename(backup.c_str(), path.c_str()))
	{ espChoiceError = "Could not recover the previous plugin choices."; return false; }
	FILE* output = fopen(temporary.c_str(), "wb");
	bool ok = output != nullptr;
	if (output)
	{
		std::vector<std::string> sorted(espPendingDisabled.begin(), espPendingDisabled.end());
		std::sort(sorted.begin(), sorted.end());
		for (const auto& id : sorted) if (fprintf(output, "%s\n", id.c_str()) < 0) ok = false;
		if (fflush(output)) ok = false;
		if (fclose(output)) ok = false;
	}
	if (!ok) { remove(temporary.c_str()); espChoiceError = "Could not write plugin choices to the SD card."; return false; }
	const bool previous = exists(path);
	if (previous)
	{
		if (exists(backup) && remove(backup.c_str())) ok = false;
		if (ok && rename(path.c_str(), backup.c_str())) ok = false;
	}
	if (ok && rename(temporary.c_str(), path.c_str()))
	{
		ok = false;
		if (previous) rename(backup.c_str(), path.c_str());
	}
	if (!ok) { remove(temporary.c_str()); espChoiceError = "Could not replace plugin choices on the SD card."; return false; }
	remove(backup.c_str());
	espSavedDisabled = espPendingDisabled;
	return true; // The running world's enabled set is unchanged until the next start.
}

void Session::loadSettings()
{
	FILE* f = fopen(kSettingsPath, "r");
	if (!f)
		return;
	char line[256];
	static const char quickCastingKey[] = "controls.quick_casting=";
	while (fgets(line, sizeof(line), f))
	{
		if (strncmp(line, "stereo=on", 9) == 0) stereoMode = STEREO_ON;
		else if (strncmp(line, "stereo=off", 10) == 0) stereoMode = STEREO_OFF;
		else if (strncmp(line, "stereo=auto", 11) == 0) stereoMode = STEREO_ON;
		else if (strncmp(line, "difficulty=", 11) == 0) difficulty = atoi(line + 11);
		else if (strncmp(line, "effects=", 8) == 0) effectsVolume = atoi(line + 8);
		else if (strncmp(line, "music=", 6) == 0) musicVolume = std::max(0, std::min(150, atoi(line + 6)));
		else if (strncmp(line, "qa.pc_hud=", 10) == 0) pcLinkHudVisible = atoi(line + 10) != 0;
		else if (strncmp(line, "controls=classic", 16) == 0) g_controlLayout = CONTROLS_CLASSIC;
		else if (strncmp(line, "controls.face_swap=", 19) == 0) g_faceButtonsSwapped = atoi(line + 19) != 0;
		else if (strncmp(line, "lookspeed=", 10) == 0) g_lookSpeed = std::max(25, std::min(300, atoi(line + 10)));
		else if (strncmp(line, "invertlook=", 11) == 0) g_invertY = atoi(line + 11) != 0;
		else if (strncmp(line, "gamma=", 6) == 0) gammaPercent = std::max(80, std::min(180, atoi(line + 6)));
		else if (strncmp(line, "subtitles=", 10) == 0) subtitlesEnabled = atoi(line + 10) != 0;
		else if (strncmp(line, "dynamicview=", 12) == 0) dynamicView = atoi(line + 12) != 0;
		else if (strncmp(line, "combat=gbac", 11) == 0) combatMode = COMBAT_GBAC;
		else if (strncmp(line, "numbers=on", 10) == 0) hitIndicators = true;
		else if (strncmp(line, "numbers=off", 11) == 0) hitIndicators = false;
		else if (strncmp(line, "movement.overloaded_crawl=", 26) == 0) overloadedCrawl = atoi(line + 26) != 0;
		else if (strncmp(line, quickCastingKey, sizeof(quickCastingKey) - 1) == 0)
			quickCasting = atoi(line + sizeof(quickCastingKey) - 1) != 0;
		else if (strncmp(line, "combat=vanilla", 14) == 0) combatMode = COMBAT_VANILLA;
		else if (strncmp(line, "controls=xbox", 13) == 0) g_controlLayout = CONTROLS_XBOX;
		else if (strncmp(line, "mod.accurate_attack=", 20) == 0) w.accurateAttackEnabled = atoi(line + 20) != 0;
		else if (strncmp(line, "mod.balmora_storage_home=", 25) == 0) w.storageHomeEnabled = atoi(line + 25) != 0;
		else if (strncmp(line, "mod.restore_magicka_rat=", 24) == 0) w.ratVendorEnabled = atoi(line + 24) != 0;
		else if (strncmp(line, "mod.pfmr_magicka_regen=", 23) == 0) w.pfmrEnabled = atoi(line + 23) != 0;
		else if (strncmp(line, "mod.impact_effects=", 19) == 0) impactEffectsEnabled = atoi(line + 19) != 0;
		else if (strncmp(line, "mod.exit_guide=", 15) == 0) exitGuideEnabled = atoi(line + 15) != 0;
		else if (strncmp(line, "mod.exit_guide_long=", 20) == 0) exitGuideLongRange = atoi(line + 20) != 0;
		else if (strncmp(line, "mod.detect_markers=", 19) == 0) detectMarkersEnabled = atoi(line + 19) != 0;
		else if (strncmp(line, "mod.detect_markers_occluded=", 28) == 0) detectMarkersOccluded = atoi(line + 28) != 0;
		else if (strncmp(line, "mod.detect_panel=", 17) == 0) detectPanelEnabled = atoi(line + 17) != 0;
		else if (strncmp(line, "mod.detect_markers_range=", 25) == 0) detectMarkerRange = std::max(0, std::min(2, atoi(line + 25)));
		else if (strncmp(line, "mod.detect_markers_style=", 25) == 0) detectMarkerStyle = std::max(0, std::min(2, atoi(line + 25)));
		else if (strncmp(line, "mod.nearby_actors=", 18) == 0) nearbyActors = atoi(line + 18) != 0;
		else if (strncmp(line, "mod.nearby_doors=", 17) == 0) nearbyDoors = atoi(line + 17) != 0;
		else if (strncmp(line, "mod.nearby_loot=", 16) == 0) nearbyLoot = atoi(line + 16) != 0;
		else if (strncmp(line, "mod.nearby_harvest=", 19) == 0) nearbyHarvest = atoi(line + 19) != 0;
		else if (strncmp(line, "mod.nearby_range=", 17) == 0) nearbyRange = std::max(0, std::min(1, atoi(line + 17)));
		else if (strncmp(line, "mod.physics=", 12) == 0) physicsEnabled = atoi(line + 12) != 0;
		else if (strncmp(line, "mod.physics_item_collisions=", 28) == 0) physicsObjectCollisions = atoi(line + 28) != 0;
		else if (strncmp(line, "mod.physics_breakables=", 23) == 0) physicsBreakables = atoi(line + 23) != 0;
		else if (strncmp(line, "mod.voiced_dialogue=", 20) == 0) w.voicedDialogueEnabled = atoi(line + 20) != 0;
		else if (strncmp(line, "mod.voice_greetings_only=", 25) == 0) w.voiceGreetingsOnly = atoi(line + 25) != 0;
		else if (strncmp(line, "mod.voice_skip_admire=", 22) == 0) w.voiceSkipAdmire = atoi(line + 22) != 0;
		else if (strncmp(line, "mod.voice_stop_on_close=", 24) == 0) w.voiceStopOnClose = atoi(line + 24) != 0;
		else if (strncmp(line, "map.show_places=", 16) == 0) mapPlaceScope = std::max(0, std::min(2, atoi(line + 16)));
		else if (strncmp(line, "map.show_notes=", 15) == 0) mapShowNotes = atoi(line + 15) != 0;
		else if (strncmp(line, "map.show_quest_pins=", 20) == 0) mapShowQuestPins = atoi(line + 20) != 0;
		else if (strncmp(line, "map.show_doors=", 15) == 0) mapShowDoors = atoi(line + 15) != 0;
		else if (strncmp(line, "map.show_detect=", 16) == 0) mapShowDetect = atoi(line + 16) != 0;
		else if (strncmp(line, "map.show_transport=", 19) == 0) mapShowTransport = atoi(line + 19) != 0;
		else if (strncmp(line, "map.quest_compass=", 18) == 0) questCompassEnabled = atoi(line + 18) != 0;
		else if (compassAppearance.read(line)) {}
		else if (strncmp(line, "map.travel_enabled=", 19) == 0) mapFastTravel = atoi(line + 19) != 0;
		else if (strncmp(line, "map.travel_followers=", 21) == 0) mapFastTravelFollowers = atoi(line + 21) != 0;
		else if (strncmp(line, "map.pin_view=", 13) == 0) mapPinnedView = atoi(line + 13) != 0;
		else if (strncmp(line, "map.pin_scope=", 14) == 0)
		{
			std::string scope(line + 14);
			size_t end = scope.find_first_of("\r\n");
			if (end != std::string::npos) scope.resize(end);
			if (scope.size() <= 120 && (scope == "world" || scope == "@exterior" || scope.rfind("cell:", 0) == 0))
				mapPinnedScope = scope;
		}
		else if (strncmp(line, "map.pin_x=", 10) == 0)
		{
			float x = strtof(line + 10, nullptr);
			if (std::isfinite(x) && fabsf(x) < 10000000.0f) mapPinnedX = x;
		}
		else if (strncmp(line, "map.pin_y=", 10) == 0)
		{
			float y = strtof(line + 10, nullptr);
			if (std::isfinite(y) && fabsf(y) < 10000000.0f) mapPinnedY = y;
		}
		else if (strncmp(line, "map.pin_zoom=", 13) == 0)
			mapPinnedZoom = std::max(0, std::min(kMapZoomSteps - 1, atoi(line + 13)));
	}
	fclose(f);
}

void Session::saveSettings()
{
	FILE* f = fopen(kSettingsPath, "w");
	if (!f)
		return;
	fprintf(f, "stereo=%s\n", stereoMode == STEREO_OFF ? "off" : "on");
	fprintf(f, "difficulty=%d\neffects=%d\nmusic=%d\n", difficulty, effectsVolume, musicVolume);
	fprintf(f, "qa.pc_hud=%d\n", pcLinkHudVisible ? 1 : 0);
	fprintf(f, "controls=%s\n", g_controlLayout == CONTROLS_CLASSIC ? "classic" : "xbox");
	fprintf(f, "controls.face_swap=%d\n", g_faceButtonsSwapped ? 1 : 0);
	fprintf(f, "lookspeed=%d\ninvertlook=%d\ngamma=%d\nsubtitles=%d\ndynamicview=%d\n",
		g_lookSpeed, g_invertY ? 1 : 0, gammaPercent, subtitlesEnabled ? 1 : 0, dynamicView ? 1 : 0);
	fprintf(f, "combat=%s\n", combatMode == COMBAT_GBAC ? "gbac" : "vanilla");
	fprintf(f, "numbers=%s\n", hitIndicators ? "on" : "off");
	fprintf(f, "movement.overloaded_crawl=%d\n", overloadedCrawl ? 1 : 0);
	fprintf(f, "controls.quick_casting=%d\n", quickCasting ? 1 : 0);
	fprintf(f, "mod.accurate_attack=%d\nmod.balmora_storage_home=%d\nmod.restore_magicka_rat=%d\n",
		w.accurateAttackEnabled, w.storageHomeEnabled, w.ratVendorEnabled);
	fprintf(f, "mod.pfmr_magicka_regen=%d\n", w.pfmrEnabled);
	fprintf(f, "mod.impact_effects=%d\n", impactEffectsEnabled);
	fprintf(f, "mod.exit_guide=%d\nmod.exit_guide_long=%d\n", exitGuideEnabled, exitGuideLongRange);
	fprintf(f, "mod.detect_markers=%d\nmod.detect_markers_occluded=%d\nmod.detect_markers_range=%d\nmod.detect_panel=%d\n",
		detectMarkersEnabled, detectMarkersOccluded, detectMarkerRange, detectPanelEnabled);
	fprintf(f, "mod.detect_markers_style=%d\n", detectMarkerStyle);
	fprintf(f, "mod.nearby_actors=%d\nmod.nearby_doors=%d\nmod.nearby_loot=%d\nmod.nearby_harvest=%d\nmod.nearby_range=%d\n",
		nearbyActors, nearbyDoors, nearbyLoot, nearbyHarvest, nearbyRange);
	fprintf(f, "mod.physics=%d\nmod.physics_item_collisions=%d\nmod.physics_breakables=%d\n",
		physicsEnabled, physicsObjectCollisions, physicsBreakables);
	fprintf(f, "mod.voiced_dialogue=%d\nmod.voice_greetings_only=%d\nmod.voice_skip_admire=%d\nmod.voice_stop_on_close=%d\n",
		w.voicedDialogueEnabled, w.voiceGreetingsOnly, w.voiceSkipAdmire, w.voiceStopOnClose);
	fprintf(f, "map.show_places=%d\nmap.show_notes=%d\nmap.show_quest_pins=%d\nmap.show_doors=%d\nmap.show_detect=%d\n",
		mapPlaceScope, mapShowNotes, mapShowQuestPins, mapShowDoors, mapShowDetect);
	fprintf(f, "map.show_transport=%d\n", mapShowTransport);
	fprintf(f, "map.quest_compass=%d\n", questCompassEnabled);
	compassAppearance.write(f);
	fprintf(f, "map.travel_enabled=%d\nmap.travel_followers=%d\n", mapFastTravel, mapFastTravelFollowers);
	fprintf(f, "map.pin_view=%d\nmap.pin_scope=%s\nmap.pin_x=%.3f\nmap.pin_y=%.3f\nmap.pin_zoom=%d\n",
		mapPinnedView, mapPinnedScope.c_str(), mapPinnedX, mapPinnedY, mapPinnedZoom);
	fclose(f);
}

// Called by the main loop after it has shown the loading screen
void Session::finishTravel()
{
	int dest = w.cellAtPosition(travelCell, travelPos);
	travelCell = -1;
	const bool recovering = travelRecovery;
	travelRecovery = false;
	bool takeFollowers = travelTakeFollowers;
	travelTakeFollowers = true;
	int magickaCost = travelMagickaCost;
	travelMagickaCost = 0;
	w.player.inertia[0] = w.player.inertia[1] = 0.0f;     // (a jump's take-off doesn't come along: doors, travel)
	// Voices of the cell we leave stop with it
	for (auto& r : w.refs)
		if (r.voiceChannel >= 0)
		{
			audioStop(r.voiceChannel);
			r.voiceChannel = -1;
		}
	sayUntil.clear();
	subtitle.clear();
	stopLoopSounds();
	target = -1;
	u64 start = osGetTime();
	// Followers (a follow package, summons; not escorts) within 800 units come along (OpenMW's getFollowers): not
	// one whose script says stayoutside when it is outdoors and the way leads in; one fighting the player stops
	// instead and stays
	std::vector<int> followers;
	bool toExterior = !w.cells[dest].interior;
	for (int i : w.loadedActors)
		if (takeFollowers && w.followsPlayer(i) && w.refs[i].aiPackage != AIPKG_ESCORT)
		{
			Ref& f = w.refs[i];
			float* stay = f.script >= 0 ? w.scripts[f.script].local("stayoutside") : nullptr;
			float dx = f.pos[0] - w.player.feet[0], dy = f.pos[1] - w.player.feet[1], dz = f.pos[2] - w.player.feet[2];
			bool taken = followerTaken(dx * dx + dy * dy + dz * dz, stay && *stay == 1.0f, !w.cells[w.placeOf(i)].interior, toExterior);
			logf("travel: follower %s %.0f units away%s", f.id.c_str(), sqrtf(dx * dx + dy * dy + dz * dz), taken ? "" : ", stays");
			if (!taken)
				continue;
			if (f.ai == AI_COMBAT)
			{
				f.ai = AI_IDLE;
				continue;
			}
			followers.push_back(i);
		}
	// Outdoors the cells to load follow the player's position
	const int fromCell = w.current;
	float fromFeet[3] = { w.player.feet[0], w.player.feet[1], w.player.feet[2] };
	float fromYaw = w.player.yaw;
	w.player.feet[0] = travelPos[0];
	w.player.feet[1] = travelPos[1];
	w.player.yaw = travelYaw; // choose the visible exterior neighbour during the transition
	if (!w.enterCell(dest))
	{
		travelToSpawn = false;
		logf("travel: failed to load %s (linear free %lu KB)", w.cells[dest].name.c_str(), linearSpaceFree() / 1024);
		memcpy(w.player.feet, fromFeet, sizeof(fromFeet));
		w.player.yaw = fromYaw;
		if (fromCell >= 0 && !w.enterCell(fromCell))
			logf("travel: failed to restore previous cell %s", w.cells[fromCell].name.c_str());
		notify("Could not load " + w.cells[dest].name + " (out of memory?). See log.txt.");
		return;
	}
	if (magickaCost > 0)
		w.stats.magicka = fmaxf(0.0f, w.stats.magicka - magickaCost);
	if (travelToSpawn)
	{
		travelToSpawn = false;
		const float* sp = w.here().spawn;
		if (sp[0] != 0.0f || sp[1] != 0.0f)
		{
			memcpy(travelPos, sp, sizeof(travelPos));
			travelYaw = w.here().yaw;
			w.player.feet[0] = sp[0];
			w.player.feet[1] = sp[1];
		}
		else
			travelPos[2] = 2000.0f;   // no spawn spot: dropped onto the ground from the middle
	}
	float eye[3] = { travelPos[0], travelPos[1], travelPos[2] + PLAYER_EYE_HEIGHT };
	Scene scene = w.scene();
	if (recovering)
	{
		float safe[3];
		const float rise = w.cells[dest].interior ? 128.0f : 4096.0f;
		bool found = playerRecoveryGround(scene, travelPos, rise, 4096.0f, safe);
		if (!found)
		{
			const float* spawn = w.here().spawn;
			float fallback[3] = {spawn[0], spawn[1], spawn[2] - PLAYER_EYE_HEIGHT};
			found = playerRecoveryGround(scene, fallback, 128.0f, 2048.0f, safe);
		}
		if (!found)
		{
			memcpy(w.player.feet, fromFeet, sizeof(fromFeet)); w.player.yaw = fromYaw;
			notifyBrief("No clear floor found. Your position was not changed.");
			logf("recovery: refused unsafe destination in %s", w.cells[dest].file.c_str());
			return;
		}
		for (int k = 0; k < 3; ++k) eye[k] = safe[k];
		eye[2] += PLAYER_EYE_HEIGHT;
		logf("recovery: verified ground in %s at %.0f %.0f %.0f", w.cells[dest].file.c_str(), safe[0], safe[1], safe[2]);
	}
	playerSpawn(w.player, scene, eye, travelYaw, 0.0f);
	for (size_t k = 0; k < followers.size(); k++)
	{
		// Just ahead of the player, side by side (behind is the door, often a wall)
		float back = -72.0f, side = ((int)k - (int)followers.size() / 2) * 64.0f + (k % 2 ? 40.0f : -40.0f);
		float fx = sinf(w.player.yaw), fy = cosf(w.player.yaw);
		float pos[3] = { w.player.feet[0] - fx * back + fy * side, w.player.feet[1] - fy * back - fx * side,
			w.player.feet[2] };
		int c = w.current;
		if (!w.cells[c].interior)
		{
			int g = w.gridCell((int)floorf(pos[0] / 8192.0f), (int)floorf(pos[1] / 8192.0f));
			if (g >= 0 && w.cells[g].live)
				c = g;
		}
		w.relocate(followers[k], c, pos, w.player.yaw);
	}
	fade = 1.0f;
	if (!autotest)
		save();
	logf("travel: %s in %llu ms, feet %.0f %.0f %.0f", w.cellName().c_str(), osGetTime() - start,
		w.player.feet[0], w.player.feet[1], w.player.feet[2]);
}

void Session::setName(const std::string& name)
{
	w.stats.name = name.empty() ? "Stranger" : name;
	wantName = false;
	logf("chargen: name %s", w.stats.name.c_str());
}

// What was typed on the system keyboard: the name of the spell / enchanted item being made (a cancel keeps the
// name), or the journal's search (empty: everything again)
void Session::setText(bool confirmed, const std::string& text)
{
	int kind = wantText;
	wantText = TEXT_NONE;
	if (!confirmed)
		return;
	bool blank = text.find_first_not_of(' ') == std::string::npos;
	if (kind == TEXT_GUIDE_SEARCH) { guidebook.search(blank ? "" : text.substr(0, 63)); return; }
    if (kind == TEXT_GUIDE_COMMAND) { guidebook.command = text.substr(0, 240); guidebook.commandPreview = true; guidebook.commandForm=false; guidebook.commandResult.clear(); return; }
    if (kind == TEXT_GUIDE_ARGUMENT)
    {
        if(guidebook.editArgument>=0&&guidebook.editArgument<(int)guidebook.arguments.size())
        {guidebook.arguments[guidebook.editArgument]=text.substr(0,128);guidebookComposeCommand();}
        return;
    }
	if (kind == TEXT_CLASSNAME || kind == TEXT_CLASSDESC)
	{
		if (kind == TEXT_CLASSNAME && !blank) classDraft.name = text.substr(0, 128);
		if (kind == TEXT_CLASSDESC) classDraft.desc = blank ? "" : text.substr(0, 4096);
		return;
	}
	if (kind == TEXT_MAKENAME && !blank)
	{
		makeName = text;
		logf("making: name %s", makeName.c_str());
	}
	else if (kind == TEXT_SEARCH)
	{
		journalSearch = blank ? "" : text;
		list2 = UiList();
		logf("journal: search \"%s\"", journalSearch.c_str());
	}
	else if (kind == TEXT_CONSOLE && !blank)
	{
		consoleInput = text;
		if (consoleHistory.empty() || consoleHistory.back() != text)
		{
			consoleHistory.push_back(text);
			if (consoleHistory.size() > 16) consoleHistory.erase(consoleHistory.begin());
		}
		consoleHistoryCursor = (int)consoleHistory.size();
		remoteAssistRecordLocalConsole(text.c_str());
		executeConsole(text);
	}
	else if (kind == TEXT_PC_LINK_HOST && !blank)
		notifyBrief(remoteAssistSetHost(text.c_str()) ? "PC address saved. Tap Test PC." : "Use a private IPv4 address; pair on PC first.");
	else if (kind == TEXT_MAP_SEARCH)
	{
		mapSearch = blank ? "" : text.substr(0, 63);
		mapSearchResults.clear();
		mapSearchFocusCell = -1;
		mapSearchFocusLabel.clear();
		mapSearchPage = false;
		mapSearchOffset = 0;
		if (mapSearch.empty()) return;
		refreshQuestHints();
		const MapDef& map = w.game.map;
		std::string query = lower(mapSearch);
		auto matchesLead = [&](const QuestHint& hint) {
			return lower(hint.label).find(query) != std::string::npos
				|| hint.id.find(query) != std::string::npos
				|| lower(hint.cell).find(query) != std::string::npos;
		};
		if (mapLocal)
		{
			std::string scope = mapNoteScope();
			for (auto& note : w.mapNotes)
				if (note.cell == scope && lower(note.text).find(query) != std::string::npos)
					mapSearchResults.push_back({ "Note: " + note.text,
						(note.x - localMin[0]) / localSize * 256.0f,
						(localMin[1] + localSize - note.y) / localSize * 256.0f });
			if (mapShowQuestPins)
				for (const QuestHint& hint : questHints)
				{
					bool here = hint.cell.empty() ? scope == "@exterior"
						: lower(hint.cell) == lower(w.cellName());
					if (!here || !matchesLead(hint)) continue;
					float cx = (hint.pos[0] - localMin[0]) / localSize * 256.0f;
					float cy = (localMin[1] + localSize - hint.pos[1]) / localSize * 256.0f;
					if (cx < 0.0f || cx > 256.0f || cy < 0.0f || cy > 256.0f) continue;
					mapSearchResults.push_back({ "Lead: " + hint.label, cx, cy });
				}
			// Search only interactive references already loaded in this local map. Keep
			// unexplored interiors hidden just as the door markers are under fog.
			const bool outside = !w.cells[w.current].interior;
			auto fog = outside ? w.mapFog.end() : w.mapFog.find(lower(w.cells[w.current].name));
			const int fn = World::kMapFog;
			w.forLoadedRefs([&](int i) {
				if (mapSearchResults.size() >= 96) return;
				const Ref& r = w.refs[i];
				if (!r.visible() || r.pickedUp || (!outside && w.placeOf(i) != w.current)) return;
				bool searchable = r.actor >= 0 && !r.dead;
				if (r.obj)
				{
					const std::string& type = r.obj->type;
					searchable = searchable || type == "DOOR" || type == "CONT" || type == "INGR"
						|| type == "MISC" || type == "WEAP" || type == "ARMO" || type == "CLOT"
						|| type == "ALCH" || type == "BOOK" || type == "LIGH" || type == "APPA"
						|| type == "LOCK" || type == "PROB" || type == "REPA";
				}
				if (!searchable) return;
				std::string name = r.actor >= 0 ? w.game.actors[r.actor].name : r.obj ? r.obj->name : "";
				if (name.empty()) name = r.id;
				if (lower(name).find(query) == std::string::npos && r.idLower.find(query) == std::string::npos) return;
				float cx = (r.pos[0] - localMin[0]) / localSize * 256.0f;
				float cy = (localMin[1] + localSize - r.pos[1]) / localSize * 256.0f;
				if (cx < 0.0f || cx > 256.0f || cy < 0.0f || cy > 256.0f) return;
				if (fog != w.mapFog.end() && fog->second.size() == (size_t)(fn * fn))
				{
					int gi = std::max(0, std::min(fn - 1, (int)(cx / 256.0f * fn)));
					int gj = std::max(0, std::min(fn - 1, (int)(cy / 256.0f * fn)));
					if (fog->second[gj * fn + gi] >= 12) return;
				}
				mapSearchResults.push_back({ std::string(r.actor >= 0 ? "Actor: " : "Object: ") + name, cx, cy });
			});
		}
		else
		{
			for (const MapLabel& label : map.labels)
			{
				bool visited = w.mapKnown.count(lower(label.text)) != 0;
				if ((visited || mapPlaceScope == 2) && lower(label.text).find(query) != std::string::npos)
					mapSearchResults.push_back({ std::string(visited ? "Place: " : "Unvisited: ") + label.text,
						(label.x - map.originX) / map.unitsPerPixel,
						map.height - (label.y - map.originY) / map.unitsPerPixel });
			}
			for (auto& note : w.mapNotes)
				if (note.cell.empty() && lower(note.text).find(query) != std::string::npos)
					mapSearchResults.push_back({ "Note: " + note.text,
						(note.x - map.originX) / map.unitsPerPixel,
						map.height - (note.y - map.originY) / map.unitsPerPixel });
			if (mapShowQuestPins)
				for (const QuestHint& hint : questHints)
					if (hint.cell.empty() && matchesLead(hint))
						mapSearchResults.push_back({ "Lead: " + hint.label,
							(hint.pos[0] - map.originX) / map.unitsPerPixel,
							map.height - (hint.pos[1] - map.originY) / map.unitsPerPixel });
		}
		if (mapSearchResults.empty())
			notify(mapLocal ? "No local object, note or quest lead matches."
				: mapPlaceScope == 2 ? "No place, note or quest lead matches."
				: "No discovered place, note or quest lead matches.");
		else
		{
			mapViewSet = true;
			mapCX = mapSearchResults[0].x;
			mapCY = mapSearchResults[0].y;
			if (mapLocal)
			{
				mapSearchFocusCell = w.cells[w.current].interior ? w.current : -2;
				mapSearchFocusX = mapCX;
				mapSearchFocusY = mapCY;
				mapSearchFocusLabel = mapSearchResults[0].label;
			}
			mapTools = false;
		}
	}
	else if (kind == TEXT_MAP_NOTE && !blank)
	{
		if (w.mapNotes.size() >= 128) { notify("The map has 128 notes already."); return; }
		std::string title = text.substr(0, 64);
		for (char& ch : title) if (ch == '\n' || ch == '\r') ch = ' ';
		MapNote note{ mapNoteX, mapNoteY, title, "" };
		note.cell = mapNoteCell;
		w.mapNotes.push_back(std::move(note));
		mapSearchResults.clear();
		mapTools = mapTravelPage = mapTravelConfirm = false;
		mapLayersPage = false;
		notify("Map note added. Save the game to keep it.");
	}
}

std::string Session::textNow()
{
	if (wantText == TEXT_CLASSNAME || wantText == TEXT_CLASSDESC)
		return wantText == TEXT_CLASSNAME ? classDraft.name : classDraft.desc;
	return wantText == TEXT_GUIDE_ARGUMENT && guidebook.editArgument>=0 && guidebook.editArgument<(int)guidebook.arguments.size() ? guidebook.arguments[guidebook.editArgument]
		: wantText == TEXT_GUIDE_SEARCH ? guidebook.query : wantText == TEXT_GUIDE_COMMAND ? guidebook.command
		: wantText == TEXT_SEARCH ? journalSearch : wantText == TEXT_CONSOLE ? consoleInput
		: wantText == TEXT_PC_LINK_HOST ? []() { char server[48] = {}; if (!remoteAssistServer(server, sizeof(server))) return std::string(); std::string host(server); return host.substr(0, host.find(':')); }()
		: wantText == TEXT_MAP_SEARCH ? mapSearch : wantText == TEXT_MAP_NOTE ? "" : makeName;
}

void Session::betaComment(int ref, const std::string& note)
{
	logf("beta comment: %s", note.empty() ? "(no note)" : note.c_str());
	logf("beta comment: player in %s at %.0f %.0f %.0f", w.cellName().c_str(),
		w.player.feet[0], w.player.feet[1], w.player.feet[2]);
	if (ref >= 0 && ref < (int)w.refs.size())
	{
		const Ref& r = w.refs[ref];
		int cell = w.placeOf(ref);
		logf("beta comment: ref %s (%s), cell %s, pos %.0f %.0f %.0f, enabled %d",
			r.id.c_str(), r.type.c_str(), cell >= 0 ? w.cells[cell].name.c_str() : "unknown",
			r.pos[0], r.pos[1], r.pos[2], r.enabled ? 1 : 0);
	}
}

bool Session::skipAnimation(int ref)
{
	auto finish = [](ActorSet& set, Actor& actor) {
		const Skeleton& sk = actorSkeleton(set, actor.skeleton);
		if (actor.group < 0 || actor.group >= (int)sk.groups.size()) return;
		actor.loopsLeft = 0;
		actor.time = sk.groups[actor.group].stop;
		actorAnimate(set, actor, 0.0f);
	};
	if (ref < 0)
	{
		attackCharge = -1.0f;
		vm.action = weaponDrawn || magicReadied ? VM_IDLE : VM_NONE;
		body.acting = BODY_NONE;
		if (!vm.set.actors.empty()) finish(vm.set, vm.set.actors[0]);
		if (!body.set.actors.empty()) finish(body.set, body.set.actors[0]);
		return true;
	}
	if (ref >= (int)w.refs.size())
		return false;
	Actor* actor = w.actorOf(ref);
	ActorSet* set = w.actorsOf(ref);
	if (!actor || !set)
		return false;
	finish(*set, *actor);
	return true;
}

int Session::reloadLua()
{
	return luaScriptsStart(dataDir, this);
}

std::string Session::executeConsoleCapture(const std::string& input)
{
	const u64 before = consoleLinesWritten;
	executeConsole(input);
	const size_t count = (size_t)std::min<u64>(consoleLinesWritten - before, consoleLines.size());
	std::string result;
	for (size_t i = consoleLines.size() - count; i < consoleLines.size(); ++i)
	{
		if (result.size() + consoleLines[i].size() + 1 > 900) break;
		result += consoleLines[i] + "\n";
	}
	return result;
}

void Session::executeConsole(const std::string& input)
{
	consoleScroll = 0;
	std::vector<std::string> args;
	std::string word;
	bool quoted = false;
	for (char ch : input)
	{
		if (ch == '"') { quoted = !quoted; continue; }
		if ((isspace((unsigned char)ch) || ch == ',') && !quoted)
		{
			if (!word.empty()) { args.push_back(word); word.clear(); }
		}
		else word.push_back(ch);
	}
	if (!word.empty()) args.push_back(word);
	if (args.empty()) return;
	auto say = [this](const std::string& line) {
		consoleLines.push_back(line);
		++consoleLinesWritten;
		if (consoleLines.size() > 32) consoleLines.erase(consoleLines.begin());
	};
	std::string cmd = lower(args[0]);
	std::string refId;
	if (size_t arrow = cmd.find("->"); arrow != std::string::npos)
	{
		refId = cmd.substr(0, arrow);
		cmd.erase(0, arrow + 2);
	}
	say("> " + input);
	if (quoted) { say("Unclosed quote in console command."); return; }
	if (cmd == "luap" || cmd == "luag" || cmd == "luas" || cmd == "luam" || cmd == "lua")
	{
		if (!refId.empty()) { say("Lua console modes do not take a target."); return; }
		int mode = cmd == "luap" ? 1 : cmd == "luag" ? 2 : cmd == "luas" ? 3 : cmd == "luam" ? 4 : 0;
		if (cmd == "lua")
		{
			if (args.size() != 2) { say("Usage: lua player | global | selected | menu | off"); return; }
			std::string choice = lower(args[1]);
			mode = choice == "player" ? 1 : choice == "global" ? 2 : choice == "selected" ? 3
				: choice == "menu" ? 4 : choice == "off" ? 0 : -1;
			if (mode < 0) { say("Usage: lua player | global | selected | menu | off"); return; }
		}
		else if (args.size() != 1) { say("Use the Lua mode alias without arguments."); return; }
		int selected = target >= 0 ? target : lastWorldTarget;
		if (mode == 3 && (selected < 0 || selected >= (int)w.refs.size() || !w.active(selected)))
		{ say("Aim at an object before using luas."); return; }
		consoleLuaMode = mode;
		consoleLuaSelected = mode == 3 ? selected : -1;
		say(mode == 0 ? "MWScript console." : std::string("Lua ")
			+ (mode == 1 ? "player" : mode == 2 ? "global" : mode == 3 ? "selected" : "menu")
			+ " context. Type mwscript to leave.");
		return;
	}
	if (cmd == "mwscript")
	{
		if (!refId.empty() || args.size() != 1) { say("Usage: mwscript"); return; }
		consoleLuaMode = 0;
		consoleLuaSelected = -1;
		say("MWScript console.");
		return;
	}
	if (consoleLuaMode)
	{
		for (const std::string& line : luaConsoleRun(dataDir, this, consoleLuaMode, consoleLuaSelected, input))
			say(line);
		return;
	}
	if (cmd == "help" || cmd == "?")
	{
		if (!refId.empty() || args.size() > 2) { say("Usage: help [2 | 3 | prefix]"); return; }
		if (args.size() > 1 && args[1] != "2" && args[1] != "3")
		{
			std::string prefix = lower(args[1]);
			const char* local[] = {"help", "coc", "centeroncell", "coe", "centeronexterior",
				"tgm", "togglegodmode", "tcl", "togglecollision", "tfow", "togglefogofwar", "unstuck", "fixme",
				"fillmap", "getcell", "set", "show", "getglobal", "ori", "outputrefinfo", "showvars", "sv",
				"luap", "luag", "luas", "luam", "lua", "mwscript"};
			std::vector<std::string> found = scriptConsoleNames(prefix, 13);
			for (const char* name : local)
				if (std::string(name).compare(0, prefix.size(), prefix) == 0
					&& std::find(found.begin(), found.end(), name) == found.end())
					found.push_back(name);
			std::sort(found.begin(), found.end());
			if (found.empty()) say("No implemented command begins with: " + prefix);
			else
			{
				say("Commands beginning with " + prefix + ":");
				for (size_t i = 0; i < found.size() && i < 12; i++) say(found[i]);
				if (found.size() > 12) say("Narrow the search prefix for more.");
			}
			return;
		}
		if (args.size() > 1 && args[1] == "3")
		{
			say("help 3 : world and actor commands");
			say("coe x y : exterior grid");
			say("player->SetPos axis value");
			say("player->SetLevel value");
			say("ORI : aimed object info");
			say("ShowVars / SV : aimed script locals");
			say("Supported MWScript names work.");
		}
		else if (args.size() > 1 && args[1] == "2")
		{
			say("help 2 : items, spells, and quests");
			say("player->RemoveItem \"id\" count");
			say("player->GetItemCount \"id\"");
			say("player->AddSpell / RemoveSpell \"id\"");
			say("GetJournalIndex \"quest id\"");
			say("SetJournalIndex \"quest id\" stage");
		}
		else
		{
			say("help / ? : commands; help 2 / 3 : more");
			say("help <prefix> : search available names");
			say("coc / CenterOnCell \"cell\" : travel");
			say("player->AddItem \"id\" count : give item");
			say("tgm / ToggleGodMode : on or off");
			say("tcl / ToggleCollision : walk through walls");
			say("player->SetHealth value : set health");
			say("unstuck / fixme : find nearby safe ground");
			say("fillmap : reveal all world map cells");
			say("getpos / getcell : current location");
			say("set <global> to <number>; show <global>");
		}
		return;
	}
	if (refId.empty() && (cmd == "set" || cmd == "show" || cmd == "getglobal"))
	{
		if (args.size() < 2 || (cmd == "set" && (args.size() != 4 || lower(args[2]) != "to"))
			|| (cmd != "set" && args.size() != 2))
		{ say(cmd == "set" ? "Usage: set <global> to <number>" : "Usage: show <global>"); return; }
		std::string name = lower(args[1]);
		if (!w.game.globals.count(name) && !w.globals.count(name))
		{ say("Unknown global: " + name); return; }
		if (cmd == "set")
		{
			char* end = nullptr;
			float value = strtof(args[3].c_str(), &end);
			if (!end || *end || !std::isfinite(value))
			{ say("Value must be a finite number."); return; }
			w.setGlobal(name, value);
		}
		auto current = w.globals.find(name);
		float value = current != w.globals.end() ? current->second : w.game.globals.at(name).value;
		char buf[96];
		snprintf(buf, sizeof(buf), "%s: %g", name.c_str(), value);
		say(buf);
		return;
	}
	if (cmd == "coc" || cmd == "centeroncell")
	{
		if (!refId.empty()) { say("Usage: coc \"Cell Name\""); return; }
		if (args.size() < 2) { say("Usage: coc \"Cell Name\""); return; }
		std::string cell = args[1];
		for (size_t i = 2; i < args.size(); i++) cell += " " + args[i];
		if (w.cellIndex(cell) < 0 && args.size() > 2)
		{
			cell = args[1] + ", " + args[2];
			for (size_t i = 3; i < args.size(); i++) cell += " " + args[i];
		}
		if (w.cellIndex(cell) < 0) { say("Cell is not in this data pack."); return; }
		testGoto(cell);
		say("Travelling to " + cell);
		closeScreen();
		return;
	}
	if (cmd == "coe" || cmd == "centeronexterior")
	{
		if (!refId.empty() || args.size() != 3) { say("Usage: coe gridX gridY"); return; }
		char *endX = nullptr, *endY = nullptr;
		long gx = strtol(args[1].c_str(), &endX, 10), gy = strtol(args[2].c_str(), &endY, 10);
		if (!endX || *endX || !endY || *endY || gx < -1000 || gx > 1000 || gy < -1000 || gy > 1000)
		{ say("Exterior grid coordinates must be whole numbers."); return; }
		int cell = w.gridCell((int)gx, (int)gy);
		if (cell < 0) { say("Exterior cell is not in this data pack."); return; }
		travelCell = cell;
		travelPos[0] = (gx + 0.5f) * 8192.0f;
		travelPos[1] = (gy + 0.5f) * 8192.0f;
		travelPos[2] = 0.0f;
		travelYaw = w.player.yaw;
		travelToSpawn = true;
		say("Travelling to exterior " + std::to_string(gx) + ", " + std::to_string(gy));
		closeScreen();
		return;
	}
	if (cmd == "additem" && (refId.empty() || refId == "player"))
	{
		if (args.size() < 2 || args.size() > 3) { say("Usage: player->AddItem \"id\" [count]"); return; }
		const Object* item = w.game.object(args[1]);
		if (!item || (item->type != "WEAP" && item->type != "ARMO" && item->type != "CLOT"
			&& item->type != "BOOK" && item->type != "ALCH" && item->type != "INGR"
			&& item->type != "MISC" && item->type != "APPA" && item->type != "LOCK"
			&& item->type != "PROB" && item->type != "REPA" && item->type != "LIGH"))
		{ say("Unknown item ID in this data pack."); return; }
		char* end = nullptr;
		long count = args.size() >= 3 ? strtol(args[2].c_str(), &end, 10) : 1;
		if (count < 1 || count > 10000 || (end && *end)) { say("Count must be 1..10000."); return; }
		w.addItem(item->id, (int)count);
		say("Added " + std::to_string(count) + " x " + item->name);
		return;
	}
	if ((cmd == "removeitem" || cmd == "getitemcount") && (refId.empty() || refId == "player"))
	{
		if (args.size() < 2 || args.size() > (cmd == "getitemcount" ? 2u : 3u))
		{ say("Usage: " + args[0] + " \"id\"" + (cmd == "getitemcount" ? "" : " [count]")); return; }
		const Object* item = w.game.object(args[1]);
		if (!item) { say("Unknown item ID in this data pack."); return; }
		if (cmd == "getitemcount") { say(item->id + ": " + std::to_string(w.itemCount(item->id))); return; }
		char* end = nullptr;
		long count = args.size() >= 3 ? strtol(args[2].c_str(), &end, 10) : 1;
		if (count < 1 || count > 10000 || (end && *end)) { say("Count must be 1..10000."); return; }
		int removed = w.removeItem(item->id, (int)count);
		say("Removed " + std::to_string(removed) + " x " + item->name);
		return;
	}
	if ((cmd == "addspell" || cmd == "removespell") && (refId.empty() || refId == "player"))
	{
		if (args.size() != 2) { say("Usage: " + args[0] + " \"spell id\""); return; }
		std::string id = lower(args[1]);
		auto spell = w.game.spells.find(id);
		if (spell == w.game.spells.end()) { say("Unknown spell ID in this data pack."); return; }
		float hp = w.stats.health, mp = w.stats.magicka, fp = w.stats.fatigue;
		auto& owned = w.stats.spells;
		if (cmd == "addspell")
		{
			if (std::find(owned.begin(), owned.end(), id) == owned.end()) owned.push_back(id);
			say("Added spell: " + spell->second.name);
		}
		else
		{
			owned.erase(std::remove(owned.begin(), owned.end(), id), owned.end());
			if (w.stats.selectedSpell == id) w.stats.selectedSpell.clear();
			say("Removed spell: " + spell->second.name);
		}
		w.recomputeStats();
		w.stats.health = fminf(w.stats.healthMax, hp);
		w.stats.magicka = fminf(w.stats.magickaMax, mp);
		w.stats.fatigue = fminf(w.stats.fatigueMax, fp);
		return;
	}
	if (cmd == "getjournalindex" || cmd == "setjournalindex")
	{
		if (!refId.empty() || args.size() != (cmd == "setjournalindex" ? 3u : 2u))
		{ say("Usage: " + args[0] + " \"quest id\" [stage]"); return; }
		std::string quest = lower(args[1]);
		if (w.game.journals.find(quest) == w.game.journals.end())
		{ say("Unknown quest ID in this data pack."); return; }
		if (cmd == "setjournalindex")
		{
			char* end = nullptr;
			long stage = strtol(args[2].c_str(), &end, 10);
			if (stage < 0 || stage > 10000 || !end || *end) { say("Stage must be 0..10000."); return; }
			w.journalIndex[quest] = (int)stage;
		}
		say(quest + ": " + std::to_string(w.getJournal(quest)));
		return;
	}
	if (cmd == "tgm" || cmd == "togglegodmode")
	{
		if (!refId.empty() || args.size() != 1) { say("Usage: ToggleGodMode (or TGM)"); return; }
		consoleGodMode = !consoleGodMode;
		say(consoleGodMode ? "God mode: on" : "God mode: off");
		return;
	}
	if (cmd == "tcl" || cmd == "togglecollision")
	{
		if (!refId.empty() || args.size() != 1) { say("Usage: ToggleCollision (or TCL)"); return; }
		w.player.flying = !w.player.flying;
		w.player.vz = 0.0f;
		w.player.onGround = false;
		say(w.player.flying ? "Collision: off. Use vertical controls to rise/fall."
			: "Collision: on. Move clear of walls before turning it on.");
		return;
	}
	if (cmd == "tfow" || cmd == "togglefogofwar")
	{
		if (!refId.empty() || args.size() != 1) { say("Usage: ToggleFogOfWar (or TFOW)"); return; }
		consoleFogOfWarOff = !consoleFogOfWarOff;
		say(consoleFogOfWarOff ? "World map fog: off" : "World map fog: on");
		return;
	}
	if (cmd == "unstuck" || cmd == "fixme")
	{
		if (!refId.empty() || args.size() != 1) { say("Usage: unstuck (or fixme)"); return; }
		if (!unstuckFromBugIt()) { say("No safe entry found for this cell."); return; }
		say("Checking nearby safe ground...");
		closeScreen();
		return;
	}
	if (cmd == "fillmap")
	{
		if (!refId.empty() || args.size() != 1) { say("Usage: FillMap"); return; }
		for (const LevelCell& cell : w.cells)
			if (!cell.interior)
			{
				w.mapCells.insert(w.mapCellKey(cell.gx, cell.gy));
				if (!cell.name.empty()) w.mapKnown.insert(lower(cell.name));
			}
		say("World map revealed, including Solstheim.");
		return;
	}
	if (cmd == "getpos" && args.size() == 1 && (refId.empty() || refId == "player"))
	{
		char buf[80];
		snprintf(buf, sizeof(buf), "Position: %.0f, %.0f, %.0f", w.player.feet[0], w.player.feet[1], w.player.feet[2]);
		say(buf);
		return;
	}
	if (cmd == "getcell")
	{
		if (!refId.empty() || args.size() != 1) { say("Usage: GetCell"); return; }
		say("Cell: " + w.cellName()); return;
	}
	if (cmd == "ori" || cmd == "outputrefinfo")
	{
		if (refId == "player")
		{
			say("Player in " + w.cellName());
			return;
		}
		int ri = args.size() > 1 ? w.findRefAnywhere(lower(args[1]))
			: !refId.empty() ? w.findRefAnywhere(refId) : target;
		if (ri < 0 || ri >= (int)w.refs.size()) { say("Aim at an object or give its ID."); return; }
		const Ref& r = w.refs[ri];
		say(r.id + " (" + r.type + ")");
		int cell = w.placeOf(ri);
		if (cell >= 0) say("Cell: " + w.cells[cell].name);
		char buf[80];
		snprintf(buf, sizeof(buf), "Pos: %.0f %.0f %.0f", r.pos[0], r.pos[1], r.pos[2]);
		say(buf);
		return;
	}
	if (cmd == "bc" || cmd == "betacomment")
	{
		int ri = refId.empty() ? target : refId == "player" ? -1 : w.findRefAnywhere(refId);
		if (!refId.empty() && refId != "player" && ri < 0)
		{ say("Target ID is not in this data pack."); return; }
		std::string note;
		for (size_t i = 1; i < args.size(); ++i)
			{ if (!note.empty()) note += ' '; note += args[i]; }
		betaComment(ri, note);
		say("Report written to log.txt.");
		return;
	}
	if (cmd == "ra" || cmd == "resetactors")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ResetActors (or RA)"); return; }
		say("Reset " + std::to_string(w.resetActors()) + " loaded actors.");
		return;
	}
	if (cmd == "tai" || cmd == "toggleai" || cmd == "togglescripts")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ToggleAI / TAI or ToggleScripts"); return; }
		bool ai = cmd == "tai" || cmd == "toggleai";
		bool& enabled = ai ? aiEnabled : scriptsEnabled;
		enabled = !enabled;
		say(std::string(ai ? "AI" : "Scripts") + (enabled ? " -> On" : " -> Off"));
		return;
	}
	if (cmd == "ts" || cmd == "togglesky")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ToggleSky (or TS)"); return; }
		g_renderParts ^= RENDER_SKY;
		say(std::string("Sky -> ") + ((g_renderParts & RENDER_SKY) ? "On" : "Off"));
		return;
	}
	if (cmd == "twa" || cmd == "togglewater" || cmd == "tw" || cmd == "toggleworld")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ToggleWater / TWA or ToggleWorld / TW"); return; }
		bool water = cmd == "twa" || cmd == "togglewater";
		bool& enabled = water ? g_renderWater : g_renderWorld;
		enabled = !enabled;
		say(std::string(water ? "Water" : "World") + (enabled ? " -> On" : " -> Off"));
		return;
	}
	if (cmd == "tfh" || cmd == "togglefullhelp")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ToggleFullHelp (or TFH)"); return; }
		fullHelp = !fullHelp;
		say(std::string("Full help -> ") + (fullHelp ? "On" : "Off"));
		return;
	}
	if (cmd == "tm" || cmd == "togglemenus")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ToggleMenus (or TM)"); return; }
		hudVisible = !hudVisible;
		say(std::string("GUI -> ") + (hudVisible ? "On" : "Off"));
		if (!hudVisible)
		{
			indicators.clear();
			closeScreen();
		}
		return;
	}
	if (cmd == "tvm" || cmd == "togglevanitymode")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ToggleVanityMode (or TVM)"); return; }
		say(std::string("Vanity mode -> ") + (toggleVanityMode() ? "On" : "Off"));
		return;
	}
	if (cmd == "skipanim")
	{
		if (args.size() != 1)
		{ say("Usage: [actor ID->]SkipAnim"); return; }
		int ri = refId.empty() ? target : refId == "player" ? -1 : w.findRefAnywhere(refId);
		if (!refId.empty() && refId != "player" && ri < 0)
		{ say("Target ID is not in this data pack."); return; }
		if (!skipAnimation(ri))
		{ say("Target has no active actor animation."); return; }
		say("Animation skipped.");
		return;
	}
	if (cmd == "tap" || cmd == "toggleactorspaths")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ToggleActorsPaths (or TAP)"); return; }
		say(std::string("Actor paths -> ") + (toggleActorPaths() ? "On" : "Off"));
		return;
	}
	if (cmd == "tb" || cmd == "toggleborders")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ToggleBorders (or TB)"); return; }
		say(std::string("Cell borders -> ") + (toggleBorders() ? "On" : "Off"));
		return;
	}
	if (cmd == "reloadlua")
	{
		if (!refId.empty() || args.size() != 1)
		{ say("Usage: ReloadLua"); return; }
		int loaded = reloadLua();
		if (loaded == -1) say("Lua scripts are not enabled in this data pack.");
		else if (loaded < 0) say("Lua pack could not load. See log.txt.");
		else say("Reloaded " + std::to_string(loaded) + " experimental Lua scripts.");
		return;
	}
	if (cmd == "showvars" || cmd == "sv")
	{
		int ri = !refId.empty() ? w.findRefAnywhere(refId)
			: args.size() > 1 ? w.findRefAnywhere(lower(args[1])) : target;
		if (ri < 0 || ri >= (int)w.refs.size()) { say("Aim at a scripted object or give its ID."); return; }
		int si = w.refs[ri].script;
		if (si < 0 || si >= (int)w.scripts.size() || !w.scripts[si].script
			|| w.scripts[si].script->localNames.empty())
		{ say("No script locals on " + w.refs[ri].id + "."); return; }
		const ScriptInstance& instance = w.scripts[si];
		say("Locals for " + w.refs[ri].id + " (" + instance.script->name + "):");
		for (size_t i = 0; i < instance.script->localNames.size() && i < instance.locals.size() && i < 20; ++i)
		{
			char line[100];
			snprintf(line, sizeof(line), "%s: %g", instance.script->localNames[i].c_str(), instance.locals[i]);
			say(line);
		}
		if (instance.script->localNames.size() > 20) say("More locals omitted.");
		return;
	}
	static const char* pcDebugOnly[] = {
#include "console_pc_debug.inc"
	};
	for (const char* name : pcDebugOnly)
		if (cmd == name)
		{ say("PC debug command unavailable on 3DS."); return; }
	if (!refId.empty() && refId != "player" && w.findRefAnywhere(refId) < 0)
	{ say("Target ID is not in this data pack."); return; }
	if (refId.empty() && target < 0 && (cmd == "enable" || cmd == "disable" || cmd == "lock"
		|| cmd == "unlock" || cmd == "activate" || cmd == "resurrect" || cmd == "setscale"))
	{ say("Aim at an object or use ID->Command."); return; }
	int required = scriptConsoleRequiredArgs(cmd);
	if (required >= 0 && (int)args.size() - 1 < required)
	{
		say("Missing arguments for " + cmd + ": expected at least " + std::to_string(required) + ".");
		return;
	}
	int maximum = scriptConsoleMaxArgs(cmd);
	if (maximum >= 0 && (int)args.size() - 1 > maximum)
	{
		say("Too many arguments for " + cmd + ": expected at most " + std::to_string(maximum) + ".");
		return;
	}
	unsigned numeric = scriptConsoleNumericArgs(cmd);
	for (size_t i = 0; i + 1 < args.size() && i < 8; ++i)
		if (numeric & (1u << i))
		{
			char* end = nullptr;
			float value = strtof(args[i + 1].c_str(), &end);
			if (!end || *end || !std::isfinite(value))
			{
				say("Argument " + std::to_string(i + 1) + " for " + cmd + " must be a finite number.");
				return;
			}
		}
	if (cmd == "addsoulgem")
	{
		bool creature = false;
		for (const ActorDef& actor : w.game.actors)
			if (actor.creature && lower(actor.id) == lower(args[1])) { creature = true; break; }
		if (!creature) { say("Unknown creature ID for soul gem."); return; }
		std::string gem = lower(args[2]);
		const Object* object = w.game.object(gem);
		if (!object || object->type != "MISC" || gem.compare(0, 13, "misc_soulgem_") != 0)
		{ say("Unknown soul gem ID."); return; }
	}
	const bool editLeveled = cmd == "addtolevcreature" || cmd == "removefromlevcreature"
		|| cmd == "addtolevitem" || cmd == "removefromlevitem";
	if (editLeveled)
	{
		if (!refId.empty()) { say("Leveled list commands do not take a target."); return; }
		const float number = strtof(args[3].c_str(), nullptr);
		const bool add = cmd.rfind("add", 0) == 0;
		if (number != floorf(number) || number < (add ? 0.0f : -1.0f) || number > 65535.0f)
		{ say("Level must be 0..65535, or -1 when removing all matching IDs."); return; }
		const int kind = cmd.find("creature") != std::string::npos ? 1 : 2;
		if (!w.modifyLeveled(args[1], args[2], (int)number, kind, add))
		{ say("No change. Check list kind, entry ID, level, or duplicate."); return; }
		say("Leveled list updated: " + lower(args[1]));
		return;
	}
	const bool removeMagic = cmd == "removeeffects" || cmd == "removespelleffects";
	std::string effectiveRef = refId;
	if (removeMagic)
	{
		int ri = !refId.empty() && refId != "player" ? w.findRefAnywhere(refId) : target;
		if (refId.empty() && target < 0) effectiveRef = "player";
		else if (effectiveRef != "player" && (ri < 0 || w.refs[ri].actor < 0))
		{ say("Target must be an actor or player."); return; }
		if (cmd == "removespelleffects" && w.game.spells.find(lower(args[1])) == w.game.spells.end())
		{ say("Unknown spell ID in this data pack."); return; }
		if (cmd == "removeeffects")
		{
			float effect = strtof(args[1].c_str(), nullptr);
			if (effect != floorf(effect) || w.game.magicEffects.find((int)effect) == w.game.magicEffects.end())
			{ say("Unknown magic effect index."); return; }
		}
	}
	static const char* actorOnly[] = {
		"aiactivate", "aiescort", "aiescortcell", "aifollow", "aifollowcell", "aitravel", "aiwander",
		"getalarm", "getfight", "getflee", "gethello", "modalarm", "modfight", "modflee", "modhello",
		"setalarm", "setfight", "setflee", "sethello", "startcombat", "stopcombat"
	};
	for (const char* name : actorOnly)
		if (cmd == name)
		{
			int ri = refId.empty() ? target : w.findRefAnywhere(refId);
			if (ri < 0 || ri >= (int)w.refs.size() || w.refs[ri].actor < 0)
			{ say("Target must be an actor. Aim at one or use actor ID->Command."); return; }
			break;
		}
	const bool placeNear = cmd == "placeatpc" || cmd == "placeatme";
	const bool placeFixed = cmd == "placeitem" || cmd == "placeitemcell";
	if (placeNear || placeFixed)
	{
		std::string id = lower(args[1]);
		const Object* item = w.game.object(id);
		bool validItem = item && (item->type == "MISC" || item->type == "WEAP"
			|| item->type == "ARMO" || item->type == "CLOT" || item->type == "ALCH"
			|| item->type == "INGR" || item->type == "BOOK" || item->type == "APPA"
			|| item->type == "LOCK" || item->type == "PROB" || item->type == "REPA"
			|| item->type == "LIGH");
		if (!w.game.spawns.count(id) && !validItem)
		{ say("Unknown placeable actor or item ID."); return; }
		if (placeNear)
		{
			float count = strtof(args[2].c_str(), nullptr);
			float distance = strtof(args[3].c_str(), nullptr);
			float direction = strtof(args[4].c_str(), nullptr);
			if (count != floorf(count) || count < 1.0f || count > 10000.0f)
			{ say("Placement count must be a whole number from 1..10000."); return; }
			if (distance < 0.0f || distance > 100000.0f)
			{ say("Placement distance must be 0..100000."); return; }
			if (direction != floorf(direction) || direction < 0.0f || direction > 3.0f)
			{ say("Placement direction must be 0..3."); return; }
		}
		else if (cmd == "placeitemcell" && w.cellIndex(args[2]) < 0)
		{ say("Placement cell is not in this data pack."); return; }
	}
	if (cmd == "startcombat")
	{
		int source = refId.empty() ? target : w.findRefAnywhere(refId);
		if (w.refs[source].dead)
		{ say("A dead actor cannot start combat."); return; }
		std::string foe = lower(args[1]);
		if (foe != "player")
		{
			int victim = w.findRef(foe);
			if (victim < 0 || victim == source || w.refs[victim].actor < 0 || w.refs[victim].dead)
			{ say("Combat target must be a different live actor in this cell or player."); return; }
		}
	}
	float result = 0.0f;
	if (scriptConsoleCall(w, *this, cmd, effectiveRef,
		std::vector<std::string>(args.begin() + 1, args.end()), target, &result))
	{
		if (cmd.rfind("get", 0) == 0 || cmd.rfind("pcget", 0) == 0
			|| cmd.rfind("is", 0) == 0 || cmd.rfind("has", 0) == 0 || cmd == "samefaction"
			|| cmd == "hitonme" || cmd == "hitattemptonme" || cmd == "repairedonme")
		{
			char buf[72];
			snprintf(buf, sizeof(buf), "%s: %g", cmd.c_str(), result);
			say(buf);
		}
		else say("Done: " + cmd);
		return;
	}
	say("Unknown command. Type help for names.");
}

void Session::openScreen(Screen s)
{
	screen = s;
	if (s == SCR_MODS && modCatalog.empty()) loadModCatalog(w.dataDir);
	if (s == SCR_PLUGINS)
	{
		espChoiceScroll = 0; espChoiceDrag = false; espChoiceError.clear();
		if (!readEspChoices(espSavedDisabled))
		{
			espSavedDisabled = w.disabledEspIds;
			espChoiceError = "Could not read saved plugin choices.";
		}
		espPendingDisabled = espSavedDisabled;
	}
	if (s == SCR_QUEST_TARGETS)
	{
		questConditionsPage = false;
		questConditionsHint = -1;
	}
	list = UiList();
	list2 = UiList();
	grid = UiGrid();
	wornGrid = UiGrid();
	invTouchHeld = invDragging = false;
	invDragItem = -1;
	invDragSource = 0;
	scroll = UiScroll();
	focus = 0;
	containerPutting = false;
	bookFromItems = false;
	playSound(-1, "Menu Click");
}

void Session::closeScreen()
{
	invTouchHeld = invDragging = false;
	invDragItem = -1;
	invDragSource = 0;
	if (screen == SCR_DIALOGUE || screen == SCR_BARTER || screen == SCR_TRAVEL || screen == SCR_SPELLS
		|| screen == SCR_TRAINING || screen == SCR_PERSUADE || screen == SCR_SPELLMAKE
		|| (screen == SCR_REPAIR && repairRef >= 0)
		|| (screen == SCR_ENCHANT && enchanterRef >= 0))
	{
		if (w.voiceStopOnClose && dlg.open && dlg.ref >= 0 && dlg.ref < (int)w.refs.size())
		{
			int& channel = w.refs[dlg.ref].voiceChannel;
			if (channel >= 0 && audioPlaying(channel)) audioStop(channel);
			channel = -1;
			sayUntil[dlg.ref] = w.time;
		}
		dialogueClose(dlg, w);
	}
	barterRef = -1;
	// Walking away from someone's pockets: one last chance they notice
	if (screen == SCR_CONTAINER && pickpocketing && containerRef >= 0 && pickpocketCaught(0.0f))
	{
		logf("pickpocket: caught leaving %s", w.refs[containerRef].id.c_str());
		say(containerRef, "", w.game.gmst("scaughtstealingmessage", "Hey he's stealing my stuff!"));
		crimeSeen(CRIME_PICKPOCKET, 0, containerRef), reportCrime(containerRef, (int)w.game.gmstf("icrimepickpocket", 25));
	}
	pickpocketing = false;
	screen = SCR_NONE;
	bookRef = containerRef = -1;
	bookItem.clear();
	bookPagesOf.clear();
	bookSpread = 0;
}

// Per-frame time of each part of the update, summed until main logs them once a second
float g_profParts[PROF_COUNT];

static u64 profTick()
{
	return svcGetSystemTick();
}

static void profAdd(int part, u64& since)
{
	u64 now = svcGetSystemTick();
	g_profParts[part] += (now - since) * 1000.0f / SYSCLOCK_ARM11;
	since = now;
}

bool Session::refInUse(int ri) const
{
	if (ri == target || ri == enemyRef || ri == repairRef || ri == barterRef || ri == bookRef || ri == containerRef
		|| ri == arrestingGuard || ri == dlg.ref || sayUntil.count(ri) || w.followsPlayer(ri))
		return true;
	for (auto& p : projectiles)
		if (p.owner == ri)
			return true;
	return false;
}

void Session::evictFarCells(int budget)
{
	int n = w.evictCells(budget, [this](int ri) { return refInUse(ri); });
	if (n)
		logf("world: %d cells' objects out of memory, %d objects in memory, %d cells' changes kept",
			n, w.refsInMemory(), (int)w.cellStates.size());
}

// The menus that stop the world (OpenMW: a GUI mode stops the simulation). Talk, barter and the other
// services with an NPC don't (he keeps moving, as in Morrowind), nor do rest, travel, death or creation.
bool Session::worldPaused() const
{
	if (dlg.open)
		return false;
	switch (screen)
	{
	case SCR_INVENTORY: case SCR_MAGIC: case SCR_SPELLS: case SCR_STATS: case SCR_MAP: case SCR_JOURNAL:
	case SCR_DISPLAY_LOOK: case SCR_SAVES: case SCR_OPTIONS: case SCR_PC_LINK: case SCR_CONTROLS: case SCR_MODS: case SCR_PLUGINS: case SCR_PACKS: case SCR_PACK_ORDER: case SCR_CONSOLE: case SCR_PHYSICS: case SCR_VOICE: case SCR_GAMEMENU: case SCR_BOOK: case SCR_CONTAINER:
		return true;
	default:
		return false;
	}
}

void Session::update(const PlayerInput& inRaw, float dt)
{
	u64 t = profTick();
	MARK("world update");
	w.pcWeaponDrawn = weaponDrawn;
	w.update(dt);
	profAdd(PROF_WORLD, t);
	bugItSnapshot(w.current >= 0 ? w.cellName().c_str() : nullptr,
		w.player.feet[0], w.player.feet[1], w.player.feet[2],
		w.stats.health, w.stats.magicka, w.stats.fatigue, (int)w.loaded.size());
	revealLocalMap();
	// A named place outdoors, once visited, is on the map
	if (w.current >= 0 && w.current != mapCell)
	{
		mapCell = w.current;
		if (!w.cells[mapCell].interior)
		{
			const std::string& name = w.cells[mapCell].name;
			if (w.mapKnown.insert(lower(name)).second && !name.empty())
			{
				compassDiscoveryName = name;
				compassDiscoveryUntil = w.time + 4.0f;
			}
			w.mapCells.insert(World::mapCellKey(w.cells[mapCell].gx, w.cells[mapCell].gy));
		}
	}
	// The journal opens on its newest page
	if (screen != SCR_JOURNAL)
	{
		journalPage = 0;
		journalPicking = false;
	}
	// Remember the view only once, when the map closes. Local picture coordinates are
	// converted to world units so they still point at the same place after a redraw.
	if (screen != SCR_MAP)
	{
		if (mapViewSet && mapPinnedView)
		{
			bool captured = false;
			if (!mapLocal && w.game.map.unitsPerPixel > 0)
			{
				const MapDef& m = w.game.map;
				mapPinnedScope = "world";
				mapPinnedX = m.originX + mapCX * m.unitsPerPixel;
				mapPinnedY = m.originY + (m.height - mapCY) * m.unitsPerPixel;
				captured = true;
			}
			else if (mapLocal && localSize > 0 && localMapCell == (w.current >= 0 && !w.cells[w.current].interior ? -2 : w.current))
			{
				mapPinnedScope = mapNoteScope();
				mapPinnedX = localMin[0] + mapCX / 256.0f * localSize;
				mapPinnedY = localMin[1] + localSize - mapCY / 256.0f * localSize;
				captured = !mapPinnedScope.empty();
			}
			if (captured)
			{
				mapPinnedZoom = mapZoomIdx;
				saveSettings();
			}
		}
		mapViewSet = false;
		mapTools = false;
		freeMapTiles();
		mapDoorTip = -1;
		mapLocal = (w.current >= 0 && w.cells[w.current].interior) || mapLocalOutdoors;
	}
	// Every few seconds: cells the player left far behind give their objects' memory back
	if ((evictTimer -= dt) <= 0.0f)
	{
		evictTimer = 5.0f;
		evictFarCells();
		// Corprus: note when it was caught; a day later it is worse (the numbers follow)
		bool corprus = w.pcHasCorprus();
		if (corprus && w.corprusSince < 0.0f)
			w.corprusSince = w.gameHour;
		else if (!corprus && w.corprusSince > -1.5f)
			w.corprusSince = -1.0f;                // (-2: cured, kept)
		if (corprus && w.corprusLevel() != corprusShown)
		{
			if (corprusShown > 0)
				notify("Your Corprus disease grows worse.");
			corprusShown = w.corprusLevel();
			PlayerStats& s = w.stats;
			float hp = s.health, mp = s.magicka, fp = s.fatigue;
			w.recomputeStats();
			s.health = fminf(s.healthMax, hp);
			s.magicka = fminf(s.magickaMax, mp);
			s.fatigue = fminf(s.fatigueMax, fp);
		}
	}

	if (!playerDead && !menuOpen() && !wantName && !pendingMenus.empty())
	{
		ScriptMenu m = pendingMenus.front();
		pendingMenus.erase(pendingMenus.begin());
		switch (m)
		{
		case SMENU_NAME: wantName = true; break;
		case SMENU_RACE: openScreen(SCR_RACE); break;
		case SMENU_CLASS: openScreen(SCR_CLASS_METHOD); break;
		case SMENU_BIRTH: openScreen(SCR_BIRTH); break;
		case SMENU_REVIEW: openScreen(SCR_REVIEW); break;
		case SMENU_REST: openRest(false); break;
		case SMENU_REST_BED: openRest(true); break;
		case SMENU_LEVELUP: openScreen(SCR_LEVELUP); break;
		}
	}

	bool menu = menuOpen() || wantName;
	if (vanityMode && !menu)
		vanityAngle = fmodf(vanityAngle + dt * 0.3f, 6.2831853f);
	PlayerInput in = inRaw;
	// Dead: no movement or camera control while the body falls.
	if (playerDead)
	{
		in.moveX = in.moveY = in.lookX = in.lookY = 0.0f;
		in.jump = in.attack = in.attackPressed = in.cast = false;
	}
	// Paralyzed: no moving, no fighting
	else if (w.effectTotal(45) > 0.0f)
	{
		in.moveX = in.moveY = 0.0f;
		in.jump = in.attack = in.attackPressed = in.cast = false;
	}
	if (w.forceSneak || testSneak)
		in.sneak = true;
	w.player.waterWalk = w.effectTotal(2) > 0.0f;
	w.player.slowFall = w.effectTotal(11) > 0.0f;
	w.player.levitate = w.globals["_mw3ds_levitation_disabled"] != 0.0f ? 0.0f : w.effectTotal(10);
	w.player.swimBoost = w.effectTotal(1);
	// Encumbrance: the load (plus Burden, less Feather) against fEncumbranceStrMult x Strength; over it
	// the player crawls (optional), under it the load slows them (fEncumberedMoveEffect)
	{
		float weight = w.effectTotal(7) - w.effectTotal(8);
		for (auto& it : w.inventory)
			if (const Object* o = w.game.object(it.id))
				weight += o->weight * it.count;
		float capacity = w.game.gmstf("fencumbrancestrmult", 5.0f) * w.stats.attributes[ATTR_STRENGTH];
		float load = capacity > 0.0f ? fmaxf(0.0f, weight) / capacity : 0.0f;
		bool over = load > 1.0f;
		if (over && !overEncumbered)
			notify(overloadedCrawl ? "Overencumbered: you can only move very slowly."
				: w.game.gmst("snotifymessage59", "You are carrying too much to move."));
		overEncumbered = over;
		w.player.loadSpeed = over ? (overloadedCrawl ? 0.08f : 0.0f)
			: 1.0f - w.game.gmstf("fencumberedmoveeffect", 0.3f) * fminf(1.0f, load);
		playerLoad = fminf(1.0f, load);
		// Storms (ash, blight, blizzard) blow out from Red Mountain: walking into them is slower,
		// by fStromWalkMult x the angle between the wind and the way the player goes (OpenMW)
		int wx = w.weatherNow;
		if ((wx == 6 || wx == 7 || wx == 9) && w.current >= 0 && !w.cells[w.current].interior
			&& (fabsf(in.moveX) + fabsf(in.moveY)) > 0.1f)
		{
			float sx = w.player.feet[0] - 20480.0f, sy = w.player.feet[1] - 69632.0f;     // from Red Mountain
			float sl = sqrtf(sx * sx + sy * sy);
			float yaw = w.player.yaw, mx = sinf(yaw) * in.moveY + cosf(yaw) * in.moveX,
				my = cosf(yaw) * in.moveY - sinf(yaw) * in.moveX;
			float ml = sqrtf(mx * mx + my * my);
			if (sl > 1.0f && ml > 0.01f)
			{
				float c = fmaxf(-1.0f, fminf(1.0f, (sx * mx + sy * my) / (sl * ml)));
				w.player.loadSpeed *= 1.0f - w.game.gmstf("fstromwalkmult", 0.25f) * (acosf(c) / 3.14159265f);
			}
		}

		// Speed from the stats (OpenMW's reading of Morrowind): walking by the Speed attribute between
		// fMinWalkSpeed and fMaxWalkSpeed, running that times fBaseRunMultiplier plus Athletics; swimming
		// and sneaking fractions of it; the jump by Acrobatics, Jump, the load, running and fatigue
		const PlayerStats& st = w.stats;
		float speedAttr = (float)st.attributes[ATTR_SPEED], athletics = (float)st.skills[8];
		float walk = walkSpeedFor((int)speedAttr);
		float run = runSpeedFor((int)speedAttr, (int)athletics);          // (formulas.cpp)
		w.player.walkSpeed = walk;
		w.player.runSpeed = run;
		// Levitating: fMinFlySpeed + 0.01 x (Speed + Levitate) x (fMaxFlySpeed - fMinFlySpeed) (OpenMW's getMaxSpeed)
		w.player.flySpeed = w.game.gmstf("fminflyspeed", 5.0f) + 0.01f * (speedAttr + w.player.levitate)
			* (w.game.gmstf("fmaxflyspeed", 60.0f) - w.game.gmstf("fminflyspeed", 5.0f));
		w.player.swimFactor = (0.01f * athletics * w.game.gmstf("fswimrunathleticsmult", 0.1f)
			+ w.game.gmstf("fswimrunbase", 0.5f));
		w.player.sneakFactor = walk * w.game.gmstf("fsneakspeedmultiplier", 0.75f) / fmaxf(1.0f, run);
		bool flying = w.player.flying || w.player.levitate > 0.0f;
		bool running = in.fast && (!in.sneak || w.player.swimming) && !flying
			&& !menu && w.controlsEnabled && w.player.knockTimer <= 0.0f && w.player.loadSpeed > 0.0f
			&& sqrtf(in.moveX * in.moveX + in.moveY * in.moveY) > 0.0f;
		playerRunning = running;
		// in the air the pad steers fJumpMoveBase + fJumpMoveMult x Acrobatics / 100 of the run speed, at most all of it
		w.player.airControl = fminf(1.0f, w.game.gmstf("fjumpmovebase", 0.5f) + w.game.gmstf("fjumpmovemult", 0.5f) * st.skills[20] / 100.0f);
		w.player.jumpSpeed = jumpSpeedFor(st.skills[20], w.effectTotal(9), load, running, fatigueTermOf(st.fatigue, st.fatigueMax));
	}
	if (w.current >= 0 && !w.cells[w.current].interior)
		memcpy(w.lastOutside, w.player.feet, sizeof(w.lastOutside));
	// Invisibility ends when the player attacks or casts
	if ((in.attack || in.cast) && !menu)
		for (size_t i = 0; i < w.effects.size();)
			if (w.effects[i].effect == 39)
				w.effects.erase(w.effects.begin() + i);
			else
				i++;
	if (menu || !w.controlsEnabled)
	{
		in.moveX = in.moveY = 0.0f;
		in.jump = false;
		if (menu)
			in.lookX = in.lookY = 0.0f;
	}
	if (!w.jumpingEnabled)
		in.jump = false;
	if (overEncumbered)
		in.jump = false;
	if (w.controlsOff & 1u)
		in.lookX = in.lookY = 0.0f;        // DisablePlayerLooking
	{
		bool jumped = in.jump && w.player.onGround && !w.player.flying;
		Player beforeMove = w.player;
		Scene scene = w.scene();
		profAdd(PROF_OTHER, t);
		playerUpdate(w.player, scene, in, dt);
		if (beforeMove.onGround && !w.player.onGround && !jumped
			&& !beforeMove.flying && beforeMove.levitate <= 0.0f && !beforeMove.swimming
			&& w.loadNearbySupport(w.player.feet[0], w.player.feet[1]))
		{
			// A neighboring mesh can own the floor before the grid boundary. Retry
			// the same input step with that collision loaded; real drops still fall.
			w.player = beforeMove;
			scene = w.scene();
			playerUpdate(w.player, scene, in, dt);
		}
		if (w.current >= 0 && !w.cells[w.current].interior)
		{
			int under = w.gridCell((int)floorf(w.player.feet[0] / 8192.0f),
				(int)floorf(w.player.feet[1] / 8192.0f));
			// At the one-cell memory limit the neighbour is intentionally absent.
			// Load it as the new current cell before accepting a crossing; simply
			// waiting at the border would leave the streamer selecting the old cell.
			if (under >= 0 && !w.cells[under].live)
			{
				w.streamExterior(true);
				if (w.cells[under].live)
				{
					// The step used the old collision scene. Keep its horizontal
					// motion, then settle on the new floor next frame.
					w.player.feet[2] = beforeMove.feet[2];
					w.player.onGround = beforeMove.onGround;
				}
			}
			if (under < 0 || !w.cells[under].live)
				w.player = beforeMove;
		}
		profAdd(PROF_PLAYER, t);
		if (jumped)
			useSkill(20, 0);          // Acrobatics
		// Under water: fHoldBreathTime to come up, then fSuffocationDamage a second (Water Breathing: never)
		{
			Cell& here = w.here();
			bool under = w.player.swimming && here.hasWater() && playerEyeZ(w.player) < here.waterZ;
			if (!under || w.effectTotal(0) > 0.0f)
			{
				breath = -1.0f;
				drownSoundIn = 0.0f;
			}
			else
			{
				if (breath < 0.0f)
					breath = w.game.gmstf("fholdbreathtime", 20.0f);
				breath -= dt;
				if (breath <= 0.0f)
				{
					breath = 0.0f;
					w.stats.health -= w.game.gmstf("fsuffocationdamage", 3.0f) * dt;
					drownSoundIn -= dt;
					if (drownSoundIn <= 0.0f)
					{
						playSound(-1, "drown");
						auto sound = w.game.sounds.find("drown");
						drownSoundIn = sound == w.game.sounds.end() ? 1.0f
							: fmaxf(0.75f, audioDuration(sound->second.file));
					}
				}
			}
		}
		// A hard landing hurts (OpenMW's reading of Morrowind): past fFallDamageDistanceMin, less with
		// Acrobatics and Jump, and teaches Acrobatics
		if (w.player.landedFall > 0.0f)
		{
			float h = w.player.landedFall;
			w.player.landedFall = 0.0f;
			if (h > 4.0f && !w.player.swimming)
				playSound(-1, "DefaultLand");      // OpenMW: every landing makes this one, a jump's too
			float x = w.player.swimming ? 0.0f : fallDamage(h, w.stats.skills[20], w.effectTotal(9));   // (formulas.cpp)
			if (x > 0.0f)
			{
				float ft = fatigueTermOf(w.stats.fatigue, w.stats.fatigueMax);
				logf("fall: %.0f units, %.1f damage", h, x * (1.0f - 0.25f * ft));
				damagePlayer(x * (1.0f - 0.25f * ft), false);
				// a fall past Acrobatics x fatigue knocks the player down; a softer one trains Acrobatics
				if (x > w.stats.skills[20] * ft)
					w.player.knockTimer = fmaxf(w.player.knockTimer, 2.0f);
				else
					useSkill(20, 1);
			}
		}
		float movement = fminf(1.0f, sqrtf(in.moveX * in.moveX + in.moveY * in.moveY));
		bool moving = movement > 0.0f && !menu && w.controlsEnabled && w.player.knockTimer <= 0.0f
			&& w.player.loadSpeed > 0.0f;
		bool flying = w.player.flying || w.player.levitate > 0.0f;
		// Athletics advances for running or either swimming speed, never for
		// walking, sneaking, levitation or an attempt to move while immobilized.
		if (moving && !flying && (w.player.swimming || playerRunning))
			useSkill(8, w.player.swimming ? 1 : 0, dt);
		// The run button selects walking/running fatigue rates. Analog tilt
		// scales their per-second cost; walking on land has no movement cost.
		{
			const char* kind = nullptr;
			if (moving && !flying)
			{
				if (w.player.sneaking) kind = "sneak";
				else if (w.player.swimming) kind = playerRunning ? "swimrun" : "swimwalk";
				else if (playerRunning) kind = "run";
			}
			if (kind)
			{
				static const float defBase[4] = { 5.0f, 2.5f, 2.0f, 1.5f }, defMult[4] = { 2.0f, 4.0f, 1.5f, 2.0f };
				int k = !strcmp(kind, "run") ? 0 : !strcmp(kind, "swimrun") ? 1 : !strcmp(kind, "sneak") ? 2 : 3;
				float cost = w.game.gmstf((std::string("ffatigue") + kind + "base").c_str(), defBase[k])
					+ playerLoad * w.game.gmstf((std::string("ffatigue") + kind + "mult").c_str(), defMult[k]);
				w.stats.fatigue = fmaxf(0.0f, w.stats.fatigue - cost * dt * movement);
			}
			if (w.player.jumpedNow)
				w.stats.fatigue = fmaxf(0.0f, w.stats.fatigue - (w.game.gmstf("ffatiguejumpbase", 5.0f)
					+ playerLoad * w.game.gmstf("ffatiguejumpmult", 0.0f)));
			w.player.jumpedNow = false;
		}
	}

	// The converted land ends at the walkable bounds
	Cell& here = w.here();
	if (here.bounded() && !w.player.flying)
	{
		const float margin = 64.0f;
		float* f = w.player.feet;
		float cx = fmaxf(here.bounds[0] + margin, fminf(f[0], here.bounds[2] - margin));
		float cy = fmaxf(here.bounds[1] + margin, fminf(f[1], here.bounds[3] - margin));
		if (cx != f[0] || cy != f[1])
		{
			f[0] = cx;
			f[1] = cy;
			if (w.time > boundsNoteUntil)
			{
				notify("The land beyond here is not converted yet.");
				boundsNoteUntil = w.time + 8.0f;
			}
		}
	}
	// Outdoors: follow the player into other grid cells, loading one missing neighbour per frame
	profAdd(PROF_OTHER, t);
	w.streamExterior(false);
	MARK("after streamExterior");
	w.retryMissingTextures(dt);
	MARK("after retryMissingTextures");
	profAdd(PROF_STREAM, t);

	float eye[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
	float cp = cosf(w.player.pitch);
	float dir[3] = { sinf(w.player.yaw) * cp, cosf(w.player.yaw) * cp, sinf(w.player.pitch) };
	memcpy(listener, eye, sizeof(eye));
	listener[3] = w.player.yaw;

	// Telekinesis reaches farther (magnitude in feet, 22 units each)
	target = menu ? -1 : worldPick(w, eye, dir, kReach + w.effectTotal(59) * 22.0f, autotest);
	if (!menu) lastWorldTarget = target;
	if (!menu && (uiIn().down & KEY_A))
	{
		uiConsume(KEY_A);
		if (target >= 0 && w.controlsEnabled)
			playerActivate(target);
	}

	profAdd(PROF_OTHER, t);
	MARK("combat");
	combatUpdate(in, dt, menu);
	profAdd(PROF_AI, t);
	viewModelUpdate(in, dt);
	MARK("gravity");
	actorGravity(dt);
	physicsStep(dt, menu);
	MARK("effects");
	updateEffects(dt);
	castUpdate(dt);
	// (a cast, like a blow, plays out before the next: OpenMW has one spellcast animation at a time)
	if ((in.cast || (!quickCasting && magicReadied && in.attackPressed)) && !menu && w.controlsEnabled && !playerDead
		&& w.player.knockTimer <= 0.0f && w.magicEnabled && vm.action != VM_CAST && vm.action != VM_FOLLOW
		&& !castBusy())
	{
		if (!quickCasting && in.cast)
		{
			if (magicReadied)
			{
				magicReadied = false;
				vm.group = "Spell";
				vm.play(VM_UNEQUIP, "SpellUneq");
			}
			else
				readyMagicHands();
		}
		else
			castSpell();
	}
	if (in.quick >= 0 && !menu && w.controlsEnabled && !playerDead)
		useQuickKey(in.quick);
	if (in.spellCycle && !menu && w.controlsEnabled && !playerDead)
		cycleSpell(in.spellCycle);
	profAdd(PROF_OTHER, t);
	MARK("scripts");
	if (scriptsEnabled)
		scriptsRun(w, *this, dt);
	profAdd(PROF_SCRIPTS, t);
	if (!menuOpen())
	{
		MARK("monitors");
		monitorActors(dt);
		MARK("greetings");
		greetings(dt);
	}

	// Mouths follow the loudness of what each actor is saying (a flap if there's no audio)
	for (LoadedCell* l : w.loaded)
	for (auto& a : l->actors.actors)
	{
		if (a.ref < 0)
			continue;                        // detached (World::detachActor): not drawn, nobody's mouth
		Ref& r = w.refs[a.ref];
		float level = 0.0f;
		if (r.voiceChannel >= 0 && !audioPlaying(r.voiceChannel))
			r.voiceChannel = -1;             // (a finished line's channel goes to other sounds: stopping it later would cut them)
		if (r.voiceChannel >= 0)
			level = audioLoudness(r.voiceChannel);
		else if (!sayDone(a.ref))
			level = 0.2f + 0.15f * sinf(w.time * 14.0f);
		a.talkLevel += (level - a.talkLevel) * fminf(1.0f, dt * 20.0f);
	}

	// Footsteps while walking; OpenMW's Npc::getSoundIdFromSndGen picks the sound: none flying, "Swim" while
	// swimming, "FootWater" with the feet under the surface, else the ground's
	float moving = fabsf(in.moveX) + fabsf(in.moveY);
	bool wading = false;
	if (w.current >= 0)
	{
		Cell& stepCell = w.here();
		wading = stepCell.hasWater() && w.player.feet[2] < stepCell.waterZ;
	}
	if (!menu && !w.player.flying && (w.player.swimming || w.player.onGround) && moving > 0.2f)
	{
		stepTimer -= dt;
		if (stepTimer <= 0.0f)
		{
			const char* side = stepLeft ? "Left" : "Right";
			playSound(-1, std::string(w.player.swimming ? "Swim " : wading ? "FootWater" : "FootBare") + side);
			stepLeft = !stepLeft;
			stepTimer = w.player.swimming ? 0.65f : 0.42f;
		}
	}
	else
		stepTimer = 0.1f;

	updateAmbience();
	updateLoopSounds();
	updateWeatherEffects(dt);
	updateMusic(dt);
	updateSky();
	// The region's ambient sounds outdoors in fair weather (Morrowind.ini: 1 to 5 s between; each by its chance)
	if (w.current >= 0 && !w.cells[w.current].interior && w.weatherNow <= 3 && (ambientTimer -= dt) <= 0.0f)
	{
		ambientTimer = 1.0f + (rand() % 400) / 100.0f;
		auto rg = w.game.regions.find(w.cells[w.current].region);
		if (rg != w.game.regions.end() && !rg->second.ambient.empty())
		{
			int total = 0;
			for (auto& a : rg->second.ambient)
				total += a.second;
			int roll = rand() % 100;
			if (roll < total)
				for (auto& a : rg->second.ambient)
				{
					if (roll < a.second)
					{
						playSound(-1, a.first);
						break;
					}
					roll -= a.second;
				}
		}
	}
	{
		// A carried light lights the way (the equipped one, held at the hand)
		float radius = 0.0f, rgb[3] = { 0, 0, 0 };
		for (auto& it : w.inventory)
			if (it.equipped)
				if (const Object* o = w.game.object(it.id))
					if (o->type == "LIGH" && o->lightRadius > 0)
					{
						radius = (float)o->lightRadius;
						for (int k = 0; k < 3; k++)
							rgb[k] = o->lightColor[k] / 255.0f * 0.8f;
						break;
					}
		float at[3] = { w.player.feet[0] + sinf(w.player.yaw) * 20.0f, w.player.feet[1] + cosf(w.player.yaw) * 20.0f,
			w.player.feet[2] + 100.0f };
		rendererSetCarriedLight(at, radius, rgb);
	}
	updateMagicVfx(dt);
	if (consoleGodMode && !playerDead)
	{
		w.stats.health = w.stats.healthMax;
		w.stats.magicka = w.stats.magickaMax;
		w.stats.fatigue = w.stats.fatigueMax;
	}
	if (!playerDead && w.stats.health <= 0.0f)
		playerDies();
	if (playerDead && screen != SCR_DEATH && (deathTimer += dt) >= 2.0f)
		openScreen(SCR_DEATH);
	// fades back to clear after travel; scripts can hold it (FadeOut) or bring it back slowly (FadeIn)
	if (fade > fadeTarget)
		fade = fmaxf(fadeTarget, fade - dt * fadeRate);
	else if (fade < fadeTarget)
		fade = fminf(fadeTarget, fade + dt * fadeRate);
	if (fade == fadeTarget && fadeTarget == 0.0f)
		fadeRate = 2.5f;
	for (size_t i = 0; i < notes.size();)
		if (osGetTime() >= notes[i].untilMs)
			notes.erase(notes.begin() + i);
		else
			i++;
	audioUpdate();
}

// ---- Activation

void Session::playerActivate(int ref)
{
	Ref& r = w.refs[ref];
	// Scripts that test OnActivate take over; they call Activate for the default action. One that stopped asking
	// (a door script that finished, like the Census office's exit) lets the activation through (OpenMW)
	if (r.script >= 0 && w.scripts[r.script].script->usesOnActivate && w.scripts[r.script].suppress)
	{
		w.scripts[r.script].activated = true;
		w.scripts[r.script].buffered = true;
		return;
	}
	activate(ref);
}

void Session::setWerewolf(bool on)
{
	if (werewolf == on) return;
	if (!on)
	{
		int bonus = (int)w.globals["_mw3ds_werewolf_acrobatics_bonus"];
		w.stats.skillBonus[20] -= bonus;
		w.globals["_mw3ds_werewolf_acrobatics_bonus"] = 0.0f;
		w.recomputeStats();
	}
	werewolf = on;
	w.globals["_mw3ds_werewolf"] = on ? 1.0f : 0.0f;
	notify(on ? "Werewolf form." : "Human form.");
}

int Session::werewolfKills() const
{
	auto it = w.globals.find("_mw3ds_werewolf_kills");
	return it == w.globals.end() ? 0 : (int)it->second;
}

void Session::setWerewolfAcrobatics()
{
	if (!werewolf) return;
	int old = (int)w.globals["_mw3ds_werewolf_acrobatics_bonus"];
	w.stats.skillBonus[20] -= old;
	w.recomputeStats();
	int target = (int)w.game.gmstf("fwerewolfacrobatics", 80.0f);
	int bonus = std::max(0, target - w.stats.skills[20]);
	w.stats.skillBonus[20] += bonus;
	w.globals["_mw3ds_werewolf_acrobatics_bonus"] = (float)bonus;
	w.recomputeStats();
}

// A werewolf can't use things (OpenMW's sWerewolfRefusal)
bool Session::werewolfRefused()
{
	if (!werewolf)
		return false;
	notify(w.game.gmst("swerewolfrefusal", "You cannot use items while in werewolf form."));
	return true;
}

// Reading a book from the pack in a fight is refused (a book on the ground may still be read)
bool Session::readRefused()
{
	if (!enemiesNear())
		return false;
	notify(w.game.gmst("sinventorymessage4", "You cannot read during battle."));
	return true;
}

// ShowRestMenu on a bed (OpenMW's sleepInBed): a werewolf and enemies nearby are refused; an owned bed is a trespass, and
// when someone saw it and reports it the sleep is refused too
bool Session::bedRefused(int bed)
{
	if (werewolf)
	{
		notify(w.game.gmst("swerewolfrefusal", "You cannot use items while in werewolf form."));
		return true;
	}
	if (enemiesNear())
	{
		notify(w.game.gmst("snotifymessage2", "You can't rest here enemies are nearby."));
		return true;
	}
	if (!w.ownedByOther(bed))
		return false;
	int witness = crimeWitness();
	if (witness < 0)
		return false;
	crimeSeen(CRIME_TRESPASS, 0, -1);
	reportCrime(witness, crimeBounty(CRIME_TRESPASS, 0));
	notify(w.game.gmst("snotifymessage64", "You can't sleep in someone else's bed!"));
	return true;
}

void Session::activate(int ref)
{
	Ref& r = w.refs[ref];
	if (!r.visible())
		return;
	// A werewolf is refused by everything but doors (OpenMW's getWerewolfRefusalAction)
	if (r.type != "DOOR" && werewolfRefused())
		return;
	// (a light that can't be carried is part of the scenery: nothing happens)
	if (r.type == "LIGH" && r.obj && !(r.obj->flags & 2))
		return;
	if ((r.type == "NPC_" || r.type == "CREA") && r.dead)
	{
		// Search the body
		containerRef = ref;
		openScreen(SCR_CONTAINER);
		return;
	}
	// Bloodmoon's Good Beast carries an embedded arrow. The vanilla rite opens its inventory
	// while it is alive so the player can remove the arrow after driving off the Rieklings.
	if (r.type == "CREA" && r.idLower == "bm_bear_be_unique" && w.getJournal("BM_Beasts") == 30
		&& r.ai != AI_COMBAT)
	{
		containerRef = ref;
		pickpocketing = false;
		openScreen(SCR_CONTAINER);
		return;
	}
	// Creatures that trade or have words of their own are talked to like people (Creeper, the mudcrab
	// merchant, Vivec, Yagrum Bagarn); other living creatures do nothing
	// (one that is only running away still is: OpenMW bug 7631, Creeper and the mudcrab merchant hit and fleeing)
	bool talkingCreature = r.type == "CREA" && r.actor >= 0 && (r.ai != AI_COMBAT || r.fleeing)
		&& ((w.game.actors[r.actor].services & 0x3FFFF) || w.game.speakers.count(r.idLower));
	if (r.type == "CREA" && !r.dead)
		logf("activate: creature %s: services %x, speaker %d, ai %d -> %s", r.idLower.c_str(),
			r.actor >= 0 ? w.game.actors[r.actor].services : 0, (int)w.game.speakers.count(r.idLower), r.ai,
			talkingCreature ? "talk" : "nothing");
	if (r.type == "NPC_" && r.ai == AI_COMBAT)
	{
		notify(w.game.gmst("sactorincombat", "This character is in combat."));
		return;
	}
	if (r.type == "CREA" && !talkingCreature)
		return;
	// Knocked down (not fighting): their pockets are open to anyone, no roll against them. Sneaking up on someone: their
	// pockets, with the pickpocket rolls (OpenMW checks both before talking)
	if (r.type == "NPC_" && r.knockTimer > 0.0f && w.actorEffect(ref, 45) <= 0.0f)
	{
		containerRef = ref;
		pickpocketing = false;
		openScreen(SCR_CONTAINER);
		return;
	}
	if (r.type == "NPC_" && w.player.sneaking && !r.ally)
	{
		containerRef = ref;
		pickpocketing = true;
		openScreen(SCR_CONTAINER);
		return;
	}
	if (r.type == "NPC_" || talkingCreature)
	{
		// Face the speaker's head while talking
		float dx = r.pos[0] - w.player.feet[0], dy = r.pos[1] - w.player.feet[1];
		float dz = r.pos[2] + 115.0f - (w.player.feet[2] + PLAYER_EYE_HEIGHT);
		w.player.yaw = atan2f(dx, dy);
		w.player.pitch = atan2f(dz, fmaxf(1.0f, sqrtf(dx * dx + dy * dy)));
		// With no greeting that fits there is no conversation (OpenMW)
		if (dialogueStart(dlg, w, *this, ref))
		{
			wordsRevision = -1;
			openScreen(SCR_DIALOGUE);
		}
		return;
	}
	if (r.type == "DOOR")
	{
		useDoor(ref);
		return;
	}
	if (r.type == "CONT")
	{
		if (lockGate(ref, "LockedChest") != 2)
			return;
		containerRef = ref;
		openScreen(SCR_CONTAINER);
		// plants and other organic containers open without a chest's creak
		if (!r.obj || !r.obj->organic)
			playSound(ref, "chest open");
		return;
	}
	if (r.type == "BOOK")
	{
		openScreen(SCR_BOOK);
		bookRef = ref;
		playSound(-1, r.obj && r.obj->scroll ? "scroll" : "Book Open");
		return;
	}
	if (r.type == "ACTI" || r.type == "STAT")
		return;
	pickUp(ref);
}

void Session::pickUp(int ref)
{
	Ref& r = w.refs[ref];
	const std::string& t = r.type;
	const char* sound = "Item Misc Up";
	if (t == "BOOK") sound = "Item Book Up";
	else if (t == "ALCH") sound = "Item Potion Up";
	else if (t == "INGR") sound = "Item Ingredient Up";
	else if (t == "WEAP") sound = "Item Weapon Shortblade Up";
	else if (t == "CLOT") sound = "Item Clothes Up";
	else if (t == "ARMO") sound = "Item Armor Medium Up";
	else if (t == "LOCK") sound = "Item Lockpick Up";
	else if (t == "PROB") sound = "Item Probe Up";
	else if (t == "REPA") sound = "Item Repair Up";
	else if (t == "APPA") sound = "Item Apparatus Up";
	else if (r.idLower.rfind("gold_", 0) == 0) sound = "Item Gold Up";
	playSound(-1, sound);
	if (w.ownedByOther(ref))
		takeOwned(ref, r.id, r.count > 0 ? r.count : 1);
	w.pickUp(ref);
}

// The lock and the trap of a door or container, as OpenMW's Door::activate / Container::activate: the key (carried by the
// player) unlocks it, says so, and disarms a trap; with no key a locked one only gives its sound; an unlocked trapped one
// fires its trap instead of opening
int Session::lockGate(int ref, const char* lockedSound)
{
	Ref& r = w.refs[ref];
	bool locked = r.lockLevel > 0, trapped = !r.trap.empty() && !r.disarmed;
	bool key = !r.key.empty() && w.itemCount(lower(r.key)) > 0;
	if (locked && key)
	{
		const Object* k = w.game.object(r.key);
		notify((k ? k->name : r.key) + " " + w.game.gmst("skeyused", "was used to open the lock."));
		r.lockLevel = -r.lockLevel;       // (the level is kept for Lock)
		logf("lock: %s opened with %s", r.id.c_str(), r.key.c_str());
		if (trapped)
		{
			r.disarmed = true;            // the key disarms it too
			trapped = false;
			playSound(ref, "Disarm Trap");
		}
	}
	else if (locked)
	{
		playSound(ref, lockedSound);
		return 0;
	}
	if (trapped)
	{
		springTrap(ref);
		return 1;
	}
	return 2;
}

void Session::useDoor(int ref)
{
	Ref& r = w.refs[ref];
	if (lockGate(ref, "LockedDoor") != 2)
		return;
	if (r.hasDest)
	{
		int dest = r.destUnconverted ? -1 : r.destHasGrid ? w.gridCell(r.destGrid[0], r.destGrid[1]) : w.cellIndex(r.destCell);
		if (dest < 0 && !r.destEnd)
		{
			notify(r.destCell + " is not converted yet.");
			return;
		}
		if (r.obj && !r.obj->openSound.empty())
			playSound(-1, r.obj->openSound);
		if (r.destEnd)
		{
			ended = true;
			openScreen(SCR_END);
			return;
		}
		if (dest == w.current)
		{
			// Followers within 800 come along to elsewhere in the same cell too (OpenMW's ActionTeleport, every
			// teleport door: Rabinna up the trapdoor of Fatleg's Drop Off), by the rule of a door to another cell
			std::vector<int> followers;
			for (int i : w.loadedActors)
				if (w.followsPlayer(i) && w.refs[i].aiPackage != AIPKG_ESCORT)
				{
					Ref& f = w.refs[i];
					float* stay = f.script >= 0 ? w.scripts[f.script].local("stayoutside") : nullptr;
					float dx = f.pos[0] - w.player.feet[0], dy = f.pos[1] - w.player.feet[1], dz = f.pos[2] - w.player.feet[2];
					if (!followerTaken(dx * dx + dy * dy + dz * dz, stay && *stay == 1.0f, !w.cells[w.placeOf(i)].interior,
						!w.cells[dest].interior))
						continue;
					if (f.ai == AI_COMBAT)
					{
						f.ai = AI_IDLE;
						continue;
					}
					followers.push_back(i);
				}
			memcpy(w.player.feet, r.destPos, sizeof(r.destPos));
			w.player.yaw = r.destRot[2];
			w.player.pitch = 0.0f;
			w.player.vz = 0.0f;
			w.player.fallTop = w.player.feet[2];   // a door isn't a fall
			w.player.landedFall = 0.0f;
			w.player.inertia[0] = w.player.inertia[1] = 0.0f;
			for (size_t k = 0; k < followers.size(); k++)
			{
				// just ahead of the player, side by side, as a door to another cell sets them down
				float back = -72.0f, side = ((int)k - (int)followers.size() / 2) * 64.0f + (k % 2 ? 40.0f : -40.0f);
				float fx = sinf(w.player.yaw), fy = cosf(w.player.yaw);
				float pos[3] = { w.player.feet[0] - fx * back + fy * side, w.player.feet[1] - fy * back - fx * side,
					w.player.feet[2] };
				w.relocate(followers[k], w.placeOf(followers[k]), pos, w.player.yaw);
			}
			fade = 1.0f;
		}
		else
		{
			travelCell = dest;
			memcpy(travelPos, r.destPos, sizeof(travelPos));
			travelYaw = r.destRot[2];
		}
		return;
	}
	bool opening = r.doorTarget == 0.0f;
	r.doorTarget = opening ? 1.5708f : 0.0f;
	if (r.obj)
		playSound(ref, opening ? r.obj->openSound : r.obj->closeSound);
}

std::string Session::targetLabel(int ref)
{
	Ref& r = w.refs[ref];
	std::string name = r.obj ? r.obj->name : r.id;
	if (r.actor >= 0)
		name = w.game.actors[r.actor].name + (r.dead ? " (dead)" : "");
	if (r.type == "DOOR" && r.hasDest && lower(r.destCell) != lower(w.cellName()))
		name += " - " + r.destCell;
	if (r.lockLevel > 0)
		name += " - Locked";
	if (r.count > 1)
		name += " (" + std::to_string(r.count) + ")";
	return name;
}

// ---- Sound

void Session::mix3d(const float* pos, float& volume, float& pan, float minDist, float maxDist)
{
	float dx = pos[0] - listener[0], dy = pos[1] - listener[1], dz = pos[2] - listener[2];
	float dist = sqrtf(dx * dx + dy * dy + dz * dz);
	float att = dist <= minDist ? 1.0f : fmaxf(0.0f, 1.0f - (dist - minDist) / fmaxf(1.0f, maxDist - minDist));
	volume *= att;
	float rel = atan2f(dx, dy) - listener[3];
	pan = dist > 1.0f ? sinf(rel) * 0.8f : 0.0f;
}

void Session::playSound(int ref, const std::string& soundId, float volume, float pitch, bool script)
{
	auto it = w.game.sounds.find(lower(soundId));
	if (it == w.game.sounds.end())
		return;
	volume *= it->second.volume;
	float pan = 0.0f;
	if (ref >= 0)
	{
		float pos[3] = { w.refs[ref].pos[0], w.refs[ref].pos[1], w.refs[ref].pos[2] + 50.0f };
		mix3d(pos, volume, pan, it->second.minRange * 20.0f, fmaxf(it->second.maxRange * 20.0f, 600.0f));
	}
	if (volume > 0.01f)
	{
		int ch = audioPlay(it->second.file, volume, pan, false, pitch);
		// A script's sound on a reference is "playing" till it ends
		if (script && ref >= 0 && ch >= 0 && scriptSounds.size() < 16)
			scriptSounds.push_back({ ref, lower(soundId), w.time + audioDuration(it->second.file) / fmaxf(pitch, 0.1f) });
	}
}

void Session::loopSound(int ref, const std::string& soundId, bool start, float volume, float pitch)
{
	std::string id = lower(soundId);
	for (size_t k = 0; k < loopSounds.size(); k++)
		if (loopSounds[k].ref == ref && loopSounds[k].id == id)
		{
			if (start)
				return;                            // already looping
			audioStop(loopSounds[k].channel);
			loopSounds.erase(loopSounds.begin() + k);
			return;
		}
	if (!start || ref < 0)
		return;
	auto it = w.game.sounds.find(id);
	if (it == w.game.sounds.end())
		return;
	// (no channel yet: updateLoopSounds gives it one while it can be heard)
	loopSounds.push_back({ ref, id, -1, volume, pitch });
	updateLoopSounds();
}

bool Session::soundPlaying(int ref, const std::string& soundId)
{
	std::string id = lower(soundId);
	for (auto& l : loopSounds)
		if (l.ref == ref && l.id == id)
			return true;
	for (size_t k = 0; k < scriptSounds.size();)
		if (w.time >= scriptSounds[k].until)
			scriptSounds.erase(scriptSounds.begin() + k);
		else if (scriptSounds[k].ref == ref && scriptSounds[k].id == id)
			return true;
		else
			k++;
	return false;
}

// A loop holds a sound channel only while it can be heard, and only the loudest few do: a town's fires or a
// Dwemer ruin's steam and machinery are dozens of loops, which at a channel each (silent or not) used up all
// of them and left every other sound without one
void Session::forgetRefSounds(int first, int count)
{
	for (size_t k = 0; k < loopSounds.size();)
	{
		const int ref = loopSounds[k].ref;
		if (ref >= first && ref - first < count)
		{
			audioStop(loopSounds[k].channel);
			loopSounds.erase(loopSounds.begin() + k);
		}
		else ++k;
	}
	scriptSounds.erase(std::remove_if(scriptSounds.begin(), scriptSounds.end(), [&](const ScriptSound& sound) {
		return sound.ref >= first && sound.ref - first < count;
	}), scriptSounds.end());
}

void Session::updateLoopSounds()
{
	static const size_t kMaxLoops = 12;
	for (size_t k = 0; k < loopSounds.size();)
	{
		LoopSound& l = loopSounds[k];
		if (!w.active(l.ref) || !w.refs[l.ref].visible())
		{
			audioStop(l.channel);
			loopSounds.erase(loopSounds.begin() + k);
			continue;
		}
		k++;
	}
	static std::vector<float> vols, pans;
	static std::vector<size_t> order;
	static std::vector<bool> wanted;
	vols.assign(loopSounds.size(), 0.0f);
	pans.assign(loopSounds.size(), 0.0f);
	order.clear();
	for (size_t k = 0; k < loopSounds.size(); k++)
	{
		LoopSound& l = loopSounds[k];
		auto it = w.game.sounds.find(l.id);
		float volume = (it != w.game.sounds.end() ? it->second.volume : 1.0f) * l.volume;
		float pos[3] = { w.refs[l.ref].pos[0], w.refs[l.ref].pos[1], w.refs[l.ref].pos[2] + 50.0f };
		if (it != w.game.sounds.end())
			mix3d(pos, volume, pans[k], it->second.minRange * 20.0f, fmaxf(it->second.maxRange * 20.0f, 600.0f));
		vols[k] = volume;
		if (volume > 0.01f) order.push_back(k);
	}
	// A volume cutoff admits every tie at the cutoff, potentially all 23
	// channels. Rank actual entries instead, keeping equal volumes stable.
	std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return vols[a] > vols[b]; });
	wanted.assign(loopSounds.size(), false);
	for (size_t k = 0; k < std::min(kMaxLoops, order.size()); ++k) wanted[order[k]] = true;
	// Release the previous selection before allocating any replacements:
	// one-shots may legitimately occupy every channel left by the old loops.
	for (size_t k = 0; k < loopSounds.size(); k++)
	{
		LoopSound& l = loopSounds[k];
		if (l.channel >= 0 && !audioPlaying(l.channel))
			l.channel = -1;
		if (!wanted[k])
		{
			audioStop(l.channel);
			l.channel = -1;
		}
	}
	for (size_t k = 0; k < loopSounds.size(); k++)
	{
		if (!wanted[k]) continue;
		LoopSound& l = loopSounds[k];
		if (l.channel < 0)
		{
			auto it = w.game.sounds.find(l.id);
			if (it != w.game.sounds.end())
				l.channel = audioPlay(it->second.file, vols[k], pans[k], true, l.pitch);
		}
		else
			audioSetMix(l.channel, vols[k], pans[k]);
	}
}

// The weather's ambient loop outdoors (the one it's changing to past halfway), thunder in storms
C3D_Tex* Session::skyTex(const std::string& name)
{
	if (name.empty())
		return nullptr;
	auto it = skyTextures.find(name);
	if (it != skyTextures.end())
		return it->second;
	return skyTextures[name] = w.textures.acquire(w.dataDir, name);
}

// Where the sun and the moons are (OpenMW's reading of Morrowind's sky): the sun rises in the east at
// Sunrise Time and sets in the west at Sunset Time; each moon rises Daily Increment hours later every
// day (from 16 Last Seed), turns 15 x Speed degrees an hour across the sky tilted by Axis Offset, and
// goes through its 8 phases 3 days each, full on the first day; they fade in and out by the hour.
// Clouds, rain and storms hide them.
void Session::updateSky()
{
	g_skyBillboards.clear();
	g_starAlpha = 0.0f;
	if (w.current < 0 || w.cells[w.current].interior)
		return;
	const SkyBodiesDef& sky = w.game.skyBodies;
	GameDate d = w.date();
	float h = d.hour;
	float clear = w.weatherNow <= 1 ? 1.0f : w.weatherNow <= 3 ? 0.35f : 0.1f;   // clear / cloudy, foggy / overcast, worse
	auto toDir = [](float angleDeg, float tiltDeg, float out[3]) {
		float a = angleDeg * 0.0174533f, t = tiltDeg * 0.0174533f;
		out[0] = cosf(a);
		out[1] = -sinf(a) * sinf(t);
		out[2] = sinf(a) * cosf(t);
	};
	// the sun
	float st = (h - sky.sunrise) / fmaxf(1.0f, sky.sunset - sky.sunrise);
	if (st > -0.05f && st < 1.05f)
	{
		SkyBillboard sun = {};
		toDir(st * 180.0f, 30.0f, sun.dir);
		sun.size = 150.0f;
		sun.tex = skyTex(sky.sun);
		float edge = fminf(1.0f, fminf(st + 0.05f, 1.05f - st) * 8.0f);
		u8 a = (u8)(255 * clear * fmaxf(0.0f, edge));
		sun.rgba = 0x00FFFFFF | ((u32)a << 24);
		g_skyBillboards.push_back(sun);
		SkyBillboard glare = sun;
		glare.size = 420.0f;
		glare.tex = skyTex(sky.glare);
		glare.additive = true;
		glare.rgba = ((u32)(a * 0.45f) << 24) | 0x2F5FDE;     // Sun Glare Fader Color 222, 95, 39 (as ABGR)
		g_skyBillboards.push_back(glare);
	}
	// the moons
	for (int m = 0; m < 2; m++)
	{
		const MoonDef& md = sky.moons[m];
		auto riseHour = [&](int days) { return md.dailyIncrement + fmodf((days - 1 + 16) * md.dailyIncrement, 24.0f); };
		auto rotation = [&](float hours) { return 15.0f * md.speed * hours; };
		int day = d.daysPassed;
		float riseToday = riseHour(day), angle = 0.0f;
		if (h < riseToday)
		{
			float riseYesterday = riseHour(day - 1);
			if (riseYesterday < 24.0f)
				angle = rotation(h + 24.0f - riseYesterday);
		}
		else
			angle = rotation(h - riseToday);
		if (angle <= 0.0f || angle >= 180.0f)
			continue;
		int phase = w.moonPhase(m);
		float alpha = 0.0f;
		if (h >= md.fadeInFinish || h <= md.fadeOutStart)
			alpha = 1.0f;
		else if (h > md.fadeInStart && h < md.fadeInFinish)
			alpha = (h - md.fadeInStart) / fmaxf(0.01f, md.fadeInFinish - md.fadeInStart);
		else if (h > md.fadeOutStart && h < md.fadeOutFinish)
			alpha = 1.0f - (h - md.fadeOutStart) / fmaxf(0.01f, md.fadeOutFinish - md.fadeOutStart);
		alpha *= clear * fminf(1.0f, fminf(angle, 180.0f - angle) / 8.0f);
		if (alpha <= 0.01f)
			continue;
		SkyBillboard mb = {};
		toDir(angle, md.axisOffset, mb.dir);
		mb.size = md.size * 2.2f;
		mb.tex = skyTex(m == 0 ? sky.masser[phase] : sky.secunda[phase]);
		bool redMasser = m == 0 && w.globals.find("_mw3ds_moon_red") != w.globals.end()
			&& w.globals.at("_mw3ds_moon_red") != 0.0f;
		mb.rgba = (redMasser ? 0x006060FF : 0x00FFFFFF) | ((u32)(alpha * 255) << 24);
		g_skyBillboards.push_back(mb);
	}
	// the stars: from an hour after sunset to two before sunrise, fading over two hours
	float night = 0.0f;
	float startH = sky.sunset + 1.0f, endH = sky.sunrise - 2.0f;
	if (h >= startH)
		night = fminf(1.0f, (h - startH) / 2.0f);
	else if (h <= endH)
		night = 1.0f;
	else if (h < endH + 2.0f)
		night = 1.0f - (h - endH) / 2.0f;
	g_starAlpha = night * clear;
	g_starTexture = skyTex(sky.stars);
}

void Session::updateWeatherEffects(float dt)
{
	bool outside = w.current >= 0 && !w.cells[w.current].interior && !w.game.weatherTypes.empty();
	int wt = w.weatherShown();       // (OpenMW: the old weather's loops until the new one's rain threshold)
	std::string want;
	if (outside && wt < (int)w.game.weatherTypes.size())
	{
		want = w.game.weatherTypes[wt].sound;
		if (!want.empty() && !w.game.sounds.count(want))
			want = w.game.sounds.count("ashstorm") && (wt == WEATHER_BLIGHT || wt == WEATHER_ASH) ? "ashstorm" : "";
	}
	if (want != weatherSound || (weatherChannel >= 0 && !audioPlaying(weatherChannel)))
	{
		if (weatherChannel >= 0)
			audioStop(weatherChannel);
		weatherChannel = -1;
		weatherSound = want;
		auto it = w.game.sounds.find(want);
		if (it != w.game.sounds.end())
			weatherChannel = audioPlay(it->second.file, it->second.volume * 0.7f, 0.0f, true);
	}
	if (outside && wt == WEATHER_THUNDER && (thunderIn -= dt) <= 0.0f)
	{
		thunderIn = 8.0f + weatherRandom.next() % 20;
		playSound(-1, "thunder" + std::to_string(weatherRandom.next() % 4));
		fade = fmaxf(fade, 0.0f);            // (no flash: bright frames hurt on the 3D screen)
	}
}

// Rain (streaks) and ash / blight (drifting motes) over the top screen, as dense as the weather is in
void Session::drawPrecipitation()
{
	if (w.current < 0 || w.cells[w.current].interior || w.game.weatherTypes.empty())
		return;
	// OpenMW: the falling stuff fades out of the old weather up to the new one's rain threshold, then in
	float thr = w.game.weatherTypes[std::min(w.weatherNext, (int)w.game.weatherTypes.size() - 1)].rainThreshold;
	thr = thr > 0.0f ? thr : 0.5f;
	auto amount = [&](int kind) {
		if (w.weatherNow == w.weatherNext)
			return w.weatherNow == kind ? 1.0f : 0.0f;
		float out = fmaxf(0.0f, 1.0f - w.weatherBlend / thr), in = fmaxf(0.0f, (w.weatherBlend - thr) / (1.0f - thr));
		return (w.weatherNow == kind ? out : 0.0f) + (w.weatherNext == kind ? in : 0.0f);
	};
	float rain = amount(WEATHER_RAIN) + amount(WEATHER_THUNDER) * 1.5f;
	float ash = amount(WEATHER_ASH) + amount(WEATHER_BLIGHT);
	if (rain < 0.05f && ash < 0.05f)
		return;
	static float px[96], py[96];
	static bool seeded = false;
	// The drops move once a frame, not once an eye: each eye drew its own, and the two never matched (a
	// double image that hurts to look at). The same drops in both eyes sit flat on the HUD's plane
	bool step = hudEye == 0;
	if (!seeded)
	{
		for (int k = 0; k < 96; k++)
		{
			px[k] = weatherRandom.next() % 400;
			py[k] = weatherRandom.next() % 240;
		}
		seeded = true;
	}
	int n = (int)(fminf(1.5f, rain + ash) * 64.0f);
	for (int k = 0; k < n && k < 96; k++)
	{
		if (rain >= ash)
		{
			if (step)
			{
				py[k] += 9.0f;
				px[k] -= 1.5f;
			}
			uiRect(px[k], py[k], 1, 7, C2D_Color32(190, 200, 215, 120));
		}
		else
		{
			if (step)
			{
				py[k] += 1.5f;
				px[k] -= 3.5f;
			}
			uiRect(px[k], py[k], 2, 2, C2D_Color32(120, 90, 70, 150));
		}
		if (step && (py[k] > 240 || px[k] < 0))
		{
			px[k] = weatherRandom.next() % 420;
			py[k] = -(float)(weatherRandom.next() % 40);
		}
	}
}

void Session::playMusic(bool battle)
{
	std::vector<std::string> list = battle && !w.game.battleMusic.empty() ? w.game.battleMusic : w.game.music;
	// a different track first each time
	if (list.size() > 1)
		std::rotate(list.begin(), list.begin() + rand() % list.size(), list.end());
	battleMusic = battle && !w.game.battleMusic.empty();
	logf("music: switch to %s (%u tracks)", battleMusic ? "battle" : "exploration", (unsigned)list.size());
	audioMusicPlay(list, battleMusic ? 0.8f : 0.7f);
}

// StreamMusic uses canonical source paths so distinct names can share a sanitized stem.
void Session::streamMusic(const std::string& file)
{
	auto available = [&](const std::string& logical) {
		const std::string selected = audioSelectedFile(logical, true);
		if (selected.empty()) return false;
		FILE* input = fopen((std::string(w.dataDir) + "/music/" + selected).c_str(), "rb");
		if (!input) return false;
		fclose(input);
		return true; // The streaming opener checks header and payload CRC once, before queuing PCM.
	};
	std::string path = lower(file);
	std::replace(path.begin(), path.end(), '\\', '/');
	if (path.rfind("music/", 0) == 0) path.erase(0, 6);
	if (w.game.musicCatalog)
	{
		auto track = w.game.musicTracks.find(path);
		if (track == w.game.musicTracks.end() || !available(track->second))
		{
			logf("StreamMusic: %s unavailable", path.c_str());
			return;
		}
		battleMusic = false;
		audioMusicPlay({track->second}, 0.7f);
		return;
	}
	// the converter's names: music folder first, no extension, anything but letters and digits an underscore
	std::string stem = "music/" + path;
	size_t dot = stem.rfind('.');
	if (dot != std::string::npos && stem.find('/', dot) == std::string::npos)
		stem.erase(dot);
	for (auto& ch : stem)
		if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')))
			ch = '_';
	stem += ".snd";
	if (!available(stem))
	{
		logf("StreamMusic: %s not converted", stem.c_str());
		return;
	}
	battleMusic = false;
	audioMusicPlay({ stem }, 0.7f);
}

void Session::updateMusic(float dt)
{
	bool fighting = false;
	for (int i : w.loadedActors)
	{
		const Ref& r = w.refs[i];
		// Combat AI keeps pursuing until 5000 units. Start its music at the same
		// range, including an archer or spellcaster attacking before closing in.
		if (r.ai == AI_COMBAT && !r.dead && !r.ally && w.distanceToPlayer(i) < 5000.0f)
		{
			fighting = true;
			break;
		}
	}
	if (fighting)
	{
		calmFor = 0.0f;
		if (!battleMusic)
			playMusic(true);
	}
	else if (battleMusic && (calmFor += dt) > 5.0f)
		playMusic(false);
}

void Session::stopLoopSounds()
{
	for (auto& l : loopSounds)
		audioStop(l.channel);
	loopSounds.clear();
	scriptSounds.clear();
}

void Session::say(int ref, const std::string& file, const std::string& text)
{
	std::string key = voicePathKey(file);
	if (w.voiceSuppressScript && key.rfind("vo\\aiv\\", 0) == 0) return;
	// VoV has partial coverage. Its Lua player checks fileExists before Say;
	// older ESP patches also insert Say for lines absent from the voice pack.
	// Skip those before touching the current voice, just as the Lua player does.
	if (key.rfind("vo\\aiv\\", 0) == 0 && w.game.voices.find(key) == w.game.voices.end())
	{
		logf("voice pack: uncovered line %s (text only)", key.c_str());
		return;
	}
	if (key.rfind("vo\\aiv\\", 0) == 0) logf("voice pack: %s", key.c_str());
	std::string caption = text;
	// Legacy voiced-dialogue ESPs call Say with an empty subtitle. The
	// response has already entered dialogue history before its result script.
	if (caption.empty() && dlg.open && dlg.ref == ref && !dlg.history.empty())
		caption = dlg.history.back().text;
	if (caption.empty() && !key.empty())
	{
		std::string infoId = key.substr(key.find_last_of('\\') + 1);
		if (size_t dot = infoId.find_last_of('.'); dot != std::string::npos) infoId.resize(dot);
		for (const Topic& topic : w.game.topics)
		{
			for (const Info& info : topic.infos)
			{
				std::string sound = voicePathKey(info.sound);
				if (sound == key || (key.rfind("vo\\aiv\\", 0) == 0 && info.id == infoId))
				{
					caption = ref >= 0 && ref < (int)w.refs.size() ? dialogueSubstitute(w, info.text, ref) : info.text;
					break;
				}
			}
			if (!caption.empty()) break;
		}
	}
	float duration = 0.0f;
	int& channel = ref >= 0 ? w.refs[ref].voiceChannel : uiVoiceChannel;
	if (channel >= 0)
	{
		if (audioPlaying(channel))        // (a finished line's channel may be another sound's by now)
			audioStop(channel);
		channel = -1;
	}
	auto it = w.game.voices.find(key);
	if (it != w.game.voices.end())
	{
		duration = audioDuration(it->second);
		float volume = 1.0f, pan = 0.0f;
		if (ref >= 0)
		{
			float pos[3] = { w.refs[ref].pos[0], w.refs[ref].pos[1], w.refs[ref].pos[2] + 110.0f };
			mix3d(pos, volume, pan, 300.0f, 2500.0f);
		}
		channel = audioPlay(it->second, volume, pan, false, 1.0f, true);
	}
	else if (!key.empty())     // (no file: a line of text only)
	{
		logf("voice missing: %s", key.c_str());
		monitorOnce(("voice:" + key).c_str(), "missing voice line %s", key.c_str());
	}
	if (duration <= 0.0f)
		duration = 1.0f + caption.size() * 0.06f;
	if (ref >= 0)
	{
		sayUntil[ref] = w.time + duration;
		// A scripted or dialogue line also counts as a greeting
		w.refs[ref].helloTimer = fmaxf(w.refs[ref].helloTimer, duration + 20.0f);
	}
	if (!caption.empty())
	{
		std::string who = ref >= 0 && w.refs[ref].actor >= 0 ? w.game.actors[w.refs[ref].actor].name + ": " : "";
		subtitle = who + caption;
		subtitleSpoken = channel >= 0;
		subtitleUntil = w.time + fmaxf(duration, 1.0f + caption.size() * 0.06f) + 0.5f;
	}
}

bool Session::sayDone(int ref)
{
	auto it = sayUntil.find(ref);
	return it == sayUntil.end() || w.time >= it->second;
}

// NPCs greet the player with a "Hello" voice line when they come close
void Session::greetings(float dt)
{
	const Topic* hello = w.game.topic("Hello");
	// Nobody greets during scripted scenes (controls taken away)
	if (!hello || !w.controlsEnabled)
		return;
	// OpenMW's updateGreetingState: an actor wandering, travelling or with no package, not in combat, swimming or
	// paralyzed, greets once when the player is within AI Hello x iGreetDistanceMultiplier, in sight and noticed; it
	// greets again only after the player has gone fGreetDistanceReset away
	float reset = w.game.gmstf("fgreetdistancereset", 512.0f);
	for (int i : w.loadedActors)
	{
		Ref& r = w.refs[i];
		if (r.actor < 0 || !w.active(i) || !r.visible() || r.dead)
			continue;
		float d = w.distanceToPlayer(i);
		if (r.greeted && d >= reset)
			r.greeted = false;
		if (r.greeted || r.ai == AI_COMBAT || r.helloTimer > 0.0f || !sayDone(i) || (w.actorOf(i) && w.actorOf(i)->swimming)
			|| (r.aiPackage != AIPKG_NONE && r.aiPackage != AIPKG_WANDER && r.aiPackage != AIPKG_TRAVEL
				&& r.aiPackage != AIPKG_IDLE)
			|| w.actorEffect(i, 45) > 0.0f || r.knockTimer > 0.0f)
			continue;
		int helloSetting = r.hello >= 0 ? r.hello : w.game.actors[r.actor].hello;
		if (helloSetting <= 0 || d > helloSetting * w.game.gmstf("igreetdistancemultiplier", 6.0f))
			continue;
		float head[3] = { r.pos[0], r.pos[1], r.pos[2] + 110.0f }, eye[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
		if (!w.lineOfSight(head, eye) || !awarenessCheck(i))
			continue;
		const Info* info = dialogueVoiced(w, *hello, i);
		r.greeted = true;
		r.helloTimer = 2.0f;
		if (info && !info->sound.empty())
			say(i, info->sound, dialogueSubstitute(w, info->text, i));
	}
}

// ---- ScriptHost

// The tutorial's console wording (Xbox returns 1), said with the 3DS's controls
static std::string for3ds(std::string t, bool quickCasting)
{
	bool xbox = g_controlLayout == CONTROLS_XBOX;
	const char* swap[][2] = {
		{ "The LEFT THUMBSTICK moves you, and the RIGHT THUMBSTICK looks around.",
		  "The Circle Pad moves you, and the C-Stick looks around (the D-Pad looks up and down)." },
		{ "Press B to use your menus. When you are done with them, press B again to close them.",
		  "Tap the buttons on the bottom screen to use your menus (START for saves). Press B to close them." },
		{ "Press the WHITE button to use your journal", "Tap Journal on the bottom screen to use your journal" },
		{ "Press the X button to pull out your weapon. Once your weapon is readied, hold and release the RIGHT TRIGGER to swing it.",
		  xbox ? "Equip your weapon, then press X to ready it, and hold and release R to swing it."
			: "Equip your weapon, then hold and release X to swing it." },
		{ "Equip the dagger by dropping it on your picture in your inventory menu.",
		  "Equip the dagger: tap Items on the bottom screen, then tap the dagger twice." },
		{ "Like all menus, press B to use your new menu. The triggers cycle between menus. Press B again to exit your menus.",
		  "Like all menus, tap it on the bottom screen; B closes it." },
		{ "Press Y to ready your Active Magic, then the RIGHT TRIGGER to cast.",
		  quickCasting ? (xbox ? "Choose your Active Magic in the Magic menu, then press L to cast it."
			: "Choose your Active Magic in the Magic menu, then press Y to cast it.")
			: (xbox ? "Press L to ready your Active Magic, then press R to cast it."
			: "Press Y to ready your Active Magic, then press X to cast it.") },
		{ "Press BLACK to rest", "Press START and choose Rest / Wait to rest" },
		{ "Then select 'Take' to pick them up.", "Then tap Take to pick them up." },
	};
	for (auto& s : swap)
	{
		size_t at = t.find(s[0]);
		if (at != std::string::npos)
			t.replace(at, strlen(s[0]), s[1]);
	}
	return t;
}

void Session::messageBox(const std::string& text0, const std::vector<std::string>& buttons)
{
	std::string text = for3ds(text0, quickCasting);
	if (buttons.empty())
	{
		notify(text);
		return;
	}
	buttonPressed = -1;          // a new box: no answer yet
	messages.push_back({ text, buttons, true });
	logf("messagebox: %s", text.c_str());
}

int Session::takeButtonPressed()
{
	int b = buttonPressed;
	buttonPressed = -1;
	return b;
}

void Session::openMenu(ScriptMenu menu)
{
	pendingMenus.push_back(menu);
}

// ForceGreeting: the speaker opens the conversation, hostile or not (Dagoth Gares greets Nerevar before the
// fight) and without their OnActivate (that's the player's activation)
void Session::forceGreeting(int ref)
{
	if (ref < 0 || dlg.open || !w.active(ref))
		return;
	Ref& r = w.refs[ref];
	if (r.dead || !r.visible() || r.actor < 0)
		return;
	float dx = r.pos[0] - w.player.feet[0], dy = r.pos[1] - w.player.feet[1];
	float dz = r.pos[2] + 115.0f - (w.player.feet[2] + PLAYER_EYE_HEIGHT);
	w.player.yaw = atan2f(dx, dy);
	w.player.pitch = atan2f(dz, fmaxf(1.0f, sqrtf(dx * dx + dy * dy)));
	logf("dialogue: %s greets the player (ForceGreeting)", r.id.c_str());
	if (dialogueStart(dlg, w, *this, ref))
	{
		wordsRevision = -1;
		openScreen(SCR_DIALOGUE);
	}
}

void Session::dialogueChoice(const std::vector<std::pair<std::string, int>>& choices)
{
	// each Choice adds to the ones already offered
	dlg.choices.insert(dlg.choices.end(), choices.begin(), choices.end());
	dlg.revision++;
}

void Session::dialogueGoodbye()
{
	dlg.goodbye = true;
	dlg.choices.clear();         // (OpenMW) Goodbye ends any choice
	dlg.revision++;
}

void Session::notify(const std::string& text)
{
	notes.push_back({ text, osGetTime() + 5000 });
	if (notes.size() > 4)
		notes.erase(notes.begin());
	logf("notify: %s", text.c_str());
}

void Session::notifyBrief(const std::string& text)
{
	notify(text);
	// The game clock stops in this menu, so use wall time for the notice.
	notes.back().untilMs = osGetTime() + 2500;
}

// ---- Test harness helpers (autoinput BOOST / GIVE / PLACE)

void Session::testBoost(int value)
{
	w.recomputeStats();
	for (int i = 0; i < 8; i++)
		w.stats.attrBonus[i] += value - w.stats.attributes[i];
	for (int k = 0; k < 27; k++)
		w.stats.skillBonus[k] += value - w.stats.skills[k];
	w.recomputeStats();
	logf("test: boost to %d, health %.0f fatigue %.0f", value, w.stats.healthMax, w.stats.fatigueMax);
}

static std::string underscoresToSpaces(std::string s)
{
	for (auto& ch : s)
		if (ch == '_')
			ch = ' ';
	return s;
}

int Session::testFindRef(const std::string& id)
{
	// '%' stands for a literal space when an object id also contains underscores.
	// (The older underscore shorthand replaces every underscore with a space.)
	std::string literal = id;
	std::replace(literal.begin(), literal.end(), '%', ' ');
	// the creature the test placed, even once it is dead: another with its id (a spawn in a loaded neighbour) is not it
	if (testPlaced >= 0 && w.active(testPlaced))
	{
		const std::string& pid = w.refs[testPlaced].idLower;
		if (pid == lower(id) || pid == lower(literal) || pid == lower(underscoresToSpaces(id)))
			return testPlaced;
	}
	int ref = w.findRef(id);
	if (!w.active(ref) && literal != id)
	{
		int exact = w.findRef(literal);
		if (w.active(exact) || ref < 0)
			ref = exact;
	}
	if (!w.active(ref))
	{
		int spaced = w.findRef(underscoresToSpaces(id));
		if (w.active(spaced) || ref < 0)
			ref = spaced;
	}
	// a dead one when a living one shares the id (a creature placed again): the living one
	if (w.active(ref) && w.refs[ref].dead)
	{
		const std::string want = w.refs[ref].idLower;
		w.forLoadedRefs([&](int i) {
			if (w.refs[ref].dead && w.refs[i].idLower == want && !w.refs[i].dead)
				ref = i;
		});
	}
	return ref;
}

void Session::testDrop(const std::string& id)
{
	const Object* o = w.game.object(id);
	if (!o) o = w.game.object(underscoresToSpaces(id));
	if (!o) return;
	const std::string key = lower(o->id);
	for (size_t i = 0; i < w.inventory.size(); ++i)
		if (w.inventory[i].id == key)
		{
			dropInventoryItem((int)i, 1);
			break;
		}
}

void Session::testGive(const std::string& id, int count, bool topUp)
{
	const Object* o = w.game.object(id);
	if (!o)
		o = w.game.object(underscoresToSpaces(id));
	if (!o)
	{
		logf("test: no item %s", id.c_str());
		return;
	}
	bool ammo = o->type == "WEAP" && o->subtype >= 12;
	int want = count > 0 ? count : ammo ? 50 : 1;
	// (a chained chapter: only up to the count, so an item the last chapter's story handed over isn't doubled)
	if (topUp)
		want -= w.itemCount(o->id);
	if (want > 0)
		w.addItem(o->id, want);
	// (lockpicks and probes are only added: equipping one would replace the weapon in hand, and OpenMW never equips on
	// add; USELOCKPICK / USEPROBE / EQUIP hold one when a case needs it)
	bool wearable = o->type == "WEAP" || o->type == "ARMO" || o->type == "CLOT" || o->type == "LIGH";
	for (size_t k = 0; k < w.inventory.size() && wearable; k++)
		if (lower(w.inventory[k].id) == lower(o->id))
			equipItem(k, true);
	logf("test: gave %s%s", o->id.c_str(), wearable ? " and equipped it" : "");
}

void Session::testPlace(const std::string& id, float dist)
{
	int ri = testFindRef(id);
	float fx = sinf(w.player.yaw), fy = cosf(w.player.yaw);
	if (!w.active(ri) || w.refs[ri].dead)
	{
		// None to move (or only a corpse): a new one, as PlaceAtPC would
		ri = w.spawnActor(id, w.player.feet, atan2f(-fx, -fy));
		if (ri < 0)
		{
			logf("test: %s not loaded", id.c_str());
			return;
		}
	}
	Ref& r = w.refs[ri];
	Cell* cell = w.cellOf(ri);
	float to[3] = { w.player.feet[0] + fx * dist, w.player.feet[1] + fy * dist, w.player.feet[2] };
	float fz;
	if (cell && collisionFloor(cell->collision, to[0], to[1], to[2] + 200.0f, to[2] - 400.0f, &fz))
		to[2] = fz;
	for (int k = 0; k < 3; k++)
		r.pos[k] = r.home[k] = to[k];
	r.fitBox();
	r.rot[2] = atan2f(-fx, -fy);
	r.moved = true;
	w.syncActor(ri);
	testPlaced = ri;
	logf("test: placed %s at %.0f %.0f %.0f", r.id.c_str(), to[0], to[1], to[2]);
}

// Enters a cell through a door that leads there (any loaded door; else the first one found)
void Session::testGoto(const std::string& cellName)
{
	std::string want = lower(cellName);
	int door = -1;
	for (size_t i = 0; i < w.refs.size(); i++)
	{
		const Ref& r = w.refs[i];
		if (r.hasDest && lower(r.destCell) == want && (door < 0 || w.active(i)))
			door = i;
	}
	// An unloaded door can have a destination that is unsuitable as a test spawn.
	// Prefer the converter's representative entrance unless the door is in the
	// active cell, where its actual destination is what the player would use.
	if (door < 0 || !w.active(door))
	{
		// No door read yet (cells' objects load on demand): straight in; a TP step places the player
		int dest = w.cellIndex(cellName);
		if (dest < 0)
		{
			logf("test: %s is not in the level", cellName.c_str());
			return;
		}
		travelCell = dest;
		travelPos[0] = travelPos[1] = travelPos[2] = 0.0f;
		travelYaw = 0.0f;
		// an exterior cell: its middle (the position decides which cells load outdoors), not world 0 0
		if (!w.cells[dest].interior)
		{
			travelPos[0] = (w.cells[dest].gx + 0.5f) * 8192.0f;
			travelPos[1] = (w.cells[dest].gy + 0.5f) * 8192.0f;
			travelToSpawn = true;
			// a town: its street, in front of a door (the converter's pick, as a new game there starts), not the
			// cell's middle (Seyda Neen's is out in the bay)
			auto town = w.game.townSpawns.find(want);
			int at = town != w.game.townSpawns.end()
				? w.gridCell((int)floorf(town->second[0] / 8192.0f), (int)floorf(town->second[1] / 8192.0f)) : -1;
			if (at >= 0)
			{
				travelCell = at;
				memcpy(travelPos, town->second.data(), sizeof(travelPos));
				travelYaw = town->second[3];
				travelToSpawn = false;
				logf("test: going into %s (its street)", cellName.c_str());
				return;
			}
		}
		// where a door into it lands (converter: cell_entries.txt), not the cell's origin (the void, often)
		static std::unordered_map<std::string, std::array<float, 4>> entries;
		if (entries.empty())
		{
			char path[256];
			snprintf(path, sizeof(path), "%s/cell_entries.txt", w.dataDir);
			if (FILE* f = fopen(path, "r"))
			{
				char line[320];
				while (fgets(line, sizeof(line), f))
				{
					char* tab = strchr(line, '	');
					std::array<float, 4> e;
					if (tab && sscanf(tab + 1, "%f %f %f %f", &e[0], &e[1], &e[2], &e[3]) == 4)
						entries[std::string(line, tab - line)] = e;
				}
				fclose(f);
			}
		}
		auto e = entries.find(want);
		if (e != entries.end())
		{
			memcpy(travelPos, e->second.data(), sizeof(travelPos));
			travelYaw = e->second[3];
			logf("test: going into %s (where its door lands)", cellName.c_str());
			return;
		}
		logf("test: going straight into %s", cellName.c_str());
		return;
	}
	const Ref& r = w.refs[door];
	int dest = r.destHasGrid ? w.gridCell(r.destGrid[0], r.destGrid[1]) : w.cellIndex(r.destCell);
	if (dest < 0)
	{
		logf("test: %s is not in the level", cellName.c_str());
		return;
	}
	travelCell = dest;
	memcpy(travelPos, r.destPos, sizeof(travelPos));
	travelYaw = r.destRot[2];
	logf("test: going to %s", cellName.c_str());
}

void Session::noteHudMismatch(int left, int right)
{
	monitorOnce(("hud:" + std::to_string((int)screen) + ":" + std::to_string(dlg.open)).c_str(),
		"the HUD drew %d things in the left eye and %d in the right (screen %d, dialogue %d, %s): one eye is missing something",
		left, right, (int)screen, (int)dlg.open, w.cellName().c_str());
}

// Engine-side checks, run in every test (and the game): a "monitor:" line each, once per actor or place.
// Floating or sunk actors, actors going nowhere, the player under the world, doors that lead nowhere,
// linear memory that shrinks each time the same cell is entered.
void Session::monitorActors(float dt)
{
	const Player& p = w.player;
	const bool airborne = !p.onGround && !p.flying && !p.swimming && p.levitate <= 0.0f && !p.waterWalk && !playerDead
		&& !menuOpen() && travelCell < 0;
	// Ground contacts on a descending route can fall between the one-second
	// actor probes. Track continuous airtime every frame, not sampled air states.
	playerAirT = airborne ? playerAirT + dt : 0.0f;
	if (p.onGround) toldFall = false;
	monitorTimer += dt;
	if (monitorTimer < 1.0f)
		return;
	float step = monitorTimer;
	monitorTimer = 0.0f;
	if (monitorCell != w.current)
		monitorCellChanged();
	for (int i : w.loadedActors)
	{
		Ref& r = w.refs[i];
		// Out of the crosshair's reach: the box it's aimed at isn't where the actor stands (no talking to
		// them, nor searching the body)
		if (r.visible() && (!r.hasBox || r.pos[0] < r.boxMin[0] || r.pos[0] > r.boxMax[0] || r.pos[1] < r.boxMin[1]
				|| r.pos[1] > r.boxMax[1]))
			monitorOnce(("aim:" + r.idLower + ":" + w.cellName()).c_str(),
				"%s can't be aimed at in %s: at %.0f %.0f %.0f, its box %s %.0f %.0f .. %.0f %.0f", r.id.c_str(),
				w.cellName().c_str(), r.pos[0], r.pos[1], r.pos[2], r.hasBox ? "" : "(none)", r.boxMin[0], r.boxMin[1],
				r.boxMax[0], r.boxMax[1]);
		Actor* a = r.dead || !r.visible() ? nullptr : w.actorOf(i);
		if (!a)
			continue;
		// Drawn, or in the way, somewhere other than where it stands: another copy of its position that
		// whatever moved it (a cell's state, a save, a script) didn't update
		{
			const Cell* cell = w.cellOf(i);
			bool hasBlock = cell && r.cellActor >= 0 && r.cellActor < (int)cell->actors.size();
			float blocks[2] = { 0.0f, 0.0f };     // (copied: the record is packed)
			if (hasBlock)
				memcpy(blocks, (const void*)&cell->actors[r.cellActor].pos, sizeof(blocks));
			float ddx = a->place[3] - r.pos[0], ddy = a->place[7] - r.pos[1];
			if (ddx * ddx + ddy * ddy > 4.0f * 4.0f)
				monitorOnce(("drawn:" + r.idLower + ":" + w.cellName()).c_str(),
					"%s is drawn at %.0f %.0f but stands at %.0f %.0f in %s", r.id.c_str(), a->place[3], a->place[7],
					r.pos[0], r.pos[1], w.cellName().c_str());
			if (hasBlock && ((blocks[0] - r.pos[0]) * (blocks[0] - r.pos[0]) + (blocks[1] - r.pos[1]) * (blocks[1] - r.pos[1])
					> 4.0f * 4.0f))
				monitorOnce(("blocks:" + r.idLower + ":" + w.cellName()).c_str(),
					"%s blocks the way at %.0f %.0f but stands at %.0f %.0f in %s", r.id.c_str(), blocks[0], blocks[1],
					r.pos[0], r.pos[1], w.cellName().c_str());
		}
		const Skeleton& sk = actorSkeleton(*w.actorsOf(i), a->skeleton);
		const char* g = a->group < (int)sk.groups.size() ? sk.groups[a->group].name : "";
		bool cycle = a->mode == ANIM_LOOP && (strstr(g, "Walk") || strstr(g, "Run"));
		Watch& wt = watches[i];
		bool freeVertical = r.type == "CREA" && r.actor >= 0
			&& ((w.game.actors[r.actor].afloat & 0x20)
				|| ((w.game.actors[r.actor].afloat & 0x71) == 0x10 && w.underWater(r.pos[2])));
		float mx = r.pos[0] - wt.x, my = r.pos[1] - wt.y, mz = r.pos[2] - wt.z;
		wt.x = r.pos[0];
		wt.y = r.pos[1];
		wt.z = r.pos[2];
		wt.still = cycle && mx * mx + my * my + (freeVertical ? mz * mz : 0.0f) < 15.0f * 15.0f
			? wt.still + step : 0.0f;
		if (wt.still >= 4.0f && !wt.told)
		{
			wt.told = true;
			logf("monitor: %s walks in place (%s) at %.0f %.0f %.0f%s [ai %d, package %d, fleeing %d, still %.1f, hitAt %.1f, "
				"player %.0f away, %.0f up]", r.id.c_str(), g, r.pos[0], r.pos[1], r.pos[2],
				dlg.open && dlg.ref == i ? ", while talking" : "", (int)r.ai, (int)r.aiPackage, (int)r.fleeing, r.chaseStill,
				r.hitAt, w.distanceToPlayer(i), w.player.feet[2] - r.pos[2]);
			int foe = r.duelFoe;
			bool validFoe = foe >= 0 && foe < (int)w.refs.size();
			logf("ai walk detail: ref %d, wandering %d, range %d/%d, timer %.3f, check %.3f, goal %.0f %.0f, path %u, "
				"duel %d (%s), voice %d, say done %d, facing %.3f",
				i, (int)r.wandering, r.aiRange, w.game.actors[r.actor].wander, r.wanderTimer, r.wanderCheck,
				r.wanderTo[0], r.wanderTo[1], (unsigned)r.path.size(), foe,
				validFoe ? w.refs[foe].id.c_str() : "none", (int)audioPlaying(r.voiceChannel), (int)sayDone(i), r.rot[2]);
		}

		// Off the floor: an idle person more than 8 units above the floor under their feet or 20 below it
		// (creatures that fly, or swim while in water, hang where they are, so they're only checked for sinking),
		// for 2 s
		bool creature = r.actor >= 0 && w.game.actors[r.actor].creature;
		if (creature)
		{
			u8 afloat = w.game.actors[r.actor].afloat;
			creature = (afloat & 0x20) || ((afloat & 0x10) && w.underWater(r.pos[2]));
		}
		// A roaming exterior actor can outlive the collision cell under its new position
		// while its original cell is still loaded. Wait for that position's geometry
		// before judging floor support; there is no floor mesh to query meanwhile.
		bool floorCellLive = true;
		if (!w.cells[w.placeOf(i)].interior)
		{
			int groundCell = w.gridCell((int)floorf(r.pos[0] / 8192.0f), (int)floorf(r.pos[1] / 8192.0f));
			floorCellLive = groundCell >= 0 && w.cells[groundCell].live;
		}
		// Gravity can deliberately hold an actor until neighboring support geometry loads.
		// Use that actual physics decision rather than judging the incomplete floor mesh.
		bool idle = floorCellLive && r.ai != AI_COMBAT && !r.falling && !r.waitingForFloor
			&& r.knockTimer <= 0.0f && !a->swimming;
		// (on the floor anywhere from the floor under the middle up to the highest under the feet: a step and
		// gravity stand them on the latter, as OpenMW's actor box rests on a slope or a ledge's edge)
		float floorZ = -1e9f, footZ = -1e9f;
		if (idle)
			for (LoadedCell* l : w.loaded)
			{
				float z;
				if (collisionFloor(l->cell.collision, r.pos[0], r.pos[1], r.pos[2] + 40.0f, r.pos[2] - 6000.0f, &z) && z > floorZ)
					floorZ = z;
				if (collisionFootFloor(l->cell.collision, r.pos[0], r.pos[1], kActorFootReach, r.pos[2] + 40.0f, r.pos[2] - 6000.0f,
						&z) && z > footZ)
					footZ = z;
			}
		// npcStep stands on the highest floor under the feet, even when the centre hangs over a gap.
		// Judge the same support here: a bruiser at a ledge must not be reported as falling.
		bool noFloor = floorZ < -1e8f && footZ < -1e8f;
		float gap = floorZ > -1e8f ? r.pos[2] - floorZ : footZ > -1e8f ? r.pos[2] - footZ : 0.0f;
		if (gap > 0.0f && footZ > -1e8f)
			gap = fmaxf(0.0f, r.pos[2] - footZ);
		bool off = idle && ((noFloor && !creature) || gap < -20.0f || (gap > 8.0f && !creature));
		wt.off = off ? wt.off + step : 0.0f;
		if (wt.off >= 2.0f && !wt.toldFloor)
		{
			wt.toldFloor = true;
			if (noFloor)
				logf("monitor: %s has no floor under it at %.0f %.0f %.0f in %s", r.id.c_str(), r.pos[0], r.pos[1], r.pos[2],
					w.cellName().c_str());
			else
				logf("monitor: %s is %.0f units %s the floor at %.0f %.0f %.0f in %s", r.id.c_str(), fabsf(gap),
					gap > 0 ? "above" : "below", r.pos[0], r.pos[1], r.pos[2], w.cellName().c_str());
		}

		// Going somewhere and getting nowhere: a travel / follow / escort package, or a fight, with under 15
		// units of net movement in 5 s (next to the player is where a follower or a fighter stops)
		// (a scripted follower that hasn't seen its leader yet stands, as in OpenMW; a follower stops within
		// follow distance, 256, of whoever it follows, which needn't be the player)
		bool fighting = r.ai == AI_COMBAT || (r.duelFoe >= 0 && r.duelFoe < (int)w.refs.size() && !w.refs[r.duelFoe].dead);
		bool going = ((r.aiPackage == AIPKG_TRAVEL || r.aiPackage == AIPKG_FOLLOW || r.aiPackage == AIPKG_ESCORT) && !r.aiDone
				&& r.aiActive) || fighting;
		// A fighter winding up a shot, blow, or spell has deliberately stopped moving. Its
		// pending hit is evidence of combat progress, so start a fresh movement interval.
		if (fighting && r.hitAt >= 0.0f)
			going = false;
		// npcCombat has a clear target-spell position and deliberately holds it
		// while its next cast is on cooldown. This is not a movement attempt.
		if (r.ai == AI_COMBAT && r.waitingForCast) going = false;
		// Fleeing deliberately pauses after reaching its goal or after the
		// player is far enough away and out of sight. No movement is attempted.
		if (r.ai == AI_COMBAT && r.waitingForFlee) going = false;
		if (going && r.ai != AI_COMBAT && r.aiPackage == AIPKG_TRAVEL)
		{
			// npcPackage deliberately leaves a distant travel destination alone until the actor is
			// brought into its destination cell. Standing still here is the authored package behavior.
			float gx = r.aiDest[0] - r.pos[0], gy = r.aiDest[1] - r.pos[1], gz = r.aiDest[2] - r.pos[2];
			if (gx * gx + gy * gy + gz * gz > 7168.0f * 7168.0f)
				going = false;
		}
		float leaderDist = w.distanceToPlayer(i);
		if (fighting && r.duelFoe >= 0 && r.duelFoe < (int)w.refs.size())
			leaderDist = hypotf(w.refs[r.duelFoe].pos[0] - r.pos[0], w.refs[r.duelFoe].pos[1] - r.pos[1]);
		// Distant combat first retries a blocked path, then retreats or abandons
		// it after eight seconds (npcCombat). Measure persistent failure after
		// that recovery window, rather than reporting during its normal retry.
		if (fighting && leaderDist > 1500.0f && r.chaseStill < 8.0f) going = false;
		if ((r.aiPackage == AIPKG_FOLLOW || r.aiPackage == AIPKG_ESCORT) && !fighting && r.aiTarget != "player"
			&& !r.aiTarget.empty())
		{
			int t = w.findRef(r.aiTarget);
			if (t >= 0)
			{
				float dx = w.refs[t].pos[0] - r.pos[0], dy = w.refs[t].pos[1] - r.pos[1];
				leaderDist = sqrtf(dx * dx + dy * dy);
			}
		}
		bool near = (fighting || r.aiPackage != AIPKG_TRAVEL) && leaderDist < 300.0f;
		// npcTalkStand deliberately pauses travel while a voiced line is playing, including after a
		// dialogue closes. That pause is not an AI pathing failure.
		if (!going || near || r.knockTimer > 0.0f || !sayDone(i) || (dlg.open && dlg.ref == i))
		{
			wt.moveT = 0.0f;
			wt.anchorX = r.pos[0];
			wt.anchorY = r.pos[1];
			wt.anchorZ = r.pos[2];
		}
		else
		{
			float ax = r.pos[0] - wt.anchorX, ay = r.pos[1] - wt.anchorY, az = r.pos[2] - wt.anchorZ;
			if (ax * ax + ay * ay + (freeVertical ? az * az : 0.0f) >= 15.0f * 15.0f)
			{
				wt.moveT = 0.0f;
				wt.anchorX = r.pos[0];
				wt.anchorY = r.pos[1];
				wt.anchorZ = r.pos[2];
			}
			else
				wt.moveT += step;
			// A follower can get stranded on the top of an exterior rock while
			// the player passes directly underneath it. There is no path grid in
			// the wilds to lead it down. Rejoin only after it has stopped moving
			// for several seconds, and only onto the player's nearby ground.
			if (wt.moveT >= 3.0f && r.ai == AI_IDLE && r.aiActive && r.aiTarget == "player"
				&& (r.aiPackage == AIPKG_FOLLOW || r.aiPackage == AIPKG_ESCORT)
				&& w.current >= 0 && !w.cells[w.current].interior && w.placeOf(i) == w.current
				&& w.player.onGround && r.path.empty() && r.pos[2] - w.player.feet[2] > 400.0f
				&& hypotf(r.pos[0] - w.player.feet[0], r.pos[1] - w.player.feet[1]) < 160.0f)
			{
				float pos[3] = { w.player.feet[0] - sinf(w.player.yaw) * 64.0f,
					w.player.feet[1] - cosf(w.player.yaw) * 64.0f, w.player.feet[2] };
				w.snapToFloor(pos);
				if (fabsf(pos[2] - w.player.feet[2]) < 80.0f && w.gridCell((int)floorf(pos[0] / 8192.0f),
					(int)floorf(pos[1] / 8192.0f)) == w.current)
				{
					logf("ai: follower %s recovered vertical separation (%.0f to %.0f)",
						r.id.c_str(), r.pos[2], pos[2]);
					memcpy(r.pos, pos, sizeof(pos));
					r.fitBox();
					r.moved = true;
					r.path.clear();
					r.stuckTimer = 0.0f;
					r.repathTimer = 0.0f;
					w.syncActor(i);
					wt.moveT = wt.still = 0.0f;
					wt.anchorX = wt.x = r.pos[0];
					wt.anchorY = wt.y = r.pos[1];
					wt.anchorZ = wt.z = r.pos[2];
					continue;
				}
			}
			if (wt.moveT >= 5.0f && !wt.toldStuck)
			{
				wt.toldStuck = true;
				logf("monitor: %s is stuck at %.0f %.0f %.0f in %s (%s, package %d, target %s, path %d points, player %.0f away)",
					r.id.c_str(), r.pos[0], r.pos[1], r.pos[2], w.cellName().c_str(), fighting ? "fighting" : "travelling",
					r.aiPackage, r.aiTarget.c_str(), (int)r.path.size(), w.distanceToPlayer(i));
				logf("ai diagnostic: ref %d, cast ready %.2f, last spell %.2f ago, pending hit %.2f, chase still %.2f",
					i, r.castTimer, w.time - r.lastSpellCast, r.hitAt, r.chaseStill);
				float actorEye[3] = { r.pos[0], r.pos[1], r.pos[2] + 100.0f };
				float playerEye[3] = { p.feet[0], p.feet[1], playerEyeZ(p) };
				logf("ai chase detail: line of sight %d, player height difference %.1f, fleeing %d, retreat goal %d, safe distance %.0f",
					w.lineOfSight(actorEye, playerEye), p.feet[2] - r.pos[2], r.fleeing, r.combatFleeGoalActive,
					w.game.gmstf("ffleedistance", 3000.0f));
			}
		}
	}
	if (watches.size() > 400)
		watches.clear();

	// The player under the world: no floor in any loaded cell below the feet, or in the air for over 3 s
	// (flying, levitating and swimming excepted)
	if (airborne)
	{
		float floorZ = -1e9f;
		for (LoadedCell* l : w.loaded)
		{
			float z;
			if (collisionFloor(l->cell.collision, p.feet[0], p.feet[1], p.feet[2] + 30.0f, p.feet[2] - 100000.0f, &z) && z > floorZ)
				floorZ = z;
		}
		// (a jump may hang in the air much longer, over open sea too: Scroll of Icarian Flight)
		bool flight = p.jumpFlight && p.feet[2] > 0.0f;
		if (((floorZ < -1e8f && !flight) || (playerAirT >= 3.0f && !p.jumpFlight)) && !toldFall)
		{
			toldFall = true;
			logf("monitor: the player is %s at %.0f %.0f %.0f in %s (%.1f s in the air, vz %.0f)",
				floorZ < -1e8f ? "under every floor" : "falling", p.feet[0], p.feet[1], p.feet[2], w.cellName().c_str(),
				playerAirT, p.vz);
		}
	}
}

// A new cell: doors in it that lead nowhere, and the linear memory left each time the same cell is entered
// (falling on each visit: something a visit allocates isn't given back)
void Session::monitorCellChanged()
{
	monitorCell = w.current;
	if (w.current < 0)
		return;
	w.forLoadedRefs([&](int i) {
		const Ref& r = w.refs[i];
		if (!r.visible() || !r.hasDest || r.destEnd)
			return;
		int dest = r.destUnconverted ? -1 : r.destHasGrid ? w.gridCell(r.destGrid[0], r.destGrid[1]) : w.cellIndex(r.destCell);
		if (dest < 0)
			monitorOnce(("door:" + r.idLower + ":" + w.cells[w.current].name).c_str(),
				"door %s in %s leads to %s, which is not in the level (unconverted %d)", r.id.c_str(), w.cellName().c_str(),
				r.destHasGrid ? "an exterior cell" : r.destCell.c_str(), (int)r.destUnconverted);
	});
	// Several exterior grid cells share a region name. Their geometry and loaded
	// neighbours have different sizes, so compare repeat visits to the same cell.
	const std::string& cellFile = w.cells[w.current].file;
	std::vector<unsigned long>& m = cellMemory[cellFile];
	// Keep the entry workload beside the sample. Background decoded files,
	// retiring GPU buffers and different resident neighbours can change it.
	size_t geometry = 0, actors = 0, distant = 0, firstPerson = 0;
	for (const LoadedCell* loaded : w.loaded)
	{
		geometry += loaded->cell.geometryBytes;
		actors += loaded->actors.bytes;
	}
	bool sharedDistantIndices = false;
	for (const auto& cell : distantCells())
	{
		distant += (size_t)cell.batch.numVerts * cell.batch.stride;
		if (!sharedDistantIndices)
		{
			distant += (size_t)cell.batch.numIndices * 2;
			sharedDistantIndices = true;
		}
		if (cell.statics.numIndices)
			distant += (size_t)cell.statics.numVerts * cell.statics.stride + (size_t)cell.statics.numIndices * 2;
	}
	std::vector<const C3D_Tex*> texturesSeen;
	firstPerson = vm.linearBytes(&texturesSeen);
	const size_t playerBody = body.linearBytes(&texturesSeen);
	size_t sky = 0, sceneCpu = 0, sceneTextures = 0;
	for (const auto& row : skyTextures) sky += textureLinearBytes(row.second, texturesSeen);
	const size_t map = mapLoaded ? textureLinearBytes(&mapTex, texturesSeen) : 0;
	for (const LoadedCell* loaded : w.loaded)
	{
		sceneCpu += collisionLinearBytes(loaded->cell.collision) + actorSetCpuLinearBytes(loaded->actors);
		for (const C3D_Tex* texture : loaded->cell.textures) sceneTextures += textureLinearBytes(texture, texturesSeen);
	}
	size_t firstPersonGeometry = 0;
	for (const auto& row : vm.pieces) if (row.second) firstPersonGeometry += row.second->bytes;
	const size_t sharedSkeletons = skeletonsLinearBytes();
	logf("memory entry: %s, loaded %u, geometry %lu KB, actors %lu KB, textures %lu KB, distant %lu KB, first person %lu KB, FP geometry %lu KB, UI %lu KB, CPU linear %lu KB, skeleton cache %lu KB, decoded linear %lu KB (%d streams), pending GPU %lu KB, audio cache %lu KB, linear free %lu KB, streaming %d",
		cellFile.c_str(), (unsigned)w.loaded.size(), (unsigned long)(geometry / 1024), (unsigned long)(actors / 1024),
		(unsigned long)(w.textures.bytes / 1024), (unsigned long)(distant / 1024), (unsigned long)(firstPerson / 1024), (unsigned long)(firstPersonGeometry / 1024), uiTextureBytes() / 1024,
		(unsigned long)(cpuLinearBytes() / 1024), (unsigned long)(sharedSkeletons / 1024), (unsigned long)(zLinearBytes() / 1024), zOpenCount(),
		(unsigned long)(linearPendingBytes() / 1024), audioCacheBytes() / 1024, (unsigned long)(linearSpaceFree() / 1024), w.streamJob != nullptr);
	logf("memory owners: %s, scene CPU %lu KB, scene textures %lu KB, sky %lu KB, player body %lu KB, map %lu KB",
		cellFile.c_str(), (unsigned long)(sceneCpu / 1024), (unsigned long)(sceneTextures / 1024),
		(unsigned long)(sky / 1024), (unsigned long)(playerBody / 1024), (unsigned long)(map / 1024));
	// Caches warm, and resident neighbours and spawned actors can differ even
	// at the same grid cell. Count their actual live buffers, not the texture
	// cache's whole map or global CPU/decode counters, which can also contain
	// abandoned resources. Buffers outside these owners still reduce the sample.
	m.push_back((linearSpaceFree() + audioCacheBytes() + uiTextureBytes() + distant + firstPerson + sharedSkeletons
		+ geometry + actors + sceneCpu + sceneTextures + sky + playerBody + map) / 1024);
	size_t n = m.size();
	// The first visits can warm UI and renderer allocations in 256 KB steps.
	// Wait for later visits before treating a continuing decline as a leak.
	if (n >= 8 && m[n - 1] + 64 < m[n - 2] && m[n - 2] + 64 < m[n - 3] && m[n - 3] + 64 < m[n - 4])
		monitorOnce(("mem:" + cellFile).c_str(), "linear memory beyond retained resources falls on each visit to %s (%s): %lu, %lu, %lu, %lu KB free plus retained owner bytes at entry",
			w.cellName().c_str(), cellFile.c_str(), m[n - 4], m[n - 3], m[n - 2], m[n - 1]);
	if (n > 12)
		m.erase(m.begin());
}
