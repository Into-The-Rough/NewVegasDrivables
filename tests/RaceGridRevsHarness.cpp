#include <cstdint>
#include <cmath>
#include <cstdio>
using UInt32 = std::uint32_t;

void Log(const char*, ...) {}

#include "../dynamics/DynamicsCore.h"
#include "../drivables/RaceGridRevs.cpp"

using namespace DrivingDynamics;
namespace Revs = Drivables::RaceGridRevs;

static int s_failures = 0;

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) s_failures++;
}

constexpr float kStep = 1.0f / 60.0f;
constexpr float kFlyby = 5.5f;
constexpr float kCount = 3.0f;

static float TimeToGo(float t)
{
	return t < kFlyby ? Revs::kUnknownTimeToGo : kFlyby + kCount - t;
}

static Parameters Car()
{
	Parameters p;
	p.engineTorque = 235.0f;
	p.engineInertia = 0.32f + p.engineTorque * 0.0002f;
	p.clutchCapacity = p.engineTorque * 1.65f;
	return p;
}

static void Support(FrameInput& input)
{
	for (int w = 0; w < kPatchCount; w++) {
		input.hit[w] = input.supported[w] = true;
		input.support[w] = 1.0f;
		input.freeRolling[w] = true;
	}
	input.drivetrain = input.integrate = input.engineOn = true;
	input.normalAcceleration = 9.81f;
}

struct Held {
	float maxSpeed = 0, maxAxle = 0, maxClutch = 0, maxRPM = 0, finalRPM = 0;
	bool valid = true, gearKept = true;
};

//the grid hold as Drivables.cpp feeds it, brake and handbrake on, the box in neutral or not
static Held Hold(State& state, const Parameters& p, UInt32 seed, bool neutral)
{
	Held held;
	Reset(state, p);
	FrameInput input;
	Support(input);
	input.dt = kStep;
	input.brake = input.handbrake = 1;
	input.parkHold = true;
	//parked on its slot first, as a racer arrives
	for (float t = 0; t < 1.0f; t += kStep) StepFrame(state, p, input);
	input.neutral = neutral;
	for (float t = 0; t < kFlyby + kCount; t += kStep) {
		input.throttle = Revs::Pattern(seed, t, TimeToGo(t));
		input.driveDirection = input.throttle > 0 ? 1.0f : 0;
		input.positivePowerAllowed = input.throttle != 0;
		held.valid = StepFrame(state, p, input) && held.valid;
		float speed = std::fabs(state.forward);
		if (speed > held.maxSpeed) held.maxSpeed = speed;
		if (std::fabs(state.axleTorque) > held.maxAxle) held.maxAxle = std::fabs(state.axleTorque);
		if (state.clutch > held.maxClutch) held.maxClutch = state.clutch;
		float rpm = OmegaToRPM(state.engineOmega);
		if (rpm > held.maxRPM) held.maxRPM = rpm;
		if (state.gear != 1 || state.direction != 1) held.gearKept = false;
	}
	held.finalRPM = OmegaToRPM(state.engineOmega);
	return held;
}

struct Launch {
	float peakAccel = 0, speed = 0, firstStepRPM = 0;
	bool valid = true;
};

static Launch Go(State& state, const Parameters& p, float seconds)
{
	Launch launch;
	FrameInput input;
	Support(input);
	input.dt = kStep;
	input.throttle = 1;
	input.driveDirection = 1;
	input.positivePowerAllowed = true;
	float before = OmegaToRPM(state.engineOmega);
	for (float t = 0; t < seconds; t += kStep) {
		input.loadTargetLong = state.contactAccelerationLong;
		launch.valid = StepFrame(state, p, input) && launch.valid;
		if (t == 0) launch.firstStepRPM = std::fabs(OmegaToRPM(state.engineOmega) - before);
		if (state.accelerationLong > launch.peakAccel) launch.peakAccel = state.accelerationLong;
	}
	launch.speed = state.forward;
	return launch;
}

int main()
{
	constexpr UInt32 kRacers = 8;
	float onset[kRacers][64] = {};
	UInt32 onsets[kRacers] = {};
	float calmShare[kRacers] = {}, calmMean[kRacers] = {}, urgentMean[kRacers] = {}, urgentMin[kRacers];
	bool identical = true, bounded = true;
	for (UInt32 r = 0; r < kRacers; r++) {
		urgentMin[r] = 1;
		float previous = 0;
		UInt32 calmFrames = 0, urgentFrames = 0;
		for (float t = 0; t < kFlyby + kCount; t += kStep) {
			float go = TimeToGo(t);
			float value = Revs::Pattern(r * 2654435761u + 17, t, go);
			if (value < 0 || value > 1 || !std::isfinite(value)) bounded = false;
			if (value != Revs::Pattern(r * 2654435761u + 17, t, go)) bounded = false;
			if (r && value != Revs::Pattern(17, t, go)) identical = false;
			if (previous == 0 && value > 0 && onsets[r] < 64) onset[r][onsets[r]++] = t;
			previous = value;
			if (go > 2.0f) {
				calmFrames++;
				calmMean[r] += value;
				if (value > 0) calmShare[r] += 1;
			} else if (go < Revs::kUrgentSeconds * 0.5f) {
				urgentFrames++;
				urgentMean[r] += value;
				if (value < urgentMin[r]) urgentMin[r] = value;
			}
		}
		calmShare[r] /= calmFrames;
		calmMean[r] /= calmFrames;
		urgentMean[r] /= urgentFrames;
	}
	Check(bounded, "pattern stays in 0..1 and repeats for the same seed and clock");
	Check(!identical, "racers do not rev in unison");
	UInt32 shared = 0, total = 0;
	for (UInt32 a = 0; a < kRacers; a++)
		for (UInt32 i = 0; i < onsets[a]; i++) {
			total++;
			for (UInt32 b = 0; b < kRacers; b++)
				if (b != a)
					for (UInt32 j = 0; j < onsets[b]; j++)
						if (std::fabs(onset[a][i] - onset[b][j]) < kStep * 0.5f) {
							shared++;
							b = kRacers;
							break;
						}
		}
	Check(total > kRacers * 4 && shared * 4 < total, "blip onsets mostly fall on different frames between racers");
	bool calmBlips = true, builds = true, floor = true;
	for (UInt32 r = 0; r < kRacers; r++) {
		if (calmShare[r] < 0.05f || calmShare[r] > 0.45f) calmBlips = false;
		std::printf("racer %u calm share %.2f mean %.3f, last half second mean %.3f min %.3f\n", r, calmShare[r], calmMean[r],
			urgentMean[r], urgentMin[r]);
		if (urgentMean[r] < calmMean[r] * 2.0f) builds = false;
		if (urgentMin[r] < Revs::kUrgentFloor * 0.5f) floor = false;
	}
	Check(calmBlips, "every racer blips on its own rhythm while the grid waits");
	Check(builds, "the last half second before GO is at least twice as busy");
	Check(floor, "the last half second never drops off the throttle");
	bool zeroAtGo = true;
	for (float t = 0; t < 20; t += 0.013f)
		if (Revs::Pattern(5, t, 0) != 0 || Revs::Pattern(5, t, -t) != 0) zeroAtGo = false;
	Check(zeroAtGo, "no throttle at or after GO");

	Revs::Reset();
	bool silentBeforeGrid = Revs::Throttle(3) == 0 && !Revs::Running();
	float peak = 0;
	for (float t = 0; t < kFlyby + kCount; t += kStep) {
		Revs::Advance(kStep, true, TimeToGo(t + kStep));
		float value = Revs::Throttle(3);
		if (value > peak) peak = value;
	}
	Revs::Advance(kStep, true, -0.01f);
	bool endedAtGo = !Revs::Running() && Revs::Throttle(3) == 0;
	Revs::Advance(kStep, true, 2.0f);
	Revs::Reset();
	bool endedAtReset = !Revs::Running() && Revs::Throttle(3) == 0;
	Revs::Advance(kStep, false, 2.0f);
	Check(silentBeforeGrid && peak > 0.3f && endedAtGo && endedAtReset && Revs::Throttle(3) == 0,
		"the race table revs only between grid start and GO, and a reset or cancel stops it");

	Parameters p = Car();
	State held;
	Held neutral = Hold(held, p, 99, true);
	Check(neutral.valid && neutral.maxSpeed < 0.02f && neutral.maxAxle < 0.5f && neutral.maxClutch < 0.01f && neutral.gearKept,
		"held in neutral: no drive reaches the wheels and the box stays in first");
	Check(neutral.maxRPM > p.engineIdleRPM + 1500.0f && neutral.maxRPM < p.engineMaxRPM * 1.01f,
		"held in neutral: the engine revs free, up to the limiter at most");
	State engaged;
	Held geared = Hold(engaged, p, 99, false);
	Check(geared.maxClutch > 0.1f, "control: in gear the launch clutch would bite against the brakes");
	std::printf("held rpm max %.0f final %.0f clutch %.3f axle %.2f speed %.4f, in gear clutch %.2f\n",
		neutral.maxRPM, neutral.finalRPM, neutral.maxClutch, neutral.maxAxle, neutral.maxSpeed, geared.maxClutch);

	State idle;
	Reset(idle, p);
	Launch fromIdle = Go(idle, p, 3.0f);
	Launch fromRevs = Go(held, p, 3.0f);
	Check(fromIdle.valid && fromRevs.valid && fromRevs.speed > 5.0f, "GO hands over to normal driving");
	Check(fromRevs.firstStepRPM < 150.0f, "GO keeps the engine note continuous");
	Check(fromRevs.peakAccel < fromIdle.peakAccel * 1.25f + 0.5f, "GO from the revs launches no harder than a clutch-limited launch");
	std::printf("launch idle peak %.2f m/s2 speed %.2f, revved peak %.2f speed %.2f, first step %.0f rpm\n",
		fromIdle.peakAccel, fromIdle.speed, fromRevs.peakAccel, fromRevs.speed, fromRevs.firstStepRPM);
	return s_failures ? 1 : 0;
}
