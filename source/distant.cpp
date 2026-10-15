// Distant land: see distant.h and tools/convert/distant.py (the file layout).
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>
#include <cstdlib>
#include <cstring>
#include <string>
#include <zlib.h>

#include "distant.h"
#include "game.h"
#include "linear.h"
#include "log.h"
#include "zfile.h"
#include "datapath.h"

namespace
{
struct __attribute__((packed)) Sample { s16 h; u8 r, g, b; };
struct __attribute__((packed)) Vertex { s16 x, y, z, w; s16 u, v; u8 r, g, b, a; };

const float kCell = 8192.0f;
const float kSkirt = 400.0f;      // edges hang down this far: no cracks against the loaded cells' finer land

std::vector<Sample> s_grid;
struct BasePatch { int gx, gy; std::vector<Sample> samples; };
std::vector<BasePatch> s_basePatches;
int s_x0 = 0, s_y0 = 0, s_nx = 0, s_ny = 0, s_per = 0, s_cols = 0;
u16* s_indices = nullptr;         // shared by every cell (same layout)
u32 s_numIndices = 0;
std::vector<DistantCell> s_cells;
// Big objects per cell: where each cell's mesh starts in s_statics (the file's STAT section)
struct __attribute__((packed)) StaticVertex { s16 x, y, z; u8 r, g, b, pad; };
std::vector<u8> s_statics;
std::unordered_map<long long, size_t> s_staticAt;
struct StaticDiskEntry { u32 offset, length; };
std::unordered_map<long long, StaticDiskEntry> s_staticDiskAt;
FILE* s_staticDisk = nullptr;
std::unordered_map<long long, std::string> s_selectedStaticFiles;
std::string s_variantDir;
long long cellKey(int gx, int gy) { return ((long long)gx << 32) ^ (u32)gy; }

bool patchGrid(int gx, int gy, const std::vector<Sample>& samples, bool checkOnly = false)
{
	int cx = gx - s_x0, cy = gy - s_y0;
	int side = s_per + 1;
	if (cx < 0 || cy < 0 || cx >= s_nx || cy >= s_ny ||
		samples.size() != (size_t)side * side || s_grid.empty())
		return false;
	for (int j = 0; j < side; j++)
	{
		Sample* row = &s_grid[(cy * s_per + j) * s_cols + cx * s_per];
		const Sample* patch = &samples[j * side];
		if (checkOnly)
		{
			if (memcmp(row, patch, side * sizeof(Sample)) != 0)
				return false;
		}
		else
			memcpy(row, patch, side * sizeof(Sample));
	}
	return true;
}

void restoreBasePatches()
{
	for (const BasePatch& row : s_basePatches)
		patchGrid(row.gx, row.gy, row.samples);
	s_basePatches.clear();
}

bool openStaticSidecar(const char* dataDir, u32 expectedCrc, u32 expectedCount)
{
	char path[256];
	snprintf(path, sizeof(path), "%s/distant_statics.bin", dataDir);
	FILE* file = fopen(path, "rb");
	if (!file)
		return false;
	if (fseek(file, 0, SEEK_END) != 0)
	{
		fclose(file);
		return false;
	}
	long fileSize = ftell(file);
	if (fileSize < 12 || fseek(file, 0, SEEK_SET) != 0)
	{
		fclose(file);
		return false;
	}
	u8 header[12];
	if (fread(header, 1, sizeof(header), file) != sizeof(header) || memcmp(header, "MWS2", 4) != 0)
	{
		fclose(file);
		return false;
	}
	u32 count, crc;
	memcpy(&count, header + 4, 4);
	memcpy(&crc, header + 8, 4);
	if (crc != expectedCrc || count != expectedCount || count > 4096 || (u64)fileSize < 12ULL + 20ULL * count)
	{
		if (crc != expectedCrc)
			logf("distant: stale static sidecar; using the matching main pack");
		fclose(file);
		return false;
	}
	u32 nextOffset = 12 + 20 * count;
	std::unordered_map<long long, StaticDiskEntry> entries;
	for (u32 i = 0; i < count; i++)
	{
		u8 raw[20];
		if (fread(raw, 1, sizeof(raw), file) != sizeof(raw))
			break;
		s32 gx, gy;
		u32 offset, length, reserved;
		memcpy(&gx, raw, 4); memcpy(&gy, raw + 4, 4);
		memcpy(&offset, raw + 8, 4); memcpy(&length, raw + 12, 4);
		memcpy(&reserved, raw + 16, 4);
		if (reserved || length < 16 || length > 1024 * 1024 || offset != nextOffset
			|| (u64)offset + length > (u64)fileSize
			|| !entries.emplace(cellKey(gx, gy), StaticDiskEntry{offset, length}).second)
			break;
		nextOffset += length;
	}
	if (entries.size() != count || nextOffset != (u32)fileSize)
	{
		fclose(file);
		return false;
	}
	s_staticDisk = file;
	s_staticDiskAt = std::move(entries);
	logf("distant: indexed %lu static cells on SD (%ld KB), kept out of heap",
		(unsigned long)count, fileSize / 1024);
	return true;
}

void buildStatics(int gx, int gy, CellBatch& b)
{
	b = CellBatch();
	b.numIndices = 0;
	CpuArray<u8> cellData;
	const u8* p = nullptr;
	bool standalone = false;
	auto selected = s_selectedStaticFiles.find(cellKey(gx, gy));
	auto disk = s_staticDiskAt.find(cellKey(gx, gy));
	if (selected != s_selectedStaticFiles.end())
	{
		if (selected->second.empty()) return;  // the selected ESP set has no landmark here
		std::string path = s_variantDir + "/" + selected->second;
		FILE* file = fopen(path.c_str(), "rb");
		if (!file) return;
		if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return; }
		long size = ftell(file);
		if (size < 16 || size > 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0)
		{
			fclose(file);
			return;
		}
		cellData.resize((size_t)size);
		bool read = fread(cellData.data(), 1, cellData.size(), file) == cellData.size();
		fclose(file);
		if (!read) return;
		p = cellData.data();
		standalone = true;
	}
	else if (disk != s_staticDiskAt.end())
	{
		cellData.resize(disk->second.length);
		if (fseek(s_staticDisk, disk->second.offset, SEEK_SET) != 0
			|| fread(cellData.data(), 1, cellData.size(), s_staticDisk) != cellData.size())
			return;
		p = cellData.data();
	}
	else
	{
		auto it = s_staticAt.find(cellKey(gx, gy));
		if (it == s_staticAt.end())
			return;
		p = s_statics.data() + it->second;
	}
	u32 nv, ni;
	memcpy(&nv, p + 8, 4);
	memcpy(&ni, p + 12, 4);
	if (standalone || disk != s_staticDiskAt.end())
	{
		s32 recordGx, recordGy;
		memcpy(&recordGx, p, 4); memcpy(&recordGy, p + 4, 4);
		size_t expected = 16 + (size_t)nv * sizeof(StaticVertex)
			+ (((size_t)ni * 2 + 3) & ~(size_t)3);
		if (recordGx != gx || recordGy != gy || nv > 65535 || ni < 3 || expected != cellData.size())
			return;
	}
	const StaticVertex* sv = (const StaticVertex*)(p + 16);
	const u8* ip = p + 16 + nv * sizeof(StaticVertex);
	Vertex* v = (Vertex*)lockedLinearAlloc(nv * sizeof(Vertex));
	u16* idx = (u16*)lockedLinearAlloc(ni * sizeof(u16));
	if (!v || !idx)
	{
		if (v) lockedLinearFree(v);
		if (idx) lockedLinearFree(idx);
		return;
	}
	float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
	for (u32 k = 0; k < nv; k++)
	{
		StaticVertex s;
		memcpy(&s, sv + k, sizeof(s));
		v[k] = { s.x, s.y, s.z, 0, 0, 0, s.r, s.g, s.b, 255 };
		float wp[3] = { gx * kCell + s.x * 0.5f, gy * kCell + s.y * 0.5f, (float)s.z };
		for (int a = 0; a < 3; a++)
		{
			lo[a] = fminf(lo[a], wp[a]);
			hi[a] = fmaxf(hi[a], wp[a]);
		}
	}
	memcpy(idx, ip, ni * sizeof(u16));
	GSPGPU_FlushDataCache(v, nv * sizeof(Vertex));
	GSPGPU_FlushDataCache(idx, ni * sizeof(u16));
	b.tex = -1;
	b.flags = BATCH_TWO_SIDED;
	b.numVerts = nv;
	b.numIndices = ni;
	b.verts = v;
	b.indices = idx;
	memcpy(b.bmin, lo, sizeof(lo));
	memcpy(b.bmax, hi, sizeof(hi));
	b.posOffset[0] = gx * kCell; b.posOffset[1] = gy * kCell; b.posOffset[2] = 0.0f;
	b.posScale[0] = b.posScale[1] = 0.5f; b.posScale[2] = 1.0f;
	b.stride = CELL_VERTEX_SIZE_PACKED;
}

void freeCell(DistantCell& c)
{
	lockedLinearFree(c.batch.verts);
	if (c.statics.numIndices)
	{
		lockedLinearFree(c.statics.verts);
		lockedLinearFree(c.statics.indices);
	}
}

void buildIndices()
{
	int n = s_per + 1;
	std::vector<u16> idx;
	for (int j = 0; j < s_per; j++)
		for (int i = 0; i < s_per; i++)
		{
			u16 a = j * n + i;
			u16 q[6] = { a, (u16)(a + 1), (u16)(a + n + 1), a, (u16)(a + n + 1), (u16)(a + n) };
			idx.insert(idx.end(), q, q + 6);
		}
	// the skirt: the edge ring, then the same ring lowered
	int ring = 4 * s_per, base = n * n;
	std::vector<u16> edge;
	for (int i = 0; i < s_per; i++) edge.push_back(i);                           // bottom, left to right
	for (int j = 0; j < s_per; j++) edge.push_back(j * n + s_per);               // right, upwards
	for (int i = s_per; i > 0; i--) edge.push_back(s_per * n + i);               // top, right to left
	for (int j = s_per; j > 0; j--) edge.push_back(j * n);                       // left, downwards
	for (int k = 0; k < ring; k++)
	{
		int k1 = (k + 1) % ring;
		u16 q[6] = { edge[k], edge[k1], (u16)(base + k1), edge[k], (u16)(base + k1), (u16)(base + k) };
		idx.insert(idx.end(), q, q + 6);
	}
	s_numIndices = idx.size();
	s_indices = (u16*)lockedLinearAlloc(idx.size() * sizeof(u16));
	if (s_indices)
		memcpy(s_indices, idx.data(), idx.size() * sizeof(u16));
}

bool buildCell(int gx, int gy, DistantCell& out)
{
	int cx = gx - s_x0, cy = gy - s_y0;
	if (cx < 0 || cy < 0 || cx >= s_nx || cy >= s_ny || !s_indices)
		return false;
	int n = s_per + 1, ring = 4 * s_per;
	Vertex* v = (Vertex*)lockedLinearAlloc((n * n + ring) * sizeof(Vertex));
	if (!v)
		return false;
	float step = kCell / s_per;
	float lo = 1e9f, hi = -1e9f;
	for (int j = 0; j < n; j++)
		for (int i = 0; i < n; i++)
		{
			const Sample& s = s_grid[(cy * s_per + j) * s_cols + cx * s_per + i];
			Vertex& o = v[j * n + i];
			o = { (s16)(i * step * 2.0f), (s16)(j * step * 2.0f), s.h, 0, 0, 0, s.r, s.g, s.b, 255 };
			lo = fminf(lo, s.h);
			hi = fmaxf(hi, s.h);
		}
	int k = 0;
	auto lower = [&](int at) { Vertex o = v[at]; o.z = (s16)fmaxf(-32768.0f, o.z - kSkirt); v[n * n + k++] = o; };
	for (int i = 0; i < s_per; i++) lower(i);
	for (int j = 0; j < s_per; j++) lower(j * n + s_per);
	for (int i = s_per; i > 0; i--) lower(s_per * n + i);
	for (int j = s_per; j > 0; j--) lower(j * n);
	GSPGPU_FlushDataCache(v, (n * n + ring) * sizeof(Vertex));

	CellBatch& b = out.batch;
	b = CellBatch();
	b.tex = -1;
	b.flags = BATCH_TWO_SIDED;
	b.alphaRef = 0;
	b.numVerts = n * n + ring;
	b.numIndices = s_numIndices;
	b.verts = v;
	b.indices = s_indices;
	b.bmin[0] = gx * kCell; b.bmin[1] = gy * kCell; b.bmin[2] = lo - kSkirt;
	b.bmax[0] = b.bmin[0] + kCell; b.bmax[1] = b.bmin[1] + kCell; b.bmax[2] = hi;
	b.maxDist = 0.0f;
	b.posOffset[0] = gx * kCell; b.posOffset[1] = gy * kCell; b.posOffset[2] = 0.0f;
	b.posScale[0] = b.posScale[1] = 0.5f; b.posScale[2] = 1.0f;
	b.stride = CELL_VERTEX_SIZE_PACKED;
	out.gx = gx;
	out.gy = gy;
	buildStatics(gx, gy, out.statics);
	return true;
}
}

static std::string s_loadedFrom;

bool distantLoad(const char* dataDir)
{
	char path[256];
	snprintf(path, sizeof(path), "%s/distant.bin", dataDir);
	// the same data again (a save loaded): keep it. Reading it needs ~20 MB at once (the file, then the
	// objects copied out), which a heap fragmented by a session or two can't give.
	if (s_loadedFrom == path && !s_grid.empty())
	{
		for (auto& c : s_cells)
			freeCell(c);
		s_cells.clear();
		logf("distant: kept from the last session");
		return true;
	}
	distantFree();
	size_t size = 0;
	bool dataLinear = false;
	char* data = zreadAllPreferLinear(path, &size, &dataLinear);
	logf("distant: %lu bytes, temporary %s", (unsigned long)size, dataLinear ? "linear" : "heap");
	if (!data)
	{
		logf("distant: no %s", path);
		return false;
	}
	bool ok = size >= 24 && memcmp(data, "MWD1", 4) == 0;
	if (ok)
	{
		s32 hdr[2];
		u32 dims[3];
		memcpy(hdr, data + 4, 8);
		memcpy(dims, data + 12, 12);
		s_x0 = hdr[0]; s_y0 = hdr[1]; s_nx = dims[0]; s_ny = dims[1]; s_per = dims[2];
		s_cols = s_nx * s_per + 1;
		size_t count = (size_t)s_cols * (s_ny * s_per + 1);
		ok = s_per > 0 && s_per <= 16 && size >= 24 + count * sizeof(Sample);
		if (ok)
		{
			s_grid.resize(count);
			memcpy(s_grid.data(), data + 24, count * sizeof(Sample));
			// Recent packs keep static meshes in an indexed sidecar. Loading a
			// nearby mesh on demand saves about 9 MB of persistent heap on GOTY.
			// Older packs keep the original in-memory STAT section.
			// Big objects (older files end with the grid)
			size_t at = 24 + count * sizeof(Sample);
			bool statSection = size >= at + 8 && memcmp(data + at, "STAT", 4) == 0;
			bool indexedSection = size >= at + 12 && memcmp(data + at, "STX2", 4) == 0;
			u32 staticCount = 0, staticCrc = 0;
			if (statSection || indexedSection)
				memcpy(&staticCount, data + at + 4, 4);
			if (indexedSection)
				memcpy(&staticCrc, data + at + 8, 4);
			else if (statSection)
				staticCrc = crc32(0L, (const Bytef*)data + at + 8, size - at - 8);
			bool diskStatics = (statSection || indexedSection)
				&& openStaticSidecar(dataDir, staticCrc, staticCount);
			if (indexedSection && !diskStatics)
				logf("distant: missing or mismatched static sidecar; terrain remains available");
			if (!diskStatics && statSection)
			{
				u32 cells;
				memcpy(&cells, data + at + 4, 4);
				s_statics.assign((const u8*)data + at + 8, (const u8*)data + size);
				size_t off = 0;
				for (u32 k = 0; k < cells && off + 16 <= s_statics.size(); k++)
				{
					s32 g[2];
					u32 nv, ni;
					memcpy(g, &s_statics[off], 8);
					memcpy(&nv, &s_statics[off + 8], 4);
					memcpy(&ni, &s_statics[off + 12], 4);
					size_t len = 16 + nv * sizeof(StaticVertex) + ((ni * 2 + 3) & ~3u);
					if (off + len > s_statics.size())
						break;
					s_staticAt[cellKey(g[0], g[1])] = off;
					off += len;
				}
			}
		}
	}
	if (dataLinear) linearFree(data); else free(data);
	if (!ok)
	{
		logf("distant: bad %s", path);
		s_grid.clear();
		return false;
	}
	buildIndices();
	s_loadedFrom = path;
	logf("distant: %d x %d cells from %d %d, %d samples a side, big objects in %d cells (%u KB heap)",
		s_nx, s_ny, s_x0, s_y0, s_per,
		(int)(s_staticDisk ? s_staticDiskAt.size() : s_staticAt.size()), (unsigned)(s_statics.size() / 1024));
	return true;
}

bool distantSelect(const char* dataDir, const GameData& game)
{
	// distantLoad keeps its grid across save reloads. Restore the last selected
	// cells before checking this pack's baseline, without retaining a second grid.
	restoreBasePatches();
	s_selectedStaticFiles.clear();
	s_variantDir = dataDir;
	for (const auto& choice : game.distantStaticFiles)
	{
		int gx, gy;
		char extra;
		if (sscanf(choice.first.c_str(), "%d,%d%c", &gx, &gy, &extra) != 2)
		{
			logf("distant: invalid static profile cell %s", choice.first.c_str());
			return false;
		}
		const std::string& name = choice.second;
		if (!name.empty())
		{
			if (name.size() > 80 || name.rfind("distant_static_v_", 0) != 0 ||
				name.size() < 5 || name.substr(name.size() - 4) != ".bin" ||
				!std::all_of(name.begin(), name.end(), [](char c) {
					return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
				}))
			{
				logf("distant: invalid static profile file %s", name.c_str());
				return false;
			}
			std::string path = s_variantDir + "/" + name;
			FILE* file = fopen(path.c_str(), "rb");
			if (!file)
			{
				logf("distant: missing required static profile %s", path.c_str());
				return false;
			}
			long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
			u8 header[16] = {};
			bool valid = size >= 16 && size <= 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0
				&& fread(header, 1, sizeof(header), file) == sizeof(header);
			if (valid)
			{
				s32 recordGx, recordGy;
				u32 nv, ni;
				memcpy(&recordGx, header, 4); memcpy(&recordGy, header + 4, 4);
				memcpy(&nv, header + 8, 4); memcpy(&ni, header + 12, 4);
				valid = recordGx == gx && recordGy == gy && nv <= 65535 && ni >= 3 &&
					16ULL + (u64)nv * sizeof(StaticVertex) + (((u64)ni * 2 + 3) & ~3ULL) == (u64)size;
			}
			fclose(file);
			if (!valid)
			{
				logf("distant: invalid static profile %s", path.c_str());
				return false;
			}
		}
		s_selectedStaticFiles[cellKey(gx, gy)] = name;
	}
	if (!s_selectedStaticFiles.empty())
		logf("distant: selected %lu modular static cells", (unsigned long)s_selectedStaticFiles.size());
	if (!game.distantTerrainFiles.empty())
	{
		if (s_grid.empty() || game.distantVariants) return false;
		struct SelectedLand { int gx, gy; std::vector<Sample> base, selected; };
		std::vector<SelectedLand> selectedLand;
		const size_t samples = (s_per + 1) * (s_per + 1);
		for (const auto& choice : game.distantTerrainFiles)
		{
			int gx, gy; char extra;
			if (sscanf(choice.first.c_str(), "%d,%d%c", &gx, &gy, &extra) != 2) return false;
			const std::string path = shardedPath(dataDir, "land", choice.second);
			FILE* file = fopen(path.c_str(), "rb");
			if (!file) { logf("distant: missing baked land patch %s", path.c_str()); return false; }
			auto invalidLand = [&]() {
				logf("distant: invalid baked land patch %s", path.c_str()); fclose(file); return false;
			};
			long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
			u8 header[28];
			if (size != (long)(sizeof(header) + samples * sizeof(Sample) * 2) || fseek(file, 0, SEEK_SET) != 0
				|| fread(header, 1, sizeof(header), file) != sizeof(header) || memcmp(header, "MWLP", 4)) return invalidLand();
			u32 version, per, bytes, checksum; s32 x, y;
			memcpy(&version, header + 4, 4); memcpy(&x, header + 8, 4); memcpy(&y, header + 12, 4);
			memcpy(&per, header + 16, 4); memcpy(&bytes, header + 20, 4); memcpy(&checksum, header + 24, 4);
			if (version != 1 || x != gx || y != gy || per != (u32)s_per || bytes != samples * sizeof(Sample)) return invalidLand();
			SelectedLand row{gx, gy, std::vector<Sample>(samples), std::vector<Sample>(samples)};
			if (fread(row.base.data(), sizeof(Sample), samples, file) != samples
				|| fread(row.selected.data(), sizeof(Sample), samples, file) != samples) return invalidLand();
			uLong crc = crc32(0, (const Bytef*)row.base.data(), bytes);
			crc = crc32(crc, (const Bytef*)row.selected.data(), bytes);
			if (crc != checksum || !patchGrid(gx, gy, row.base, true)) return invalidLand();
			fclose(file);
			selectedLand.push_back(std::move(row));
		}
		for (auto& row : selectedLand)
		{
			patchGrid(row.gx, row.gy, row.selected);
			s_basePatches.push_back({row.gx, row.gy, std::move(row.base)});
		}
		logf("distant: selected %lu baked land source cells", (unsigned long)selectedLand.size());
	}
	if (!game.distantVariants)
		return true;
	char path[256];
	snprintf(path, sizeof(path), "%s/distant_variants.bin", dataDir);
	FILE* file = fopen(path, "rb");
	if (!file)
	{
		logf("distant: missing required variant sidecar %s", path);
		return false;
	}
	auto invalid = [&](const char* reason) {
		logf("distant: invalid variant sidecar (%s)", reason);
		fclose(file);
		return false;
	};
	if (s_grid.empty())
		return invalid("missing distant grid");
	if (fseek(file, 0, SEEK_END) != 0)
		return invalid("seek");
	long size = ftell(file);
	if (size < 32 || size > 32 * 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0)
		return invalid("size");
	u8 header[32];
	if (fread(header, 1, sizeof(header), file) != sizeof(header) || memcmp(header, "MWDV", 4) != 0)
		return invalid("header");
	u32 version, nx, ny, per, count;
	s32 x0, y0;
	memcpy(&version, header + 4, 4);
	memcpy(&x0, header + 8, 4); memcpy(&y0, header + 12, 4);
	memcpy(&nx, header + 16, 4); memcpy(&ny, header + 20, 4);
	memcpy(&per, header + 24, 4); memcpy(&count, header + 28, 4);
	if (version != 1 || s_nx < 8 || s_ny < 8 ||
		x0 != s_x0 + 4 || y0 != s_y0 + 4 ||
		nx != (u32)(s_nx - 8) || ny != (u32)(s_ny - 8) || per != (u32)s_per ||
		count > 4096)
		return invalid("grid mismatch");
	const size_t samplesPerCell = (s_per + 1) * (s_per + 1);
	std::unordered_map<long long, std::string> selectedFiles;
	for (const auto& cell : game.cells)
		if (!cell.interior)
			selectedFiles[cellKey(cell.gx, cell.gy)] =
				cell.geometryFile.empty() ? cell.file : cell.geometryFile;
	struct Row { int gx, gy; std::vector<Sample> base, selected; };
	std::vector<Row> rows;
	rows.reserve(count);
	std::unordered_set<long long> seen;
	for (u32 k = 0; k < count; k++)
	{
		u8 rowHeader[12];
		if (fread(rowHeader, 1, sizeof(rowHeader), file) != sizeof(rowHeader))
			return invalid("short row");
		s32 gx, gy;
		u32 alternatives;
		memcpy(&gx, rowHeader, 4); memcpy(&gy, rowHeader + 4, 4);
		memcpy(&alternatives, rowHeader + 8, 4);
		if (alternatives > 1024 || !seen.insert(cellKey(gx, gy)).second)
			return invalid("duplicate or oversized row");
		Row row{gx, gy, std::vector<Sample>(samplesPerCell), {}};
		if (fread(row.base.data(), sizeof(Sample), samplesPerCell, file) != samplesPerCell ||
			!patchGrid(gx, gy, row.base, true))
			return invalid("stale baseline");
		std::unordered_set<std::string> names;
		auto selected = selectedFiles.find(cellKey(gx, gy));
		for (u32 i = 0; i < alternatives; i++)
		{
			u8 length = 0;
			char name[81] = {};
			if (fread(&length, 1, 1, file) != 1 || !length || length > 80 ||
				fread(name, 1, length, file) != length || !names.insert(name).second)
				return invalid("file name");
			std::vector<Sample> patch(samplesPerCell);
			if (fread(patch.data(), sizeof(Sample), samplesPerCell, file) != samplesPerCell)
				return invalid("short samples");
			if (selected != selectedFiles.end() && selected->second == name)
				row.selected = std::move(patch);
		}
		rows.push_back(std::move(row));
	}
	if (ftell(file) != size)
		return invalid("trailing bytes");
	fclose(file);
	int changed = 0;
	for (auto& row : rows)
	{
		if (!row.selected.empty())
		{
			patchGrid(row.gx, row.gy, row.selected);
			changed++;
		}
		s_basePatches.push_back({row.gx, row.gy, std::move(row.base)});
	}
	logf("distant: selected %d of %lu modular terrain cells", changed, (unsigned long)rows.size());
	return true;
}

void distantFree()
{
	s_loadedFrom.clear();
	s_basePatches.clear();
	for (auto& c : s_cells)
		freeCell(c);
	s_cells.clear();
	s_statics.clear();
	s_statics.shrink_to_fit();
	s_staticAt.clear();
	if (s_staticDisk)
		fclose(s_staticDisk);
	s_staticDisk = nullptr;
	s_staticDiskAt.clear();
	s_selectedStaticFiles.clear();
	s_variantDir.clear();
	if (s_indices)
		lockedLinearFree(s_indices);
	s_indices = nullptr;
	s_grid.clear();
	s_grid.shrink_to_fit();
}

void distantUpdate(int gx, int gy, int radius)
{
	if (s_grid.empty())
		return;
	// free what is out of reach
	for (size_t i = 0; i < s_cells.size();)
		if (abs(s_cells[i].gx - gx) > radius + 1 || abs(s_cells[i].gy - gy) > radius + 1)
		{
			freeCell(s_cells[i]);
			s_cells[i] = s_cells.back();
			s_cells.pop_back();
		}
		else
			i++;
	// Build nearby terrain first. The old north-west-to-south-east scan could
	// leave the mountain directly behind the next street cell absent for several
	// frames while farther corners were already resident.
	int built = 0;
	for (int ring = 0; ring <= radius && built < 4; ring++)
		for (int dy = -ring; dy <= ring && built < 4; dy++)
		for (int dx = -ring; dx <= ring && built < 4; dx++)
		{
			if (std::max(abs(dx), abs(dy)) != ring)
				continue;
			bool have = false;
			for (auto& c : s_cells)
				have |= c.gx == gx + dx && c.gy == gy + dy;
			DistantCell c;
			if (!have && buildCell(gx + dx, gy + dy, c))
			{
				s_cells.push_back(c);
				built++;
			}
		}
}

const std::vector<DistantCell>& distantCells()
{
	return s_cells;
}
