#include "session.h"
#include <cmath>
#include <cstdio>
#include <cstring>

struct WanderFixture
{
	LoadedCell loaded;
	Session session;
	WanderFixture()
	{
		World& w = session.w;
		w.cells.resize(1); w.current = loaded.index = 0;
		w.cells[0].interior = true; w.cells[0].live = &loaded; w.loaded.push_back(&loaded);
		w.game.actors.resize(1); w.game.actors[0].wander = 1000;
		w.refs.emplace_back(); Ref& r = w.refs[0];
		r.type = "NPC_"; r.actor = r.anim = r.cell = 0;
		r.pos[0] = -22; r.rot[2] = 1.570796327f;
		r.wandering = true; r.wanderTimer = 30; r.wanderCheck = 1;
		r.wanderFrom[0] = -22; r.wanderTo[0] = 500; r.path.push_back(0);
		w.pathPoints.resize(1); w.pathPoints[0].cell = 0; w.pathPoints[0].pos[0] = 500;
		loaded.actors.skeletons.resize(1);
		Skeleton& sk = loaded.actors.skeletons[0]; sk.groups.resize(2); sk.numIdle = 1;
		std::strcpy(sk.groups[0].name, "Idle"); std::strcpy(sk.groups[1].name, "WalkForward");
		sk.groups[0].stop = sk.groups[1].stop = 1;
		loaded.actors.actors.resize(1); Actor& a = loaded.actors.actors[0];
		a.skeleton = a.ref = 0; a.group = 1; a.mode = ANIM_LOOP;
		CollisionMesh& m = loaded.cell.collision;
		m.verts = { -2000,-2000,0, 2000,-2000,0, 2000,2000,0, -2000,2000,0,
			0,-2000,0, 0,2000,0, 0,2000,1000, 0,-2000,1000 };
		m.tris = { 0,1,2, 0,2,3, 4,5,6, 4,6,7 };
		m.originX = m.originY = -2000; m.cellSize = 4000; m.nx = m.ny = 1;
		m.cellStart = { 0,4 }; m.cellTris = { 0,1,2,3 }; m.stamp = { 0,0,0,0 };
	}
	void removeWall()
	{
		auto& m = loaded.cell.collision;
		m.tris.resize(6); m.cellStart = { 0,2 }; m.cellTris = { 0,1 }; m.stamp = { 0,0 };
	}
	~WanderFixture() { session.w.loaded.clear(); session.w.cells[0].live = nullptr; }
};

int main()
{
	int checks = 0, failures = 0;
	auto check = [&](bool okay, const char* name, float dt) {
		++checks; if (!okay) ++failures;
		std::printf("%s dt %.4f: %s\n", okay ? "PASS" : "FAIL", dt, name);
	};
	for (float dt : { 1.0f / 60, 1.0f / 30, 0.1f })
	{
		WanderFixture f; Session& s = f.session; Ref& r = s.w.refs[0]; Actor& a = f.loaded.actors.actors[0];
		s.npcWander(0, dt);
		check(std::fabs(r.pos[0] + 22) < 0.01f && a.mode == ANIM_IDLE && a.group == 0,
			"blocked path stops the walk cycle on this frame", dt);
		check(r.wandering && !r.path.empty() && r.wanderCheck < 1,
			"blocked animation keeps the normal path retry", dt);
		for (int i = 0; i < (int)(0.4f / dt); ++i) s.npcWander(0, dt);
		check(std::fabs(r.pos[0] + 22) < 0.01f && a.mode == ANIM_IDLE,
			"blocked retries do not walk in place or cross the wall", dt);
		f.removeWall(); s.npcWander(0, dt);
		check(r.pos[0] > -22 && a.mode == ANIM_LOOP && a.group == 1,
			"removing the obstruction resumes movement and its walk cycle", dt);
		float before = r.pos[0]; s.w.pathPoints[0].pos[0] = r.wanderTo[0] = -500;
		// Begin a separate turn with a fresh progress observation window.
		r.wanderCheck = 1; r.wanderFrom[0] = r.pos[0]; r.wanderFrom[1] = r.pos[1];
		s.npcWander(0, dt);
		check(r.pos[0] == before && a.mode == ANIM_IDLE, "turning uses an idle pose", dt);
		for (int i = 0; i < (int)(1.5f / dt); ++i) s.npcWander(0, dt);
		check(r.pos[0] < before && a.mode == ANIM_LOOP, "walking resumes after turning", dt);
	}
	std::printf("Wander animation: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
