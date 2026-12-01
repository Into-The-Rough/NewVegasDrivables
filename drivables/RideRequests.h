#pragma once
#include "Config.h"

class TESForm;
class TESObjectREFR;
class Actor;

#include "RideApi.h"

struct NVSESerializationInterface;

namespace Drivables
{
	void StartAiRide(TESObjectREFR* vehicle);

	namespace RideRequests
	{
		struct Request
		{
			UInt32 vehID = 0;
			UInt32 driverID = 0;
			UInt32 targetID = 0;
			float time = 0;
			UInt8 navMode = kNav_Route;
			UInt8 source = kRide_Hotkey;
			UInt32 destRefID = 0;
			float cruise = 0;
			float aggression = 1.0f;
			char routeFile[96] = {};
			bool driverMoved = false;
			UInt32 groupLeaderVehID = 0;
			UInt8 groupSlot = 0;
			float groupSide = 0;
			float groupBack = 0;
			UInt32 huntTargetID = 0;
			float leash = 0;
			bool resumed = false;			//queued from the cosave, waits out the slower cell stream
			UInt32 spawnedDriverID = 0;	//a chase driver the plugin placed, retired with the ride
			//a ride joining its route afresh passes the marks behind its joining point
			static constexpr UInt16 kMarksUnknown = 0xFFFF;
			UInt16 marksPassed = kMarksUnknown; //a resumed route ride's marks already behind it
			bool standing = false; //resumed standing at the route stop that is next
			bool lent = false; //the player put the driver at the controls
		};

		struct SavedRide
		{
			UInt32 vehID = 0;
			UInt32 driverID = 0;
			UInt32 targetID = 0;
			UInt8 navMode = 0;
			UInt32 destRefID = 0;
			float cruise = 0;
			float aggression = 1.0f;
			char routeFile[96] = {};
			UInt8 source = kRide_Script;
			bool spawnedDriver = false;
			UInt32 crew[3] = {}; //the actor in each passenger seat, the crew resumes with its ride
			UInt8 playerSeat = 0; //the seat the player rode in, counted from 1
			UInt16 marksPassed = Request::kMarksUnknown; //the route marks behind the ride
			bool standing = false; //the ride stood at the route stop that is next
			UInt8 aim = 0; //the aim a passenger gave its pilot, PilotAim's kind
			bool lent = false; //the player put the driver at the controls
			UInt8 paceStep = 0xFF, liftStep = 0xFF; //the passenger's speed and height orders, out of range is the driver's own
		};

		bool Submit(const Request& request, const char** error);
		void Update(float dt);
		bool Cancel(UInt32 vehicle);
		bool Contains(UInt32 vehicle);
		UInt32 PendingCount();
		bool DriverQueued(UInt32 actor);
		void ClearPending();
		void Save(NVSESerializationInterface* ser);
		void Load(NVSESerializationInterface* ser, UInt32 version);
		void Resume();
		void ClearResumes();
	}
}
