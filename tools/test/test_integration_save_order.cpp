#include <filesystem>
#include <fstream>
#include <cassert>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#endif
#include "../../source/saves.cpp"
#ifdef _WIN32
#undef mkdir
#endif

// This unit exercises save metadata, not the rendering entry point in saves.cpp.
int uiList(UiList&, float, float, float, float, const std::vector<std::string>&, float, bool) { return -1; }

int main(int argc, char** argv)
{
	assert(argc == 2);
	std::filesystem::path root(argv[1]);
	assert(!std::filesystem::exists(root));
	std::filesystem::create_directories(root / "saves");
	std::filesystem::create_directories(root / "data/saves");
	g_saveDir = (root / "saves").generic_string(); g_autosavePath = (root / "auto.json").generic_string();
	auto make = [&](const char* name) { std::string p = (root / "saves" / name).generic_string(); std::ofstream(p) << "{}"; return p; };
	const auto first = make("one.json"), second = make("two.json");
	const auto data = (root / "data").generic_string();
	writeSaveMeta(first.c_str(), "Tester", "Balmora", 1, 4000000000000ULL);
	writeSaveMeta(second.c_str(), "Tester", "Vivec", 1, 3000000000000ULL);
	assert(savesList(data.c_str())[0].path == second); // Clock moved backward.
	SaveInfo info; assert(readInfo(second, info) && info.order == 2);
	writeSaveMeta(second.c_str(), "Tester", "Vivec", 1, 2900000000000ULL);
	assert(readInfo(second, info) && info.order == 3); // Overwrite cannot lower the counter.
	std::ofstream(g_autosavePath) << "{}";
	writeSaveMeta(g_autosavePath.c_str(), "Tester", "Seyda Neen", 1, 2800000000000ULL);
	assert(savesList(data.c_str())[0].path == g_autosavePath); // Our combined list retains newest autosave semantics.
	std::ofstream(first + ".meta") << "Legacy\tBalmora\t1\t4100000000000\n";
	assert(readInfo(first, info) && info.order == 0 && info.title == "Legacy - Balmora");
	assert(savesList(data.c_str())[0].path == g_autosavePath);
	std::puts("PASS: clock reset, repeated overwrite, combined autosave ordering, legacy metadata");
}
