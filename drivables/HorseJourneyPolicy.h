#pragma once
#include "HorseAffinityTravel.h"

namespace HorseJourneyPolicy
{
	using Clock = HorseAffinityPolicy::Clock;
	constexpr Clock kTravel = 30 * HorseAffinityPolicy::kSecond;
	constexpr Clock kSettle = 3 * HorseAffinityPolicy::kSecond / 2;
	constexpr Clock kExpiry = 8 * HorseAffinityPolicy::kSecond;
	struct Arrival {
		unsigned horse = 0;
		bool mounted = false, dismounted = false;
		bool safe = false, nearby = false, settled = false, eligible = false;
	};
	struct View {
		unsigned horse = 0;
		Clock travelled = 0, age = 0, settled = 0;
		bool riding = false, pending = false, paused = false;
	};
	inline bool ValidElapsed(Clock elapsed)
	{
		return elapsed && elapsed <= HorseAffinityPolicy::kSecond;
	}
}
