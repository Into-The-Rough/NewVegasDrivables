#pragma once

#include <cstdint>

namespace Drivables::RearLampPolicy
{
	enum State : std::uint8_t
	{
		kOff = 0,
		kBrake = 1,
		kReverse = 2,
	};

	inline std::uint8_t Select(float serviceBrake, float driveCommand,
		int selectedDirection, bool engineOn)
	{
		int requestedDirection = driveCommand < -0.05f ? -1
			: driveCommand > 0.05f ? 1 : 0;
		std::uint8_t state = kOff;
		if (serviceBrake > 0.05f || (requestedDirection
			&& requestedDirection != selectedDirection))
			state |= kBrake;
		if (engineOn && selectedDirection < 0) state |= kReverse;
		return state;
	}
}
