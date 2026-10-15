#include "session.h"
#include "log.h"
#include <cstdio>

static int checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { std::printf("FAIL: %s\n", #condition); return 1; } } while (0)

int main()
{
	LoadedCell cell;
	Session session;
	World& world = session.w;
	world.cells.resize(1);
	world.cells[0].name = "Idle flyer fixture";
	world.cells[0].file = "idle_flyer_fixture";
	world.cells[0].interior = true;
	world.cells[0].live = &cell;
	world.current = cell.index = 0;
	CollisionMesh& floor = cell.cell.collision;
	floor.verts = { -1000, -1000, 0, 1000, -1000, 0, 0, 1000, 0 };
	floor.tris = { 0, 1, 2 };
	floor.originX = floor.originY = -1000;
	floor.cellSize = 2000; floor.nx = floor.ny = 1;
	floor.cellStart = { 0, 1 }; floor.cellTris = { 0 }; floor.stamp = { 0 };
	world.game.actors.resize(1);
	world.game.actors[0].creature = true;
	world.game.actors[0].afloat = 0x20;
	world.refs.emplace_back();
	Ref& flyer = world.refs.back();
	flyer.id = flyer.idLower = "idle flyer";
	flyer.type = "CREA"; flyer.actor = flyer.cell = flyer.cellActor = 0;
	flyer.pos[0] = flyer.pos[1] = 0; flyer.pos[2] = -37;
	flyer.health = flyer.healthMax = 50;
	flyer.hasBox = true;
	flyer.boxStart[0] = flyer.boxStart[1] = -22;
	flyer.boxStart[2] = 0;
	flyer.boxStart[3] = flyer.boxStart[4] = 22;
	flyer.boxStart[5] = 140;
	flyer.fitBox();
	cell.cell.actors.resize(1);
	cell.cell.actors[0].pos[2] = -37;
	world.loadedActors.push_back(0);
	logInit();
	// An absent streamed mesh must not move an idle flyer or apply gravity.
	session.actorGravity(0.1f);
	CHECK(flyer.pos[2] == -37);
	// Terrain arrives around a live, stationary creature with a small overlap.
	world.loaded.push_back(&cell);
	flyer.floorCheck = 0;
	session.actorGravity(0.1f);
	CHECK(flyer.pos[2] >= 0 && flyer.pos[2] <= 3);
	CHECK(flyer.boxMin[2] == flyer.pos[2]);
	CHECK(cell.cell.actors[0].pos[2] == flyer.pos[2]);
	CHECK(flyer.health == 50 && !flyer.dead && !flyer.falling);
	// Ordinary flight above terrain must retain its altitude and health.
	flyer.pos[2] = 200; flyer.floorCheck = 0;
	for (int frame = 0; frame < 30; ++frame) session.actorGravity(0.1f);
	CHECK(flyer.pos[2] == 200);
	CHECK(flyer.health == 50 && !flyer.falling);
	// A distant surface above the creature is not a short overlap correction.
	flyer.pos[2] = -80; flyer.floorCheck = 0;
	session.actorGravity(0.1f);
	CHECK(flyer.pos[2] == -80);
	// Dead flyers still fall and land through the ordinary gravity path.
	flyer.pos[2] = 200; flyer.floorCheck = 0; flyer.dead = true; flyer.health = 0;
	session.actorGravity(0.1f);
	CHECK(flyer.falling && flyer.pos[2] < 200 && flyer.pos[2] > 0);
	for (int frame = 0; frame < 30; ++frame) session.actorGravity(0.1f);
	CHECK(!flyer.falling && flyer.pos[2] == 0);
	CHECK(flyer.health == 0);
	// The existing small-overlap correction for grounded actors is preserved.
	flyer.dead = false; flyer.type = "NPC_"; flyer.pos[2] = -37; flyer.floorCheck = 0;
	world.game.actors[0].creature = false; world.game.actors[0].afloat = 0;
	session.actorGravity(0.1f);
	CHECK(flyer.pos[2] == 0);
	world.loaded.clear(); world.cells[0].live = nullptr;
	logExit();
	std::printf("PASS: %d idle flyer floor checks\n", checks);
}
