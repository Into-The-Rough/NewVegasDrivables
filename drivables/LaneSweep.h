#pragma once
#include "src/LaneRoad.h"
#include <cstdint>

class TESObjectREFR;

namespace Drivables {
	struct Config;
}

//one drive envelope cast from a ride to its pursuit point, for what the lanes do not know of. the lanes' own rides
//are passed through, steps the wheels climb are left to them
namespace Drivables::LaneSweep {
	//a line is read against the navmesh every this far
	constexpr float kFloorStep = 45;

	struct Hit {
		//travel before the first thing in the way, kFar when clear
		float swept = Lanes::kFar;
		uint32_t ref = 0, person = 0;
		Lanes::Point point;
		//the hull's measured half width, 0 when not read
		float halfWidth = 0;
		//where the hull would stand at the cast's end, at its origin height
		Lanes::Point end;
		bool complete = false;
		//the contact it met and let by, and why: 1 climbed, 2 peeled off, 3 a living animal
		uint32_t passed = 0;
		uint8_t passedBy = 0;
		//where a contact passed as a step was met and how far the ground short of it stands over the cast's own line
		Lanes::Point passedAt;
		float passedRise = 0;
		//what a piloted cast read about the contact that stopped it: the ground it stands on short of it, the thing's top just past it and further on, where the cast had the ground
		float metFloor = 0, metTop = 0, metTread = 0, metLine = 0;
		//what the body steps or rolls up, as that cast reckoned it
		float metClimb = 0;
		//times the cast took its ground afresh before that contact
		uint8_t steps = 0;
	};

	//false when the ride changed under a query, out is then not to be used. from is where the hull stands at the cast's
	//start, the ride itself when null. backward sweeps a ride backing toward target, still facing away from it. startContacts sweeps
	//as the ride moves: placed scenery the ride already touches stands in its way unless the cast peels off it, and nothing taller than a tyre rolls up is passed over.
	//a mount so swept is cast as its own body over what it steps up, otherwise felt for with rays. ground it walks or rolls on is never in the way
	//a line of points, each z near the ground there, against the navmesh of the loaded cells: the first point off it after one on it, count when none is.
	//started: the line counts as on it before its first point, so a first point off it is the one told
	uint32_t Floor(TESObjectREFR* vehicle, const Lanes::Point* points, uint32_t count, bool started = false);
	bool Cast(TESObjectREFR* vehicle, uint32_t rider, const Config& config, float halfWidth, const uint32_t* known,
		uint32_t knownCount, const Lanes::Point* from, const Lanes::Point& target, bool backward, Hit& out, bool startContacts = false);
}
