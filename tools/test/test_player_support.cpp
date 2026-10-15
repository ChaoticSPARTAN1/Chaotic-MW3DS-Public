#include "session.h"
#include <cmath>
#include <cstdio>
#undef rename
#include <filesystem>

static int checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { std::printf("FAIL: %s\n", #condition); return 1; } } while (0)
template<class T> static void put(FILE* file, T value) { fwrite(&value, sizeof(value), 1, file); }

// Tiny exterior cells with no assets. The west cell's floor extends into the
// east cell, as large placed meshes do in the actual world.
static bool writeCell(const std::string& path, float left)
{
	FILE* file = fopen(path.c_str(), "wb");
	if (!file) return false;
	fwrite("MWC1", 1, 4, file);
	put(file, u32(4)); put(file, u32(0));
	for (int i = 0; i < 5; ++i) put(file, 0.0f); // spawn and view
	for (int i = 0; i < 8; ++i) put(file, u8(0));
	put(file, 0.0f); // fog density
	for (int i = 0; i < 7; ++i) put(file, 0.0f); // exterior extension
	put(file, u32(0)); put(file, u32(0)); // textures, render batches
	put(file, u32(4));
	for (float value : { left, 3900.0f, 1000.0f, 1000.0f, 3900.0f, 1000.0f,
		1000.0f, 4300.0f, 1000.0f, left, 4300.0f, 1000.0f }) put(file, value);
	put(file, u32(2));
	for (u32 value : { 0u, 1u, 2u, 0u, 2u, 3u }) put(file, value);
	for (float value : { -2000.0f, 3000.0f, 8192.0f }) put(file, value);
	put(file, u32(1)); put(file, u32(1)); // collision grid
	for (u32 value : { 0u, 2u, 0u, 1u }) put(file, value); // starts, triangle IDs
	put(file, u32(0)); put(file, u32(0)); put(file, u32(0)); // actors, doors, sky
	return fclose(file) == 0;
}

int main()
{
	const std::string data = "build/player-support-fixture";
	std::filesystem::create_directories(data + "/cells");
	CHECK(writeCell(data + "/cells/support_here.cel", 650.0f));
	CHECK(writeCell(data + "/cells/support_west.cel", 0.0f));
	Session session;
	World& world = session.w;
	world.dataDir = data.c_str();
	world.cells.resize(2);
	for (int i = 0; i < 2; ++i)
	{
		auto& cell = world.cells[i];
		cell.file = cell.geometryFile = i ? "support_west" : "support_here";
		cell.name = cell.file;
		cell.interior = false;
		cell.gx = -i; cell.gy = 0;
		cell.refsLoaded = true;
		world.gridIndex[(long long)(uint64_t(uint32_t(cell.gx)) << 32)] = i;
	}
	auto* here = new LoadedCell();
	here->index = 0;
	CHECK(cellLoad(here->cell, data.c_str(), "support_here.cel", world.textures));
	world.loaded.push_back(here);
	world.cells[0].live = here;
	world.current = 0;
	for (int& attribute : world.stats.attributes) attribute = 100;
	for (int& skill : world.stats.skills) skill = 100;
	Player& player = world.player;
	player.feet[0] = 640; player.feet[1] = 4096; player.feet[2] = 1000;
	player.yaw = -1.57079632679f;
	player.onGround = player.fits = true;
	PlayerInput input = {};
	input.moveY = 1; input.fast = true;
	session.update(input, 0.1f);
	CHECK(world.cells[1].live != nullptr);
	CHECK(player.feet[0] < 635);
	CHECK(player.onGround && std::fabs(player.feet[2] - 1000) < 0.1f);

	// With all geometry loaded, walking off the actual edge still starts a fall.
	player.feet[0] = 10; player.feet[2] = 1000; player.vz = 0; player.onGround = true;
	session.update(input, 0.1f);
	CHECK(!player.onGround && player.vz < 0 && player.feet[2] < 1000);
	player.feet[0] = 500; player.feet[2] = 1000; player.vz = 0; player.onGround = true;
	input.jump = true;
	session.update(input, 0.1f);
	CHECK(!player.onGround && player.vz > 0 && player.feet[2] > 1000);
	std::printf("PASS: %d player support checks\n", checks);
}
