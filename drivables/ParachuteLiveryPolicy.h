#pragma once
#include <cmath>

namespace Drivables::ParachuteLivery
{
	enum Kind { Plain, NCR, Legion, Brotherhood, Count };

	struct Reputation
	{
		double fame = 0;
		double infamy = 0;
	};

	inline Kind Select(const Reputation (&relations)[Count - 1])
	{
		Kind best = Plain;
		double bestScore = 0;
		bool tied = false;
		for (unsigned i = 0; i < Count - 1; ++i) {
			const auto& rep = relations[i];
			if (!std::isfinite(rep.fame) || !std::isfinite(rep.infamy)) continue;
			double score = rep.fame - rep.infamy;
			if (score <= 0) continue;
			if (score > bestScore + 0.000001) {
				best = static_cast<Kind>(i + 1);
				bestScore = score;
				tied = false;
			} else if (std::fabs(score - bestScore) <= 0.000001) {
				tied = true;
			}
		}
		return tied ? Plain : best;
	}
}
