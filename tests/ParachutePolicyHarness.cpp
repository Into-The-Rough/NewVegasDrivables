#include "../drivables/ParachutePolicy.h"
#include <cstdio>
#include <limits>
#include <initializer_list>

using namespace ParachutePolicy;
static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static EndReason Tick(FallState& st, bool unsupported, float dt = 0.1f,
	bool controller = true, bool swimming = false)
{
	FallState next;
	EndReason result = Update(st, controller, unsupported, swimming, dt, next);
	st = next;
	return result;
}

int main()
{
	Check(FlareDemand(1, 3) == 1 && FlareDemand(0.5f, 3) == 0.5f,
		"landing brake accepts keyboard and proportional stick pull within five metres");
	Check(FlareDemand(1, 5.01f) == 0 && FlareDemand(1, -0.1f) == 0
		&& FlareDemand(0.1f, 3) == 0 && FlareDemand(-1, 3) == 0,
		"high altitude, overhead hits, forward input and stick noise cannot flare");
	Check(FlareDemand(1, std::numeric_limits<float>::quiet_NaN()) == 0
		&& FlareDemand(std::numeric_limits<float>::quiet_NaN(), 3) == 0,
		"invalid ground/input fails closed");
	for (int rate : { 30, 60, 120 }) {
		float amount = 0;
		HorizontalVelocity braking = { 0, kOpenHorizontalSpeed };
		bool noReverse = true;
		for (int frame = 0; frame < rate; ++frame) {
			amount = StepFlare(amount, 1, 1.0f / rate);
			braking = SteerHorizontal(braking, 0, 0, 0, 0,
				kFlareBrakeResponse * amount, 1.0f / rate);
			noReverse &= braking.y >= 0;
		}
		Check(noReverse, "brake never accelerates backwards");
		Check(amount == 1 && braking.y == 0,
			"full flare stops a full-speed glide within one second at each frame rate");
		Check(StepFlare(amount, 0, 1.0f / rate) == 0,
			"release or lost ground evidence immediately restores ordinary flight");
	}
	Check(kFlareSinkSpeed * 70.0f * 0.0699219f > 1.0f,
		"flare descent cannot trip the existing near-zero landing detector");
	Check(kOpenSinkSpeed == 3.5f && kOpenFastSinkSpeed == 8.0f,
		"normal and crouch descent constants remain unchanged");
	HorizontalVelocity open;
	for (int i = 0; i < 60; i++)
		open = SteerHorizontal(open, 1, 0, kOpenHorizontalSpeed,
			kOpenSteerResponse, kOpenReleaseResponse, 1.0f / 60.0f);
	Check(std::fabs(open.x - kOpenHorizontalSpeed) < 0.001f && std::fabs(open.y) < 0.001f,
		"open canopy reaches its authored horizontal speed within one second");
	for (int i = 0; i < 90; i++)
		open = SteerHorizontal(open, -1, 0, kOpenHorizontalSpeed,
			kOpenSteerResponse, kOpenReleaseResponse, 1.0f / 60.0f);
	Check(std::fabs(open.x + kOpenHorizontalSpeed) < 0.001f,
		"open canopy can reverse full travel within one and a half seconds");
	HorizontalVelocity analogue;
	for (int i = 0; i < 60; i++)
		analogue = SteerHorizontal(analogue, 0, 0.5f, kOpenHorizontalSpeed,
			kOpenSteerResponse, kOpenReleaseResponse, 1.0f / 60.0f);
	Check(std::fabs(analogue.y - kOpenHorizontalSpeed * 0.5f) < 0.001f,
		"analogue stick magnitude scales canopy speed");
	HorizontalVelocity freefall;
	for (int i = 0; i < 120; i++)
		freefall = SteerHorizontal(freefall, 0, 1, kFreefallHorizontalSpeed,
			kFreefallSteerResponse, kFreefallReleaseResponse, 1.0f / 60.0f);
	Check(std::fabs(freefall.y - kFreefallHorizontalSpeed) < 0.001f,
		"freefall has bounded horizontal authority");
	float descent = -40.0f;
	for (int i = 0; i < 60; i++)
		descent = RecoverDescent(descent, kFreefallSinkSpeed,
			kFreefallVerticalResponse, 1.0f / 60.0f);
	Check(std::fabs(descent + kFreefallSinkSpeed) < 0.001f,
		"ordinary freefall recovers to the reduced terminal cap");
	Check(RecoverDescent(-12.0f, kFreefallSinkSpeed,
		kFreefallVerticalResponse, 0.1f) == -12.0f,
		"descent limiting never accelerates a slower fall");
	float fastCanopy = -kOpenSinkSpeed;
	for (int i = 0; i < 60; i++)
		fastCanopy = IncreaseDescent(fastCanopy, kOpenFastSinkSpeed,
			kOpenFastSinkResponse, 1.0f / 60.0f);
	Check(std::fabs(fastCanopy + kOpenFastSinkSpeed) < 0.001f,
		"fast canopy input reaches its deeper descent cap");
	Check(IncreaseDescent(-8.0f, kOpenFastSinkSpeed,
		kOpenFastSinkResponse, 0.1f) == -8.0f,
		"fast canopy input never slows an already faster descent");
	HorizontalVelocity rates[3];
	const int frames[3] = { 15, 30, 60 };
	for (int rate = 0; rate < 3; rate++) {
		float dt = 0.5f / frames[rate];
		for (int frame = 0; frame < frames[rate]; frame++)
			rates[rate] = SteerHorizontal(rates[rate], 1, 0,
				kOpenHorizontalSpeed, kOpenSteerResponse, kOpenReleaseResponse, dt);
	}
	Check(std::fabs(rates[0].x - rates[1].x) < 0.001f
		&& std::fabs(rates[1].x - rates[2].x) < 0.001f,
		"steering response is stable at 30, 60 and 120 fps");
	Check(CanopyWindBirths(0) == kCanopyWindMinimumBirths
		&& CanopyWindBirths(kCanopyWindStartSpeed) == kCanopyWindMinimumBirths,
		"canopy wind retains a subtle minimum trace");
	Check(std::fabs(CanopyWindBirths(7) - 3.0f) < 0.001f
		&& CanopyWindBirths(100) == kCanopyWindMaximumBirths,
		"canopy wind scales with airspeed and stays bounded");
	Check(CanopyWindBirths(std::numeric_limits<float>::quiet_NaN()) == 0,
		"invalid airspeed suppresses canopy particles");

	FallState st;
	Check(Tick(st, false) == kContinue && !st.armed,
		"a grounded vehicle exit does not create a fall session");
	bool normal = true;
	for (int jump = 0; jump < 20; jump++) {
		Tick(st, true);
		normal &= !Freefall(st, true, 0.6f);
		Tick(st, false);
	}
	Check(normal, "repeated ordinary jumps cannot re-arm freefall, even with a packed chute");
	Arm(st, false);
	Check(Tick(st, false, 0.25f) == kContinue && st.armed && !st.airborneSeen,
		"the supported controller sample inherited from riding gets a short grace");
	Check(!Freefall(st, false, 1), "an armed exit never animates on supported ground");
	Tick(st, true);
	Check(!Freefall(st, true, 0.25f), "the exit must reach the existing committed-fall threshold");
	Check(Freefall(st, true, 0.5f), "an actual airborne exit can use freefall");
	for (int i = 0; i < 600; i++) Tick(st, true);
	Check(Freefall(st, true, 60), "a long genuine fall is not cut off by the handoff timer");
	Check(Tick(st, false) == kLanded && !st.armed,
		"first supported or sliding contact ends the fall session");
	Tick(st, true);
	Check(!Freefall(st, true, 0.8f), "jumping immediately after a real landing stays vanilla");
	Arm(st, false);
	Tick(st, false, 0.25f);
	Tick(st, false, 0.25f);
	Check(Tick(st, false, 0.25f) == kNoAirborneHandoff && !st.armed,
		"an exit that never leaves the ground expires instead of waiting for a future jump");
	Tick(st, true);
	Check(!Freefall(st, true, 2), "an expired handoff cannot be revived by a later cliff or jump");
	Arm(st, true);
	Check(Freefall(st, true, 1), "deliberate canopy deployment owns its current fall");
	Tick(st, true);
	Check(Freefall(st, true, 1), "cutting away can continue that same fall");
	Tick(st, false);
	Check(!Freefall(st, true, 1), "cut-away permission cannot survive touchdown");
	Arm(st, true);
	Check(Tick(st, true, 0.1f, false) == kNoController && !st.armed,
		"losing the character controller cancels the fall");
	Tick(st, true);
	Check(!Freefall(st, true, 1), "a replacement controller does not revive old permission");
	Arm(st, true);
	Check(Tick(st, true, 0.1f, true, true) == kWater && !st.armed,
		"swimming ends the fall even if Havok still reports unsupported");
	Tick(st, true);
	Check(!Freefall(st, true, 1), "leaving water does not restore freefall");
	Arm(st, true);
	st = FallState();
	Check(!Freefall(st, true, 1), "mount, death and world-reset cleanup discard the session");
	Arm(st, false);
	Check(!Freefall(st, true, 1), "a new exit must observe its own controller handoff");
	Tick(st, true);
	Check(Freefall(st, true, 1), "another genuine exit re-arms normally after cleanup");
	Check(!Freefall(st, true, std::numeric_limits<float>::quiet_NaN()),
		"invalid fall time cannot enable presentation");
	Arm(st, false);
	Check(Tick(st, false, std::numeric_limits<float>::quiet_NaN()) == kNoAirborneHandoff,
		"invalid elapsed time cannot leave an unbounded handoff window");
	return failures ? 1 : 0;
}
