#pragma once
#include "IdleQueue.h"

#include "drivables/AiDriver.h"
#include "drivables/DriverSeatScale.h"
#include "drivables/SeatArmedPose.h"
#include "drivables/SeatAim.h"
#include "drivables/SeatSights.h"

class Actor;
class NiNode;
class TESObjectREFR;

namespace Drivables {
	struct VehicleSessionState;
}

//a real body in a passenger seat, held the way the ai driver is: capsule parked above the ride, skeleton on the ##DrvRiderBody pivot
namespace Drivables::SeatedBody {
	struct Pose {
		AiDriver::State guard;
		NiVector3 seatLocal = {};
		float yaw = 0;
		UInt32 idleFormID = 0;
		UInt32 seat = 0; //counted from 1
		UInt32 idleRequests = 0;
		IdleQueue::Request idle;
		float startTime = 0;
		float idleRetry = 0;
		float playing = 0;
		NiNode* root = nullptr;
		NiNode* pivot = nullptr;
		DriverSeatScale seatScale;
		UInt32 pivotEpoch = 0;
		NiVector3 rootTranslate = {};
		NiMatrix33 rootRotate = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		float heldZ = 0;
		NiVector3 ground = {}; //where the ride stood at the last update, a release with the ride gone stands the body there
		bool groundValid = false;
		UInt32 lastMoveFrame = 0;
		UInt32 lastMoveCellID = 0;
		bool idleActive = false;
		bool idleEverActive = false;
		bool idleOwned = false;
		bool rootHeld = false;
		bool rootHidden = false; //the seat hid this root until its clip holds Bip01 NonAccum
		bool refused = false;
		bool announced = false;
		bool sealed = false; //a closed cab routes its hits like the sealed driver's
		bool sealLogged = false;
		//the player's own body: its life state, its gun and its look stay its own, its capsule sits in its seat
		bool player = false;
		bool weaponSaved = false;
		bool savedWantsWeapon = false;
		bool savedWeaponOut = false;
		//seat fire owns the gun: drawn or put away as wanted, the body held restrained whenever its gun is settled
		bool armsManaged = false;
		bool armsWanted = false;
		bool lifeApplied = false;
		UInt8 arms = 0; //SeatFirePolicy::Arms as last read
		float armsClock = 0;
		float armsRetry = 0; //a draw or holster that ran out of time leaves the gun as it is this long
		float combatRetry = 0;
		SeatArmedPose::Layer seatPart, armsPart;
		SeatAim::State aim;
		SeatSights::State sights;
	};

	void Begin(Pose& pose, Actor* actor, const NiVector3& seatLocal, float yaw, UInt32 idleFormID);
	//capsule, protection and the seat idle, under the ride's bank scope
	void Update(Pose& pose, Actor* actor, TESObjectREFR* vehicle, const VehicleSessionState& session,
		const NiVector3& capsule, float capsuleZ, float dt);
	//the pivot onto the seat, in the publication window after every mover
	void Present(Pose& pose, Actor* actor, TESObjectREFR* vehicle, bool fitShort);
	//living is false for a dead body, which takes no animation calls
	void End(Pose& pose, Actor* actor, bool living, const char* reason);
	//the life state the seat applied is given back before a save, the next update applies it again
	void Suspend(Pose& pose, Actor* actor);
	//a body killed or put down in its seat loses its seat parts and its aim before its ragdoll is held
	void Disarm(Pose& pose, Actor* actor);
	//the seat's target line from seat fire, null for none, and the aim wanted and held
	SeatAimPolicy::Reading Aim(Pose& pose, const SeatAimPolicy::Angles* line);
	//the trunk turned onto the held aim, once the engine's animation has posed the body
	void ApplyAim(Pose& pose, Actor* actor);
	bool Shown(const Pose& pose);
	//the body's neck in its seat pivot's frame, world units, false while it has no pivot
	bool NeckInSeat(Actor* actor, NiVector3& out);
}
