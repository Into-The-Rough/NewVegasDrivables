#pragma once
#include "HorseJourneyPolicy.h"

namespace Drivables::HorseJourney
{
	using Clock = HorseJourneyPolicy::Clock;
	using Arrival = HorseJourneyPolicy::Arrival;
	using View = HorseJourneyPolicy::View;
	void Travel(const HorseAffinityTravel::Sample& sample, Clock elapsed);
	bool Pending(unsigned horse);
	bool Observe(const Arrival& arrival, Clock elapsed);
	View Get(unsigned horse);
	void Pause();
	void Reset();
}
