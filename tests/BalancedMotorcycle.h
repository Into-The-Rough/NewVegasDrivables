#pragma once

#include "../dynamics/MotorcycleRiderRelease.h"
#include "../dynamics/MotorcycleRoadRecovery.h"

namespace BalancedMotorcycle {
	struct Stop {
		float distance = 0;
		float rearSlip = 0;
		float frontSlip = 0;
	};

	static Stop Brake(const Parameters& p, float grip, int fps, bool assist, bool reverseKey)
	{
		State state;
		Reset(state, p);
		state.forward = 20.14f;
		state.patch[0].wheelOmega = state.forward / p.wheelRadiusF;
		state.patch[2].wheelOmega = state.forward / p.wheelRadiusR;
		state.gear = state.pendingGear = 3;
		state.clutch = 1;
		state.engineOmega = state.patch[2].wheelOmega * TransmissionRatio(state, p);
		FrameInput in;
		in.dt = 1.f / fps;
		in.integrate = in.drivetrain = in.engineOn = true;
		in.brake = reverseKey ? 0 : 1;
		in.driveDirection = reverseKey ? -1 : 0;
		in.throttle = reverseKey ? 1 : 0;
		in.motorcycleAbs = assist;
		SetSupport(in, p, grip);
		Stop stop;
		for (int i = 0; i < 8 * fps && state.forward > 0.1f; ++i) {
			in.loadTargetLong = state.contactAccelerationLong;
			assert(StepFrame(state, p, in));
			if (state.forward <= 5) continue;
			stop.rearSlip = std::max(stop.rearSlip, -state.patch[2].slipRatio);
			stop.frontSlip = std::max(stop.frontSlip, -state.patch[0].slipRatio);
		}
		assert(std::fabs(state.forward) < 0.2f && !state.nanCount && !state.capacityCount);
		stop.distance = state.positionX;
		return stop;
	}

	static void Split(Parameters p)
	{
		State state;
		state.forward = 20.14f;
		state.patch[0].supported = state.patch[2].supported = true;
		state.patch[0].capacity = 1704 * 1.15f;
		state.patch[2].capacity = 57 * 1.15f;
		FrameInput in;
		auto apply = [&]() {
			state.brakeTorque[0] = 620;
			state.brakeTorque[2] = 380;
			BalanceMotorcycleBrakes(state, p, in);
			assert(state.brakeTorque[0] + state.brakeTorque[2] <= 1000.01f);
		};
		apply();
		assert(state.brakeTorque[0] > 0 && state.brakeTorque[2] > 0);
		assert(state.brakeTorque[2] < state.brakeTorque[0] * .05f);
		state.patch[2].slipRatio = -.40f;
		apply();
		assert(state.brakeTorque[2] == 0 && state.brakeTorque[0] > 0);
		state.patch[2].slipRatio = 0;
		state.patch[2].supported = false;
		apply();
		assert(state.brakeTorque[2] == 0);
		state.patch[0].forceLat = state.patch[0].capacity * p.lateralGripScale;
		apply();
		assert(state.brakeTorque[0] == 0);
		for (auto preset : {kHandlingSim, kHandlingArcade}) {
			in.motorcycleHandlingPreset = preset;
			apply();
			assert(state.brakeTorque[0] == 620 && state.brakeTorque[2] == 380);
		}
		in.motorcycleHandlingPreset = kHandlingBalanced;
		in.handbrake = 1;
		apply();
		assert(state.brakeTorque[2] == 380);
		in.handbrake = 0;
		p.motorcycle = false;
		apply();
		assert(state.brakeTorque[2] == 380);
	}

	static void CheckLanding(float dt)
	{
		using namespace MotorcycleRiderRelease;
		MotorcycleRiderRelease::Landing hop;
		Advance(hop, true, false, true, true, dt);
		assert(hop.air);
		Advance(hop, true, false, true, false, dt);
		assert(!hop.air);
		assert(!Recovering(hop, .489f, .391f, 10.77f));
		assert(!Recovering(hop, .478f, .429f, 8.10f));
		assert(Recovering(hop, .399f, .399f, 1.21f));
		assert(!Recovering(hop, .399f, .399f, 9));
		assert(!Recovering(hop, -.1f, .4f, 2));
		for (int i = 0; i < 24; ++i) Advance(hop, true, false, true, i % 2 == 0, dt);
		assert(!Recovering(hop, .489f, .391f, 2));
		Advance(hop, true, true, false, false, dt);
		for (int i = 0; i < 100; ++i) Advance(hop, true, false, true, true, dt);
		assert(!hop.air);
		Advance(hop, true, false, false, false, dt);
		assert(hop.remaining == 0);
		MotorcycleRoadRecovery::State road;
		float up[] = {0.f, 0.f, 1.f}, left[] = {0.f, 1.f, 0.f};
		float spin[] = {3.f, -4.f, 1.f}, corrected[3];
		assert(MotorcycleRoadRecovery::Advance(road, true, true, up, kHandlingBalanced, dt, true));
		assert(MotorcycleRoadRecovery::Correct(road, kHandlingBalanced, up, left, spin, dt, corrected));
		assert(corrected[0] < 3 && corrected[1] > -4 && corrected[2] == 1);
		for (auto [dot, rate] : {std::pair{.862f, 3.95f}, std::pair{.857f, 4.41f}}) {
			float tilted[] = {std::sqrt(1 - dot * dot), 0.f, dot};
			float kick[] = {0.f, rate, 0.f};
			assert(MotorcycleRoadRecovery::Correct(road, kHandlingBalanced, tilted, left, kick, dt, corrected));
			assert(corrected[1] < rate && corrected[1] > 0);
		}
	}

	static void Check(const Parameters& p, float grip)
	{
		Split(p);
		for (int fps : {30, 75, 144}) {
			CheckLanding(1.f / fps);
			auto before = Brake(p, grip, fps, false, false);
			auto after = Brake(p, grip, fps, true, false);
			auto key = Brake(p, grip, fps, true, true);
			std::cout << fps << " fps, rear slip " << before.rearSlip << " -> " << after.rearSlip
					  << ", stop " << before.distance << " -> " << after.distance << ", key " << key.rearSlip << std::endl;
			assert(after.rearSlip < .20f && after.frontSlip < .20f && key.rearSlip < .20f);
			assert(after.distance < before.distance * 1.05f);
		}
	}
}
