#pragma once

// TES3's fixed MGEF flags, effect indices 0..142 (including Tribunal/Bloodmoon).
// Reference: OpenMW components/esm3/loadmgef.cpp, HardcodedFlags. These bits are
// supplied by the engine; TES3 records can change only spellmaking, enchanting
// and negative-light bits (0xE00). The converter reads the same .inc table.
inline int magicEffectFlags(int effect, int recordFlags)
{
	static constexpr int fixed[] = {
#include "magic_effect_flags.inc"
	};
	return effect >= 0 && effect < (int)(sizeof(fixed) / sizeof(*fixed))
		? (recordFlags & 0xE00) | fixed[effect] : recordFlags;
}
