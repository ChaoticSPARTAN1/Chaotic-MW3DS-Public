#include "session.h"
#include "linear.h"
#include "log.h"
#include <cstdio>

static int checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { std::printf("FAIL: %s\n", #condition); return 1; } } while (0)

int main()
{
	const size_t before = linearSpaceFree();
	Session session;
	World& world = session.w;
	world.cells.resize(1);
	world.cells[0].name = "Resident fixture";
	world.cells[0].file = "resident_owned";
	world.current = 0;
	LoadedCell cell;
	cell.index = 0;
	world.cells[0].live = &cell;
	cell.cell.batches.resize(1);
	cell.actors.actors.resize(1);
	cell.actors.actors[0].meshes.resize(1);
	world.loaded.push_back(&cell);
	C3D_Tex shared = {};
	FpPiece arms, human;
	arms.textures.push_back(&shared);
	session.vm.pieces["arms"] = &arms;
	session.body.textures.push_back(&shared);
	cell.cell.textures.push_back(&shared);
	session.skyTextures["shared"] = &shared;
	// Human body meshes alias the cached piece's GPU allocation.
	human.bytes = 96 * 1024;
	void* humanBuffer = linearAlloc(human.bytes);
	session.body.pieces["human"] = &human;
	session.body.set.bytes = human.bytes;
	session.mapLoaded = true;
	session.mapTex.size = 64 * 1024;
	session.mapTex.data = linearAlloc(session.mapTex.size);
	CHECK(humanBuffer && session.mapTex.data);
	logInit();
	for (unsigned visit = 1; visit <= 10; ++visit)
	{
		CellBatch& batch = cell.cell.batches[0];
		ActorMesh& actor = cell.actors.actors[0].meshes[0];
		linearFree(batch.verts); linearFree(actor.verts); linearFree(shared.data);
		batch.stride = 16; batch.numVerts = visit * 16384;
		cell.cell.geometryBytes = batch.numVerts * batch.stride;
		batch.verts = linearAlloc(cell.cell.geometryBytes);
		actor.numVerts = visit * 8192;
		cell.actors.bytes = actor.numVerts * 24;
		actor.verts = linearAlloc(cell.actors.bytes);
		shared.size = visit * 128 * 1024;
		shared.data = linearAlloc(shared.size);
		CHECK(batch.verts && actor.verts && shared.data);
		session.monitorCellChanged();
		// Growing live geometry, actors and shared textures leave the residual
		// unchanged. Counting the same shared texture twice would increase it.
		const auto& samples = session.cellMemory["resident_owned"];
		CHECK(samples.back() == samples.front());
	}
	CHECK(session.cellMemory["resident_owned"].front() == before / 1024);
	world.cells[0].file = "resident_lost";
	for (unsigned visit = 1; visit <= 10; ++visit)
	{
		// A cache entry with no live cell, body, sky or first-person owner is not
		// legitimate retained scene memory, even though cache.bytes includes it.
		auto* orphan = new TextureCache::Entry();
		orphan->ok = true; orphan->refs = 1;
		orphan->tex.size = 128 * 1024;
		orphan->tex.data = linearAlloc(orphan->tex.size);
		CHECK(orphan->tex.data);
		world.textures.entries[std::to_string(visit)] = orphan;
		world.textures.bytes += orphan->tex.size;
		session.monitorCellChanged();
		CHECK(session.cellMemory["resident_lost"].back() == before / 1024 - visit * 128);
	}
	logExit();
	for (auto& row : world.textures.entries) { linearFree(row.second->tex.data); delete row.second; }
	world.textures.entries.clear(); world.textures.bytes = 0;
	linearFree(cell.cell.batches[0].verts);
	linearFree(cell.actors.actors[0].meshes[0].verts);
	linearFree(shared.data); linearFree(humanBuffer); linearFree(session.mapTex.data);
	world.loaded.clear();
	session.vm.pieces.clear(); session.body.pieces.clear(); session.skyTextures.clear();
	CHECK(linearSpaceFree() == before);
	std::printf("PASS: %d resident ownership checks\n", checks);
}
