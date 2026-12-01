#include "../dynamics/DeckAirCore.h"
#include <cstdio>

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace DeckAirCore;

struct Body {
	float r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	Vec spin;
};

static Vec Column(const Body& b, int c) { return {b.r[0][c], b.r[1][c], b.r[2][c]}; }

//turn the body by its spin over dt, first order with the columns made orthonormal again
static void Turn(Body& b, float dt)
{
	float w[3] = {b.spin.x * dt, b.spin.y * dt, b.spin.z * dt};
	for (int c = 0; c < 3; c++) {
		float v[3] = {b.r[0][c], b.r[1][c], b.r[2][c]};
		b.r[0][c] = v[0] + w[1] * v[2] - w[2] * v[1];
		b.r[1][c] = v[1] + w[2] * v[0] - w[0] * v[2];
		b.r[2][c] = v[2] + w[0] * v[1] - w[1] * v[0];
	}
	for (int c = 0; c < 3; c++) {
		for (int p = 0; p < c; p++) {
			float dot = b.r[0][c] * b.r[0][p] + b.r[1][c] * b.r[1][p] + b.r[2][c] * b.r[2][p];
			for (int i = 0; i < 3; i++) b.r[i][c] -= dot * b.r[i][p];
		}
		float length = std::sqrt(b.r[0][c] * b.r[0][c] + b.r[1][c] * b.r[1][c] + b.r[2][c] * b.r[2][c]);
		for (int i = 0; i < 3; i++) b.r[i][c] /= length;
	}
}

static void Fly(Body& b, float travelX, float travelY, bool travelling, float seconds)
{
	const float dt = 1.0f / 120.0f;
	for (float t = 0; t < seconds; t += dt) {
		b.spin = Step(Column(b, 0), Column(b, 2), b.spin, travelX, travelY, travelling, dt);
		Turn(b, dt);
	}
}

int main()
{
	{
		Body b;
		b.spin = {10.0f, 6.0f, 6.0f};
		Fly(b, 1, 0, true, 1.0f);
		Vec up = Column(b, 2), nose = Column(b, 0);
		Check(up.z > 0.99f, "a board tumbling at take-off is level within a second");
		Check(nose.x > 0.98f, "and its nose is back on the travel line");
		Check(std::fabs(b.spin.x) < 0.3f && std::fabs(b.spin.y) < 0.3f && std::fabs(b.spin.z) < 0.3f, "with its spin spent");
	}
	{
		Body b;
		b.spin = {0, 0, 5.5f};
		float turned = 0;
		const float dt = 1.0f / 120.0f;
		for (float t = 0; t < 1.0f; t += dt) {
			b.spin = Step(Column(b, 0), Column(b, 2), b.spin, 1, 0, true, dt);
			turned += b.spin.z * dt;
			Turn(b, dt);
		}
		Check(std::fabs(turned) < 0.5f, "a take-off yaw spin never carries the nose far off the line");
	}
	{
		Body b;
		b.r[0][0] = -1;
		b.r[1][1] = -1;
		Fly(b, 1, 0, true, 1.0f);
		Check(Column(b, 0).x < -0.98f, "a board rolling tail first keeps its tail to the line");
	}
	{
		Body b;
		b.r[1][1] = -1;
		b.r[2][2] = -1;
		Fly(b, 1, 0, true, 1.5f);
		Check(Column(b, 2).z > 0.98f, "an upturned board rights itself");
	}
	{
		Body b;
		b.spin = {0, 0, 2.0f};
		Vec out = Step(Column(b, 0), Column(b, 2), b.spin, 0, 0, false, 1.0f / 60.0f);
		Check(out.z < 2.0f && out.z > 0, "with no travel line the yaw spin only decays");
		Vec same = Step(Column(b, 0), Column(b, 2), b.spin, 1, 0, true, 0);
		Check(same.z == 2.0f, "a bad frame time leaves the spin alone");
		same = Step(Column(b, 0), Column(b, 2), b.spin, NAN, 0, true, 1.0f / 60.0f);
		Check(same.z == 2.0f, "a bad travel line leaves the spin alone");
	}
	{
		Body b;
		b.r[0][0] = 0;
		b.r[1][0] = 1;
		b.r[0][1] = -1;
		b.r[1][1] = 0;
		Vec out = Step(Column(b, 0), Column(b, 2), Vec(), 1, 0, true, 0.05f);
		Check(out.z < 0 && out.z >= -kMaxRate, "a nose a quarter turn left of the line is turned right, within the cap");
	}
	if (s_failures) {
		std::printf("%d failures\n", s_failures);
		return 1;
	}
	std::puts("deck air passed");
	return 0;
}
