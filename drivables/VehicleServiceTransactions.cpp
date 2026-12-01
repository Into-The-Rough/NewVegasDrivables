#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleServiceTransactions.h"
#include "VehicleServiceTransactionsAccess.h"
#include "VehicleServiceAccess.h"
#include "VehicleServiceQuery.h"
#include "SpawnRetirement.h"
#include "VehicleProfiles.h"
#include "VehiclePersistence.h"
#include "VehicleAccess.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "BodyDeformation.h"
#include "PlaneDamage.h"
#include "Tyres.h"
#include "GlassDamageRuntime.h"
#include "HeadlightRuntime.h"
#include "DoorDamageRuntime.h"
#include "HoodDamageRuntime.h"
#include "Bumpers.h"
#include "Boots.h"
#include "RearLights.h"
#include "VehicleDamageVisuals.h"
#include "WorldDistribution.h"
#include "WorldDistributionPolicy.h"
#include "Racing.h"
#include "Log.h"
#include <cstring>
#include <cfloat>
#include <cmath>

namespace Drivables
{
	constexpr UInt32 kAddr_InvItemCount = 0x4C8F30;	//InventoryChanges::GetItemCount(form)

	SInt32 RefItemCount(TESObjectREFR* ref, TESForm* item)
	{
		if (!ref || !item) return 0;
		//the native accessor creates missing changes; the sdk list getter does not
		UInt8* ch = ((UInt8*(__cdecl*)(TESObjectREFR*))kAddr_GetInvChanges)(ref);
		if (!ch) return 0;
		return ((SInt32(__thiscall*)(UInt8*, TESForm*))kAddr_InvItemCount)(ch, item);
	}

	void RefRemoveItem(TESObjectREFR* ref, TESForm* item, SInt32 count)
	{
		if (!ref || !item || count <= 0) return;
		ref->RemoveItem(item, nullptr, count, !ref->IsActor(), false, nullptr, 0, 0, true, false);
	}

	bool RepairVehicle(UInt32 vehRefID)
	{
		return RepairVehicleDamage(vehRefID, FLT_MAX);
	}

	bool RepairVehicleDamage(UInt32 vehRefID, float healthToRestore)
	{
		if (!std::isfinite(healthToRestore) || healthToRestore < 0) return false;
		if (Racing::ServiceBlocked(vehRefID)) return false;
		TESForm* form = LookupForm(vehRefID);
		TESObjectREFR* veh = form && (form->IsActor()
			|| form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
		if (!veh) return false;
		bool known = OneBody::RepairHull(vehRefID, healthToRestore);
		if (!known && veh->IsActor() && ProfileForVehicle(veh)) {
			Actor* actor = (Actor*)veh;
			float base = actor->avOwner.GetBaseActorValue(kAVCode_Health);
			float current = actor->avOwner.GetActorValue(kAVCode_Health);
			if (!std::isfinite(base) || !std::isfinite(current)) return false;
			float restore = fminf(healthToRestore, fmaxf(base - current, 0));
			if (restore > 0) {
				auto query = VehicleServiceQuery::Capture(veh);
				//0x881130 adds to the damage modifier; positive heals and can dispatch av callbacks
				actor->DamageActorValue(kAVCode_Health, restore, nullptr);
				if (!VehicleServiceQuery::Current(query)) return true;
			}
			known = true;
		}
		if (!known) return false;
		BodyDeformation::Repair(vehRefID);
		PlaneDamage::Repair(vehRefID);
		CancelDeflateJobs(vehRefID);
		VehicleServiceTransactionsAccess::ClearTyreState(vehRefID);
		GlassDamage::Forget(vehRefID);
		ForgetLampDamage(vehRefID);
		HoodDamage::Forget(vehRefID);
		VehicleServiceTransactionsAccess::ResetRideFeedback(vehRefID);
		ApplyGlassState(veh, 0);
		ApplyLampState(veh, 0);
		RestoreDoorDamageState(veh);
		Bumpers::Repair(veh);
		Boots::Repair(veh);
		RearLights::Repair(veh);
		ApplyHoodPose(veh, 0, 0);
		DamageVisuals::ClearEngine(veh);
		WorldDistribution::Claim(vehRefID);
		Log("api: vehicle %08X repaired", vehRefID);
		return true;
	}

	bool RestoreVehiclePart(UInt32 vehRefID)
	{
		static bool installing = false;
		if (installing || Racing::ServiceBlocked(vehRefID)) return false;
		installing = true;
		struct Guard { bool& flag; ~Guard() { flag = false; } } guard{ installing };
		UInt32 repair = 0;
		UInt32 partID = VehicleAccess::RestorationPart(vehRefID, repair);
		UInt32 count = WorldDistribution::RestorationCount(vehRefID, partID);
		TESForm* part = partID ? LookupForm(partID) : nullptr;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESForm* form = LookupForm(vehRefID);
		TESObjectREFR* vehicle = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (!player || !vehicle || vehicle->IsDeleted() || vehicle->GetDisabled()
			|| !vehicle->GetRefNiNode() || VehicleBusy(vehRefID) || IsVehicleLocked(vehRefID)) return false;
		auto inReach = [&]() {
			float dx = vehicle->position.x - player->position.x;
			float dy = vehicle->position.y - player->position.y;
			float dz = vehicle->position.z - player->position.z;
			return dx * dx + dy * dy + dz * dz <= 600.0f * 600.0f;
		};
		if (!inReach()) return false;
		UInt32 skillOnly = WorldDistribution::RepairRequirement(vehRefID);
		if (skillOnly) {
			if (!WorldDistributionPolicy::CanRepair(skillOnly, player->avOwner.GetActorValue(kAVCode_Repair))
				|| !VehicleAccess::SetFault(vehRefID, "")) return false;
			WorldDistribution::Claim(vehRefID);
			CornerMessage("The vehicle's engine is repaired.");
			return true;
		}
		if (!part || part->typeID != kFormType_TESObjectMISC || !count
			|| !(player->avOwner.GetActorValue(kAVCode_Repair) >= repair)) return false;
		int before = RefItemCount(player, part);
		if (before < (int)count) return false;
		const char* currentFault = VehicleAccess::Fault(vehRefID);
		if (!currentFault) return false;
		char fault[128] = {};
		strncpy_s(fault, currentFault, _TRUNCATE);
		if (!WorldDistribution::RecoverRestored(vehRefID, false)) {
			CornerMessage("Recovery area blocked or vehicle not ready. Repair items not used.");
			return false;
		}
		UInt32 world = SpawnedActorWorld(), playerFormID = player->refID;
		auto query = VehicleServiceQuery::Capture(vehicle);
		auto recipientCurrent = [&]() {
			return world == SpawnedActorWorld() && PlayerCharacter::GetSingleton() == player
				&& LookupForm(playerFormID) == player && LookupForm(partID) == part;
		};
		RefRemoveItem(player, part, (int)count);
		//removeitem may run scripts, replace the world or delete any participant
		if (!recipientCurrent()) return false;
		int removed = before - RefItemCount(player, part);
		UInt32 currentRepair = 0;
		bool sameRecipe = VehicleAccess::RestorationPart(vehRefID, currentRepair) == partID
			&& currentRepair == repair && WorldDistribution::RestorationCount(vehRefID, partID) == count;
		currentFault = VehicleAccess::Fault(vehRefID);
		sameRecipe = sameRecipe && currentFault && !strcmp(currentFault, fault)
			&& VehicleServiceQuery::Current(query) && vehicle->GetRefNiNode()
			&& !VehicleBusy(vehRefID) && !IsVehicleLocked(vehRefID) && inReach()
			&& player->avOwner.GetActorValue(kAVCode_Repair) >= repair;
		bool restored = removed == (int)count && sameRecipe && VehicleAccess::SetFault(vehRefID, "");
		bool recoveryFailed = restored && !WorldDistribution::RecoverRestored(vehRefID, true);
		if (!recipientCurrent()) return false;
		if (recoveryFailed) {
			if (VehicleServiceQuery::Current(query)) VehicleAccess::SetFault(vehRefID, fault);
			restored = false;
		}
		if (!restored && removed > 0 && removed <= (int)count)
			player->AddItem(part, nullptr, removed);
		//additem and recovery notifications can also dispatch; never finish in a replacement world
		if (world != SpawnedActorWorld()) return false;
		if (restored) {
			WorldDistribution::Claim(vehRefID);
			CornerMessage("The vehicle is restored. Repair items consumed.");
		}
		else if (recoveryFailed) CornerMessage("Vehicle recovery failed. Repair items returned.");
		Log("restoration: %08X component %08X count %u installed %u", vehRefID, partID, count, restored ? 1 : 0);
		return restored;
	}

	bool RefuelVehicle(UInt32 vehRefID)
	{
		if (Racing::ServiceBlocked(vehRefID)) {
			Log("api: vehicle %08X refuel refused: entrant still racing", vehRefID);
			return false;
		}
		TESForm* form = LookupForm(vehRefID);
		TESObjectREFR* veh = form && (form->IsActor()
			|| form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
		if (!veh) { Log("api: vehicle %08X refuel refused: invalid reference", vehRefID); return false; }
		Config* profile = ProfileForVehicle(veh);
		if (!profile) { Log("api: vehicle %08X refuel refused: no vehicle profile", vehRefID); return false; }
		VehPersist& vp = Persist(vehRefID, *profile);
		vp.fuel = profile->fuelCap;
		WorldDistribution::Claim(vehRefID);
		Log("api: vehicle %08X refuelled to %.1f", vehRefID, vp.fuel);
		return true;
	}
}
