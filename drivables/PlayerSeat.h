#pragma once

class Actor;
class OSInputGlobals;
class PlayerCharacter;
class TESObjectREFR;
struct NiVector3;

namespace Drivables {
	struct VehicleSessionState;
}

//the player riding an ai ride as a passenger: its own body in a seat of the seat table, free to look and to fight
namespace Drivables::PlayerSeat {
	//movement, activation and sneak are given up, the look, the view, the pip-boy and the fight stay the player's
	constexpr UInt8 kControlMask = 0x61;
	//the view switch, key and wheel, given up as well on a seat that holds first person
	constexpr UInt8 kViewControl = 0x10;
	//s a ride getting ready or resuming is waited for before the seat asked of it is given up
	constexpr float kResumeWait = 20.0f;
	constexpr float kRadians = 0.01745329252f, kTurn = 6.2831853f;
	//the passenger's orders to the driver: the shares of its own pace a press steps through, the first a stand
	constexpr float kPaceSteps[] = {0, 0.5f, 1.0f, 1.5f};
	constexpr UInt8 kPaceOwn = 2;
	//game units a press of left or right steps an ai pilot's height over the ground through, added to its own
	constexpr float kLiftSteps[] = {-400.0f, 0, 900.0f, 2200.0f};
	constexpr UInt8 kLiftOwn = 1;
	//s the screen stays black once the seat is settled, s it then clears over, s it waits for the seat to settle
	constexpr float kCoverHold = 0.6f, kCoverClear = 0.6f, kCoverLongest = 3.0f;
	//s the ready control is down for at most to switch the thermal sight
	constexpr float kThermalTap = 0.4f;

	//seat counted from 1, 0 takes the first free authored seat, the seat taken is returned, 0 with error set
	UInt32 Take(TESObjectREFR* vehicle, UInt32 seat, const char** error);
	//a script's request: the seat is taken now, or as soon as a ride still getting ready drives
	bool Request(TESObjectREFR* vehicle, UInt32 seat, const char** error);
	//the player steps out beside the ride
	bool Leave(const char* reason);
	//the ride the player sits in, 0 on foot or driving
	UInt32 Vehicle();
	//counted from 1, 0 without a seat
	UInt32 Seat();
	//seated, or still holding the press that got it out: the player is not on foot at a ride, its activate is the seat's
	bool Rides();
	//the ride or its hull, a passenger's view passes through both
	bool Carries(UInt32 refID);
	//per frame under the ride's bank: the capsule in its seat when the ride's pairing takes it, parked over the ride
	//otherwise, and the controls a passenger gives up
	void Carry(Actor* player, TESObjectREFR* vehicle, const VehicleSessionState& session, const NiVector3& seat,
		const NiVector3& parked);
	//the controller, the ride's collision pairing and the controls given back, by the seat or for a save
	void Free(Actor* player, const char* why);
	//the seat table released the player's seat for good
	void Left(UInt32 vehicleID, UInt32 seat, const char* reason);
	//the exit key and a seat waiting on its resumed ride, once a frame
	void Update(float dt);
	//the body on its seat for this frame's view and, in first person, where its eye is
	bool Eye(PlayerCharacter* player, NiVector3& eye);
	//the player takes this seat once the ride drives, 0 the first free one
	void Resume(UInt32 vehicleID, UInt32 seat, UInt8 paceStep = kPaceOwn, UInt8 liftStep = kLiftOwn);
	//the steps the passenger has ordered the driver's speed and height to
	void Orders(UInt8& paceStep, UInt8& liftStep);
	//before the seat table lets go on a world reset: the loaded player's controls are not this ride's to restore
	void OnWorldReset();
	//the engine's fire call: a round leaves the gun where the seat draws it
	void InitHooks();
	//the share of its own pace the passenger orders of this ride's driver: 1 on a ride the player is no passenger
	//of, 0 a stand
	float Pace(UInt32 vehicleID);
	//the seat's ride carries a thermal sight, the passenger's to switch
	bool ThermalFitted();
	//the guns the seat hands the player to change between, and s between two changes
	constexpr float kGunChangeSeconds = 0.6f;
	//game units along the passenger's look that the searchlight is pointed at
	constexpr float kLightReach = 8000.0f;
	UInt32 Guns();
	//the seat's ride carries a searchlight, lit for the passenger while it is dark and aimed where the player looks
	bool Searchlit();
	//after the engine's device poll: the ready control never reaches the game in a seat whose gun cannot be put away
	void Withhold(OSInputGlobals* input);
	void SuppressWheel(OSInputGlobals* input);

	//a developer build times the seat's work each frame and logs it once a second
	enum TimedPart : unsigned {
		kTimedCarry,
		kTimedMove,
		kTimedPose,
		kTimedPresent,
		kTimedEye,
		kTimedParts
	};
	struct Timed {
		explicit Timed(unsigned part);
		~Timed();
		long long start = 0;
		unsigned part = kTimedParts;
	};
}
