#pragma once

#include "drivables/SeatAimPolicy.h"

class Actor;
class TESObjectREFR;
struct NiVector3;

namespace Drivables {
	struct Config;
	struct PassengerSeatConfig;
	struct VehicleSessionState;
	constexpr UInt32 kPassengerIdle = 0x00003BCB;
}

namespace Drivables::SeatOccupancy {
	enum Kind : UInt8 {
		kCompanion,
		kNpc,
		//the player as a passenger of an ai ride, always its own body
		kPlayer
	};

	struct OccupantInfo {
		UInt32 actorID = 0;
		Kind kind = kCompanion;
		bool suspended = false;
		bool enclosed = false;
		bool visible = false;
		bool body = false; //a real body on the seat pivot, not a clone
		bool dead = false; //killed in its seat and still held there
		//the seat point in the ride's RotControl frame, y to the left, and its yaw in degrees
		float seatX = 0, seatY = 0, seatZ = 0, seatYaw = 0;
	};

	//session is the bank driving the vehicle, every occupant reads its heading, motion and ride state
	bool OpenVehicle(UInt32 vehicleID, VehicleSessionState* session, bool boarding);
	//body seats a real body the way the ai driver sits, otherwise the occupant shows as a clone
	bool Seat(UInt32 vehicleID, UInt32 seat, UInt32 actorID, Kind kind, const Config& cfg,
		const PassengerSeatConfig& seatConfig, const NiVector3& driverSeat, UInt32 idleID, bool body = false);
	bool SeatAuthored(const Config& cfg, UInt32 index, const PassengerSeatConfig& seat);
	bool UpdateVehicle(UInt32 vehicleID, float dt);
	bool ReleaseVehicle(UInt32 vehicleID, bool moveOut, const char* reason = nullptr);
	//one occupant steps out beside the ride, seat counted from 1, the rest stay seated
	bool ReleaseSeat(UInt32 vehicleID, UInt32 seat, const char* reason);
	void BeginDismount(UInt32 vehicleID);
	void LateUpdate();
	void Publish();
	//one body occupant on its seat pivot now, seat counted from 1, true while its body shows there
	bool PresentBody(UInt32 vehicleID, UInt32 seat);
	void RestoreSway();
	void BeforeSave();
	void OnWorldReset();

	bool IsOpen(UInt32 vehicleID);
	//the vehicle has a seat record or one is free for it
	bool HasRoom(UInt32 vehicleID);
	bool Suspended(UInt32 vehicleID);
	unsigned Generation(UInt32 vehicleID);
	TESObjectREFR* ResolveVehicle(UInt32 vehicleID);
	bool Inspect(UInt32 vehicleID, UInt32 seat, OccupantInfo& info);
	//a body occupant's gun wanted out or away, arms is SeatFirePolicy::Arms as its body was last read, refused while a
	//draw or holster that ran out of time is left alone, false for a seat with no living body
	bool Arms(UInt32 vehicleID, UInt32 seat, bool wanted, UInt8& arms, bool& refused);
	//a body occupant's target line for its aim, null for none, seat counted from 0, and how its aim and barrel read,
	//false for a seat with no living body
	bool Aim(UInt32 vehicleID, UInt32 seat, const SeatAimPolicy::Angles* line, SeatAimPolicy::Reading& reading);
	//every shown body's trunk turned onto its aim, after the engine's animation
	void AfterAnimation();
	//the living occupant of a seat counted from 1, a body killed in its seat is not crew, nor is the player
	UInt32 Crew(UInt32 vehicleID, UInt32 seat);
	UInt32 CrewCount(UInt32 vehicleID);
	bool FloatingPassenger(Actor* actor, const Config& cfg);

	//safe off the main thread
	bool IsSeatedOccupant(UInt32 actorID);
	bool IsSeatedCompanion(UInt32 actorID);
	//its own skeleton on the seat pivot, not a copy
	bool IsSeatedBody(UInt32 actorID);
	UInt32 SeatedVehicle(UInt32 actorID);

	UInt32 OccupantVehicle(UInt32 actorID);
	UInt32 Count(UInt32 vehicleID);
	UInt32 At(UInt32 vehicleID, UInt32 seat);
}
