#pragma once
#include "RideEvents.h"
#include "RideStop.h"

//script-facing ride orchestration over the ai session pool, implemented in Drivables.cpp

namespace Drivables
{
	enum RideNavMode : UInt8 { kNav_Route = 0, kNav_Wander = 1, kNav_Destination = 2, kNav_Hold = 3, kNav_Race = 4, kNav_Journey = 5 };
	enum RideSource : UInt8 {
		kRide_Hotkey = 0, kRide_Script = 1, kRide_Traffic = 2, kRide_Race = 3,
		kRide_Companion = 4, kRide_Traveller = 5, kRide_Journey = 6
	};
	enum RideEndReason : UInt8
	{
		kEnd_Arrived = 0, kEnd_Aborted, kEnd_Stopped, kEnd_DriverLost,
		kEnd_Wrecked, kEnd_Handover, kEnd_WorldReset, kEnd_Robbed
	};
	enum RideState : UInt32
	{
		kState_None = 0, kState_Pending, kState_Route, kState_Wander,
		kState_Destination, kState_Chasing
	};

	struct RideRequest
	{
		TESObjectREFR* vehicle = nullptr;
		Actor* driver = nullptr;		//null = the configured test driver
		const char* routeFile = nullptr;	//kNav_Route only, data-relative
		UInt32 destRefID = 0;			//kNav_Destination
		UInt8 navMode = kNav_Route;
		UInt8 source = kRide_Script;
		float cruise = 0;			//m/s, 0 = global default
		float aggression = 1.0f;
		UInt32 groupLeaderVehID = 0;		//followers ride on this vehicle's tail
		UInt8 groupSlot = 0;
		float groupSide = 0;
		float groupBack = 0;
		UInt32 huntTargetID = 0; //the brain hunts this ref whenever it has no fight of its own
		float leash = 0; //chase leash for this ride, 0 keeps the global
		bool lent = false; //the player put the driver at the controls: the ride is handed back, never taken from it
		bool driverSpawned = false; //the driver was placed for this ride and is retired with it
	};

	//false with *outError set on refusal, pending vehicles queue internally and
	//start once their 3d streams in
	bool StartRide(const RideRequest& request, const char** outError);
	//target may be any vehicle or actor refID, driver null spawns the chase driver
	bool StartChaseRide(TESObjectREFR* vehicle, Actor* driver, UInt32 targetRefID,
		const char** outError);
	//spawns a driver at the vehicle and starts a wander ride, a null base draws from
	//the traffic driver pool, returns the driver refID or 0 with *outError set
	UInt32 AddDriver(TESObjectREFR* vehicle, TESForm* driverBase, const char** outError);
	//the player's own driver: this npc, or one spawned from the traffic driver pool with none given, takes the controls
	//of a ride that holds where it stands, returns the driver refID or 0 with *outError set
	UInt32 AppointDriver(TESObjectREFR* vehicle, Actor* driver, const char** outError);
	bool StopRideByVehicle(UInt32 vehRefID, bool retainMotion);
	bool RequestRideDismount(UInt32 vehRefID, RideStop::Reason reason = RideStop::Reason::Calm);
	bool TetherRideHorse(UInt32 horseRefID, UInt32 postRefID);
	bool ReleaseRideHorseTether(UInt32 horseRefID);
	bool RideHorseTethered(UInt32 horseRefID);
	UInt32 RideStateForVehicle(UInt32 vehRefID);	//RideState
	UInt32 RideDriverForVehicle(UInt32 vehRefID);
	UInt32 RideVehicleForDriver(UInt32 driverRefID);
	UInt32 AiSessionsInUse();
	bool RideVehicleRidden(UInt32 vehRefID);
	bool RideIsExposed(UInt32 vehRefID);
	UInt32 RideTargetForVehicle(UInt32 vehRefID);
	bool SetRideCruise(UInt32 vehRefID, float cruise);
	bool SetRideAggression(UInt32 vehRefID, float aggression);
	bool SetRideHuntTarget(UInt32 vehRefID, UInt32 targetRefID);
	bool AiSessionMotion(UInt32 vehRefID, float& vx, float& vy, float& heading, UInt8& source);
	void FrightenHorseByRef(UInt32 horseRefID, const NiVector3& origin, float strength, const char* why);
	bool BuckAiHorseRider(UInt32 horseRefID, UInt32 instigatorID, float pushForce);
	//a ride standing at a route stop drives on, false when it stands at none
	bool ContinueRide(UInt32 vehRefID);
	bool RepairVehicle(UInt32 vehRefID);
	bool RestoreVehiclePart(UInt32 vehRefID);
	bool RefuelVehicle(UInt32 vehRefID);
	UInt32 GetPlayerVehicle();
	//takes this share of the player's ride's full condition
	void DamagePlayerVehicleShare(float share);
	bool ActorIsDriving(UInt32 actorRefID);
	bool ActorIsRiding(UInt32 actorRefID);
	UInt32 ActorVehicle(UInt32 actorRefID);
	UInt32 VehicleDriver(UInt32 vehicleRefID);
	bool IsDrivableRef(UInt32 refID);
	enum VehicleType : UInt32
	{
		kVehicleInvalid, kVehicleRoad, kVehicleMotorcycle, kVehiclePedal,
		kVehicleHover, kVehicleAircraft, kVehicleBoat, kVehicleHorse
	};
	VehicleType VehicleTypeForRef(UInt32 refID);
	float VehicleSpeed(UInt32 refID);
	bool VehicleEngineRunning(UInt32 refID);
	bool VehicleWrecked(UInt32 refID);
	float VehicleCondition(UInt32 refID);
	float VehicleFuelCapacity(UInt32 refID);
	enum VehicleUseResult : UInt32
	{
		kUseAllowed, kUseInvalidVehicle, kUseInvalidActor, kUseDead,
		kUseOccupied, kUseActorBusy, kUseRaceRestricted, kUseFault,
		kUseLocked, kUseMissingKey, kUseWaterBlocked, kUseOwnership,
		kUseHostile, kUseNotReady, kUseUnsupported, kUseCapacity
	};
	VehicleUseResult VehicleUseFailure(UInt32 vehicleRefID, UInt32 actorRefID);
	float HorseStaminaForRef(UInt32 refID);
	bool HorsePanicking(UInt32 refID);
	bool VehicleBusy(UInt32 vehRefID);
	float VehicleHealth(UInt32 vehRefID);
	float MountStaminaFraction(UInt32 vehRefID);
	float VehicleFuel(UInt32 vehRefID);
	bool SetVehicleFuel(UInt32 vehRefID, float value);
	UInt32 SpawnVehicle(UInt32 baseFormID, TESObjectREFR* at);
	//zero offsets at the player search for clear ground ahead, other anchors keep their location
	UInt32 SpawnVehicleBeside(UInt32 baseFormID, TESObjectREFR* at, float ahead, float right);
	bool MountPlayerOn(UInt32 vehRefID);
	bool MountRacePlayer(UInt32 vehRefID);
	bool DismountPlayer();
	//the player leaves its passenger seat as a driver bails out: thrown and hurt by the ride's speed, in freefall off
	//an airborne one, on its feet off a slow one. false when it has no seat
	bool BailPlayerFromSeat();
	bool RecoverVehicleRef(UInt32 vehRefID);
	bool DamageVehicleRef(UInt32 vehRefID, float amount);
	bool PopVehicleTyres(UInt32 vehRefID, int index);
	bool SetVehicleLocked(UInt32 vehRefID, bool locked);
	bool IsVehicleLocked(UInt32 vehRefID);

	//encounter spawns and the moment a quest's last rider is gone
	struct EncounterEvent { UInt32 questID; UInt32 leaderRefID; UInt8 kind; };
	enum EncounterEventKind : UInt8 { kEnc_Spawn = 0, kEnc_End };
	UInt32 DrainEncounterEvents(EncounterEvent* out, UInt32 max);
}
