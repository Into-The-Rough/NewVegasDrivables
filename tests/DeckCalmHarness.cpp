#include "../dynamics/DeckCalm.h"

#include <cstdio>
#include <cstring>

using namespace DeckCalm;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

//the right handed turn about a unit axis, row major
static void AxisAngle(const float axis[3], float radians, float out[9])
{
	float s = std::sin(radians), c = std::cos(radians), t = 1.0f - c;
	float x = axis[0], y = axis[1], z = axis[2];
	float m[9] = {c + x * x * t, x * y * t - z * s, x * z * t + y * s, y * x * t + z * s, c + y * y * t, y * z * t - x * s,
		z * x * t - y * s, z * y * t + x * s, c + z * z * t};
	memcpy(out, m, sizeof(m));
}

static void Mul(const float a[9], const float b[9], float out[9])
{
	float m[9];
	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 3; c++) {
			m[r * 3 + c] = 0;
			for (int k = 0; k < 3; k++) m[r * 3 + c] += a[r * 3 + k] * b[k * 3 + c];
		}
	memcpy(out, m, sizeof(m));
}

static float Gap(const float a[9], const float b[9])
{
	float most = 0;
	for (int i = 0; i < 9; i++)
		if (std::fabs(a[i] - b[i]) > most) most = std::fabs(a[i] - b[i]);
	return most;
}

int main()
{
	const float up[3] = {0, 0, 1}, slant[3] = {0.6f, 0, 0.8f}, side[3] = {1, 0, 0};
	float stance[9], thrown[9], axis[3], radians = 0;
	AxisAngle(side, 0.3f, stance);
	float swing[9];
	AxisAngle(slant, 1.2f, swing);
	Mul(swing, stance, thrown);
	{
		//the thrown pose is the stance turned 1.2 about the slant, so the way back is the same turn the other way
		Check(Turn(thrown, stance, axis, radians) && std::fabs(radians - 1.2f) < 1e-4f
				&& std::fabs(axis[0] + slant[0]) < 1e-4f && std::fabs(axis[1]) < 1e-4f && std::fabs(axis[2] + slant[2]) < 1e-4f,
			"the turn back from a thrown pose is the throw undone");
		float back[9], whole[9];
		AxisAngle(axis, radians, back);
		Mul(back, thrown, whole);
		Check(Gap(whole, stance) < 1e-4f, "taken whole it lands on the stance");
		float half[9], halfway[9], rest[9], there[9];
		AxisAngle(axis, radians * 0.5f, half);
		Mul(half, thrown, halfway);
		float more[3], left = 0;
		Check(Turn(halfway, stance, more, left) && std::fabs(left - 0.6f) < 1e-4f, "taken by half it leaves half the throw");
		AxisAngle(more, left, rest);
		Mul(rest, halfway, there);
		Check(Gap(there, stance) < 1e-4f, "and the other half finishes it");
	}
	Check(!Turn(stance, stance, axis, radians), "a bone already in the stance has nothing to turn");
	{
		float flipped[9], over[9];
		AxisAngle(up, 3.14159265f, over);
		Mul(over, stance, flipped);
		Check(!Turn(flipped, stance, axis, radians), "a bone half a turn off has no one way back and is left alone");
		float broken[9];
		memcpy(broken, stance, sizeof(broken));
		broken[4] = 0.0f / 0.0f;
		Check(!Turn(broken, stance, axis, radians) && !Turn(stance, broken, axis, radians), "a broken rotation turns nothing");
	}
	{
		//a rider's frame turned about the vertical: a bone held the same against the frame reads the same within it
		float frame[9], other[9], world[9], within[9], again[9], out[9];
		AxisAngle(up, 0.9f, frame);
		AxisAngle(up, -2.1f, other);
		Mul(frame, stance, world);
		Within(frame, world, within);
		Check(Gap(within, stance) < 1e-5f, "a bone's rotation within the rider's frame drops the frame's turn");
		Out(other, within, out);
		Within(other, out, again);
		Check(Gap(again, stance) < 1e-5f, "carried out to another frame and read back it is the same");
	}
	if (failures) {
		printf("HARNESS FAIL (%d)\n", failures);
		return 1;
	}
	printf("deck calm passed\n");
	return 0;
}
