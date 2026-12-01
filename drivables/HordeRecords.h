#pragma once
#include <cstdint>

namespace Drivables::HordeRecords
{
	enum class Result : unsigned { None, Survived, Wrecked, Died, Retired, Unavailable, Abandoned };
	constexpr unsigned kTopCount = 5, kMaxKills = 1000000, kDurationMs = 300000;
	struct Run {
		unsigned kills = 0, milliseconds = 0, wave = 1;
		Result result = Result::None;
	};
	struct Board {
		unsigned runs = 0, wins = 0, bestTime = 0, count = 0;
		std::uint64_t totalKills = 0;
		Run last, top[kTopCount];
	};
	const Board& Current();
	bool Record(const Run& run);
}
