#pragma once

class PlayerCharacter;
class TESObjectREFR;
namespace Drivables { struct Config; }

namespace Drivables::DrivingSeat
{
	//a rider this far from both his last seat and the new one was moved by the engine
	constexpr float kRiderReach = 1500.0f;

	struct State
	{
		float lift = 0;
		NiVector3 cameraOffset = {};
		NiVector3 seated = {};
		bool hasSeated = false;
		//the capsule sits on the seated body, paired with the hull
		bool bodySeat = false;
	};

	struct Placement
	{
		NiVector3 position;
		bool firstPerson;
		bool riderMoved;
	};

	struct Frame
	{
		float heading;
		bool lookBack;
		UInt32 hullID;
		bool (*physicsActive)();
		//a closed cab seats the player on the body too
		bool cabSeat = false;
	};

	Placement Place(State& state, PlayerCharacter* player, TESObjectREFR* vehicle,
		const Config& config, const Frame& frame);
}
