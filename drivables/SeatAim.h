#pragma once

#include "drivables/SeatAimPolicy.h"
#include <cstdint>

class NiAVObject;
class NiNode;

//a seated shooter's trunk turned onto its aim after the engine's animation, the rules live in SeatAimPolicy.h
namespace Drivables::SeatAim {
	struct Trunk {
		NiNode* skeleton = nullptr; //the seat pivot the turn was written under
		SeatAimPolicy::Written written;
		SeatAimPolicy::ArmWritten arms;
	};

	struct State {
		SeatAimPolicy::Angles line, wanted, held, correction;
		//the aim as laid, the held aim and its correction swung onto: its yaw turns the trunk, its pitch swings the arms
		SeatAimPolicy::Angles applied;
		//the barrel as the last after-animation pass read it, and whether the aim stance was playing then
		SeatAimPolicy::Angles barrel;
		SeatAimPolicy::Barrel source = SeatAimPolicy::Barrel::None;
		bool stance = false;
		uint32_t stanceKey = 0; //the gun and sights the correction was measured for
		bool lined = false;
		float lineAge = 0;
		Trunk trunk;
	};

	//the seat's latest target line, null when it holds none
	void Line(State& state, const SeatAimPolicy::Angles* line);
	//the wanted aim from the gun and the line, the held aim swung toward it, the barrel's correction eased on, reset
	//with the gun away or a new stance, a weapon and sights key
	void Step(State& state, bool gunUp, int view, uint32_t stance, float dt);
	//the trunk under pivot turned onto the held yaw and its correction and, while armed, the arms and gun swung onto the
	//held pitch and its correction, after the animation has posed them, then the barrel read off muzzle, the gun's
	//projectile node, while stance says the aim stance plays
	void Apply(State& state, NiNode* pivot, int view, NiAVObject* muzzle, bool stance, bool armed);
	SeatAimPolicy::Reading Read(const State& state);
	//a trunk still holding a written turn gets its animation's rotation back when pivot is still its skeleton's, the aim
	//returns to rest
	void Clear(State& state, NiNode* pivot);
	void InitHooks();
}
