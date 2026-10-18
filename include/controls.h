#pragma once
#include <3ds.h>
#include <cmath>
#include "player.h"

// Shared by hardware input and native controller tests. The layout and physical label swap are independent.
inline PlayerInput playerInputFor(u32 held, u32 down, const circlePosition& cp, const circlePosition& cs, bool xboxLayout)
{
	PlayerInput in = {};
	in.moveX = fabsf(cp.dx) > 15 ? fmaxf(-1.0f, fminf(1.0f, cp.dx / 150.0f)) : 0.0f;
	in.moveY = fabsf(cp.dy) > 15 ? fmaxf(-1.0f, fminf(1.0f, cp.dy / 150.0f)) : 0.0f;
	// A dead zone on each axis makes circles catch four times per revolution:
	// the small axis snaps between zero and 21/150 at every threshold crossing.
	// Remove the dead zone radially, preserving direction and smoothly starting
	// at zero. No temporal filter: releasing the stick stops the camera this frame.
	const float lookRadius = sqrtf(float(cs.dx) * cs.dx + float(cs.dy) * cs.dy);
	if (lookRadius > 20.0f)
	{
		// Keep the original sensitivity from radius 40 outward. Only the narrow
		// inner band ramps from rest; subtracting 20 across the entire range made
		// the pressure-sensitive C-stick require more force for fast turns.
		const float strength = fminf(1.0f, lookRadius / 150.0f)
			* fminf(1.0f, (lookRadius - 20.0f) / 20.0f);
		const float lookScale = strength / lookRadius;
		in.lookX = cs.dx * lookScale;
		in.lookY = cs.dy * lookScale;
	}
	in.quick = -1;
	if (held & KEY_ZL)
	{
		if (down & KEY_L) in.spellCycle = -1;
		if (down & KEY_R) in.spellCycle = 1;
	}
	if (xboxLayout)
	{
		if (down & KEY_DUP) in.quick = 0;
		if (down & KEY_DRIGHT) in.quick = 1;
		if (down & KEY_DDOWN) in.quick = 2;
		if (down & KEY_DLEFT) in.quick = 3;
		in.attack = (held & KEY_R) && !(held & KEY_ZL);
		in.attackPressed = (down & KEY_R) && !(held & KEY_ZL);
		in.cast = (down & KEY_L) && !(held & KEY_ZL);
		in.readyToggle = down & KEY_X;
		in.jump = down & KEY_Y;
		in.fast = held & KEY_B;
		in.togglePov = down & KEY_SELECT;
		in.up = held & KEY_ZR;
		in.down = held & KEY_ZL;
		in.sneak = held & KEY_ZL;
		return in;
	}
	if (held & KEY_ZL)
	{
		// quick keys: ZL + a direction
		if (down & KEY_DUP) in.quick = 0;
		if (down & KEY_DRIGHT) in.quick = 1;
		if (down & KEY_DDOWN) in.quick = 2;
		if (down & KEY_DLEFT) in.quick = 3;
	}
	else
	{
		if (held & KEY_DRIGHT) in.lookX += 1.0f;
		if (held & KEY_DLEFT)  in.lookX -= 1.0f;
		if (held & KEY_DUP)    in.lookY += 1.0f;
		if (held & KEY_DDOWN)  in.lookY -= 1.0f;
	}
	in.jump = down & KEY_B;
	in.togglePov = down & KEY_SELECT;
	in.fast = held & KEY_ZR;
	in.up = held & KEY_R;
	in.down = held & KEY_L;
	// ZL + X puts the weapon away (Morrowind's Ready Weapon toggle); X alone draws and strikes
	in.sheathe = (held & KEY_ZL) && (down & KEY_X);
	in.attack = (held & KEY_X) && !(held & KEY_ZL);
	in.attackPressed = (down & KEY_X) && !(held & KEY_ZL);
	in.cast = down & KEY_Y;
	in.sneak = held & KEY_L;
	return in;
}

inline PlayerInput lookPreferences(PlayerInput in, int speedPercent, bool invertY)
{
	const float scale = fmaxf(0.25f, fminf(3.0f, speedPercent / 100.0f));
	in.lookX *= scale;
	in.lookY *= invertY ? -scale : scale;
	return in;
}

// Case files use logical classic controls and a separate jump column.
// Keep held run, sneak, quick keys and D-pad look on the same path as HID.
inline PlayerInput scriptedPlayerInput(float moveX, float moveY, float lookX, bool jump, u32 keys, bool first)
{
	circlePosition none = {};
	PlayerInput in = playerInputFor(keys, first ? keys : 0, none, none, false);
	in.moveX = moveX; in.moveY = moveY; in.lookX += lookX; in.jump = jump && first;
	return in;
}

inline u32 mapFaceButtons(u32 keys, bool swapped)
{
	if (!swapped) return keys;
	u32 out = keys & ~(KEY_A | KEY_B | KEY_X | KEY_Y);
	if (keys & KEY_A) out |= KEY_B;
	if (keys & KEY_B) out |= KEY_A;
	if (keys & KEY_X) out |= KEY_Y;
	if (keys & KEY_Y) out |= KEY_X;
	return out;
}

