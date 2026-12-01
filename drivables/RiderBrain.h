#pragma once
//the driver's own ai package is the ride's intent, read each tick and turned into
//navigation, never written. riders that step off keep a link to their vehicle and
//get back on when their package wants to travel again
class Actor;
class TESObjectREFR;
namespace Drivables
{
	namespace RiderBrain
	{
		enum Mode : UInt8 { kNone, kWander, kTravel, kFollow, kPatrol, kHunt, kDismount };
		constexpr UInt32 kMaxRoute = 32;
		struct Intent
		{
			Mode mode = kNone;
			UInt8 packageType = 0xFF;
			NiVector3 point = {};
			float radius = 0;
			UInt32 targetRefID = 0;
			UInt32 routeCount = 0;
			NiVector3 route[kMaxRoute];
			const char* why = "";
			bool arrived = false; //a dismount where the ride was taking its rider
		};
		//the engine's in-combat flag (actor +0x104), never the raw combatTarget field
		bool Fighting(Actor* rider);
		//huntTargetID is a standing target the ride hunts whenever the driver has no fight of its own, then a
		//tracked traffic ride travels to its standing destination, then the package decides. a traffic driver
		//that rolled fleeing fire never turns its fight into a hunt
		//a combat target beyond chaseLeash, when one is given, is left to the rest of the ladder
		bool Decide(Actor* driver, TESObjectREFR* vehicle, bool exposedRide, Intent& out,
			bool traffic = false, UInt32 huntTargetID = 0, float chaseLeash = 0);
		const char* ModeName(Mode mode);
		//a rider that stepped off for its package, remounted when the package moves again
		void NoteParked(UInt32 npcRefID, UInt32 vehRefID);
		//a rider that left its ride without choosing to, thrown or forced off to fight, watched to remount once it
		//is up and out of the fight whatever its package wants
		void NoteUnseated(UInt32 npcRefID, UInt32 vehRefID);
		bool IsParked(UInt32 npcRefID, UInt32 vehRefID);
		//a ride whose rider stepped off and is watched to remount
		bool ParkedVehicle(UInt32 vehRefID);
		void ForgetParked(UInt32 npcRefID);
		//whoever parked beside this ride stops waiting to get back on it
		void ForgetVehicle(UInt32 vehRefID);
		void Init();
		void Update(float dt);
		void OnWorldReset();
	}
}
