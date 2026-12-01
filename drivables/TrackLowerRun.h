#pragma once
#include "nvse/GameObjects.h"
#include "../dynamics/TrackBelt.h"

namespace Drivables {
	struct Config;
}

namespace Drivables::Tracks {
	struct BeltRun {
		TrackBelt::Station stations[TrackBelt::kStations];
		unsigned count;
		float rear, front;
		float ground; //support rest plane in the root frame, station heights stand on it
	};

	//one side's lower run in the root frame from its links' rest translates, all under one parent
	bool LowerRun(UInt8* root, const Config& config, NiAVObject* const* links, const NiVector3* rest, unsigned count,
		BeltRun& run);
	void LogLowerRun(UInt32 vehicle, const BeltRun (&runs)[2]);
}
