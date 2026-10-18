#include "controls.h"
#include <cstdio>

static int failures = 0;
static void check(bool ok, const char* message)
{
	if (!ok) { std::printf("FAIL: %s\n", message); ++failures; }
}

static PlayerInput look(int x, int y, bool xbox = true, u32 held = 0)
{
	circlePosition cp = {}, cs = {};
	cs.dx = x; cs.dy = y;
	return playerInputFor(held, 0, cp, cs, xbox);
}

int main()
{
	float worstStep = 0.0f;
	for (bool xbox : {false, true})
	{
		// Integer HID samples around the whole circle, including both axes and
		// both old +/-20 cutoffs. A small angular step must not snap either axis.
		for (float radius : {21.0f, 50.0f, 100.0f, 150.0f, 200.0f})
		{
			PlayerInput prev = look((int)radius, 0, xbox);
			bool continuous = true, bounded = true, directed = true;
			for (int i = 1; i <= 1440; ++i)
			{
				float a = i * (6.28318530718f / 1440.0f);
				int x = (int)roundf(radius * cosf(a)), y = (int)roundf(radius * sinf(a));
				auto in = look(x, y, xbox);
				float dx = in.lookX - prev.lookX, dy = in.lookY - prev.lookY;
				float step = sqrtf(dx * dx + dy * dy);
				worstStep = fmaxf(worstStep, step);
				continuous &= step < 0.025f;
				bounded &= in.lookX * in.lookX + in.lookY * in.lookY <= 1.00001f;
				directed &= fabsf(in.lookX * y - in.lookY * x) < 0.001f;
				prev = in;
			}
			check(continuous, "circular aiming has an abrupt velocity step");
			check(bounded, "diagonal or excess HID input exceeds maximum look speed");
			check(directed, "stick direction is distorted near an axis");
		}
	}
	check(look(21, 0).lookX < 0.01f, "slow aiming snaps when leaving dead zone");
	for (int radius = 40; radius <= 150; ++radius)
	{
		check(fabsf(look(radius, 0).lookX - radius / 150.0f) < 0.00001f,
			"sustained right turn requires more pressure than original controls");
		check(fabsf(look(-radius, 0).lookX + radius / 150.0f) < 0.00001f,
			"sustained left turn requires more pressure than original controls");
	}
	check(look(150, 0).lookX == 1.0f, "full horizontal speed changed");
	check(look(0, -150).lookY == -1.0f, "vertical direction or full speed changed");
	for (int x = -20; x <= 20; ++x)
		for (int y = -20; y <= 20; ++y)
			if (x*x + y*y <= 400)
				check(look(x, y).lookX == 0 && look(x, y).lookY == 0, "rest noise moves camera");
	auto released = look(0, 0);
	const auto base = look(100, 50);
	const auto faster = lookPreferences(base, 200, true);
	check(fabsf(faster.lookX - base.lookX * 2) < 0.00001f && fabsf(faster.lookY + base.lookY * 2) < 0.00001f,
		"look preference must scale and invert without distorting radial aiming");
	const auto defaults = lookPreferences(base, 100, false);
	check(defaults.lookX == base.lookX && defaults.lookY == base.lookY, "default look preferences changed proven aiming");
	check(released.lookX == 0 && released.lookY == 0, "release must stop immediately");
	check(look(0, 0, false, KEY_DRIGHT).lookX == 1, "classic D-pad look changed");
	check(look(0, 0, true, KEY_DRIGHT).lookX == 0, "Xbox quick key causes camera motion");
	check(look(0, 0, false, KEY_ZL | KEY_DRIGHT).lookX == 0, "classic quick key causes camera motion");
	std::printf("C-stick circle sweep: worst adjacent step %.6f, failures %d\n", worstStep, failures);
	return failures ? 1 : 0;
}
