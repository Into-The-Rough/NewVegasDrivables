#pragma once
#include "Config.h"
#include "DriveActions.h"
#include "dynamics/AiSteering.h"
#include "dynamics/FormationFollow.h"
#include "dynamics/FormationPeople.h"
#include "dynamics/LeaderMotion.h"
#include "dynamics/WanderSteer.h"
#include "HuntRouting.h"
#include "src/TrafficHorn.h"

class TESObjectREFR;
namespace Drivables::RiderBrain { struct Intent; }

namespace Drivables::RideNavigation
{
	struct State
	{
		TrafficHorn::State horn;
		AiSteering::State route;
		AiSteering::PursuitState pursuit;
		FormationFollow::State formation;
		LeaderMotion::State leaderMotion;
		FormationPeople::Clearance people;
		float peopleTimer = 0;
		UInt32 peopleVehicle = 0;
		bool following = false;
		bool trafficWaiting = false;
		UInt32 chaseTargetID = 0;
		UInt32 huntTargetID = 0;
		float leashOverride = 0;
		HuntRouting::Sight sight;
		HuntRouting::Haul haul;
		float telemetry = 0;
		UInt8 mode = 0;
		UInt32 destinationID = 0;
		float cruise = 0;
		//the share of its pace a passenger orders: the seat writes it while taken, a new ride and a seat left put 1 back
		float ordered = 1.0f;
		//game units a passenger adds to the height an ai pilot holds over the ground, put back to 0 with it
		float orderedLift = 0;
		float aggression = 1.0f;
		char routeFile[96] = {};
		NiVector3 destination = {};
		bool destinationValid = false;
		float arriveRadius = 0;
		bool holdAtDestination = false;
		UInt32 leaderID = 0;
		UInt8 groupSlot = 0;
		float groupSide = 0;
		float groupBack = 0;
		WanderSteer::State wander;
	};

	struct Kinematics
	{
		const float& heading;
		const float& speed;
		const float& measuredSpeed;
	};
	struct Ride
	{
		const UInt8& source;
		const UInt8& dismountStage;
		UInt32 index;
	};
	struct Tuning
	{
		const float& defaultCruise;
		const float& chaseLeash;
		bool gaitLadder = true;
	};

	DriveActions Controls(State& state, TESObjectREFR* vehicle, const Config& config,
		Ride ride, Kinematics motion, Tuning tuning, const char*& endReason, float dt);
	bool LoadRoute(State& state, const char* name, const char* defaultRoute);
	void ApplyIntent(State& state, const RiderBrain::Intent& intent, TESObjectREFR* vehicle);
}
