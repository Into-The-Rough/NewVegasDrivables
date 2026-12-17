#pragma once

#include "SupportFrameCore.h"

namespace EasyRoads {
	//upward speed in m/s the fixed world may leave a hull with over one strike
	constexpr float kLiftAllowance = 1.5f;
	//lean from the ground under the wheels a hull may reach, radians
	constexpr float kLeanLimit = 0.45f;
	//share of the lean still free that may be used up each second
	constexpr float kLeanApproach = 10.0f;
	//share of a bike's roll from upright shed each second
	constexpr float kRollReturn = 6.0f;
	//a bike past this lean, this climb of the nose or this roll rate is crashing and stays physics'
	constexpr float kTippedUp = 0.55f, kSteepClimb = 0.65f, kCrashSpin = 4.0f;
	//share of a wrecking impact that throws an exposed rider
	constexpr float kRiderThrow = 0.25f;

	struct Lift {
		float reference = 0, gained = 0, trimmed = 0;
	};

	//holds the upward speed a strike adds to the allowance, arresting a fall is not lift
	inline bool Limit(Lift& lift, float rise, float allowance, float& result)
	{
		if (!std::isfinite(rise) || !std::isfinite(lift.reference) || !(allowance > 0)) return false;
		float step = (rise > 0 ? rise : 0) - (lift.reference > 0 ? lift.reference : 0);
		float total = lift.gained + step;
		if (!(step > 0) || !(total > allowance)) {
			lift.gained = total > 0 ? total : 0;
			return false;
		}
		float excess = total - allowance < step ? total - allowance : step;
		result = rise - excess;
		lift.gained = total - excess;
		lift.trimmed += excess;
		return true;
	}

	//sets a bike's roll rate about its heading to the return rate, a roll spring alone loses to the tipping torque
	inline bool Upright(const float ground[3], const float forward[3], const float left[3], const float up[3],
		const float angular[3], float level, float result[3])
	{
		using namespace SupportFrameCore;
		float climb = Dot(forward, ground), stand = Dot(up, ground), axis[3];
		if (!(level > 0) || !(stand >= kTippedUp) || !(std::fabs(climb) <= kSteepClimb)) return false;
		for (int i = 0; i < 3; ++i) axis[i] = forward[i] - ground[i] * climb;
		if (!(Normalize(axis) > 0)) return false;
		float rate = Dot(angular, axis);
		if (!std::isfinite(rate) || !(std::fabs(rate) <= kCrashSpin)) return false;
		float change = (-kRollReturn * std::atan2(Dot(left, ground), stand) - rate) * (level < 1 ? level : 1);
		for (int i = 0; i < 3; ++i) result[i] = angular[i] + axis[i] * change;
		return true;
	}

	//takes out the turn rate leaning the hull further from the ground than the limit leaves room for
	inline bool Lean(const float ground[3], const float up[3], const float angular[3], float level, float result[3])
	{
		using namespace SupportFrameCore;
		if (!(level > 0)) return false;
		float axis[3];
		Cross(ground, up, axis);
		float sine = Normalize(axis);
		if (!(sine > 0)) return false;
		float room = kLeanLimit / level - std::atan2(sine, Dot(ground, up));
		float allowed = room > 0 ? room * kLeanApproach : 0, rate = Dot(angular, axis);
		if (!std::isfinite(rate) || !(rate > allowed)) return false;
		for (int i = 0; i < 3; ++i) result[i] = angular[i] - axis[i] * (rate - allowed);
		return true;
	}
}
