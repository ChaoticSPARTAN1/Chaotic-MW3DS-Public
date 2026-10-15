#include "session.h"
#include <cstdio>

static int checks = 0;
#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL: %s\n", #condition); return 1; } ++checks; } while (0)

int main()
{
	Session session;
	World& w = session.w;
	LoadedCell live;
	w.cells.resize(2);
	w.cells[0].file = "synthetic_live";
	w.cells[0].live = &live;
	w.cells[1].file = "synthetic_evicted";
	w.cells[1].refsLoaded = true;
	w.cells[1].refBase = 1;
	w.cells[1].refCount = 2;
	w.current = 0;
	w.refs.resize(3);
	for (int i = 0; i < 3; ++i)
	{
		w.refs[i].id = w.refs[i].idLower = "synthetic_owner_" + std::to_string(i);
		w.refs[i].type = "ACTI";
		w.refs[i].cell = i ? 1 : 0;
		w.refs[i].baseHash = w.refHash(i);
	}
	session.loopSounds.push_back({0, "kept_loop", -1, 1, 1});
	session.loopSounds.push_back({1, "evicted_loop", -1, 1, 1});
	session.loopSounds.push_back({2, "evicted_loop_2", -1, 1, 1});
	session.scriptSounds.push_back({0, "kept_one_shot", 100});
	session.scriptSounds.push_back({1, "evicted_one_shot", 100});
	w.evictCell(1);
	CHECK(w.refs.size() == 1);
	CHECK(session.loopSounds.size() == 1);
	CHECK(session.loopSounds[0].ref == 0);
	CHECK(session.scriptSounds.size() == 1);
	CHECK(session.scriptSounds[0].ref == 0);
	// Reusing the numeric slot must not transfer old sound ownership.
	w.refs.emplace_back();
	w.refs[1].id = w.refs[1].idLower = "synthetic_replacement";
	w.refs[1].cell = 0;
	CHECK(w.active(1));
	CHECK(!session.soundPlaying(1, "evicted_loop"));
	CHECK(!session.soundPlaying(1, "evicted_one_shot"));
	CHECK(session.soundPlaying(0, "kept_loop"));
	CHECK(!w.active(-1));
	CHECK(!w.active(10000));
	w.refs[1].at = 9;
	CHECK(!w.active(1));
	w.refs[1].at = -1;
	w.refs[1].cell = 9;
	CHECK(!w.active(1));
	w.refs[1].cell = -1;
	CHECK(!w.active(1));
	w.refs.clear();
	CHECK(!w.active(0));
	std::printf("PASS: %d reference/sound lifetime checks\n", checks);
	return 0;
}
