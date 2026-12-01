#include "../dynamics/MissileSteering.h"
#include <cstdio>
#include <limits>

using namespace MissileSteering;
static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) ++failures;
}

static float Error(Vector a, Vector b)
{
	float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return std::sqrt(x * x + y * y + z * z);
}

int main()
{
	constexpr float pi = 3.14159265f;
	Vector out{};
	Check(Error(Direction(0, 0), { 0, 1, 0 }) < 0.0001f, "native forward is +y");
	Check(Error(Direction(0, pi / 2), { 1, 0, 0 }) < 0.0001f, "native positive yaw turns toward +x");
	Check(Error(Direction(pi / 2, 0), { 0, 0, -1 }) < 0.0001f, "native positive pitch points down");
	Check(Turn({ 0, 1, 0 }, { 1, 0, 0 }, pi / 6, out)
		&& Error(out, { 0.5f, 0.8660254f, 0 }) < 0.0001f, "turn obeys angular limit");
	Check(Turn({ 0, 1, 0 }, { 1, 0, 0 }, pi, out)
		&& Error(out, { 1, 0, 0 }) < 0.0001f, "turn does not overshoot");
	Check(Turn({ 0, 1, 0 }, { 1, 0, 0 }, 0, out)
		&& Error(out, { 0, 1, 0 }) < 0.0001f, "zero elapsed time preserves heading");
	Check(Turn(Direction(0, pi - 0.01f), Direction(0, -pi + 0.01f), 0.01f, out)
		&& Error(out, { 0, -1, 0 }) < 0.0001f, "yaw seam takes the short turn");
	Check(Turn({ 0, 0, -1 }, { 0, 0, 1 }, pi / 4, out)
		&& std::fabs(out.z + 0.7071068f) < 0.0001f, "opposite vertical directions remain finite");
	Vector a{ 0, 1, 0 }, b = a, target{ 1, 0, -1 };
	for (int i = 0; i < 30; ++i) Turn(a, target, 1.0f / 30, a);
	for (int i = 0; i < 144; ++i) Turn(b, target, 1.0f / 144, b);
	Check(Error(a, b) < 0.0002f, "steering agrees at 30 and 144 updates per second");
	Check(std::fabs(a.x * a.x + a.y * a.y + a.z * a.z - 1) < 0.0001f,
		"steering preserves unit direction and leaves speed to the engine");
	Check(!Turn({ 0, 0, 0 }, target, 1, out), "zero current direction rejected");
	Check(!Turn(a, { 0, 0, 0 }, 1, out), "coincident target rejected");
	Check(!Turn(a, target, -1, out), "negative timestep rejected");
	Check(!Turn(a, target, std::numeric_limits<float>::infinity(), out), "nonfinite timestep rejected");
	Check(!Turn(a, { std::numeric_limits<float>::quiet_NaN(), 0, 0 }, 1, out), "nonfinite target rejected");
	return failures ? 1 : 0;
}
