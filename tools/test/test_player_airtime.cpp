#include "session.h"
#include "log.h"
#include <cstdio>

static int checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { std::printf("FAIL: %s\n", #condition); return 1; } } while (0)

int main()
{
	Session session;
	World& world = session.w;
	world.cells.resize(1);
	world.cells[0].name = "Airtime fixture";
	world.cells[0].file = "airtime_fixture";
	world.current = 0;
	LoadedCell cell;
	cell.index = 0;
	CollisionMesh& floor = cell.cell.collision;
	floor.verts = { -1000, -1000, 0, 1000, -1000, 0, 0, 1000, 0 };
	floor.tris = { 0, 1, 2 };
	floor.originX = floor.originY = -1000;
	floor.cellSize = 2000; floor.nx = floor.ny = 1;
	floor.cellStart = { 0, 1 }; floor.cellTris = { 0 }; floor.stamp = { 0 };
	world.cells[0].live = &cell;
	world.loaded.push_back(&cell);
	Player& player = world.player;
	player.feet[0] = player.feet[1] = 0; player.feet[2] = 100;
	player.vz = -355;
	logInit();
	// Each one-second actor probe sees air. Real ground contacts occur between
	// probes, so none of these airborne intervals lasts even one second.
	for (int frame = 0; frame < 24; ++frame)
	{
		player.onGround = frame % 8 == 3;
		session.monitorActors(0.125f);
	}
	CHECK(session.playerAirT < 1.0f);
	CHECK(!session.toldFall);
	// An uninterrupted fall must still report after three seconds.
	player.onGround = false;
	for (int frame = 0; frame < 25; ++frame) session.monitorActors(0.125f);
	CHECK(session.playerAirT >= 3.0f);
	CHECK(session.toldFall);
	// A landing resets both states immediately, between actor probes.
	player.onGround = true; session.monitorActors(0.125f);
	CHECK(session.playerAirT == 0);
	CHECK(!session.toldFall);
	player.onGround = false; session.monitorActors(0.125f);
	player.levitate = 10; session.monitorActors(0.125f);
	CHECK(session.playerAirT == 0);
	player.levitate = 0; player.swimming = true; session.monitorActors(0.125f);
	CHECK(session.playerAirT == 0);
	// Missing all floor support is still reported without waiting three seconds.
	world.loaded.clear(); player.swimming = false;
	session.monitorTimer = 0.875f; session.monitorActors(0.125f);
	CHECK(session.toldFall && session.playerAirT < 1.0f);
	logExit();
	std::printf("PASS: %d player airtime checks\n", checks);
}
