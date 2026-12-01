#pragma once
#include "drivables/PopulationRules.h"

class TESForm;

//an ordinary road spawn as someone the census found placed around the player, on a vehicle for their kind
namespace Drivables::CensusRiders {
	constexpr unsigned kMaxRiders = 3;

	struct Plan {
		unsigned count = 1;
		PopulationRules::Budget budget = PopulationRules::kBudgetOrdinary;
		int kind = -1;
		unsigned placement = 0; //the placed reference the leader was drawn from
		unsigned world = 0;
		TESForm* drivers[kMaxRiders] = {}; //null rides the encounter's own rider pool
		TESForm* vehicles[kMaxRiders] = {}; //null rides the encounter's own pool
	};

	//the [Census] section of DrivablesTraffic.ini
	void ReadSettings(const char* path);
	//false leaves the spawn to the encounter's own pools, including when repetition is suppressed
	bool Choose(unsigned maxRiders, Plan* out);
	void Spawned(const Plan& plan);
	//one of the kind's standing riders from s<kind>Riders in [Census], 0 when it names none
	unsigned RiderFor(int kind);
	//one line naming who rides what, the text lives until the next call
	const char* Describe(const Plan& plan);
}
