#include <vector>
#include "BucketLoader.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "ParkedDiscovery.h"
#include "ParkedDiscoveryAccess.h"
#include "ParkedVehicleApi.h"
#include "VehicleRootPose.h"
#include "VehicleProfiles.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "VehicleDamageVisuals.h"
#include "VehicleFlames.h"
#include "GlassDamageRuntime.h"
#include "HeadlightRuntime.h"
#include "HoodDamageRuntime.h"
#include "DoorDamageRuntime.h"
#include "Bumpers.h"
#include "Boots.h"
#include "RearLights.h"
#include "Tyres.h"

namespace Drivables::ParkedDiscovery
{
	struct SeenVehicle
	{
		UInt32 refID = 0;
		UInt8 applied = 0xFF;
	};
	constexpr int kSeenSlots = 32;
	static SeenVehicle s_seenVehicles[kSeenSlots];
	static UInt32 s_seenScanIdx = 0;
	static float s_parkedClaimWindow = 0;
	static float s_parkedClaimTimer = 0;

	static void Note(UInt32 refID)
	{
		if (!refID) return;
		int freeSlot = -1;
		for (int i = 0; i < kSeenSlots; i++) {
			if (s_seenVehicles[i].refID == refID) return;
			if (!s_seenVehicles[i].refID && freeSlot < 0) freeSlot = i;
		}
		if (freeSlot < 0) freeSlot = (int)(s_seenScanIdx % kSeenSlots);
		s_seenVehicles[freeSlot] = SeenVehicle();
		s_seenVehicles[freeSlot].refID = refID;
	}

	//0xfe forces one restore pass; the scan re-applies the map's current mask
	void MarkFlatsDirty(UInt32 refID)
	{
		NoteSeenVehicle(refID);
		for (auto& v : s_seenVehicles)
			if (v.refID == refID) v.applied = 0xFE;
	}

	void Forget(UInt32 refID)
	{
		for (int i = 0; i < kSeenSlots; i++)
			if (s_seenVehicles[i].refID == refID) s_seenVehicles[i] = SeenVehicle();
	}

	void ResetApplied()
	{
		for (int i = 0; i < kSeenSlots; i++) {
			UInt32 kept = s_seenVehicles[i].refID;
			s_seenVehicles[i] = SeenVehicle();
			s_seenVehicles[i].refID = kept;
		}
	}

	void Visit(void (*visit)(UInt32, void*), void* context)
	{
		for (int i = 0; i < kSeenSlots; i++) visit(s_seenVehicles[i].refID, context);
	}

	static void ClaimLoadedCells()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectCELL* base = pc ? pc->parentCell : nullptr;
		if (!base) return;
		TESObjectCELL* cells[26] = { base };
		UInt32 cellCount = 1;
		TES* tes = TES::GetSingleton();
		GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
		if (!base->IsInterior() && grid && grid->gridCells) {
			UInt32 n = grid->gridSize * grid->gridSize;
			for (UInt32 g = 0; g < n && cellCount < 26; g++)
				if (grid->gridCells[g] && grid->gridCells[g] != base)
					cells[cellCount++] = grid->gridCells[g];
		}
		//the lists are read under their lock, hulls and parking change cell contents so they run after
		std::vector<UInt32> found;
		for (UInt32 ci = 0; ci < cellCount; ci++) {
			cells[ci]->RefLockEnter();
			for (auto it = cells[ci]->objectList.Begin(); (bool)it; ++it) {
				TESObjectREFR* r = it.Get();
				if (!r || !r->baseForm || (r->flags & 0x20)) continue;
				if (r->baseForm->typeID == kFormType_TESObjectCONT || IsRegisteredVehicleActor(r)) found.push_back(r->refID);
			}
			cells[ci]->RefLockLeave();
		}
		for (UInt32 id : found) {
			TESForm* form = LookupForm(id);
			TESObjectREFR* r = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			if (!r || !r->baseForm || (r->flags & 0x20)) continue;
			if (r->baseForm->typeID == kFormType_TESObjectCONT) {
				OneBody::EnsureHull(r);
				continue;
			}
			if (!IsRegisteredVehicleActor(r)) continue;
			Actor* veh = (Actor*)r;
			if (veh->GetDead() || ParkedDiscoveryAccess::Occupied(veh->refID)) continue;
			NoteSeenVehicle(veh->refID);
			UInt8* root = GetVehicleNode(veh);
			if (root) ParkVehicle(veh); //no root yet, the sweep returns for it
		}
	}

	static void ClaimTick(float dt)
	{
		if (s_parkedClaimWindow > 0) {
			s_parkedClaimWindow -= dt;
			ClaimLoadedCells();
			return;
		}
		s_parkedClaimTimer -= dt;
		if (s_parkedClaimTimer > 0) return;
		s_parkedClaimTimer = 0.5f;
		ClaimLoadedCells();
	}

	static void HoldAll()
	{
		for (int i = 0; i < kSeenSlots; i++) {
			UInt32 id = s_seenVehicles[i].refID;
			TESForm* f = id && !ParkedDiscoveryAccess::Occupied(id) ? LookupForm(id) : nullptr;
			Actor* veh = f && f->IsActor() ? (Actor*)f : nullptr;
			if (!veh || !veh->parentCell || veh->GetDead()) continue;
			if (Config* p = ProfileForForm(veh->baseForm->refID))
				if (p->oneBody) continue;	//the anchor is glued to the hull instead
			ParkedHold(veh);
		}
	}

	static void ScanOne()
	{
		s_seenScanIdx++;
		SeenVehicle& sv = s_seenVehicles[s_seenScanIdx % kSeenSlots];
		if (!sv.refID) return;
		if (ParkedDiscoveryAccess::Occupied(sv.refID)) {
			sv.applied = 0xFF;
			return;
		}
		TESForm* form = LookupForm(sv.refID);
		TESObjectREFR* veh = form && form->GetIsReference()
			? (TESObjectREFR*)form : nullptr;
		Actor* actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
		bool hull = veh && OneBody::IsHull(veh->refID);
		if (!veh || !veh->parentCell
			|| (actor && (actor->GetDead() || !IsRegisteredVehicleActor(veh)))
			|| (!actor && !hull)) {
			if (veh) DamageVisuals::StopSmoke(veh);
			else DamageVisuals::ForgetSmoke(sv.refID);
			VehicleFlames::Forget(sv.refID);
			sv = SeenVehicle();
			return;
		}
		if (actor) if (Config* obp = ProfileForForm(veh->baseForm->refID))
			if (obp->oneBody) {
				//the creature is only a placement seed, the hull replaces it once
				ParkedDiscoveryAccess::ConvertSeed(actor);
				return;
			}
		BucketLoader::Track(veh);
		ParkedDiscoveryAccess::UpdateSmoke(veh);
		UInt8 mask = ParkedDiscoveryAccess::FlatMask(sv.refID);
		if (ParkedDiscoveryAccess::GlassEnabled()) {
			ApplyGlassState(veh, VehicleGlassState(sv.refID));
			ApplyLampState(veh, LampMaskFor(sv.refID));
		}
		if (HoodDamageEnabled(veh)) {
			ApplyHoodPose(veh, VehicleHoodState(sv.refID), 0.15f);
		}
		if (ParkedDiscoveryAccess::DoorsEnabled()) ApplyDoorDamageState(veh);
		Bumpers::Apply(veh);
		Boots::Apply(veh);
		RearLights::Apply(veh);
		if (actor) ParkVehicle(actor);
		//re-assert each visit, a frozen sequence may stomp the wheel bones between scans
		if ((mask || sv.applied != mask) && !DeflateJobActive(sv.refID)) {
			if (!(sv.applied == 0xFF && mask == 0)) {
				bool changed = sv.applied != mask;
				UInt8 prev = (sv.applied == 0xFF || sv.applied == 0xFE) ? 0x3F : sv.applied;
				ApplyParkedFlats(veh, mask, prev);
				if (changed && actor) ParkedConform(actor);
			}
			sv.applied = mask;
		}
	}

	void StageRoots()
	{
		for (int i = 0; i < kSeenSlots; i++) {
			UInt32 id = s_seenVehicles[i].refID;
			if (!id || ParkedDiscoveryAccess::Occupied(id) || !ParkedFrozenContains(id)) continue;
			TESForm* form = LookupForm(id);
			Actor* veh = form && form->IsActor() ? (Actor*)form : nullptr;
			Config* profile = veh && veh->baseForm
				? ProfileForForm(veh->baseForm->refID) : nullptr;
			if (!veh || !veh->parentCell || veh->GetDead() || !profile
				|| profile->creatureAnims) continue;
			VehicleRootPose::Stage(veh, veh->rotation.z);
		}
	}

	void Update(float dt)
	{
		HoldAll();
		ClaimTick(dt);
		ScanOne();
	}

	void ClaimAfterLoad()
	{
		s_parkedClaimWindow = 5.0f;
		ClaimLoadedCells();
	}
}

namespace Drivables
{
	void NoteSeenVehicle(UInt32 refID)
	{
		ParkedDiscovery::Note(refID);
	}
}
