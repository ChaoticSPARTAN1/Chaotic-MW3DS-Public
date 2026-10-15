// Native, bounded loose-item physics. Cell meshes are baked, so a touched item
// switches once to the same live mesh path used by dropped inventory items.
// The solver only handles nearby inventory objects and never moves doors,
// containers, actors, or scripted level geometry.
#include "session.h"

#include <algorithm>
#include <cmath>

#include "collision.h"
#include "log.h"

static bool looseItemType(const Ref& r)
{
	const std::string& t = r.type;
	return t == "MISC" || t == "BOOK" || t == "ALCH" || t == "INGR" || t == "WEAP"
		|| t == "ARMO" || t == "CLOT" || t == "APPA" || t == "LOCK" || t == "PROB"
		|| t == "REPA" || (t == "LIGH" && r.obj && (r.obj->flags & 2));
}

bool Session::physicsCanMove(int ri) const
{
	if (!physicsEnabled || !w.controlsEnabled || playerDead || menuOpen() || ri < 0
		|| ri >= (int)w.refs.size() || !w.active(ri))
		return false;
	const Ref& r = w.refs[ri];
	// A script can rely on a placed item's exact location; leave such objects in
	// the level until their author explicitly provides a physics binding.
	if (!r.visible() || r.actor >= 0 || (r.at >= 0 && !r.physicsDynamic)
		|| r.script >= 0 || !r.obj || !looseItemType(r))
		return false;
	return w.game.firstPerson.items.find(r.idLower) != w.game.firstPerson.items.end();
}

bool Session::physicsGrab(int ri)
{
	if (!physicsCanMove(ri) || heldPhysics >= 0)
		return false;
	for (PhysicsBody& b : physicsBodies)
		if (b.ref == ri)
		{
			heldPhysics = ri;
			b.still = 0.0f;
			w.refs[ri].physicsResting = false;
			return true;
		}
	if (physicsBodies.size() >= 32)
		return false;
	Ref& r = w.refs[ri];
	auto model = w.game.firstPerson.items.find(r.idLower);
	if (model == w.game.firstPerson.items.end() || !vm.piece(w, model->second.model))
	{
		notify("This item cannot be drawn while moving.");
		return false;
	}
	if (w.ownedByOther(ri))
	{
		int witness = crimeWitness();
		if (witness >= 0)
		{
			int value = std::max(1, r.obj->value * std::max(1, r.count));
			crimeSeen(CRIME_THEFT, value, -1);
			reportCrime(witness, crimeBounty(CRIME_THEFT, value));
		}
	}
	w.setPhysicsDynamic(ri);
	r.physicsResting = false;
	PhysicsBody body = {};
	body.ref = ri;
	body.cell = r.cell;
	body.id = r.idLower;
	physicsBodies.push_back(body);
	heldPhysics = ri;
	logf("physics: grabbed %s", r.idLower.c_str());
	return true;
}

// A melee ray can put a loose, nonscripted item into the same bounded solver
// used by Grab. The first scene hit may be the item's own baked collision, so
// only a substantially nearer wall blocks the swing.
bool Session::physicsStrike(const float from[3], const float to[3], float strength)
{
	if (!physicsEnabled || heldPhysics >= 0) return false;
	auto rayBox = [&](const Ref& r, float* hit) {
		if (!r.hasBox) return false;
		float enter = 0.0f, leave = 1.0f;
		for (int k = 0; k < 3; k++)
		{
			float delta = to[k] - from[k];
			float lo = r.boxMin[k] - 8.0f, hi = r.boxMax[k] + 8.0f;
			if (fabsf(delta) < 0.001f)
			{
				if (from[k] < lo || from[k] > hi) return false;
				continue;
			}
			float a = (lo - from[k]) / delta, b = (hi - from[k]) / delta;
			if (a > b) std::swap(a, b);
			enter = fmaxf(enter, a);
			leave = fminf(leave, b);
			if (enter > leave) return false;
		}
		*hit = enter;
		return enter <= 1.0f;
	};
	int chosen = -1;
	float closest = 1.0f;
	for (int ri : w.loadedPickables)
	{
		if (!physicsCanMove(ri)) continue;
		float t;
		if (rayBox(w.refs[ri], &t) && t < closest) { chosen = ri; closest = t; }
	}
	if (chosen < 0) return false;
	for (LoadedCell* cell : w.loaded)
	{
		float t;
		if (collisionRaycast(cell->cell.collision, from, to, &t) && t + 0.04f < closest)
			return false;
	}
	Ref& r = w.refs[chosen];
	PhysicsBody* body = nullptr;
	for (PhysicsBody& b : physicsBodies)
		if (b.ref == chosen) { body = &b; break; }
	if (!body)
	{
		if (physicsBodies.size() >= 32) return false;
		auto model = w.game.firstPerson.items.find(r.idLower);
		if (model == w.game.firstPerson.items.end() || !vm.piece(w, model->second.model)) return false;
		w.setPhysicsDynamic(chosen);
		PhysicsBody b = {};
		b.ref = chosen; b.cell = r.cell; b.id = r.idLower;
		physicsBodies.push_back(b);
		body = &physicsBodies.back();
	}
	r.physicsResting = false;
	float length = sqrtf((to[0] - from[0]) * (to[0] - from[0]) + (to[1] - from[1]) * (to[1] - from[1])
		+ (to[2] - from[2]) * (to[2] - from[2]));
	float impulse = 250.0f + fmaxf(0.0f, fminf(1.0f, strength)) * 450.0f;
	for (int k = 0; k < 3; k++) body->velocity[k] = (to[k] - from[k]) / fmaxf(1.0f, length) * impulse;
	body->velocity[2] += 120.0f;
	body->still = 0.0f;
	logf("physics: melee moved %s", r.idLower.c_str());
	return true;
}

void Session::physicsRelease(bool throwItem)
{
	if (heldPhysics < 0)
		return;
	for (PhysicsBody& b : physicsBodies)
		if (b.ref == heldPhysics)
		{
			if (throwItem)
			{
				float cp = cosf(w.player.pitch);
				b.velocity[0] = sinf(w.player.yaw) * cp * 650.0f;
				b.velocity[1] = cosf(w.player.yaw) * cp * 650.0f;
				b.velocity[2] = sinf(w.player.pitch) * 650.0f + 120.0f;
			}
			else
				b.velocity[0] = b.velocity[1] = b.velocity[2] = 0.0f;
			b.still = 0.0f;
			break;
		}
	heldPhysics = -1;
}

static float floorUnder(const World& w, const float p[3])
{
	float best = -1e9f;
	for (LoadedCell* l : w.loaded)
	{
		float z;
		if (collisionFloor(l->cell.collision, p[0], p[1], p[2] + 64.0f, p[2] - 1800.0f, &z) && z > best)
			best = z;
	}
	return best;
}

// Sweep a small item sphere through an actor's current box. The item can move
// over 30 units in one solver step, so testing only its next position misses
// a person standing between two frames.
static bool sweepActorContact(const float before[3], const float next[3], const Ref& actor,
	float* hitTime, int* hitAxis)
{
	if (!actor.hasBox) return false;
	float enter = 0.0f, leave = 1.0f;
	int axis = -1;
	for (int k = 0; k < 3; k++)
	{
		float start = before[k] + (k == 2 ? 12.0f : 0.0f);
		float delta = next[k] - before[k];
		float lo = actor.boxMin[k] - 12.0f, hi = actor.boxMax[k] + 12.0f;
		if (fabsf(delta) < 0.001f)
		{
			if (start < lo || start > hi) return false;
			continue;
		}
		float a = (lo - start) / delta, b = (hi - start) / delta;
		if (a > b) std::swap(a, b);
		if (a > enter) { enter = a; axis = k; }
		leave = fminf(leave, b);
		if (enter > leave) return false;
	}
	if (axis < 0 || enter > 1.0f) return false;
	*hitTime = enter;
	*hitAxis = axis;
	return true;
}

void Session::physicsStep(float dt, bool paused)
{
	if (paused || !w.controlsEnabled)
	{
		if (heldPhysics >= 0) physicsRelease(false);
		return;
	}
	// On loading a save or returning to a cell, moving items settle from their
	// saved position. At rest they are drawn without consuming solver time.
	if (physicsEnabled && (physicsScanTimer -= dt) <= 0.0f)
	{
		physicsScanTimer = 1.0f;
		for (int ri : w.loadedPickables)
		{
			if (physicsBodies.size() >= 32) break;
			const Ref& r = w.refs[ri];
			if (!r.physicsDynamic || r.physicsResting || !r.visible() || !w.active(ri)) continue;
			bool known = false;
			for (const PhysicsBody& b : physicsBodies) if (b.ref == ri) { known = true; break; }
			if (!known)
			{
				PhysicsBody b = {};
				b.ref = ri; b.cell = r.cell; b.id = r.idLower;
				physicsBodies.push_back(b);
			}
		}
	}
	if (dt <= 0.0f) return;
	dt = fminf(dt, 0.05f);
	for (size_t i = 0; i < physicsBodies.size();)
	{
		PhysicsBody& b = physicsBodies[i];
		if (b.ref < 0 || b.ref >= (int)w.refs.size() || !w.active(b.ref))
		{
			if (heldPhysics == b.ref) heldPhysics = -1;
			physicsBodies.erase(physicsBodies.begin() + i);
			continue;
		}
		Ref& r = w.refs[b.ref];
		if (r.cell != b.cell || r.idLower != b.id || !r.visible() || !(r.dropped || r.physicsDynamic))
		{
			if (heldPhysics == b.ref) heldPhysics = -1;
			physicsBodies.erase(physicsBodies.begin() + i);
			continue;
		}
		float before[3] = { r.pos[0], r.pos[1], r.pos[2] };
		float next[3];
		if (b.ref == heldPhysics)
		{
			float cp = cosf(w.player.pitch);
			float eye[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
			float goal[3] = { eye[0] + sinf(w.player.yaw) * cp * 125.0f,
				eye[1] + cosf(w.player.yaw) * cp * 125.0f,
				eye[2] + sinf(w.player.pitch) * 125.0f - 24.0f };
			float fraction = 1.0f;
			for (LoadedCell* l : w.loaded)
			{
				float hit;
				if (collisionRaycast(l->cell.collision, eye, goal, &hit) && hit < fraction)
					fraction = hit;
			}
			float t = fmaxf(0.0f, fraction - 0.07f);
			for (int k = 0; k < 3; k++)
			{
				goal[k] = eye[k] + (goal[k] - eye[k]) * t;
				next[k] = before[k] + (goal[k] - before[k]) * fminf(1.0f, dt * 12.0f);
				b.velocity[k] = fmaxf(-650.0f, fminf(650.0f, (next[k] - before[k]) / dt));
			}
			b.still = 0.0f;
		}
		else
		{
			b.velocity[2] = fmaxf(-1200.0f, b.velocity[2] - 850.0f * dt);
			for (int k = 0; k < 3; k++) next[k] = before[k] + b.velocity[k] * dt;
			// Sweep sideways only. A downward ray starts on the supporting surface
			// and often reports t=0 forever; the floor query below owns vertical contact.
			float sideways[3] = { next[0], next[1], before[2] };
			float hitAt = 1.0f;
			if (fabsf(next[0] - before[0]) + fabsf(next[1] - before[1]) > 0.01f)
			for (LoadedCell* l : w.loaded)
			{
				float hit;
				if (collisionRaycast(l->cell.collision, before, sideways, &hit) && hit < hitAt) hitAt = hit;
			}
			if (hitAt < 1.0f)
			{
				for (int k = 0; k < 2; k++) next[k] = before[k] + (next[k] - before[k]) * fmaxf(0.0f, hitAt - 0.01f);
				b.velocity[0] *= -0.3f; b.velocity[1] *= -0.3f;
			}
			if (physicsObjectCollisions)
			{
				float first = 2.0f;
				int hitActor = -1, hitAxis = -1;
				int place = w.placeOf(b.ref);
				float minX = fminf(before[0], next[0]) - 12.0f, maxX = fmaxf(before[0], next[0]) + 12.0f;
				float minY = fminf(before[1], next[1]) - 12.0f, maxY = fmaxf(before[1], next[1]) + 12.0f;
				for (int ai : w.loadedActors)
				{
					const Ref& actor = w.refs[ai];
					if (actor.dead || !actor.visible() || !actor.hasBox
						|| actor.boxMax[0] < minX || actor.boxMin[0] > maxX
						|| actor.boxMax[1] < minY || actor.boxMin[1] > maxY
						|| w.placeOf(ai) != place) continue;
					float t;
					int axis;
					if (sweepActorContact(before, next, actor, &t, &axis) && t < first)
					{ first = t; hitActor = ai; hitAxis = axis; }
				}
				if (hitActor >= 0)
				{
					for (int k = 0; k < 3; k++) next[k] = before[k] + (next[k] - before[k]) * fmaxf(0.0f, first - 0.01f);
					for (int k = 0; k < 3; k++) b.velocity[k] *= k == hitAxis ? -0.28f : 0.75f;
					b.still = 0.0f;
					physicsActorContacts++;
					logf("physics: %s contacted %s", r.idLower.c_str(), w.refs[hitActor].id.c_str());
				}
			}
			float floor = floorUnder(w, next);
			if (floor < -1e8f)
			{
				// Missing collision or an unconverted neighbour: keep the object retrievable.
				for (int k = 0; k < 3; k++) next[k] = before[k];
				b.velocity[0] = b.velocity[1] = b.velocity[2] = 0.0f;
				b.still = 1.0f;
			}
			else if (next[2] <= floor + 2.0f)
			{
				next[2] = floor + 2.0f;
				float impact = -b.velocity[2];
				b.velocity[2] = impact > 60.0f ? impact * 0.23f : 0.0f;
				b.velocity[0] *= 0.72f; b.velocity[1] *= 0.72f;
				if (physicsBreakables && r.type == "ALCH" && impact > 650.0f)
				{
					if (!impactSounds.empty()) impactEffect("Ice", 2, next, false); // glass-like potion impact
					int gone = b.ref;
					physicsBodies.erase(physicsBodies.begin() + i);
					if (r.dropped) w.despawn(gone); else w.deleteRef(gone);
					logf("physics: potion broke on impact");
					continue;
				}
				float speed = fabsf(b.velocity[0]) + fabsf(b.velocity[1]) + fabsf(b.velocity[2]);
				b.still = speed < 30.0f ? b.still + dt : 0.0f;
			}
			else b.still = 0.0f;
		}
		for (int k = 0; k < 3; k++) r.pos[k] = next[k];
		r.fitBox();
		r.moved = true;
		if (w.current >= 0 && !w.cells[w.current].interior)
		{
			int dest = w.gridCell((int)floorf(r.pos[0] / 8192.0f), (int)floorf(r.pos[1] / 8192.0f));
			if (dest >= 0 && dest != w.placeOf(b.ref) && w.cells[dest].live)
				w.relocate(b.ref, dest, r.pos, r.rot[2]);
		}
		if (b.still > 0.25f)
		{
			r.physicsResting = true;
			physicsBodies.erase(physicsBodies.begin() + i);
		}
		else ++i;
	}
	// Normal mode adds cheap sphere contacts only among active loose items. The
	// default light mode has no per-cell bookkeeping while objects sleep.
	if (physicsObjectCollisions)
	for (size_t i = 0; i < physicsBodies.size(); i++)
	for (size_t j = i + 1; j < physicsBodies.size(); j++)
	{
		if (physicsBodies[i].ref == heldPhysics || physicsBodies[j].ref == heldPhysics) continue;
		Ref& a = w.refs[physicsBodies[i].ref], &b = w.refs[physicsBodies[j].ref];
		if (w.placeOf(physicsBodies[i].ref) != w.placeOf(physicsBodies[j].ref)) continue;
		float dx = a.pos[0] - b.pos[0], dy = a.pos[1] - b.pos[1], dz = a.pos[2] - b.pos[2];
		float d2 = dx * dx + dy * dy + dz * dz;
		if (d2 >= 32.0f * 32.0f || d2 < 0.001f) continue;
		float scale = (32.0f - sqrtf(d2)) / sqrtf(d2) * 0.5f;
		a.pos[0] += dx * scale; a.pos[1] += dy * scale; a.pos[2] += dz * scale;
		b.pos[0] -= dx * scale; b.pos[1] -= dy * scale; b.pos[2] -= dz * scale;
		a.fitBox(); b.fitBox();
		for (int k = 0; k < 3; k++) std::swap(physicsBodies[i].velocity[k], physicsBodies[j].velocity[k]);
	}
}
