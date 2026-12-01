#include "../drivables/VehicleBailout.h"

#include <cmath>
#include <cstdio>

using namespace VehicleBailout;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance = 0.001f)
{
	return std::fabs(a - b) <= tolerance;
}

static float RunCoastRighting(float hz)
{
	float tilt = 0.70f;
	Vector3 angular;
	float frame = 1.0f / hz;
	for (float time = 0; time < 1.0f - 0.000001f; time += frame) {
		float dt = 1.0f - time < frame ? 1.0f - time : frame;
		Vector3 up = { std::sin(tilt), 0, std::cos(tilt) };
		Vector3 output;
		if (!StabilizeCoastAngular(up, angular, dt, output)) break;
		tilt += output.y * dt;
		angular = output;
	}
	return tilt;
}

int main()
{
	Outcome safe = Classify(5.99f, false);
	Outcome edge = Classify(6.0f, false);
	Outcome ten = Classify(10.0f, false);
	Outcome twenty = Classify(20.0f, false);
	Outcome fatal = Classify(30.0f, false);
	Check(safe.kind == kSafe && safe.damage == 0, "settled low-speed exit safe");
	Check(Classify(4.4704f, false).kind == kSafe, "ten mph exit safe");
	Check(edge.kind == kRagdoll && edge.damage == 0, "safe-speed edge ragdolls");
	Check(ten.kind == kRagdoll && Near(ten.damage, 6.4f), "ten metre damage curve");
	Check(twenty.kind == kRagdoll && Near(twenty.damage, 78.4f), "twenty metre damage curve");
	Check(fatal.kind == kFatal, "fatal-speed edge kills");
	Check(Classify(0, true).kind == kRagdoll, "unsettled stationary exit ragdolls");
	Check(Classify(std::nanf(""), false).kind == kSafe, "nan speed fails safe");
	Check(Classify(0, false, true).kind == kFreefall, "airborne hover exit freefalls");
	Check(Classify(40.0f, false, true).kind == kFreefall, "airborne fatal-speed exit still freefalls");
	Outcome freefall = Classify(20.0f, true, true);
	Check(freefall.kind == kFreefall && freefall.damage == 0, "freefall exits take no doorway damage");

	Vector3 linear = { 10, 0, 0 };
	Vector3 angular = { 0, 0, 2 };
	Vector3 offset = { 0, -1.5f, 0 };
	Vector3 exit = ExitPointVelocity(linear, angular, offset);
	Check(Near(exit.x, 13) && Near(exit.y, 0) && Near(exit.z, 0),
		"angular velocity adds at exit point");
	Check(Near(Length(exit), 13), "exit-point speed magnitude");

	Vector3 stabilizedSeed;
	Check(SeedStabilizedCoastAngular({ 2.33f, -2.84f, 18.51f }, stabilizedSeed)
		&& Near(stabilizedSeed.x, 0) && Near(stabilizedSeed.y, 0)
		&& Near(stabilizedSeed.z, kStabilizedCoastYawRate),
		"stabilized coast strips tilt and caps crash yaw at handoff");
	Vector3 stabilized;
	Check(StabilizeCoastAngular({ 0, 0, 1 }, { 4, -3, 2 }, 1.0f / 60.0f,
		stabilized) && Near(stabilized.x, 0) && Near(stabilized.y, 0)
		&& stabilized.z > 0 && stabilized.z < 2,
		"upright coast rejects tilt impulse and damps yaw");
	Check(StabilizeCoastAngular({ 0.5f, 0, 0.8660254f }, {}, 1.0f / 60.0f,
		stabilized) && Near(stabilized.x, 0) && stabilized.y < -1.9f,
		"tilted coast commands the shortest upright rotation");
	Check(StabilizeCoastAngular({ 1, 0, 0 }, {}, 1.0f / 60.0f, stabilized)
		&& Near(Length(stabilized), kStabilizedCoastRightingRate),
		"coast righting rate is bounded");
	float righted30 = RunCoastRighting(30.0f);
	float righted120 = RunCoastRighting(120.0f);
	Check(std::fabs(righted120) < 0.01f && Near(righted30, righted120, 0.003f),
		"coast righting converges across frame rates");
	Check(!StabilizeCoastAngular({ 0, 0, 0 }, {}, 1.0f / 60.0f, stabilized)
		&& !StabilizeCoastAngular({ 0, 0, 1 }, {}, std::nanf(""), stabilized),
		"invalid coast attitude fails without a body write");

	Vector3 slide = SlideDirection({ 10, 0, 0 }, { 0, 1, 0 });
	Check(slide.x > 0.90f && slide.y > 0.35f && Near(Length(slide), 1),
		"slide retains momentum with outward bias");
	Vector3 verticalSlide = SlideDirection({ 0, 0, 20 }, { -1, 0, 0 });
	Check(verticalSlide.x < -0.95f && std::fabs(verticalSlide.z) < 0.15f,
		"slide impulse stays near horizontal");
	Vector3 idleSlide = SlideDirection({}, { 0, -1, 0 });
	Check(Near(idleSlide.x, 0) && Near(idleSlide.y, -1) && Near(idleSlide.z, 0),
		"stationary unsettled exit moves outward");
	Check(Near(PushForce(3), 6) && Near(PushForce(12), 12)
		&& Near(PushForce(30), 24), "push force is bounded");

	Vector3 pushSlide = { 0, 1, 0 }, pushSide = { 1, 0, 0 };
	ClearPush open = ChooseClearPush(pushSlide, pushSide, 300, 20, 200);
	Check(!open.side && Near(open.scale, 1) && Near(open.direction.y, 1),
		"clear slide keeps the full shove");
	ClearPush turned = ChooseClearPush(pushSlide, pushSide, 40, 250, 200);
	Check(turned.side && Near(turned.scale, 1) && Near(turned.direction.x, 1),
		"walled slide turns to a clear side");
	ClearPush shortened = ChooseClearPush(pushSlide, pushSide, 40, 100, 200);
	Check(shortened.side && Near(shortened.scale, 0.5f),
		"both blocked shortens along the clearer side");
	ClearPush pinned = ChooseClearPush(pushSlide, pushSide, -10, -20, 200);
	Check(!pinned.side && Near(pinned.scale, 0) && Near(pinned.direction.y, 1),
		"pinned rider keeps the knockdown with no shove");
	ClearPush unknown = ChooseClearPush(pushSlide, pushSide, std::nanf(""), 500, 200);
	Check(!unknown.side && Near(unknown.scale, 1),
		"an unmeasured slide keeps the original shove");

	BalanceLossState balance;
	bool premature = false;
	for (int i = 0; i < 29; i++)
		premature |= balance.Advance(6.0f, 1.0f, 5.0f, true,
			0.55f, 0.30f, 3.0f, 0.01f);
	Check(!premature, "balance overload waits for hold time");
	Check(balance.Advance(6.0f, 1.0f, 5.0f, true,
		0.55f, 0.30f, 3.0f, 0.02f), "sustained extreme turn loses balance");
	Check(!balance.Advance(12.0f, 0.5f, 5.0f, true,
		0.55f, 0.20f, 3.0f, 0.10f), "partial steering cannot lose balance");
	Check(!balance.Advance(12.0f, 1.0f, 2.0f, true,
		0.55f, 0.20f, 3.0f, 0.10f), "low-speed steering cannot lose balance");
	Check(!balance.Advance(12.0f, 1.0f, 5.0f, false,
		0.55f, 0.20f, 3.0f, 0.10f), "airborne steering cannot lose balance");
	Check(!balance.Advance(std::nanf(""), 1.0f, 5.0f, true,
		0.55f, 0.20f, 3.0f, 0.10f), "invalid balance input fails safe");
	Check(!balance.Advance(12.0f, 1.0f, 5.0f, true,
		0.55f, 0.20f, 3.0f, 0.25f), "large frame gap fails safe");

	CoastRestState rest;
	bool settled = false;
	for (int i = 0; i < 55; i++)
		settled = rest.Advance(0.1f, 0.1f, 1.0f / 75.0f);
	Check(!settled, "coast does not settle early");
	settled = rest.Advance(0.1f, 0.1f, 1.0f / 75.0f);
	Check(!settled, "coast threshold remains strict");
	settled = rest.Advance(0.1f, 0.1f, 1.0f / 75.0f);
	Check(settled, "coast settles after stable interval");
	rest.Advance(1.0f, 0.1f, 1.0f / 75.0f);
	Check(rest.stableTime == 0, "motion resets coast interval");
	Check(!CoastTimedOut(19.9f, 20.0f, true, 30.0f, 2.0f), "a coast runs its full time");
	Check(CoastTimedOut(20.0f, 20.0f, true, 30.0f, 2.0f), "a hull coast ends on time at any speed");
	Check(!CoastTimedOut(25.0f, 20.0f, false, 2.5f, 2.0f), "a moving actor vehicle is never frozen by the time limit");
	Check(CoastTimedOut(25.0f, 20.0f, false, 2.0f, 2.0f), "a slow actor vehicle ends on the time limit");
	Check(!CoastTimedOut(25.0f, 20.0f, false, std::nanf(""), 2.0f), "an unreadable speed never freezes an actor vehicle");
	Check(!CoastTimedOut(1000.0f, 0, true, 0, 2.0f), "no limit when it is off");
	Check(!CoastTimedOut(std::nanf(""), 20.0f, true, 0, 2.0f), "an invalid clock never ends a coast");
	Check(kDepartingRiderHoldSeconds > kCoastStableTime && kDepartingRiderHoldSeconds <= 5.0f,
		"a departing rider holds the hull no longer than five seconds");

	float datum = 0;
	Check(SupportPlaneDatum(12, 12, 4, 4, 160, 130, datum)
		&& Near(datum, 7.586207f), "coast support datum follows asymmetric wheelbase");
	Check(SupportPlaneDatum(42, 38, 42, 38, 160, 130, datum)
		&& Near(datum, 40), "coast support datum cancels cross-slope at center");
	Check(!SupportPlaneDatum(0, 0, 0, 0, 0, 130, datum),
		"coast support datum rejects invalid geometry");
	float lift = 0;
	Check(CoastVisualLift(4322.4f, 4347.0f, 0, 120, lift)
		&& Near(lift, 24.6f), "coast visual follows support while proxy settles");
	Check(CoastVisualLift(4322.4f, 4347.0f, 7.0f, 120, lift)
		&& Near(lift, 31.6f), "coast visual includes parked datum correction");
	Check(!CoastVisualLift(4380, 4347, 0, 120, lift),
		"coast visual leaves airborne proxy motion intact");
	Check(!CoastVisualLift(4200, 4347, 0, 120, lift),
		"coast visual rejects distant support");
	Check(!CoastVisualLift(4345, 4347, -4, 120, lift),
		"coast visual never pushes a supported proxy down");

	return failures ? 1 : 0;
}
