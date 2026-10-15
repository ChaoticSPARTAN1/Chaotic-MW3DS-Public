#include "session.h"
#include <cstdio>

static int checks;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL: %s\n", #c); return 1; } } while (0)

int main()
{
	LoadedCell cell;
	Session session;
	World& w = session.w;
	w.cells.resize(1); w.current = cell.index = 0;
	w.cells[0].interior = true; w.cells[0].live = &cell;
	w.cells[0].name = "Blocked combat path"; w.cells[0].refCount = 1;
	w.cells[0].pathCount = 3; w.cells[0].refsLoaded = true;
	w.loaded.push_back(&cell);
	CollisionMesh& mesh = cell.cell.collision;
	mesh.verts = { -1000,-1000,0, 1000,-1000,0, 1000,1000,0, -1000,1000,0,
		0,-1000,0, 0,1000,0, 0,1000,200, 0,-1000,200 };
	mesh.tris = { 0,1,2, 0,2,3, 4,5,6, 4,6,7 };
	mesh.originX = mesh.originY = -1000; mesh.cellSize = 2000; mesh.nx = mesh.ny = 1;
	mesh.cellStart = { 0,4 }; mesh.cellTris = { 0,1,2,3 };
	w.pathPoints.resize(3);
	const float x[] = { -50, 100, -300 };
	for (int i = 0; i < 3; i++) { w.pathPoints[i].cell = 0; w.pathPoints[i].pos[0] = x[i]; }
	w.pathPoints[0].links = { 1,2 }; w.pathPoints[1].links = { 0 }; w.pathPoints[2].links = { 0 };
	w.game.actors.resize(1);
	for (int& v : w.game.actors[0].attributes) v = 60;
	for (int& v : w.game.actors[0].skills) v = 30;
	w.game.actors[0].creature = true;
	w.refs.emplace_back(); Ref& r = w.refs[0];
	r.id = r.idLower = "blocked fighter"; r.type = "CREA"; r.actor = 0;
	r.ai = AI_COMBAT; r.pos[0] = -50; r.health = r.healthMax = 100;
	r.path = { 0,1 }; r.repathTimer = 10;
	r.chaseStill = 4; r.chaseWindow = .9f;
	r.chaseAnchor[0] = -50;
	w.player.feet[0] = 100;
	// The authored route exists but crosses a solid wall. A reachable retreat
	// on the fighter's side is available; standing forever is not progress.
	session.npcCombat(0,.1f);
	CHECK(r.fleeing && r.combatFleeGoalActive);
	CHECK(r.combatFleeGoal[0] < -200);
	float before = r.pos[0];
	for (int i = 0; i < 10; i++) { w.time += .1f; session.npcCombat(0,.1f); }
	CHECK(r.pos[0] < before - 50);
	CHECK(r.pos[0] < -100 && r.pos[2] == 0);
	CHECK(r.health == 100 && !r.dead);
	// A short pause on a still-existing route keeps its normal chase grace.
	r.fleeing = r.combatFleeGoalActive = false;
	r.pos[0] = -50; r.path = {0,1}; r.repathTimer = 10;
	r.chaseStill = 3; r.chaseWindow = 0; r.hitAt = -1;
	session.npcCombat(0,.02f);
	CHECK(!r.fleeing && !r.path.empty());
	// A newly moving fighter follows a physically clear route normally.
	mesh.tris = {0,1,2,0,2,3}; mesh.cellStart = {0,2}; mesh.cellTris = {0,1};
	r.pos[0] = -50; r.chaseStill = r.chaseWindow = 0; r.stuckTimer = 0;
	r.path = {0,1}; r.repathTimer = 10;
	session.npcCombat(0,.1f);
	CHECK(!r.fleeing && r.pos[0] > -50);
	// A failed chase samples movement once a second. Reconsidering the same
	// expensive escape search on every intervening frame does not add progress.
	mesh.tris = {0,1,2,0,2,3,4,5,6,4,6,7}; mesh.cellStart = {0,4}; mesh.cellTris = {0,1,2,3};
	r.pos[0] = -50; r.pos[1] = r.pos[2] = 0;
	r.fleeing = r.combatFleeGoalActive = false;
	r.path = {0,1}; r.repathTimer = 10; r.hitAt = -1;
	r.chaseStill = 4; r.chaseWindow = .1f;
	r.chaseAnchor[0] = -50; r.chaseAnchor[1] = 0;
	session.npcCombat(0,.1f);
	CHECK(!r.fleeing && !r.combatFleeGoalActive);
	for (int i = 0; i < 10; ++i) { w.time += .1f; session.npcCombat(0,.1f); }
	CHECK(r.fleeing && r.combatFleeGoalActive);
	CHECK(r.pos[0] < -50 && r.pos[2] == 0 && r.health == 100);
	// A low obstacle can block a melee body without blocking its eye ray.
	// The continuous Bloodmoon run exposed this on an outdoor Riekling:
	// clear sight and a small height difference do not prove a usable path.
	mesh.verts[6 * 3 + 2] = mesh.verts[7 * 3 + 2] = 92;
	r.pos[0] = -50; r.pos[1] = r.pos[2] = 0;
	r.fleeing = r.combatFleeGoalActive = false;
	r.path = {0,1}; r.repathTimer = 10; r.hitAt = -1;
	r.chaseStill = 4; r.chaseWindow = .9f;
	r.chaseAnchor[0] = -50; r.chaseAnchor[1] = 0;
	float actorEye[3] = {-50,0,100}, playerEye[3] = {100,0,128};
	CHECK(w.lineOfSight(actorEye, playerEye));
	session.npcCombat(0,.1f);
	CHECK(r.fleeing && r.combatFleeGoalActive);
	CHECK(r.combatFleeGoal[0] < -200);
	before = r.pos[0];
	for (int i = 0; i < 10; ++i) { w.time += .1f; session.npcCombat(0,.1f); }
	CHECK(r.pos[0] < before - 50 && r.pos[2] == 0 && r.health == 100);
	// Clear sight still lets a caster use its target spell through this same
	// low obstruction. A usable ranged attack must not trigger a retreat.
	SpellDef spell{}; spell.id = "test_target"; spell.type = 5;
	SpellEffect effect{}; effect.effect = 14; effect.range = 2;
	spell.effects.push_back(effect); w.game.spells[spell.id] = spell;
	w.game.actors[0].combatSpells = {spell.id};
	w.player.feet[0] = 2500;
	r.pos[0] = -50; r.pos[1] = r.pos[2] = 0;
	r.fleeing = r.combatFleeGoalActive = false;
	r.path = {0,1}; r.repathTimer = 10; r.hitAt = -1; r.castTimer = 100;
	r.chaseStill = 4; r.chaseWindow = .9f;
	r.chaseAnchor[0] = -50; r.chaseAnchor[1] = 0;
	session.npcCombat(0,.1f);
	CHECK(!r.fleeing && !r.combatFleeGoalActive);
	w.player.feet[0] = 1000;
	session.npcCombat(0,.1f);
	CHECK(r.waitingForCast && !r.fleeing && r.pos[0] < 0);
	w.game.actors[0].combatSpells.clear(); w.game.spells.clear();
	w.player.feet[0] = 100;
	mesh.verts[6 * 3 + 2] = mesh.verts[7 * 3 + 2] = 200;
	// A mounted Riekling on a small outdoor rock lip could climb onto the
	// support but could not descend its 52-unit edge. It then chased in place
	// in wilderness without any path grid. Keep larger drops and indoor edges
	// blocked, while permitting a small supported outdoor step down.
	mesh.verts = { -1000,-1000,52, 0,-1000,52, 0,1000,52, -1000,1000,52,
		0,-1000,0, 1000,-1000,0, 1000,1000,0, 0,1000,0 };
	mesh.tris = {0,1,2,0,2,3,4,5,6,4,6,7};
	mesh.cellStart = {0,4}; mesh.cellTris = {0,1,2,3};
	r.path.clear(); r.trailUntil = 0; w.cells[0].interior = false;
	r.pos[0] = -50; r.pos[1] = 0; r.pos[2] = 52;
	CHECK(session.npcStep(0, cell.cell, 1, 0, 100, 52));
	CHECK(r.pos[0] == 50 && r.pos[2] == 0);
	w.cells[0].interior = true;
	r.pos[0] = -50; r.pos[2] = 52;
	CHECK(!session.npcStep(0, cell.cell, 1, 0, 100, 52));
	CHECK(r.pos[0] == -50 && r.pos[2] == 52);
	w.cells[0].interior = false;
	for (int i = 0; i < 4; ++i) mesh.verts[i * 3 + 2] = 200;
	r.pos[0] = -50; r.pos[2] = 200;
	CHECK(!session.npcStep(0, cell.cell, 1, 0, 100, 200));
	CHECK(r.pos[0] == -50 && r.pos[2] == 200);
	mesh.tris = {0,1,2,0,2,3}; mesh.cellStart = {0,2}; mesh.cellTris = {0,1};
	CHECK(!session.npcStep(0, cell.cell, 1, 0, 100, 200));
	// Short outdoor rises need the same supported step used on authored
	// stair routes, even when the wilderness has no path grid.
	mesh.verts = { -1000,-1000,0, 0,-1000,0, 0,1000,0, -1000,1000,0,
		0,-1000,52, 1000,-1000,52, 1000,1000,52, 0,1000,52 };
	mesh.tris = {0,1,2,0,2,3,4,5,6,4,6,7,1,2,7,1,7,4};
	mesh.cellStart = {0,6}; mesh.cellTris = {0,1,2,3,4,5};
	r.path.clear(); r.pos[0] = -50; r.pos[2] = 0;
	CHECK(session.npcStep(0, cell.cell, 1, 0, 100, 0));
	CHECK(r.pos[0] == 50 && r.pos[2] == 52);
	w.cells[0].interior = true;
	r.pos[0] = -50; r.pos[2] = 0;
	CHECK(!session.npcStep(0, cell.cell, 1, 0, 100, 0));
	CHECK(r.pos[0] == -50 && r.pos[2] == 0);
	w.cells[0].interior = false;
	for (int i = 4; i < 8; ++i) mesh.verts[i * 3 + 2] = 200;
	r.pos[0] = -50; r.pos[2] = 0;
	CHECK(!session.npcStep(0, cell.cell, 1, 0, 100, 0));
	CHECK(r.pos[0] == -50 && r.pos[2] == 0);
	w.loaded.clear(); w.cells[0].live = nullptr;
	std::printf("PASS: %d stalled combat path checks\n", checks);
}
