#pragma once
#include "src/LaneTraffic.h"
#include "src/RoadControlFilter.h"
#include <cstdint>

class TESObjectREFR;

namespace Drivables {
	struct Config;
	struct DriveActions;
}

namespace Lanes {
	struct Vehicle;
}

//patrol traffic on the lane model: every frame the bound rides and the other rides on the patrol roads are placed on
//their lanes and planned together, then each bound ride follows its plan through its own control update
namespace Drivables::LaneRuntime {
	struct Lane {
		uint32_t road = 0, serial = 0;
		uint8_t direction = 0;
	};

	struct Outcome {
		Lanes::Wait wait = Lanes::Wait::None;
		Lanes::Recovery recovery = Lanes::Recovery::None;
		//the ride or static it waits on, while that holds it
		uint32_t blocker = 0;
		//the person its sweep stopped it for
		uint32_t person = 0;
		//giving way to people, and the person its people filter holds it for
		bool waiting = false;
		uint32_t givingWay = 0;
		bool located = false, queueFront = false;
		//its plan wants it moving, it stands and no lane rule holds it
		bool blocked = false;
		//its turn round is done, it faces the way back
		bool turned = false;
		//its forward along where it stands, and its plan's ask for a way round: the static, how far ahead, the forward along it rejoins at
		float along = 0;
		bool ask = false;
		uint32_t askOn = 0;
		float askGap = 0, askTo = 0;
	};

	void BeginFrame(float dt);
	//a ride's body and steering as the lanes drive it at this speed, its launch accel left unset
	Lanes::Vehicle Body(uint32_t vehicle, const Config& config, float speed);
	//drives a bound ride along its lane by its plan, the people filter last
	void Controls(TESObjectREFR* vehicle, const Config& config, const Lane& lane, float heading, float speed, float dt, bool held,
		DriveActions& out, RoadControlFilter filter, Outcome& outcome);
	const Outcome* Last(uint32_t vehicle);
	void Reset();
	//a ride the lanes placed this frame, bound or not
	bool Located(uint32_t ref);
	//a placed ride that stood long enough for the others to pass it
	bool Standing(uint32_t ref);
	//drops a ride's lane state, it starts afresh where it is put
	void Forget(uint32_t vehicle);
	//forward along range on a road held for the way other than direction
	bool HeldAgainst(uint32_t road, float from, float to, uint8_t direction);
	//a placed ride on the road with its forward along in the range
	bool Occupied(uint32_t road, float from, float to);
}
