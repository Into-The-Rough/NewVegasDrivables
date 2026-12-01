#include "../camera/CameraHeading.h"

#include <cmath>
#include <cstdio>

using namespace CameraHeading;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

//row major, columns forward left up, heading 0 drives along +y
static void Matrix(const float forward[3], const float left[3], const float up[3], float m[9])
{
	for (int r = 0; r < 3; r++) {
		m[r * 3 + 0] = forward[r];
		m[r * 3 + 1] = left[r];
		m[r * 3 + 2] = up[r];
	}
}

//nose over through angle about the body left, +y travel, x is the car's right
static void Looped(float angle, float m[9])
{
	float c = std::cos(angle), s = std::sin(angle);
	const float forward[3] = { 0, c, s }, left[3] = { -1, 0, 0 }, up[3] = { 0, -s, c };
	Matrix(forward, left, up, m);
}

//rolled through angle about the nose
static void Rolled(float angle, float m[9])
{
	float c = std::cos(angle), s = std::sin(angle);
	const float forward[3] = { 0, 1, 0 }, left[3] = { -c, 0, s }, up[3] = { s, 0, c };
	Matrix(forward, left, up, m);
}

static bool Sweep(void (*pose)(float, float[9]))
{
	float heading = 0, worst = 0;
	bool valid = false;
	for (int i = 0; i <= 720; i++) {
		float m[9], out = heading;
		pose(i * 6.2831853f / 720.0f, m);
		if (Follow(m, heading, valid, out)) {
			float step = std::fabs(Wrap(out - heading));
			if (valid && step > worst) worst = step;
			heading = out;
			valid = true;
		}
	}
	return worst < 0.05f && std::fabs(Wrap(heading)) < 0.01f;
}

int main()
{
	{
		float m[9], out = 9;
		const float forward[3] = { 1, 0, 0 }, left[3] = { 0, 1, 0 }, up[3] = { 0, 0, 1 };
		Matrix(forward, left, up, m);
		Check(Follow(m, 0, false, out) && std::fabs(out - 1.5707963f) < 1.0e-4f,
			"level car heading is its nose");
	}
	Check(Sweep(Looped), "a full loop never swings the camera round");
	Check(Sweep(Rolled), "a full barrel roll never swings the camera round");
	{
		float m[9], out = 0;
		Looped(3.14159265f, m);
		Check(Follow(m, 0, true, out) && std::fabs(Wrap(out)) < 1.0e-3f,
			"upside down at the loop top the camera still faces the loop");
		Rolled(3.14159265f, m);
		Check(Follow(m, 0, true, out) && std::fabs(Wrap(out)) < 1.0e-3f,
			"upside down from a roll the camera still faces the nose");
	}
	std::printf("%d failures\n", failures);
	return failures ? 1 : 0;
}
