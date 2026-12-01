#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "ArenaLoans.h"
#include "ArenaVehicleAccess.h"
#include "Thunderdome.h"
#include "RaceTravel.h"
#include "Racing.h"
#include "VehicleAccess.h"
#include "VehicleInteractionAccess.h"
#include "VehicleProfiles.h"
#include "VehicleFlames.h"
#include "SeatOccupancy.h"
#include "Trailer.h"
#include "SpawnRetirement.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "RideApi.h"
#include "Log.h"
#include <cmath>
#include <cstdint>

namespace Drivables::ArenaLoans {
	constexpr uint32_t kParkingMarker = 0x34, kRetryMillis = 1000;
	static bool s_busy;
	static uint32_t s_attempt[kLoanCount], s_attemptWorld[kLoanCount];

	struct Loan {
		uint32_t ref, marker, base;
	};

	static constexpr Loan kLoans[] = {{0x030F00, 0x030F01, 0xCDA}, {0x030DA0, 0x030F02, 0xCCC}, {0x030EDD, 0x030F04, 0xAEF}};
	static_assert(sizeof(kLoans) / sizeof(kLoans[0]) == kLoanCount, "one loan per slot");

	static TESObjectREFR* Ref(unsigned id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto* ref = static_cast<TESObjectREFR*>(form);
		return ref->IsDeleted() ? nullptr : ref;
	}

	bool MayFollow(unsigned vehicle, PlayerCharacter* player)
	{
		TESObjectREFR* ref = Ref(vehicle);
		if (!ref || !ref->baseForm) return true;
		unsigned base = ref->baseForm->refID;
		if (ArenaVehicleAccess::MayTravel(vehicle, base, 0)) return true;
		//sdk GetParentWorld is unlinked, native returns the effective parent world
		TESWorldSpace* world = player ? ThisCall<TESWorldSpace*>(0x575D70, player) : nullptr;
		return world && ArenaVehicleAccess::MayTravel(vehicle, base, world->refID);
	}

	bool Prepare(unsigned slot)
	{
		if (s_busy || slot >= kLoanCount || RaceTravel::Busy() || !Thunderdome::InArena()) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell || !pc->parentCell->IsAttached()) return false;
		unsigned now = GetTickCount(), world = SpawnedActorWorld();
		if (s_attemptWorld[slot] == world && s_attempt[slot] && now - s_attempt[slot] < kRetryMillis) return false;
		s_attempt[slot] = now;
		s_attemptWorld[slot] = world;
		Loan loan = kLoans[slot];
		unsigned id = Racing::ResolveForm("New Vegas Drivables.esm", loan.ref);
		unsigned markerID = Racing::ResolveForm("New Vegas Drivables.esm", loan.marker);
		TESObjectREFR* initial = Ref(id);
		auto current = [&]() -> TESObjectREFR* {
			if (world != SpawnedActorWorld() || RaceTravel::Busy() || !Thunderdome::InArena()
				|| VehicleBusy(id) || RideVehicleRidden(id) || IsUnoccupiedCoasting(id)
				|| SeatOccupancy::Count(id) || Trailer::IsHitched(id)) return nullptr;
			TESObjectREFR* ref = Ref(id);
			return ref && ref == initial && ref->baseForm && BuiltinVehicleLow(ref->baseForm->refID) == loan.base ? ref : nullptr;
		};
		TESObjectREFR* ref = current();
		TESObjectREFR* marker = Ref(markerID);
		if (!ref || !marker || !marker->baseForm || marker->baseForm->refID != kParkingMarker) return false;
		NiVector3 position = marker->position, rotation = marker->rotation;
		if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)
			|| !std::isfinite(rotation.x) || !std::isfinite(rotation.y) || !std::isfinite(rotation.z)) return false;

		struct Guard {
			Guard() { s_busy = true; }

			~Guard() { s_busy = false; }
		} guard;

		VehicleAccess::Forget(id);
		VehicleFlames::Forget(id);
		OneBody::ForgetHull(id);
		ref = current();
		if (!ref) return false;
		//disable drops the old 3d, enable queues fresh 3d at the committed transform
		if (!ref->GetDisabled()) ThisCall<void>(kAddr_RefrDisable, ref);
		ref = current();
		marker = Ref(markerID);
		if (!ref || !marker || marker->position.x != position.x || marker->position.y != position.y
			|| marker->position.z != position.z || marker->rotation.x != rotation.x
			|| marker->rotation.y != rotation.y || marker->rotation.z != rotation.z) return false;
		MoveToRefRaw(ref, marker, 0, 0, 0);
		ref = current();
		if (!ref) return false;
		SetAngleZ(ref, rotation.x, rotation.y, rotation.z);
		ref = current();
		if (!ref) return false;
		ThisCall<void>(0x573F40, ref);
		ref = current();
		if (!ref || ref->GetDisabled() || !OneBody::EnsureHull(ref)) return false;
		if (!current() || !RepairVehicle(id) || !current()) return false;
		if (!RefuelVehicle(id) || !current()) return false;
		if (!OneBody::SettleWhenConfigured(id) || !current()) return false;
		Log("thunderdome: loan %08X repaired, refuelled and parked at %.0f/%.0f/%.0f", id, position.x, position.y, position.z);
		return true;
	}
}
