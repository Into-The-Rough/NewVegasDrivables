#include "../dynamics/TravelStopCore.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>

using namespace TravelStopCore;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

//a bar in the vertical plane, contacts at -half and +half, vertical normals
struct Bar
{
	float mass = 1200, half = 0.75f, inertia = 0;
	float vz = 0, w = 0;
	float PointVz(float x) const { return vz + w * x; }
	float InverseMass(float x) const { return 1.0f / mass + x * x / inertia; }
	void Impulse(float x, float j) { vz += j / mass; w += j * x / inertia; }
};

static void Solve(Bar& bar, const float gap[2], float dt)
{
	float x[2] = { -bar.half, bar.half }, accumulated[2] = {};
	for (int pass = 0; pass < kPasses; pass++)
		for (int c = 0; c < 2; c++) {
			float delta = Step(-bar.PointVz(x[c]), AllowedApproach(gap[c], dt),
				bar.InverseMass(x[c]), accumulated[c]);
			bar.Impulse(x[c], delta);
		}
}


//a corner at its stop on a surface closing on it at accel havok units per s^2, a loop's curve at speed
struct Curve
{
	float worst = 0, last = 0, highest = 0;
};

static Curve RideCurve(float accel, float fps, bool lead, float bumpAt = -1, float bump = 0)
{
	const float dt = 1.0f / fps, recovery = 10.0f;
	float gap = 0, v = 0;
	Lead memory;
	Curve out;
	for (int frame = 0; frame < (int)(fps * 0.5f); frame++) {
		if (bumpAt >= 0 && frame == (int)(bumpAt * fps)) gap -= bump;
		float allowed = RecoveringApproach(gap, dt, recovery) - (lead ? LeadSpeed(memory, gap, dt) : 0);
		if (v > allowed) v = allowed;
		if (lead) Remember(memory, gap, v, dt);
		gap -= v * dt + 0.5f * accel * dt * dt;
		v += accel * dt;
		if (gap < out.worst) out.worst = gap;
		if (gap > out.highest) out.highest = gap;
		out.last = gap;
	}
	return out;
}

int main()
{
	constexpr float dt = 1.0f / 60.0f;
	float accumulated = 0;
	Check(Step(-2.0f, 0.0f, 0.001f, accumulated) == 0 && accumulated == 0, "a rising corner is left alone");
	accumulated = 0;
	Check(Step(5.0f, AllowedApproach(0.2f, dt), 0.001f, accumulated) == 0, "a corner with travel left this step is left alone");
	accumulated = 0;
	float delta = Step(19.5f, 0.0f, 1.0f / 300.0f, accumulated);
	Check(std::fabs(delta / 300.0f - 19.5f) < 1.0e-3f, "a corner at full travel loses all its closing speed");
	Check(AllowedApproach(-0.05f, dt) == 0, "a corner past full travel may not close further");
	Check(Climbable(-10.0f, 25.0f) && !Climbable(-16.0f, 25.0f), "a kerb is climbed, a step taller than half the wheel is not");

	Bar level;
	level.inertia = level.mass * level.half * level.half / 3.0f;
	level.vz = -19.5f;
	float flat[2] = { 0.0f, 0.0f };
	Solve(level, flat, dt);
	Check(std::fabs(level.vz) < 0.05f && std::fabs(level.w) < 0.05f, "a level landing at full travel stops without spin");

	Bar tilted;
	tilted.inertia = tilted.mass * tilted.half * tilted.half / 3.0f;
	tilted.vz = -19.5f;
	float low[2] = { 0.0f, 0.24f };
	Solve(tilted, low, dt);
	float lowSide = tilted.PointVz(-tilted.half), highSide = tilted.PointVz(tilted.half);
	Check(lowSide > -0.05f, "the low side stops at full travel");
	Check(-highSide <= AllowedApproach(low[1], dt) + 0.05f, "the high side never closes past its own travel");
	Check(tilted.vz > -19.5f * 0.5f, "a tilted landing loses most of its fall");

	float x[4] = { 0, 3, 0, 3 }, y[4] = { 0, 0, 2, 2 }, z[4] = { 0, 0, 0, 0 };
	Plane flatPlane = FitPlane(x, y, z);
	Check(flatPlane.valid && flatPlane.gx == 0 && flatPlane.gy == 0, "flat probes give level ground");
	float rampZ[4] = { 0, 1.5f, 0, 1.5f };
	Plane ramp = FitPlane(x, y, rampZ);
	float normal[3];
	float length = Normal(ramp, normal);
	Check(ramp.valid && std::fabs(ramp.gx - 0.5f) < 1.0e-4f && std::fabs(length - std::sqrt(1.25f)) < 1.0e-4f, "a ramp gives its rise");
	float wallZ[4] = { 0, 9, 0, 9 };
	Check(!FitPlane(x, y, wallZ).valid, "a wall reads as level ground");
	float line[4] = { 0, 1, 2, 3 }, lineZ[4] = { 0, 0, 0, 0 };
	Check(!FitPlane(line, line, lineZ).valid, "probes in a line give no plane");
	Check(RecoveringApproach(2.0f, 0.02f, 10.0f) == AllowedApproach(2.0f, 0.02f),
		"short of the stop the recovering stop matches the plain one");
	Check(RecoveringApproach(-0.1f, 0.02f, 10.0f) == -5.0f, "a small overrun is undone in one step");
	Check(RecoveringApproach(-1.0f, 0.02f, 10.0f) == -10.0f, "a deep overrun eases out at the recovery speed");
	{
		//40 m/s round a 9 m loop is 178 m/s^2, 1780 havok units
		Curve held = RideCurve(1780, 80, false);
		std::printf("loop curve without lead: worst %.3f last %.3f\n", held.worst, held.last);
		Check(held.last < -0.3f, "a stop that only stops the closing speed sinks into a curving deck");
		for (float fps : { 30.0f, 60.0f, 80.0f, 144.0f }) {
			Curve led = RideCurve(1780, fps, true);
			float sag = 0.5f * 1780 / (fps * fps);
			std::printf("loop curve with lead %.0f fps: worst %.3f last %.3f\n", fps, led.worst, led.last);
			Check(led.worst >= -2 * sag - 0.001f && std::fabs(led.last) < 0.01f,
				"a stop that leads the curve holds it once the curve repeats");
		}
		Curve resting = RideCurve(98, 60, true);
		Check(std::fabs(resting.last) < 0.01f && resting.highest < 0.01f, "standing under gravity neither sinks nor lifts");
		Curve bumped = RideCurve(98, 60, true, 0.2f, 1.0f);
		Curve plain = RideCurve(98, 60, false, 0.2f, 1.0f);
		std::printf("bump: highest %.3f plain %.3f last %.3f\n", bumped.highest, plain.highest, bumped.last);
		Check(bumped.highest < 0.5f && std::fabs(bumped.last) < 0.05f,
			"a one-off step is eased out at the recovery speed, not launched by the lead");
	}
	return failures ? 1 : 0;
}
