#include "../dynamics/SupportFrameCore.h"

#include <cmath>
#include <cstdio>

using namespace SupportFrameCore;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance = 1.0e-4f)
{
	return std::fabs(a - b) <= tolerance;
}

static bool NearVector(const float a[3], const float b[3], float tolerance = 1.0e-4f)
{
	return Near(a[0], b[0], tolerance) && Near(a[1], b[1], tolerance) && Near(a[2], b[2], tolerance);
}

//rotation about world y by angle, x forward z up, positive pitches the nose down
static void Pitch(const float in[3], float angle, float out[3])
{
	float c = std::cos(angle), s = std::sin(angle);
	float x = c * in[0] + s * in[2], z = -s * in[0] + c * in[2];
	out[0] = x; out[1] = in[1]; out[2] = z;
}

static Frame BuildPitched(float angle, const float (&normals)[4][3], const bool (&valid)[4],
	const float bodyForward[3], const float bodyLeft[3], const float bodyUp[3])
{
	Contact contacts[4];
	for (int w = 0; w < 4; w++) {
		contacts[w].valid = valid[w];
		Pitch(normals[w], angle, contacts[w].normal);
	}
	float f[3], l[3], u[3];
	Pitch(bodyForward, angle, f);
	Pitch(bodyLeft, angle, l);
	Pitch(bodyUp, angle, u);
	return Build(contacts, f, l, u);
}

int main()
{
	const float forward[3] = { 1, 0, 0 }, left[3] = { 0, 1, 0 }, up[3] = { 0, 0, 1 };
	const float flat[4][3] = { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } };
	const bool all[4] = { true, true, true, true };
	{
		Frame frame = BuildPitched(0, flat, all, forward, left, up);
		Check(frame.valid && frame.count == 4 && frame.mask == 15u
			&& NearVector(frame.up, up) && NearVector(frame.forward, forward)
			&& NearVector(frame.left, left), "level road keeps the body axes");
		float cross[3];
		Cross(frame.forward, frame.left, cross);
		Check(NearVector(cross, frame.up), "basis is right handed, forward x left is up");
	}
	{
		const float pi = 3.14159265f;
		const float angles[3] = { -pi * 0.5f, pi, 0.7f };
		const char* names[3] = { "wall frame turns with the car", "ceiling frame turns with the car",
			"oblique frame turns with the car" };
		for (int i = 0; i < 3; i++) {
			Frame frame = BuildPitched(angles[i], flat, all, forward, left, up);
			float u[3], f[3], l[3];
			Pitch(up, angles[i], u);
			Pitch(forward, angles[i], f);
			Pitch(left, angles[i], l);
			Check(frame.valid && NearVector(frame.up, u) && NearVector(frame.forward, f)
				&& NearVector(frame.left, l), names[i]);
		}
	}
	{
		//a car on the inside of the loop roof, upside down, drives with its own axes
		Frame frame = BuildPitched(3.14159265f, flat, all, forward, left, up);
		float delta[3];
		TangentDelta(frame, 2.0f, 0, delta);
		const float expected[3] = { -2.0f, 0, 0 };
		Check(NearVector(delta, expected), "throttle on the roof pushes along the inverted nose");
	}
	{
		//6 m loop, 2.67 m wheelbase, front contacts 25 degrees round from the rear
		const float spread = 0.445f;
		float front[3];
		Pitch(up, -spread, front);
		const float loop[4][3] = { { front[0], front[1], front[2] }, { front[0], front[1], front[2] },
			{ 0, 0, 1 }, { 0, 0, 1 } };
		Frame frame = BuildPitched(0, loop, all, forward, left, up);
		float expected[3];
		Pitch(up, -spread * 0.5f, expected);
		Check(frame.valid && frame.count == 4 && NearVector(frame.up, expected, 1.0e-3f),
			"loop curvature across the wheelbase averages into one surface");
	}
	{
		const float mixed[4][3] = { { -1, 0, 0 }, { -1, 0, 0 }, { 0, 0, 1 }, { 0, 0, 1 } };
		Frame frame = BuildPitched(0, mixed, all, forward, left, up);
		Check(frame.valid && frame.count == 2 && frame.mask == 12u && NearVector(frame.up, up),
			"floor and wall never average into a 45 degree ramp");
	}
	{
		const float lone[4][3] = { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } };
		const bool one[4] = { false, false, true, false };
		Frame frame = BuildPitched(0, lone, one, forward, left, up);
		Check(frame.valid && frame.count == 1 && frame.mask == 4u, "one wheel still orients the frame");
		const bool none[4] = {};
		Check(!BuildPitched(0, lone, none, forward, left, up).valid, "no contacts, no frame");
	}
	{
		//nose pointing straight along the normal, the projected left carries the basis
		const float noseDown[3] = { 0, 0, -1 };
		float f[3], l[3];
		bool ok = Basis(up, noseDown, left, f, l);
		float cross[3];
		Cross(f, l, cross);
		Check(ok && NearVector(l, left) && NearVector(cross, up) && Near(Dot(f, up), 0),
			"nose along the normal falls back to the body left");
	}
	{
		Check(Near(NormalForce(1000.0f, 1.0f), 1000.0f), "aligned axis carries the spring force");
		Check(Near(NormalForce(1000.0f, 0.5f), 2000.0f), "oblique face takes the force over the cosine");
		Check(NormalForce(1000.0f, 0.45f) == 0, "grazing face carries nothing");
		Check(NormalForce(-10.0f, 1.0f) == 0, "suspension never pulls");
	}
	{
		Check(Support(0, 14.0f) == 1.0f && Support(-14.0f - kFullOvertravel, 14.0f) == 1.0f,
			"full support to the overtravel allowance");
		Check(Support(-14.0f - kReleaseOvertravel, 14.0f) == 0, "released past the release overtravel");
		float mid = Support(-14.0f - 0.5f * (kFullOvertravel + kReleaseOvertravel), 14.0f);
		Check(mid > 0.45f && mid < 0.55f, "fades between them");
	}
	{
		Frame frame = BuildPitched(-1.2f, flat, all, forward, left, up);
		float velocity[3] = { 3.0f * frame.forward[0] + 5.0f * frame.up[0],
			3.0f * frame.forward[1] + 5.0f * frame.up[1], 3.0f * frame.forward[2] + 5.0f * frame.up[2] };
		float u, w;
		TangentVelocity(frame, velocity, u, w);
		Check(Near(u, 3.0f) && Near(w, 0), "normal velocity stays out of the tyre seed");
		float delta[3];
		TangentDelta(frame, 1.5f, -0.5f, delta);
		Check(Near(Dot(delta, frame.up), 0), "tyre delta has no normal part");
	}
	{
		const float diagonal[9] = { 1.0f / 2000, 0, 0, 0, 1.0f / 3500, 0, 0, 0, 1.0f / 4000 };
		float axis[3] = { 0.6f, 0, 0.8f }, impulse[3];
		bool ok = AxisImpulse(diagonal, axis, 0.3f, impulse);
		float change[3] = { diagonal[0] * impulse[0], diagonal[4] * impulse[1], diagonal[8] * impulse[2] };
		Check(ok && Near(Dot(change, axis), 0.3f, 1.0e-5f), "yaw impulse lands the requested rate about the normal");
		const float zero[9] = {};
		Check(!AxisImpulse(zero, axis, 0.3f, impulse), "no inertia, no impulse");
	}
	{
		//the interceptor's two-piece proxy, front piece then rear, sharing the belly line at x 0
		const float hull[][3] = {
			{ 0, -88, 34 }, { 0, 88, 34 }, { 0, -88, 129 }, { 0, 88, 129 },
			{ 124, -88, 19 }, { 124, 88, 19 }, { 208, -88, 129 }, { 208, 88, 129 }, { 208, -88, 44 }, { 208, 88, 44 },
			{ -209, -88, 129 }, { -209, 88, 129 }, { -125, -88, 19 }, { -125, 88, 19 },
			{ 0, -88, 34.4f }, { 0, 88, 34.4f }, { 0, -88, 129 }, { 0, 88, 129 }, { -209, -88, 44 }, { -209, 88, 44 } };
		float bottom[16][3];
		int count = BottomPoints(hull, 20, bottom, 16);
		bool roofless = true;
		for (int i = 0; i < count; i++) roofless = roofless && bottom[i][2] < 60;
		Check(count == 10 && roofless, "every underside corner, no roof, one belly pair");
		Check(BottomPoints(hull, 20, bottom, 4) == 4, "capacity bounds the corners");
		const float flat[][3] = { { 0, 0, 5 }, { 10, 0, 5 } };
		Check(BottomPoints(flat, 2, bottom, 16) == 0, "a shape with no height has no underside");
	}
	{
		//the dune buggy's proxy lists its tail first, sixteen corners of it before any of the nose
		float hull[40][3];
		int n = 0;
		for (int i = 0; i < 16; i++) {
			hull[n][0] = -170.0f + i * 5.0f; hull[n][1] = (i & 1) ? 83.0f : -83.0f; hull[n][2] = 28; n++;
		}
		for (int i = 0; i < 16; i++) {
			hull[n][0] = 120.0f + i * 4.6f; hull[n][1] = (i & 1) ? 82.0f : -82.0f; hull[n][2] = 29; n++;
		}
		hull[n][0] = 189; hull[n][1] = 0; hull[n][2] = 44; n++;
		hull[n][0] = 189; hull[n][1] = 0.5f; hull[n][2] = 36; n++;
		hull[n][0] = 0; hull[n][1] = 0; hull[n][2] = 120; n++;
		hull[n][0] = 50; hull[n][1] = 0; hull[n][2] = 110; n++;
		float bottom[16][3];
		int count = BottomPoints(hull, n, bottom, 16);
		float front = -1000, back = 1000, noseZ = 0;
		for (int i = 0; i < count; i++) {
			if (bottom[i][0] > front) front = bottom[i][0];
			if (bottom[i][0] < back) back = bottom[i][0];
			if (bottom[i][0] == 189) noseZ = bottom[i][2];
		}
		Check(count == 16 && front >= 189 && back <= -170, "past capacity the skids reach both ends of the hull");
		Check(noseZ == 36, "stacked corners keep the lowest");
	}
	Check(Near(SkidMargin(12, 0.7f, 10, 7, 1), 1.3f, 1e-4f), "a low racer's skids wait for its springs to bottom");
	Check(SkidMargin(20, 0.7f, 10, 7, 1) == 7, "a tall hull keeps the full margin");
	Check(SkidMargin(28, 0.7f, 30, 7, 1) == 1, "travel past the hull leaves the least margin");
	std::printf("%d failures\n", failures);
	return failures ? 1 : 0;
}
