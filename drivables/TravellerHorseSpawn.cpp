#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "TravellerHorseSpawn.h"
#include "VehicleProfiles.h"
#include "HorseAppearance.h"
#include "HorseOwnership.h"
#include "VehicleAccess.h"
#include "TrafficLeftovers.h"
#include "RiderBrain.h"
#include "SpawnRetirement.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>
#include <cstdint>

namespace Drivables::TravellerHorseSpawn
{
	struct Identity
	{
		UInt32 id, base, world;
		std::uintptr_t pointer;
	};
	static bool s_creating = false;

	static Identity Capture(TESObjectREFR* ref, UInt32 world)
	{
		return { ref->refID, ref->baseForm ? ref->baseForm->refID : 0, world,
			reinterpret_cast<std::uintptr_t>(ref) };
	}

	static TESObjectREFR* Resolve(const Identity& identity)
	{
		if (!identity.id || !identity.base || identity.world != SpawnedActorWorld()) return nullptr;
		TESForm* form = LookupForm(identity.id);
		if (!form || reinterpret_cast<std::uintptr_t>(form) != identity.pointer
			|| !form->GetIsReference()) return nullptr;
		TESObjectREFR* ref = static_cast<TESObjectREFR*>(form);
		return ref->baseForm && ref->baseForm->refID == identity.base ? ref : nullptr;
	}

	static bool Alive(TESObjectREFR* ref)
	{
		return ref && ref->IsActor() && !ref->IsDeleted() && !ref->GetDisabled()
			&& ref->parentCell && !static_cast<Actor*>(ref)->GetDead();
	}

	UInt32 Create(UInt32 baseID, UInt32 riderID)
	{
		if (s_creating) return 0;
		TESForm* base = LookupForm(baseID);
		Config* profile = ProfileForForm(baseID);
		TESForm* form = LookupForm(riderID);
		Actor* rider = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
		if (!base || !profile || !profile->livingMount || !HorseAppearance::IsBase(baseID)
			|| !Alive(rider)) return 0;
		const float heading = rider->rotation.z;
		if (!std::isfinite(heading)) return 0;
		const UInt32 world = SpawnedActorWorld();
		const Identity riderIdentity = Capture(rider, world);
		struct Guard { ~Guard() { s_creating = false; } } guard;
		s_creating = true;
		//spawnvehicle moves from the player using borrowed pointers; placeatme inherits the rider's heading
		//cdecl(anchor, base, count, distance, direction, health), returns the created reference
		TESObjectREFR* placed = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, rider, base, 1, 0, 0, 0.0f);
		if (world != SpawnedActorWorld() || !placed) return 0;
		const Identity horseIdentity = Capture(placed, world);
		if (horseIdentity.id == riderID || horseIdentity.pointer == riderIdentity.pointer) return 0;
		auto current = [&]() {
			TESObjectREFR* horse = Resolve(horseIdentity);
			return Alive(Resolve(riderIdentity)) && Alive(horse)
				&& horseIdentity.base == baseID && IsLivingMountActor(horse);
		};
		auto abandon = [&]() {
			if (TESObjectREFR* horse = Resolve(horseIdentity)) SafeDeleteSpawnedRef(horse);
			return UInt32(0);
		};
		if (!current()) return abandon();
		using ForgetFn = void (*)(UInt32);
		static const ForgetFn forget[] = { HorseOwnership::Forget, VehicleAccess::Forget,
			TrafficLeftovers::Forget, RiderBrain::ForgetParked, RiderBrain::ForgetVehicle };
		for (ForgetFn fn : forget) {
			fn(horseIdentity.id);
			if (!current()) return abandon();
		}
		Log("travellers: horse %08X base %08X placed at rider %08X", horseIdentity.id, baseID, riderID);
		return horseIdentity.id;
	}
}
