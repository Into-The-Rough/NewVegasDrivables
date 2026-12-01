#pragma once
#include "SceneQueries.h"
#include "../dynamics/TrackBeltStops.h"

namespace Drivables {
	struct Config;
}

namespace Drivables::TrackBeltSupport {
	struct Ground {
		TrackBeltStops::Stop stop;
		float ground = 0;
		float normal[3] = {0, 0, 1};
		bool left = false;
	};

	//a ray under each belt station of a tracked hull, cast with its support probes in the frame of its root
	void Sample(TESObjectREFR* vehicle, TESObjectREFR* ignore, const Config& config, UInt32 filterInfo,
		const NiTransform* world, const SceneQueries::Context& context);
	//the stations this frame's rays found ground under, for the vehicle that cast them
	unsigned Grounds(UInt32 vehicle, UInt32 frame, const Ground*& out);
	//once a frame after the stops are solved, impulses in havok units, gripped the held stations' tangential impulse
	void Note(UInt32 vehicle, bool player, const Ground* grounds, const float* gaps, const float* impulses,
		unsigned count, float massInverse, float dt, bool held, float gripped);
	void Forget(UInt32 vehicleID);
	void Reset();
}
