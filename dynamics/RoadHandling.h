#pragma once

#include "DynamicsCore.h"
#include "SupportFrameCore.h"

namespace RoadHandling {
	struct Tune {
		float blend = 0;
		float damping = 0;
		float recovery = 1;
		float angularDecay = 0;
		float angularLimit = 0;
	};

	inline Tune Resolve(std::uint32_t preset, float normalZ, bool motorcycle = false)
	{
		if (preset == DrivingDynamics::kHandlingSim || !std::isfinite(normalZ)) return {};
		if (motorcycle) {
			float blend = DrivingDynamics::Clamp((normalZ - 0.75f) / 0.17f, 0, 1);
			if (preset == DrivingDynamics::kHandlingArcade) return {blend, 1.0f, 0.15f, 16, 24};
			return {blend, 0.85f, 0.30f, 10, 16};
		}
		//balanced and arcade share the car's road tune, they part on steering, grip and the skid assist
		float blend = DrivingDynamics::Clamp((normalZ - 0.90f) / 0.07f, 0, 1);
		return {blend, 0.85f, 0.15f, 8, 12};
	}

	inline float NearbySupport(bool singleTrack, const float compression[4],
		const float travel[4], const float support[4], bool oneWheel)
	{
		float axle[2] = {};
		for (int w = 0; w < 4; ++w) {
			if (singleTrack && (w & 1)) continue;
			if (std::isfinite(compression[w]) && std::isfinite(support[w])
				&& compression[w] >= -travel[w] * (oneWheel ? 2.0f : 1.0f))
				axle[w / 2] += support[w] * (singleTrack ? 1.0f : 0.5f);
		}
		//a road kick lifts one tyre before the pitch-over; deliberate stunts are gated by the caller
		return oneWheel ? (axle[0] > axle[1] ? axle[0] : axle[1])
						: (axle[0] < axle[1] ? axle[0] : axle[1]);
	}

	inline float NearbySupport(bool motorcycle, const float compression[4],
		const float travel[4], const float support[4])
	{
		return NearbySupport(motorcycle, compression, travel, support, motorcycle);
	}

	inline float Damping(const Tune& tune, float authored)
	{
		return authored < tune.damping ? authored + (tune.damping - authored) * tune.blend : authored;
	}

	inline float StopApproach(const Tune& tune, float original, float recovery)
	{
		//cap the combined recovery and predictive lift, not the impulse arresting a fall
		float limit = -recovery * tune.recovery;
		return original < limit ? original + (limit - original) * tune.blend : original;
	}

	//native angular damping cannot distinguish road pitch/roll from steering or a stunt
	inline bool Damp(const Tune& tune, const float up[3], const float left[3],
		const float bodyUp[3], const float angular[3], float support, bool motorcycle,
		float dt, float result[3], float tumbleRate = 4.0f)
	{
		using namespace SupportFrameCore;
		if (!(tune.blend > 0) || !std::isfinite(dt) || dt <= 0
			|| !std::isfinite(support) || support <= 0.1f) return false;
		for (int i = 0; i < 3; ++i)
			if (!std::isfinite(up[i]) || !std::isfinite(left[i])
				|| !std::isfinite(bodyUp[i]) || !std::isfinite(angular[i])) return false;
		if (std::fabs(Dot(up, up) - 1) > 0.01f
			|| std::fabs(Dot(left, left) - 1) > 0.01f
			|| std::fabs(Dot(up, left)) > 0.01f || Dot(up, bodyUp) < 0.65f) return false;
		float yaw = Dot(angular, up), pitch = Dot(angular, left), tilt[3];
		for (int i = 0; i < 3; ++i)
			tilt[i] = motorcycle ? left[i] * pitch : angular[i] - up[i] * yaw;
		float rate = std::sqrt(Dot(tilt, tilt));
		//gentle road following stays free; an established tumble is not rescued
		constexpr float kFreeRate = 0.35f;
		if (rate <= kFreeRate || rate > tumbleRate) return false;
		dt = DrivingDynamics::Clamp(dt, 0, 0.05f);
		float strength = tune.blend * DrivingDynamics::Clamp(support, 0, 1);
		float delta = (rate - kFreeRate) * (1 - std::exp(-tune.angularDecay * strength * dt));
		float limit = tune.angularLimit * strength * dt;
		if (delta > limit) delta = limit;
		for (int i = 0; i < 3; ++i) result[i] = angular[i] - tilt[i] * (delta / rate);
		return delta > 0;
	}
}
