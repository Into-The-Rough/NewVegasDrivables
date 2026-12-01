#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "Thunderdome.h"
#include "RaceTravel.h"
#include "Racing.h"
#include "SceneApi.h"
#include "Log.h"
#include "VehicleProfiles.h"
#include "Hints.h"
#include <cstdio>

namespace Drivables::Thunderdome
{
	constexpr const char* kPlugin = "New Vegas Drivables.esm";
	//TheThunderdome and TDArrivalREF, the world's persistent XMarkerHeading south of the ramps
	constexpr UInt32 kWorld = 0x030801, kArrival = 0x030D19;
	//the Camp Golf map marker, the way home when the origin marker was lost
	constexpr UInt32 kHome = 0x0CDF05;

	static TESObjectREFR* Arrival()
	{
		UInt32 id = Racing::ResolveForm(kPlugin, kArrival);
		TESForm* form = id ? LookupForm(id) : nullptr;
		return form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
	}

	bool Available() { return Racing::ResolveForm(kPlugin, kWorld) && Arrival(); }

	bool IsWorld(unsigned world) { return BuiltinVehicleLow(world) == kWorld; }

	bool InArena()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		//sdk GetParentWorld is unlinked; native thiscall(ref) returns its cell's world
		TESWorldSpace* world = pc ? ThisCall<TESWorldSpace*>(0x575D70, pc) : nullptr;
		return world && IsWorld(world->refID);
	}

	bool Go()
	{
		TESObjectREFR* arrival = Arrival();
		UInt32 world = Racing::ResolveForm(kPlugin, kWorld);
		if (!arrival || !world) {
			Log("thunderdome: world %08X or arrival %08X missing", world, arrival ? arrival->refID : 0);
			return false;
		}
		RaceTravel::Arrival trip;
		trip.ref = arrival->refID;
		trip.x = arrival->position.x; trip.y = arrival->position.y; trip.z = arrival->position.z;
		trip.heading = arrival->rotation.z;
		return RaceTravel::Go(world, trip, kHome);
	}

	constexpr const char* kWelcomeKey = "bThunderdomeWelcome";
	//-1 until the tips file is read, postponed lasts the visit
	static int s_welcomed = -1;
	static bool s_welcomeShowing = false, s_welcomePostponed = false;
	static char s_welcome[512];

	bool WelcomePending()
	{
		if (s_welcomed > 0) return false;
		if (!InArena()) {
			s_welcomePostponed = false;
			return false;
		}
		if (s_welcomed < 0) s_welcomed = Hints::NoticeSeen(kWelcomeKey);
		return !s_welcomed && !s_welcomePostponed && !s_welcomeShowing && !RaceTravel::Busy();
	}

	const char* OpenWelcome(bool pad)
	{
		if (!WelcomePending()) return nullptr;
		s_welcomeShowing = true;
		char menu[48];
		Hints::MenuLabel(menu, pad);
		snprintf(s_welcome, sizeof s_welcome, "Jumps, loops, a crush yard, a skatepark and an airstrip, and nobody watching. The board beside you shows what lies each way.\n\nLoan rides are parked around the arena and %s Garage can spawn your own. RETURN HOME on the %s Racing page takes you back where you started.",
			menu, menu);
		return s_welcome;
	}

	bool WelcomeActive() { return s_welcomeShowing && InArena(); }

	void WelcomeEnded(bool acknowledged, bool postponed)
	{
		if (!s_welcomeShowing) return;
		s_welcomeShowing = false;
		s_welcomePostponed = postponed;
		if (!acknowledged) return;
		s_welcomed = 1;
		Hints::NoticeShown(kWelcomeKey);
		Log("thunderdome: welcome card acknowledged");
	}
}
