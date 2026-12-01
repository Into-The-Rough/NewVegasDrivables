#pragma once
#include "HorseAffinityPolicy.h"

namespace HorseAffinityTravel
{
	struct Sample {
		std::uint32_t horse = 0, cell = 0;
		std::uintptr_t root = 0;
		double x = 0, y = 0;
		float speed = 0, walkCap = 0, topSpeed = 0;
		bool safe = false, intent = false, discontinuity = false;
	};
	struct State { Sample previous; bool ready = false; };
	inline HorseAffinityPolicy::Clock Observe(State& state, const Sample& sample,
		HorseAffinityPolicy::Clock elapsed, std::uint32_t gain = 1000)
	{
		Sample previous = state.previous;
		bool ready = state.ready;
		state.previous = sample;
		state.ready = sample.horse && sample.cell && sample.root && sample.safe
			&& std::isfinite(sample.x) && std::isfinite(sample.y) && !sample.discontinuity
			&& elapsed && elapsed <= HorseAffinityPolicy::kSecond;
		if (!state.ready || !ready || previous.horse != sample.horse || previous.cell != sample.cell
			|| previous.root != sample.root || !previous.intent || !sample.intent
			|| !std::isfinite(sample.walkCap) || !(sample.walkCap > 0)
			|| !std::isfinite(sample.topSpeed) || !(sample.topSpeed > 0)
			|| !std::isfinite(sample.speed) || gain < 250 || gain > 2000) return 0;
		double seconds = double(elapsed) / HorseAffinityPolicy::kSecond;
		double dx = sample.x - previous.x, dy = sample.y - previous.y;
		double distance = std::sqrt(dx * dx + dy * dy);
		if (!std::isfinite(distance) || distance > sample.topSpeed * seconds + 8) return 0;
		double threshold = (std::min)(30.0, .5 * sample.walkCap);
		if (std::fabs(sample.speed) <= threshold || std::fabs(previous.speed) <= threshold) return 0;
		double fraction = (std::min)(distance / (seconds * threshold), 1.0);
		return static_cast<HorseAffinityPolicy::Clock>(elapsed * fraction * gain / 1000.0 + .5);
	}
}
