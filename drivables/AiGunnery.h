#pragma once
#include "nvse/GameObjects.h"

namespace Drivables { struct Config; }

namespace Drivables::AiGunnery
{
	struct Target
	{
		NiVector3 position = {};
		NiVector3 velocity = {};	//game units/s
		bool valid = false;
		UInt32 refID = 0;
	};
	struct State
	{
		float fireTimer = 0;
		float burstLeft = 0;
		float pause = 1.0f;
		float coneTime = 0;
		float missileTimer = 4.0f;
		float salvoTimer = 0;
		unsigned salvoLeft = 0;
		unsigned bursts = 0;
	};
	//rounds fired by any ai gun, so a hit on the player's hull knows its shooter without the source actor
	void NoteShot(UInt32 projectileRefID);
	bool AiShot(UInt32 projectileRefID);
	//fires the vehicle's nose gun and payload at the target while it sits in the nose cone
	void Update(State& state, TESObjectREFR* vehicle, Actor* driver, const Config& config,
		const Target& target, bool allowed, float heading, float dt);
}
