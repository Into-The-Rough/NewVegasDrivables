#ifndef VEHICLE_INTRODUCTION_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleServiceAccess.h"
#include "VehicleServiceRuntime.h"
#include "VehicleInteractionAccess.h"
#include "Hints.h"
#include "ConfigMenu.h"
#include "Racing.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#endif
#include "VehicleIntroduction.h"

namespace Drivables::VehicleIntroduction {
	struct Pending {
		uint32_t vehicle = 0, base = 0, player = 0, world = 0;
		uint32_t playerCell = 0, vehicleCell = 0;
		Action action = Action::Inspect;
	};

	static Pending s_pending;
	static uint32_t s_generation = 0;
	static bool s_requesting = false;

	static TESObjectREFR* Resolve(const Pending& pending, Config*& profile)
	{
		profile = nullptr;
		if (pending.world != SpawnedActorWorld() || Racing::Active() || Racing::IsLoanVehicle(pending.vehicle)
			|| VehicleInteractionAccess::PlayerRideBlocksPrompt()) return nullptr;
		TESForm* form = pending.vehicle ? LookupForm(pending.vehicle) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto* ref = static_cast<TESObjectREFR*>(form);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || player->refID != pending.player || ref->IsDeleted()
			|| !ref->baseForm || ref->baseForm->refID != pending.base
			|| !ref->GetRefNiNode() || VehicleBusy(pending.vehicle)
			|| !ServiceContextMatches(ref, pending.playerCell, pending.vehicleCell)) return nullptr;
		if (ResolveVehicleServiceRef(pending.vehicle, profile) != ref || !profile || profile->livingMount) return nullptr;
		return ref;
	}

	void Cancel()
	{
		++s_generation;
		s_pending = {};
		Hints::CancelVehicleChoice();
	}

	bool Defer(TESObjectREFR* vehicle, Action action)
	{
		if (s_pending.vehicle || s_requesting) return true;
		if (action != Action::Inspect && action != Action::Board) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!vehicle || !vehicle->GetIsReference() || vehicle->IsDeleted() || !vehicle->baseForm
			|| !vehicle->parentCell || !player || !player->parentCell) return false;
		Pending pending{vehicle->refID, vehicle->baseForm->refID, player->refID, SpawnedActorWorld(),
			player->parentCell->refID, vehicle->parentCell->refID, action};
		Config* profile = nullptr;
		if (Resolve(pending, profile) != vehicle) return false;
		uint32_t generation = s_generation;
		s_pending = pending;
		s_requesting = true;
		bool requested = Hints::RequestVehicleChoice();
		s_requesting = false;
		if (generation != s_generation) {
			Hints::CancelVehicleChoice();
			return true;
		}
		if (!requested) s_pending = {};
		return requested;
	}

	void Update()
	{
		if (!s_pending.vehicle || s_requesting) return;
		Config* profile = nullptr;
		TESObjectREFR* vehicle = Resolve(s_pending, profile);
		if (!vehicle) {
			Cancel();
			return;
		}
		if (Hints::VehicleChoiceWaiting() || ConfigMenu::IsOpen()) return;
		if (!Hints::ChoiceAnswered()) {
			Cancel();
			return;
		}
		Action action = s_pending.action;
		//resuming can reenter activation, so the completed request no longer owns the slot
		s_pending = {};
		++s_generation;
		if (action == Action::Inspect) OpenVehicleServiceOverview(vehicle, *profile);
		else ServiceBeginMount(vehicle);
	}
}
