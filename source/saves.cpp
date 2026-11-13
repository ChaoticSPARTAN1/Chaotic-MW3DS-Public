#include "saves.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <limits>
#include <sys/stat.h>

namespace
{
std::string g_autosavePath = "sdmc:/3ds/chaotic-mw3ds-integration/save.json";
std::string g_saveDir = "sdmc:/3ds/chaotic-mw3ds-integration/saves";
std::string g_packRoot;
std::vector<SaveInfo> g_saveCache;
std::string g_cacheDir, g_cacheNamespace;
bool g_cacheValid = false, g_orderValid = false;
u64 g_maxOrder = 0;
std::string saveNamespace() { return g_autosavePath + "|" + g_saveDir; }
}

int g_saveListReads = 0, g_saveMetaReads = 0;

void forgetSavesList() { g_cacheValid = false; g_orderValid = false; }

void forgetSave(const std::string& path)
{
	g_saveCache.erase(std::remove_if(g_saveCache.begin(), g_saveCache.end(),
		[&](const SaveInfo& s) { return s.path == path; }), g_saveCache.end());
}

void savesSetPack(const std::string& pack)
{
	forgetSavesList();
	// The pack selector accepts only a single safe directory component.
	g_packRoot = pack.empty() ? "" : "sdmc:/3ds/chaotic-mw3ds-integration/pack-save/" + pack;
	g_autosavePath = g_packRoot.empty() ? "sdmc:/3ds/chaotic-mw3ds-integration/save.json" : g_packRoot + "/save.json";
	g_saveDir = g_packRoot.empty() ? "sdmc:/3ds/chaotic-mw3ds-integration/saves" : g_packRoot + "/saves";
	if (!g_packRoot.empty())
	{
		mkdir("sdmc:/3ds/chaotic-mw3ds-integration/pack-save", 0777);
		mkdir(g_packRoot.c_str(), 0777);
	}
}

const char* autosavePath() { return g_autosavePath.c_str(); }

static std::string formatTime(u64 ms)
{
	if (ms <= 2208988800ULL * 1000ULL)
		return "";
	// osGetTime counts from 1900-01-01; time_t from 1970-01-01
	time_t t = (time_t)(ms / 1000 - 2208988800ULL);
	struct tm* tm = gmtime(&t);
	char buf[32];
	strftime(buf, sizeof(buf), "%d %b %Y %H:%M", tm);
	return buf;
}

static bool readInfo(const std::string& path, SaveInfo& out);
static std::vector<std::string> jsonFiles(const std::string& dir);

static bool newerSave(const SaveInfo& a, const SaveInfo& b)
{
	if (a.bundled != b.bundled) return !a.bundled;
	if (a.bundled) return false; // preserve the existing bundled order
	if (a.order != b.order) return a.order > b.order;
	if (a.time != b.time) return a.time > b.time;
	return a.path > b.path;
}

static void describeSave(SaveInfo& info)
{
	if (info.autosave) info.detail = "Autosave" + (info.detail.empty() ? "" : ", " + info.detail);
	if (info.time)
	{
		std::string when = formatTime(info.time);
		if (!when.empty()) info.detail += ", " + when;
	}
}

void writeSaveMeta(const char* savePath, const std::string& name, const std::string& place, int level, u64 timeMs)
{
	// Upstream bdaeba8: order survives a reset clock. Our list combines manual
	// saves and autosaves, so both receive a count. Include the overwritten slot
	// to keep the sequence increasing when repeatedly saving into the same slot.
	if (g_cacheNamespace != saveNamespace()) forgetSavesList();
	if (!g_orderValid)
	{
		g_maxOrder = 0;
		SaveInfo old;
		if (readInfo(autosavePath(), old)) g_maxOrder = old.order;
		for (const auto& path : jsonFiles(g_saveDir))
		{
			SaveInfo item;
			if (readInfo(path, item)) g_maxOrder = std::max(g_maxOrder, item.order);
		}
		g_orderValid = true; g_cacheNamespace = saveNamespace();
	}
	u64 order = g_maxOrder == std::numeric_limits<u64>::max() ? g_maxOrder : g_maxOrder + 1;
	std::string meta = std::string(savePath) + ".meta";
	if (FILE* f = fopen(meta.c_str(), "w"))
	{
		bool ok = fprintf(f, "%s\t%s\t%d\t%llu\t%llu\n", name.c_str(), place.c_str(), level, timeMs, order) >= 0;
		if (fclose(f) != 0) ok = false;
		if (!ok) { forgetSavesList(); return; }
		g_maxOrder = order;
		std::string path(savePath);
		bool listedPath = path == g_autosavePath || (path.compare(0, g_saveDir.size() + 1, g_saveDir + "/") == 0
			&& path.size() > 5 && path.compare(path.size() - 5, 5, ".json") == 0);
		if (g_cacheValid && listedPath)
		{
			SaveInfo item;
			if (!readInfo(savePath, item)) { forgetSavesList(); return; }
			item.autosave = item.path == g_autosavePath;
			describeSave(item);
			forgetSave(savePath); g_saveCache.push_back(item);
			std::stable_sort(g_saveCache.begin(), g_saveCache.end(), newerSave);
		}
	}
	else forgetSavesList();
}

static bool readInfo(const std::string& path, SaveInfo& out)
{
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return false;
	out = SaveInfo{};
	out.path = path;
	out.title = path.substr(path.find_last_of('/') + 1);
	// Older saves have no .meta file. Use their file time so they still appear
	// in roughly the right place instead of sinking below every newer save.
	if (st.st_mtime > 0)
		out.time = ((u64)st.st_mtime + 2208988800ULL) * 1000ULL;
	FILE* f = fopen((path + ".meta").c_str(), "r");
	++g_saveMetaReads;
	if (!f)
		return true;
	char line[256] = {};
	if (fgets(line, sizeof(line), f))
	{
		line[strcspn(line, "\r\n")] = 0;
		char* fields[5] = {};
		int n = 0;
		for (char* p = line; n < 5; n++)
		{
			fields[n] = p;
			char* tab = strchr(p, '\t');
			if (!tab)
			{
				n++;
				break;
			}
			*tab = 0;
			p = tab + 1;
		}
		if (n >= 2)
			out.title = strcmp(fields[0], fields[1]) == 0 ? fields[0] : std::string(fields[0]) + " - " + fields[1];
		if (n >= 3)
			out.detail = std::string("Level ") + fields[2];
		if (n >= 4)
		{
			u64 recorded = strtoull(fields[3], nullptr, 10);
			if (recorded) out.time = recorded;
		}
		if (n >= 5) out.order = strtoull(fields[4], nullptr, 10);
	}
	fclose(f);
	return true;
}

static std::vector<std::string> jsonFiles(const std::string& dir)
{
	std::vector<std::string> out;
	DIR* d = opendir(dir.c_str());
	if (!d)
		return out;
	while (struct dirent* e = readdir(d))
	{
		std::string name = e->d_name;
		if (name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0)
			out.push_back(dir + "/" + name);
	}
	closedir(d);
	return out;
}

std::vector<SaveInfo> savesList(const char* dataDir)
{
	if (g_cacheValid && g_cacheDir == dataDir && g_cacheNamespace == saveNamespace()) return g_saveCache;
	++g_saveListReads;
	g_maxOrder = 0;
	std::vector<SaveInfo> out, mine, bundled;
	SaveInfo info;
	if (readInfo(autosavePath(), info))
	{
		info.autosave = true;
		mine.push_back(info);
	}
	for (auto& p : jsonFiles(g_saveDir))
	{
		SaveInfo s;
		if (readInfo(p, s))
			mine.push_back(s);
	}
	std::sort(mine.begin(), mine.end(), newerSave);
	for (auto& p : jsonFiles(std::string(dataDir) + "/saves"))
	{
		SaveInfo s;
		if (readInfo(p, s))
		{
			s.bundled = true;
			s.detail = "Starting point" + (s.detail.empty() ? "" : ", " + s.detail);
			s.time = 0;
			bundled.push_back(s);
		}
	}
	for (auto& s : mine)
	{
		g_maxOrder = std::max(g_maxOrder, s.order);
		describeSave(s);
	}
	out.insert(out.end(), mine.begin(), mine.end());
	out.insert(out.end(), bundled.begin(), bundled.end());
	g_saveCache = out; g_cacheDir = dataDir; g_cacheNamespace = saveNamespace();
	g_cacheValid = g_orderValid = true;
	return out;
}

std::string saveNewPath()
{
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/chaotic-mw3ds-integration", 0777);
	if (!g_packRoot.empty())
	{
		mkdir("sdmc:/3ds/chaotic-mw3ds-integration/pack-save", 0777);
		mkdir(g_packRoot.c_str(), 0777);
	}
	mkdir(g_saveDir.c_str(), 0777);
	for (int i = 1; i < 1000; i++)
	{
		char path[160];
		snprintf(path, sizeof(path), "%s/save_%03d.json", g_saveDir.c_str(), i);
		struct stat st;
		if (stat(path, &st) != 0)
			return path;
	}
	return g_saveDir + "/save_999.json";
}

int uiSaveList(UiList& list, const std::vector<SaveInfo>& saves, float x, float y, float w, float h, bool keys)
{
	std::vector<std::string> rows;
	for (auto& s : saves)
		rows.push_back(s.title + "   (" + s.detail + ")");
	return uiList(list, x, y, w, h, rows, 0.45f, keys);
}
