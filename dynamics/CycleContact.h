#pragma once
#include <cmath>

namespace CycleContact {
	struct Foot {
		float up, back, forward, down;
	};

	constexpr float kToeOut = 1.5857f;
	constexpr float kSoleDepth = 6.8f;
	constexpr float kForefoot = 4.5f;
	constexpr float kToeForward = 11.633f;
	constexpr float kToeDown = 5.889f;
	constexpr float kHeelRise = .4363323f;

	inline Foot Sample(float crank, bool left, float weight = 1)
	{
		float x = left ? 10.1670008f : -8.2831583f;
		float z = left ? -8.6706724f : 10.4875670f;
		float lower = (std::sin(crank) * x - std::cos(crank) * z) / std::sqrt(x * x + z * z);
		if (lower < 0) lower = 0;
		else if (lower > 1) lower = 1;
		float pitch = kHeelRise * lower * lower * (3 - 2 * lower) * weight;
		float c = std::cos(pitch), s = std::sin(pitch);
		//vanilla boot sole is 6.8 below the ankle, its toe bone slopes down 5.889 over 11.633
		return {1.8f + kSoleDepth * c + kForefoot * s, kForefoot * c - kSoleDepth * s,
			kToeForward * c - kToeDown * s, kToeForward * s + kToeDown * c};
	}
}
