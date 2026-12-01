#pragma once

#include <cmath>

namespace GroundEvidence
{
	constexpr unsigned kWheels = 4;
	constexpr unsigned kReportLimit = 4;
	constexpr float kNoGround = -100000.0f;
	constexpr float kSunkDepth = 60.0f;
	constexpr float kSunkDelay = 0.4f;

	struct Sample
	{
		float lowest = kNoGround;
		unsigned count = 0;
	};

	inline bool ValidHeight(float height)
	{
		return std::isfinite(height) && height > -90000.0f && height < 90000.0f;
	}

	//the suspension retains heights on a miss; that history is not collision evidence
	inline Sample Read(const float (&heights)[kWheels], const bool (&hits)[kWheels])
	{
		Sample sample;
		for (unsigned w = 0; w < kWheels; ++w) {
			if (!hits[w] || !ValidHeight(heights[w])) continue;
			if (!sample.count || heights[w] < sample.lowest) sample.lowest = heights[w];
			++sample.count;
		}
		return sample;
	}

	inline bool Sunk(const Sample& ground, float bodyZ)
	{
		return ground.count == kWheels && ValidHeight(ground.lowest)
			&& ValidHeight(bodyZ) && bodyZ < ground.lowest - kSunkDepth;
	}

	enum Recovery { kNone, kRespawnActorProxy, kReportOneBody };

	inline Recovery AdvanceRecovery(float& timer, const Sample& ground,
		float bodyZ, float dt, bool oneBody)
	{
		if (!Sunk(ground, bodyZ) || !std::isfinite(dt) || dt <= 0) {
			timer = 0;
			return kNone;
		}
		if (!std::isfinite(timer) || timer < 0) timer = 0;
		bool reported = timer >= kSunkDelay;
		timer = std::fmin(timer + dt, kSunkDelay);
		if (reported || timer < kSunkDelay) return kNone;
		//parking and readopting the same hull erases velocity without escaping anything
		if (oneBody) return kReportOneBody;
		timer = 0;
		return kRespawnActorProxy;
	}
}
