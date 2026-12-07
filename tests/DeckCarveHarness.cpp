#include "../drivables/ConfigDocument.h"
#include "../drivables/ProfileConfig.h"
#include "../drivables/SteeringRuntime.h"
#include "../dynamics/DeckDynamics.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>

void Log(const char*, ...) {}

namespace Drivables {
	float Approach(float current, float target, float rate, float dt)
	{
		return current + (target - current) * std::min(rate * dt, 1.0f);
	}
}

using namespace DrivingDynamics;
using Drivables::Config;
namespace Steering = Drivables::SteeringRuntime;

static int failures = 0;

static void Check(bool ok, const char* condition)
{
	if (!ok) {
		std::printf("FAIL %s\n", condition);
		++failures;
	}
}

struct Ride {
	const Config& c;
	Parameters p;
	Steering::State steering;
	DeckDynamics::Params kick;
	DeckDynamics::State deck;
	State body;
	int fps;
	int strokes = 0;

	Ride(const Config& config, int rate, float forward = 0)
		: c(config), p(Drivables::BuildDynamicsParameters(c)), fps(rate)
	{
		Reset(body, p);
		body.forward = deck.velocity = forward;
		kick = {c.riddenMass, c.kickForce, c.kickTopSpeed, c.kickDriveTime, c.kickCadence,
			c.kickSprintScale, c.deckDrag, c.deckRollingHard, c.deckRollingSoft, c.deckBrake, c.kickReverseSpeed};
	}

	void Step(float left, int push = 0, bool ground = true)
	{
		float seed = body.forward;
		FrameInput in;
		in.dt = 1.0f / fps;
		in.integrate = true;
		in.positivePowerAllowed = push != 0;
		in.motorcycleHandlingPreset = c.handlingPreset;
		in.loadTargetLong = body.contactAccelerationLong;
		in.loadTargetLat = body.contactAccelerationLat;
		in.suspensionLoadMeasured = true;
		in.suspensionLoadAuthority = c.supportRide != 0;
		for (int w = 0; w < kPatchCount; ++w) {
			in.hit[w] = in.supported[w] = ground && PatchActive(p, w);
			in.support[w] = in.supported[w] ? 1.0f : 0.0f;
			in.suspensionLoad[w] = in.support[w] * p.mass * in.normalAcceleration / (p.bicycle ? 2 : 4);
			in.surfaceFriction[w] = c.gripHard;
			in.freeRolling[w] = true;
		}
		auto controls = Steering::Advance(steering, c,
			{seed, body.left, -body.yawRate, body.patch[0].steer},
			{in.dt, -left, (float)push, 0, true, false, false}, {in.supported, in.support});
		in.steering = -controls.wheelAngle;
		in.motorcycleRiderCommand = controls.rider;
		in.motorcycleLateralG = controls.envelope.lateralG;
		Check(StepFrame(body, p, in), "solver returned a finite frame");
		if (c.deckPropulsion) {
			float roll = ground ? DeckDynamics::RollingSpeed(deck, seed, body.forward, body.left, in.dt) : body.forward;
			bool planted = deck.kickActive;
			DeckDynamics::Advance(deck, kick, push > 0, push < 0, false, false, ground, roll, false, 0, in.dt);
			if (!planted && deck.kickActive) ++strokes;
			body.forward = deck.velocity;
		}
	}

	void Hold(int frames, float left, int push = 0, bool ground = true)
	{
		for (int i = 0; i < frames; ++i) Step(left, push, ground);
	}
};

struct Slalom {
	float kickSpeed;
	std::array<float, 4> turn;
	float coastSpeed, coastYaw, coastLean;
};

static Slalom SlalomRun(const Config& c, int fps, bool twoPushes)
{
	Ride r(c, fps);
	if (twoPushes) {
		for (int push = 0; push < 2; ++push) {
			r.Step(0, 1);
			r.Hold(fps - 1, 0);
		}
		Check(r.strokes == 2, "two separate forward presses produce exactly two pushes");
	} else {
		r.Hold(8 * fps, 0, 1);
	}
	Slalom result{};
	result.kickSpeed = r.body.forward;
	Check(result.kickSpeed > (twoPushes ? 1.0f : 4.0f) && result.kickSpeed < c.kickTopSpeed, "kicks launch from rest");
	for (unsigned i = 0; i < result.turn.size(); ++i) {
		float direction = i % 2 ? -1.0f : 1.0f;
		float before = r.body.heading;
		r.Hold(fps, direction * .65f);
		result.turn[i] = r.body.heading - before;
		Check(direction * result.turn[i] > .04f, "each slalom gate turns the board toward the stick");
		Check(direction * r.body.patch[0].steer > 0 && direction * r.body.patch[2].steer < 0,
			"front and rear trucks steer in opposite directions");
		Check(direction * r.body.leanAngle < 0, "the rider banks into the requested turn");
	}
	r.Hold(2 * fps, 0);
	result.coastSpeed = r.body.forward;
	result.coastYaw = r.body.yawRate;
	result.coastLean = r.body.leanAngle;
	Check(result.coastSpeed > 1 && result.coastSpeed < result.kickSpeed, "release preserves a rolling coast");
	Check(std::fabs(result.coastYaw) < .06f && std::fabs(result.coastLean) < .02f, "release straightens the trucks and board");
	std::printf("%3d FPS %d pushes, %.3f m/s, gates %.3f %.3f %.3f %.3f rad, coast %.3f m/s yaw %.4f lean %.4f\n",
		fps, r.strokes, result.kickSpeed, result.turn[0], result.turn[1], result.turn[2], result.turn[3],
		result.coastSpeed, result.coastYaw, result.coastLean);
	return result;
}

static void SmallInputs(const Config& c, int fps)
{
	float previous = 0;
	for (float input : {.10f, .25f, .50f, 1.0f}) {
		Ride left(c, fps, 6), right(c, fps, 6);
		left.Hold(fps, input);
		right.Hold(fps, -input);
		float angle = left.body.heading;
		std::printf("  steer command %.2f left/right %.4f / %.4f rad, yaw %.4f, front/rear %.4f / %.4f\n",
			input, angle, right.body.heading, left.body.yawRate, left.body.patch[0].steer, left.body.patch[2].steer);
		Check(angle > .01f && angle > previous, "off-centre stick makes progressively wider heading changes");
		Check(std::fabs(angle + right.body.heading) < .002f, "left and right turns mirror");
		previous = angle;
	}
}

static void PressureChange(const Config& c, int fps)
{
	Ride r(c, fps, 8);
	r.Hold(fps, .5f);
	float settled = r.body.leanAngle;
	r.Step(-.5f);
	Check(settled < 0 && r.body.leanAngle < 0 && r.body.patch[0].steer > 0,
		"reversing the stick crosses centre through the existing bank");
	r.Hold(fps - 1, -.5f);
	Check(r.body.leanAngle > 0 && r.body.yawRate < 0, "weight and heading complete the change of side");
	float maximumG = 0;
	for (int i = 0; i < fps; ++i) {
		r.Step(-1);
		maximumG = std::max(maximumG, std::fabs(r.body.contactAccelerationLat) / 9.81f);
	}
	std::printf("  full pressure after reversal: %.3f g peak, %.3f g rider limit\n", maximumG, c.riderBalanceLimitG);
	Check(maximumG > .1f && maximumG < c.riderBalanceLimitG, "full pressure after reversal stays below the authored lateral-g limit");
}

static void ReverseAndAir(const Config& c, int fps)
{
	Ride reverse(c, fps);
	reverse.Hold(3 * fps, 0, -1);
	Check(reverse.body.forward < -.5f, "backward pushes start the board rolling in reverse");
	reverse.Hold(fps, .55f, -1);
	Check(reverse.body.heading < -.02f && reverse.body.yawRate < 0, "a reverse carve has opposite heading response");
	Ride rest(c, fps);
	rest.Hold(fps, 1);
	Check(std::fabs(rest.body.yawRate) < 1e-5f && std::fabs(rest.body.forward) < 1e-5f, "leaning at rest cannot pivot or propel the board");

	Ride air(c, fps, 6);
	air.Hold(fps, .55f);
	Ride coast = air;
	float takeoffYaw = air.body.yawRate;
	for (int frame = 0; frame < fps; ++frame) {
		air.Step(frame < fps / 2 ? 1 : -1, 0, false);
		coast.Step(0, 0, false);
		Check(std::fabs(air.body.yawRate - takeoffYaw) < 1e-5f && std::fabs(air.body.yawRate - coast.body.yawRate) < 1e-5f
				&& std::fabs(air.body.forward - coast.body.forward) < 1e-5f
				&& std::fabs(air.body.left - coast.body.left) < 1e-5f
				&& air.body.sumLeft == 0 && air.body.yawMoment == 0,
			"air steering cannot change inherited yaw or momentum");
	}
}

int main(int argc, char** argv)
{
	assert(argc == 2);
	std::ifstream file(argv[1]);
	assert(file);
	Drivables::ConfigSource source;
	auto doc = source.Read(file);
	Config global;
	doc.ApplyGlobals(global);
	unsigned boards = 0, bicycles = 0, motorcycles = 0, cars = 0;
	for (const auto& raw : doc.rawVehicles) {
		auto c = Drivables::FinishLoadedProfile(raw.section.c_str(), doc.AuthoredProfile(raw, global));
		if (c.deckPropulsion) {
			++boards;
			for (bool twoPushes : {false, true}) {
				auto reference = SlalomRun(c, 60, twoPushes);
				for (int fps : {30, 144}) {
					auto run = SlalomRun(c, fps, twoPushes);
					for (unsigned i = 0; i < run.turn.size(); ++i)
						Check(std::fabs(run.turn[i] - reference.turn[i]) < .06f + .12f * std::fabs(reference.turn[i]),
							"gate angles agree across frame rates");
					Check(std::fabs(run.coastSpeed - reference.coastSpeed) < .5f, "coasting speed agrees across frame rates");
				}
			}
			for (int fps : {30, 60, 144}) {
				SmallInputs(c, fps);
				PressureChange(c, fps);
				ReverseAndAir(c, fps);
			}
		} else if (c.motorcycle || (c.bicycle && c.balanceSteering)) {
			Ride r(c, 60, 6);
			r.Hold(60, .55f);
			Check(r.body.patch[2].steer == 0 && r.body.heading > 0, "single-track rides steer only their front wheel");
			if (!(c.motorcycle ? motorcycles : bicycles))
				std::printf("%s yaw %.6f lean %.6f front %.6f\n", c.promptText, r.body.yawRate, r.body.leanAngle, r.body.patch[0].steer);
			if (c.motorcycle) ++motorcycles;
			else ++bicycles;
		} else if (!cars && c.nodeWheels && !c.bicycle && !c.differentialSteering) {
			Ride r(c, 60, 6);
			r.Hold(60, .55f);
			Check(r.body.patch[0].steer > 0 && r.body.patch[2].steer == 0 && r.body.leanAngle == 0,
				"a conventional car keeps its front rack and neutral rider lean");
			std::printf("%s yaw %.6f lean %.6f front %.6f\n", c.promptText, r.body.yawRate, r.body.leanAngle, r.body.patch[0].steer);
			++cars;
		}
	}
	Check(boards && bicycles && motorcycles && cars, "shipped skateboard, bicycles, motorcycles and car were exercised");
	return failures != 0;
}
