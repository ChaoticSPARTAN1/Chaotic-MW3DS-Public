#include "session.h"
#include "script.h"
#include "cJSON.h"
#include <cmath>
#include <cstdio>
#include <cstring>

static int checks;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL: %s\n", #c); return 1; } } while (0)

int main()
{
	LoadedCell cell;
	Session session;
	World& w = session.w;
	w.cells.resize(1); w.current = 0; cell.index = 0;
	w.cells[0].name = "Object animation fixture"; w.cells[0].file = "object_animation_fixture";
	w.cells[0].interior = true; w.cells[0].live = &cell; w.cells[0].refCount = 1;
	w.loaded.push_back(&cell);
	w.refs.emplace_back(); Ref& r = w.refs[0];
	r.id = r.idLower = "moving object"; r.type = "ACTI"; r.anim = 0;
	r.hasBox = true; r.boxStart[3] = r.boxStart[4] = r.boxStart[5] = 40;
	cell.actors.skeletons.resize(1); Skeleton& sk = cell.actors.skeletons[0];
	sk.bones.resize(1); sk.bones[0].parent = -1;
	sk.bones[0].rest[0] = sk.bones[0].rest[5] = sk.bones[0].rest[10] = 1;
	std::strcpy(sk.bones[0].name, "Root Bone"); sk.accumBone = 0;
	sk.tracks.resize(1); sk.trackOfBone = { 0 }; sk.tracks[0].bone = 0;
	sk.tracks[0].trans = { { 0, 0, 0, 0 }, { 1, 100, 0, 0 } };
	sk.groups.resize(2); sk.numIdle = 1;
	std::strcpy(sk.groups[0].name, "Idle");
	std::strcpy(sk.groups[1].name, "Death1"); sk.groups[1].stop = sk.groups[1].loopStop = 1;
	sk.groupSpeed = { 0, 100 }; // object root keys must not be treated as a walking actor's speed
	cell.actors.actors.resize(1); Actor& a = cell.actors.actors[0];
	a.ref = a.skeleton = 0; a.objectAnimation = true; a.blinkTimer = 1e30f;
	a.pose.resize(12); a.collisionSource = { 0, -20, 0, 0, 20, 0, 0, 0, 40, -20, -20, 0, 20, -20, 0, 0, 20, 0 };
	a.collisionBone = { 0, 0, 0, 0, 0, 0 }; a.objectCollision = std::make_shared<CollisionMesh>();
	a.objectCollision->verts.resize(18); a.objectCollision->tris = { 0, 1, 2, 3, 4, 5 };
	a.objectCollision->cellStart = { 0, 2 }; a.objectCollision->cellTris = { 0, 1 };
	w.syncActor(0);
	cJSON* untouched = w.refState(0);
	CHECK(cell.cell.collision.children.size() == 1);
	float begin[3] = { -10, 0, 10 }, end[3] = { 10, 0, 10 }, hit;
	CHECK(collisionRaycast(cell.cell.collision, begin, end, &hit) && std::fabs(hit - .5f) < .001f);
	float floor;
	CHECK(collisionFloor(cell.cell.collision, 0, 0, 20, -20, &floor) && floor == 0);
	float body[3] = { .5f, 0, 10 };
	CHECK(collisionPushSphere(cell.cell.collision, body, 2, true) && body[0] > 1.9f);
	float result;
	CHECK(scriptConsoleCall(w, session, "lock", "", { "47" }, 0, &result) && r.lockLevel == 47);
	CHECK(scriptConsoleCall(w, session, "unlock", "", {}, 0, &result) && r.lockLevel == -47);
	u32 initial = w.refHash(0);
	CHECK(scriptConsoleCall(w, session, "playgroup", "", { "death1" }, 0, &result));
	CHECK(r.objectGroup == "death1" && a.mode == ANIM_HOLD);
	w.update(.5f);
	CHECK(std::fabs(a.pose[3] - 50) < .001f); // object root motion is retained
	CHECK(!collisionRaycast(cell.cell.collision, begin, end, &hit));
	CHECK(!collisionFloor(cell.cell.collision, 0, 0, 20, -20, &floor));
	CHECK(collisionFloor(cell.cell.collision, 50, 0, 20, -20, &floor) && floor == 0);
	CHECK(collisionReaches(cell.cell.collision, 50, 0, 1));
	float from[3] = { 40, 0, 10 }, to[3] = { 60, 0, 10 };
	CHECK(collisionRaycast(cell.cell.collision, from, to, &hit) && std::fabs(hit - .5f) < .001f);
	CHECK(w.refHash(0) != initial);
	cJSON* saved = w.refState(0);
	CHECK(cJSON_GetObjectItem(saved, "object_animation") != nullptr);
	w.update(1);
	CHECK(a.time == 1 && std::fabs(a.pose[3] - 100) < .001f);
	w.applyRefState(r, saved); w.syncActor(0); cJSON_Delete(saved);
	CHECK(std::fabs(a.time - .5f) < .001f && std::fabs(a.pose[3] - 50) < .001f);
	CHECK(collisionRaycast(cell.cell.collision, from, to, &hit));
	r.enabled = false; w.update(.1f);
	CHECK(!collisionRaycast(cell.cell.collision, from, to, &hit));
	r.enabled = true; w.update(.1f);
	CHECK(a.objectCollision->active);
	CHECK(session.skipAnimation(0)); w.update(0);
	CHECK(a.time == 1 && std::fabs(a.pose[3] - 100) < .001f);
	w.applyRefState(r, untouched); w.syncActor(0); cJSON_Delete(untouched);
	CHECK(r.objectGroup.empty() && a.group == 0 && a.time == 0);
	CHECK(collisionRaycast(cell.cell.collision, begin, end, &hit));
	// An object with no Idle group must wait at its initial pose until scripted.
	std::strcpy(sk.groups[0].name, "Opening"); sk.groups[0].stop = 1;
	w.syncActor(0); w.update(.5f);
	CHECK(a.time == 0 && std::fabs(a.pose[3]) < .001f);
	w.detachActor(0);
	CHECK(!a.objectCollision->active);
	w.loaded.clear(); w.cells[0].live = nullptr;
	std::printf("PASS: %d object animation checks\n", checks);
}
