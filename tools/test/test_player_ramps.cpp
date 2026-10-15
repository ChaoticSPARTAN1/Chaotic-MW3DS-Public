#include "player.h"
#include <cmath>
#include <cstdio>

// Host collision arrays use the regular heap.
size_t cpuLinearAllocationBytes(const void*) { return 0; }
static int checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { std::printf("FAIL: %s\n", #condition); return 1; } } while (0)

static void ramp(Cell& cell)
{
	auto& m = cell.collision;
	// A walkable 42-degree ramp joins two flat floors. The crest reproduced
	// the actual Walker ramp failure without depending on private game assets.
	m.verts = { -1000,-1000,0, 0,-1000,0, 0,1000,0, -1000,1000,0,
		350,-1000,320, 350,1000,320, 2000,-1000,320, 2000,1000,320 };
	m.tris = { 0,1,2, 0,2,3, 1,4,5, 1,5,2, 4,6,7, 4,7,5 };
	m.originX = m.originY = -1000;
	m.cellSize = 4000; m.nx = m.ny = 1;
	m.cellStart = { 0,6 }; m.cellTris = { 0,1,2,3,4,5 };
	m.stamp = { 0,0,0,0,0,0 };
}

int main()
{
	Cell cell; ramp(cell);
	Scene scene; scene.cells.push_back(&cell); scene.here = &cell;
	PlayerInput input = {}; input.fast = true; input.moveY = 1;
	for (float dt : { 1.0f / 30.0f, 0.1f })
	for (float speed : { 200.0f, 550.0f })
	{
		Player player = {};
		float eye[3] = { -10,0,PLAYER_EYE_HEIGHT };
		playerSpawn(player, scene, eye, 1.57079632679f, 0);
		player.runSpeed = speed;
		bool supported = true;
		for (int frame = 0; frame < 300 && player.feet[0] < 500; ++frame)
		{
			playerUpdate(player, scene, input, dt);
			float floor;
			if (!collisionFloor(cell.collision, player.feet[0], player.feet[1], 340, -50, &floor)
				|| player.feet[2] < floor - 1) supported = false;
		}
		CHECK(supported);
		CHECK(player.feet[0] >= 500 && player.onGround && std::fabs(player.feet[2] - 320) < 0.1f);

		player.yaw = -1.57079632679f;
		for (int frame = 0; frame < 300 && player.feet[0] > -100; ++frame)
			playerUpdate(player, scene, input, dt);
		CHECK(player.feet[0] <= -100 && player.onGround && std::fabs(player.feet[2]) < 0.1f);
	}

	Player player = {};
	float edge[3] = { 1995,0,320 + PLAYER_EYE_HEIGHT };
	playerSpawn(player, scene, edge, 1.57079632679f, 0);
	playerUpdate(player, scene, input, 0.1f);
	CHECK(!player.onGround && player.vz < 0 && player.feet[2] < 320);

	float takeoff[3] = { -150,0,PLAYER_EYE_HEIGHT };
	playerSpawn(player, scene, takeoff, 1.57079632679f, 0);
	input.jump = true;
	playerUpdate(player, scene, input, 0.1f);
	CHECK(!player.onGround && player.vz > 0 && player.feet[2] > 0);
	input.jump = false;

	// A ceiling only 100 units above the ramp blocks ascent; stepping must
	// respect headroom rather than carrying the player through that ceiling.
	auto& m = cell.collision;
	m.verts.insert(m.verts.end(), { 0,-1000,100, 2000,-1000,100, 2000,1000,100, 0,1000,100 });
	m.tris.insert(m.tris.end(), { 8,9,10, 8,10,11 });
	m.cellStart = { 0,8 }; m.cellTris = { 0,1,2,3,4,5,6,7 }; m.stamp = { 0,0,0,0,0,0,0,0 };
	float below[3] = { -100,0,PLAYER_EYE_HEIGHT };
	playerSpawn(player, scene, below, 1.57079632679f, 0);
	CHECK(player.fits);
	for (int frame = 0; frame < 30; ++frame) playerUpdate(player, scene, input, 0.1f);
	CHECK(player.feet[0] < 0 && player.feet[2] < 1);
	std::printf("PASS: %d player ramp checks\n", checks);
}
