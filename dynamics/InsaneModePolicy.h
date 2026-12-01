#pragma once

#include "AiSteering.h"
#include "DynamicsCore.h"
#include <cmath>
#include <cstdint>

namespace InsaneModePolicy {
	constexpr float kSpeedScale = 1.5f;
	constexpr float kTorqueScale = 1.5f;
	constexpr float kAirCruiseScale = 1.4f;
	constexpr float kDriveByInterval = 0.85f;
	constexpr float kDriveBySpread = 8.0f;
	constexpr float kSpawnMinGap = 3.0f;
	constexpr float kSpawnMaxGap = 4.5f;
	constexpr float kGroundSpawnReach = 3400.0f;
	constexpr float kAirSpawnReach = 4600.0f;
	constexpr float kAirLift = 350.0f;
	constexpr float kRecycleDistance = 6800.0f;
	constexpr float kAirRecycleDistance = 8500.0f;
	constexpr float kRetargetSeconds = 6.0f;
	constexpr float kTargetScanReach = 4500.0f;
	constexpr float kBailHull = 0.15f;
	constexpr uint32_t kMaxActive = 4;
	constexpr uint32_t kMaxAirActive = 1;
	constexpr uint32_t kRecentHistory = 8;

	enum class Tier : uint8_t {
		Fast = 0,
		Heavy = 1,
		Air = 2,
		Comedy = 3,
		Count = 4
	};

	enum class TargetKind : uint8_t {
		Player = 0,
		Rival = 1,
		Npc = 2,
		None = 3
	};

	struct VehicleTraits {
		bool vtol = false;
		bool fixedWing = false;
		bool boat = false;
		bool livingMount = false;
		bool hopper = false;
		bool deckPropulsion = false;
		bool balloon = false;
		bool trailer = false;
		bool tank = false;
		bool monsterTruck = false;
		bool industrialMachine = false;
		bool bicycle = false;
		bool motorcycle = false;
		bool hoverBike = false;
		bool wheelchair = false;
		bool unicycle = false;
		float topSpeed = 0;
		float mass = 0;
	};

	inline Tier ClassifyVehicle(const VehicleTraits& v)
	{
		if (v.fixedWing || v.boat || v.livingMount || v.hopper || v.deckPropulsion || v.balloon || v.trailer || v.unicycle || v.industrialMachine)
			return Tier::Count;
		if (v.vtol) return Tier::Air;
		if (v.wheelchair || (v.bicycle && !v.motorcycle) || (v.topSpeed > 0 && v.topSpeed <= 650.0f))
			return Tier::Comedy;
		if (v.tank || v.monsterTruck || v.mass >= 2400.0f) return Tier::Heavy;
		return Tier::Fast;
	}

	inline Tier PickTier(uint32_t roll, uint32_t airActive, const bool available[4])
	{
		uint32_t weights[4] = {
			available[0] ? 50u : 0u,
			available[1] ? 25u : 0u,
			(available[2] && airActive < kMaxAirActive) ? 10u : 0u,
			available[3] ? 15u : 0u};
		uint32_t total = weights[0] + weights[1] + weights[2] + weights[3];
		if (!total) {
			for (uint32_t i = 0; i < 4; ++i)
				if (available[i]) return static_cast<Tier>(i);
			return Tier::Count;
		}
		uint32_t pick = roll % total;
		for (uint32_t i = 0; i < 4; ++i) {
			if (pick < weights[i]) return static_cast<Tier>(i);
			pick -= weights[i];
		}
		return Tier::Fast;
	}

	inline TargetKind PickTargetKind(uint32_t roll, bool hasPlayer, bool hasRival, bool hasNpc)
	{
		uint32_t weights[3] = {
			hasPlayer ? 45u : 0u,
			hasRival ? 35u : 0u,
			hasNpc ? 20u : 0u};
		uint32_t total = weights[0] + weights[1] + weights[2];
		if (!total) return TargetKind::None;
		uint32_t pick = roll % total;
		for (uint32_t i = 0; i < 3; ++i) {
			if (pick < weights[i]) return static_cast<TargetKind>(i);
			pick -= weights[i];
		}
		return TargetKind::Player;
	}

	inline AiSteering::PursuitTuning PursuitTuning(const ReinLaw::Turn& turn, bool rotorcraft)
	{
		AiSteering::PursuitTuning t;
		t.leadTimeMax = 1.6f;
		t.gapFull = 400.0f;
		t.gapEase = 0.0f;
		t.rushThrottle = 1.0f;
		t.throttleSteerLift = 0.0f;
		t.throttleFloor = 0.85f;
		t.avoidGain = 0.35f;
		t.avoidBrakeClear = 0.0f;
		t.avoidBrake = 0.0f;
		t.leash = 6500.0f;
		t.leashTime = 12.0f;
		t.stuckTime = 1.8f;
		t.reverseTime = 0.85f;
		t.maxStrikes = 999;
		t.turn = turn;
		if (rotorcraft) {
			t.stuckSpeed = 0;
			t.maxStrikes = 1 << 20;
		}
		return t;
	}

	inline float ErraticSteer(uint32_t seed, float clock, float speedMS)
	{
		if (!std::isfinite(clock) || !std::isfinite(speedMS) || speedMS < 2.5f) return 0;
		float scale = (speedMS - 2.5f) / 10.0f;
		if (scale > 1.0f) scale = 1.0f;
		float phaseA = static_cast<float>(seed & 0xFFu) * 0.0245437f;
		float phaseB = static_cast<float>((seed >> 8) & 0xFFu) * 0.0245437f;
		float weave = std::sin(clock * 2.1f + phaseA) * 0.16f + std::sin(clock * 5.7f + phaseB) * 0.10f;
		//brief sharp swerve bursts every few seconds for fishtailing chaos
		float pulse = std::sin(clock * 0.85f + phaseA * 1.7f);
		float jerk = pulse > 0.82f ? 0.22f : (pulse < -0.82f ? -0.22f : 0.0f);
		float total = (weave + jerk) * scale;
		if (total > 0.45f) total = 0.45f;
		else if (total < -0.45f) total = -0.45f;
		return total;
	}

	inline void ApplyOverdrive(DrivingDynamics::Parameters& p, bool& boost)
	{
		boost = true;
		p.engineTorque *= kTorqueScale;
		if (p.boostTorque < 1.35f) p.boostTorque = 1.35f;
		float capacity = p.engineTorque * p.boostTorque * 1.25f;
		if (p.clutchCapacity < capacity) p.clutchCapacity = capacity;
		p.engineMaxRPM *= kSpeedScale;
		p.shiftUpLightRPM *= kSpeedScale;
		p.shiftUpFullRPM *= kSpeedScale;
		p.aeroDrag /= (kSpeedScale * kSpeedScale);
	}
}
