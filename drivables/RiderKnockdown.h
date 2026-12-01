#pragma once
#include "drivables/VehicleBailout.h"

class Actor;
class PlayerCharacter;

namespace Drivables::RiderKnockdown
{
	//ragdoll time in knock state 2 before the engine's own no-GetUp end takes over
	constexpr float kStuckRagdollSeconds = 5.0f;
	constexpr float kEndRetrySeconds = 1.0f;
	//game units of ragdoll travel per unit of adjusted push force, and the probe limits
	constexpr float kPushTravelPerForce = 3.0f;
	constexpr float kPushTravelMax = 400.0f;
	constexpr float kPushBodyRadius = 30.0f;
	constexpr float kPushProbeHeight = 45.0f;

	struct Watch
	{
		int state = 0;
		float ragdoll = 0;
		float retry = 0;
	};

	//returns the live knock state (-1 without a process) and logs the skeleton chain when a knockdown starts
	int Observe(Watch& watch, Actor* actor, float dt);
	//true when the call ended the knockdown
	bool EndStuckRagdoll(Watch& watch, Actor* actor, float dt);
	VehicleBailout::ClearPush PlanPush(PlayerCharacter* pc, const VehicleBailout::Vector3& slide,
		const VehicleBailout::Vector3& side, float force, UInt32 vehicleID);
}
