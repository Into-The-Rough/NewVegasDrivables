#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/nvse/SafeWrite.h"
#include "FlightBoundary.h"
#include "FlightBoundaryAccess.h"
#include "Racing.h"
#include "RaceCorridor.h"
#include "Log.h"

namespace Drivables::LoadedAreaFlightFix
{
	//native actor/body recovery uses thiscall with ret4/ret8; keep each site's original
	using WarpActorFn = void(__thiscall*)(LoadedAreaBound*, Actor*);
	using WarpBodyFn = void(__thiscall*)(LoadedAreaBound*, bhkRigidBody*, void*);
	static WarpActorFn s_originalWarpActor[2] = {};
	static WarpBodyFn s_originalWarpBody[2] = {};
	static CallDetour s_warpActorDetours[2];
	static CallDetour s_warpBodyDetours[2];

	enum Correction { ActorRecovery, BodyRecovery, VelocityReflection, CorrectionCount };

	static void Report(Correction kind, const Flight& flight)
	{
		struct Sample { UInt32 vehicle = 0, frame = 0, calls = 0; };
		static Sample samples[CorrectionCount];
		static const char* const names[] = { "actor recovery", "body recovery", "velocity reflection" };
		auto& sample = samples[kind];
		bool changed = sample.vehicle != flight.vehicle;
		if (changed) sample = {};
		++sample.calls;
		UInt32 frame = DrivablesFrame();
		if (changed || frame - sample.frame >= 300) {
			Log("flight boundary: held %s for %s %08X shell %p (%u calls)",
				names[kind], flight.fixedWing ? "plane" : "rotorcraft",
				flight.vehicle, flight.body, sample.calls);
			sample.vehicle = flight.vehicle;
			sample.frame = frame;
			sample.calls = 0;
		}
	}

	//fixed-wing physics owns the body directly; it never sets flightAuthority
	static bool KeepFlightActor(Actor* actor)
	{
		Flight flight;
		if (!ReadOwnedFlight(flight) || !actor || actor != PlayerCharacter::GetSingleton()) return false;
		Report(ActorRecovery, flight);
		return true;
	}

	static bool KeepFlightBody(bhkRigidBody* body)
	{
		Flight flight;
		if (!ReadOwnedFlight(flight) || !body
			|| body != flight.body) return false;
		Report(BodyRecovery, flight);
		return true;
	}

	bool KeepFlightVelocity(bhkRigidBody* body)
	{
		Flight flight;
		if (!ReadOwnedFlight(flight) || !body
			|| body != flight.body) return false;
		Report(VelocityReflection, flight);
		return true;
	}

	template <UInt32 N>
	static void __fastcall WarpActorHook(LoadedAreaBound* bound, void*, Actor* actor)
	{
		if (KeepFlightActor(actor) || Racing::KeepRoadActor(actor) || RaceRoad::KeepLoadedActor(actor)) return;
		s_originalWarpActor[N](bound, actor);
	}

	template <UInt32 N>
	static void __fastcall WarpBodyHook(LoadedAreaBound* bound, void*,
		bhkRigidBody* body, void* movedBodies)
	{
		if (KeepFlightBody(body)) return;
		if (Racing::KeepRoadBody(body,Racing::RoadCorrection::BodyRecovery) || RaceRoad::KeepLoadedBody(body)) { RaceRoad::BoundaryHeld(1); return; }
		s_originalWarpBody[N](bound, body, movedBodies);
	}

	bool InitHooks()
	{
		static constexpr UInt32 actorSites[2] = { 0x6274C8, 0x628F08 };
		static constexpr UInt32 bodySites[2] = { 0x627730, 0x628BA5 };
		static constexpr void(__fastcall* actorHooks[2])(LoadedAreaBound*, void*, Actor*) = {
			WarpActorHook<0>, WarpActorHook<1> };
		static constexpr void(__fastcall* bodyHooks[2])(LoadedAreaBound*, void*,
			bhkRigidBody*, void*) = { WarpBodyHook<0>, WarpBodyHook<1> };
		UInt32 actorsInstalled = 0, bodiesInstalled = 0;
		for (UInt32 i = 0; i < 2; i++) {
			if (*(UInt8*)actorSites[i] != 0xE8
				|| !s_warpActorDetours[i].ReplaceCall(actorSites[i],
					(UInt32)actorHooks[i])) break;
			s_originalWarpActor[i] = (WarpActorFn)
				s_warpActorDetours[i].GetOverwrittenAddr();
			actorsInstalled++;
		}
		if (actorsInstalled == 2) {
			for (UInt32 i = 0; i < 2; i++) {
				if (*(UInt8*)bodySites[i] != 0xE8
					|| !s_warpBodyDetours[i].ReplaceCall(bodySites[i],
						(UInt32)bodyHooks[i])) break;
				s_originalWarpBody[i] = (WarpBodyFn)
					s_warpBodyDetours[i].GetOverwrittenAddr();
				bodiesInstalled++;
			}
		}
		if (actorsInstalled == 2 && bodiesInstalled == 2) {
			Log("loaded-area flight recovery installed (actor %08X/%08X body %08X/%08X)",
				(UInt32)s_originalWarpActor[0], (UInt32)s_originalWarpActor[1],
				(UInt32)s_originalWarpBody[0], (UInt32)s_originalWarpBody[1]);
			return true;
		}
		for (UInt32 i = 0; i < bodiesInstalled; i++)
			WriteRelCall(bodySites[i], (UInt32)s_originalWarpBody[i]);
		for (UInt32 i = 0; i < actorsInstalled; i++)
			WriteRelCall(actorSites[i], (UInt32)s_originalWarpActor[i]);
		Log("loaded-area flight recovery install failed, rolled back (actor %u/2 body %u/2)",
			actorsInstalled, bodiesInstalled);
		return false;
	}
}
