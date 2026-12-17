#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleDelivery.h"
#include "ArenaVehicleAccess.h"
#include "Thunderdome.h"
#include "RaceRewards.h"
#include "ConfigMenu.h"
#include "Config.h"
#include "OneBody.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "VehicleRecovery.h"
#include "CrashMarker.h"
#include "FlightQuery.h"
#include "../audio/DeliveryCue.h"
#include "Log.h"
#include "SpawnRetirement.h"
#include <cmath>
#include <cstdlib>

namespace Drivables
{
	Config* ProfileForForm(UInt32 baseFormID);
	void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z);
}

namespace Drivables::VehicleDelivery
{
	constexpr float kPlayerClearance = 120.0f;	//gap between the player and the vehicle's footprint
	constexpr float kDropHeight = 4.0f;
	constexpr float kSearchRadius = 1500.0f; //how far the clear ground search rings out from the point ahead
	constexpr float kExtendedSearchRadius = 4200.0f;

	struct Footprint { float radius; float lift; };

	const char* Refusal(UInt32 baseFormID)
	{
		return ArenaVehicleAccess::Refusal(baseFormID);
	}

	const char* DebugRefusal(UInt32 baseFormID)
	{
		if (const char* refusal = Refusal(baseFormID)) return refusal;
		Config global;
		if (!ConfigMenu::GetGlobalConfig(global) || !global.spawnDebug) return "DEBUG VEHICLE SPAWNING DISABLED";
		return Thunderdome::InArena() || global.worldVehicleSpawning
			? nullptr
			: "WORLD VEHICLE SPAWNING DISABLED";
	}

	//authored obnd, the datum can sit above the lowest point (vertibird gear)
	static Footprint BaseFootprint(TESForm* base)
	{
		const SInt16* b = ((TESBoundObject*)base)->bounds;
		float hx = (float)(std::abs(b[0]) > std::abs(b[3]) ? std::abs(b[0]) : std::abs(b[3]));
		float hy = (float)(std::abs(b[1]) > std::abs(b[4]) ? std::abs(b[1]) : std::abs(b[4]));
		return { std::sqrt(hx * hx + hy * hy), b[2] < 0 ? -(float)b[2] : 0.0f };
	}

	float FootprintRadius(TESForm* base)
	{
		return base && base->IsBoundObject() ? BaseFootprint(base).radius : 0;
	}

	float RestZ(TESForm* base, const Config& profile, float floor, TESObjectREFR* hull)
	{
		Footprint footprint = BaseFootprint(base);
		bool rotorcraft = UsesRotorcraftPresentation(profile);
		if (rotorcraft) footprint.lift = VertibirdGear::kRestGap;
		else if (hull) {
			FlightShell::Vec3 low, high;
			if (FlightQuery::ReadShapeAabb(hull, low, high) && std::isfinite(low.z) && -low.z > footprint.lift) {
				Log("delivery: %08X shape reaches %.1f below its datum, authored bound %.1f", hull->refID,
					-low.z, footprint.lift);
				footprint.lift = -low.z;
			}
		}
		return floor + footprint.lift + (rotorcraft ? 0.0f : kDropHeight);
	}

	bool ClearGround(PlayerCharacter* pc, TESForm* base, const Config& profile, NiVector3& at,
		float heading, float searchRadius, float avoidRadius, float* outPitch, float* outRoll,
		float* outPlane, float maxTilt, bool diagnostics, float searchedRadius)
	{
		Footprint footprint = BaseFootprint(base);
		NiVector3 clear = {};
		float floor = 0, plane = 0;
		if (!FindClearGround(pc, profile, OneBody::WalkerProbeFilter(), at, heading,
				footprint.radius, searchRadius, pc->position, avoidRadius, &clear, &floor, outPitch,
				outRoll, &plane, maxTilt, diagnostics ? base->refID : 0, searchedRadius))
			return false;
		at = clear;
		at.z = RestZ(base, profile, plane);
		if (outPlane) *outPlane = plane;
		return true;
	}

	bool FindSpawnAhead(PlayerCharacter* pc, TESForm* base, NiVector3& point, float& pitch, float& roll)
	{
		if (!pc || !pc->parentCell || !base || !base->IsBoundObject()) return false;
		const Config* profile = ProfileForForm(base->refID);
		if (!profile) return false;
		float reach = BaseFootprint(base).radius + kPlayerClearance;
		float heading = pc->rotation.z;
		point = pc->position;
		point.x += std::sin(heading) * reach;
		point.y += std::cos(heading) * reach;
		if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) return false;
		if (profile->boat) {
			float water = 0, floor = 0;
			if (SceneQueries::ProbeWaterHeight(point, pc->parentCell, water) && std::isfinite(water)
				&& RecoveryFloorAt(pc, point.x, point.y, point.z, &floor) && water > floor) {
				point.z = water + kDropHeight;
				return true;
			}
		}
		return ClearGround(pc, base, *profile, point, heading, kSearchRadius, reach - 1.0f, &pitch, &roll, nullptr);
	}

	static UInt32 Create(UInt32 baseFormID, const char** failure, bool debug)
	{
		static bool creating = false;
		const char* ignored = nullptr;
		if (!failure) failure = &ignored;
		if (creating) {
			*failure = "VEHICLE DELIVERY BUSY";
			return 0;
		}
		struct Guard {
			bool& busy;
			Guard(bool& value) : busy(value) { busy = true; }
			~Guard() { busy = false; }
		} guard(creating);
		*failure = debug ? DebugRefusal(baseFormID) : Refusal(baseFormID);
		if (*failure) return 0;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell) { *failure = "NO PLAYER CELL"; return 0; }
		if (GetPlayerVehicle()) { *failure = "DISMOUNT FIRST"; return 0; }
		TESForm* base = LookupForm(baseFormID);
		Config* profile = ProfileForForm(baseFormID);
		if (!base || !profile || !base->IsBoundObject()) { *failure = "NO VEHICLE PROFILE"; return 0; }
		Config snapshot = *profile;
		profile = &snapshot;
		UInt32 world = SpawnedActorWorld();
		const char* cue = DeliveryCue::Select(*profile);
		bool boat = profile->boat != 0;

		Footprint footprint = BaseFootprint(base);
		bool rotorcraft = UsesRotorcraftPresentation(*profile);
		//the airframe obnd includes the folding gear sweep, not its parked contact plane
		if (rotorcraft) footprint.lift = VertibirdGear::kRestGap;
		float heading = pc->rotation.z;
		float reach = footprint.radius + kPlayerClearance;
		float x = pc->position.x + std::sin(heading) * reach;
		float y = pc->position.y + std::cos(heading) * reach;
		float floor = 0;
		if (!RecoveryFloorAt(pc, x, y, pc->position.z, &floor) || !std::isfinite(floor)) {
			*failure = "NO GROUND AHEAD";
			return 0;
		}
		float water = 0;
		bool wet = SceneQueries::ProbeWaterHeight(NiVector3(x, y, floor), pc->parentCell, water)
			&& water > floor;
		if (boat && !wet) { *failure = "NO WATER AHEAD"; return 0; }
		if (!boat && wet) { *failure = "NO DRY GROUND AHEAD"; return 0; }
		float z = water + kDropHeight;
		float pitch = 0, roll = 0, plane = floor;
		if (!boat) {
			NiVector3 clear(x, y, floor);
			float searched = kSearchRadius;
			bool found = ClearGround(pc, base, *profile, clear, heading, searched, reach - 1.0f, &pitch, &roll, &plane, 0, debug);
			if (!found && debug) {
				searched = kExtendedSearchRadius;
				Log("delivery: extending clear-ground search from %.0f to %.0f", kSearchRadius, searched);
				found = ClearGround(pc, base, *profile, clear, heading, searched, reach - 1.0f,
					&pitch, &roll, &plane, 0, debug, kSearchRadius);
			}
			if (found) {
				x = clear.x;
				y = clear.y;
				z = clear.z;
			} else {
				if (!debug) {
					*failure = "NO CLEAR GROUND NEARBY";
					return 0;
				}
				Log("delivery: no clear ground within %.0f, dropped at the point ahead", searched);
				z = RestZ(base, *profile, floor);
			}
		}

		UInt32 refID = SpawnVehicle(baseFormID, pc);
		const auto current = [&]() -> TESObjectREFR* {
			if (world != SpawnedActorWorld() || !refID) return nullptr;
			TESForm* form = LookupForm(refID);
			if (!form || !form->GetIsReference()) return nullptr;
			auto* ref = static_cast<TESObjectREFR*>(form);
			return !ref->IsDeleted() && ref->baseForm && ref->baseForm->refID == baseFormID ? ref : nullptr;
		};
		const auto failed = [&]() -> UInt32 {
			TESObjectREFR* ref = current();
			if (!ref) return 0;
			bool deleted = SafeDeleteSpawnedRef(ref);
			return !deleted && current() ? refID : 0;
		};
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		pc = PlayerCharacter::GetSingleton();
		TESObjectREFR* veh = current();
		if (!veh || !pc) {
			*failure = "SPAWN FAILED";
			return failed();
		}
		MoveToRefRaw(veh, pc, x - pc->position.x, y - pc->position.y, z - pc->position.z);
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		veh = current();
		if (!veh) {
			*failure = "SPAWN FAILED";
			return failed();
		}
		bool hull = OneBody::IsHull(refID);
		SetAngleZ(veh, 0, 0, hull ? heading - 1.57079633f : heading);
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		veh = current();
		if (!veh) {
			*failure = "SPAWN FAILED";
			return failed();
		}
		if (hull) {
			if (!boat) z = RestZ(veh->baseForm, *profile, plane, veh);
			OneBody::Relocate(veh, NiVector3(x, y, z), heading, pitch, roll);
		}
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		//the drop wakes the hull into live physics, tyre support settles it onto the slope
		bool woken = hull && !boat && !rotorcraft && OneBody::SettleWhenConfigured(refID);
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		bool fuelled = RefuelVehicle(refID);
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		bool repaired = RepairVehicle(refID);
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		veh = current();
		pc = PlayerCharacter::GetSingleton();
		if (!veh || !pc) {
			*failure = "SPAWN FAILED";
			return failed();
		}
		Log("delivery: %08X from %08X at %.0f/%.0f/%.0f landed %.0f/%.0f/%.0f player %.0f/%.0f/%.0f heading %.2f reach %.0f lift %.0f %s fuel %u repair %u settle %u",
			refID, baseFormID, x, y, z, veh->position.x, veh->position.y, veh->position.z,
			pc->position.x, pc->position.y, pc->position.z, heading, reach, footprint.lift,
			boat ? "water" : "floor", fuelled ? 1u : 0, repaired ? 1u : 0, woken ? 1u : 0);
		DeliveryCue::Play(cue, refID, NiVector3(x, y, z));
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		CrashMarker::Place(refID, CrashMarker::kDelivery);
		if (!current()) {
			*failure = "WORLD CHANGED DURING DELIVERY";
			return failed();
		}
		return refID;
	}

	UInt32 Deliver(UInt32 baseFormID, const char** failure)
	{
		return Create(baseFormID, failure, true);
	}

	UInt32 DeliverReward(UInt32 baseFormID, const char** failure)
	{
		return Create(baseFormID, failure, false);
	}
}
