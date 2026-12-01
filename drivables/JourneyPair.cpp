#include "nvse/GameAPI.h"
#include "RiderOutfit.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "JourneyPair.h"
#include "SceneApi.h"
#include "ReferenceMoveApi.h"
#include "SpawnRetirement.h"
#include "TrafficLeftovers.h"
#include "VehicleAccess.h"
#include "RiderBrain.h"
#include "Log.h"

namespace Drivables::JourneyPair
{
	Identity Capture(unsigned id, unsigned base)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return {};
		auto ref = static_cast<TESObjectREFR*>(form);
		if (!ref->baseForm || ref->baseForm->refID != base || ref->IsDeleted()) return {};
		return {id, base, SpawnedActorWorld(), ref};
	}
	Identity Rider(unsigned id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return {};
		auto ref = static_cast<TESObjectREFR*>(form);
		return ref->IsCharacter() && ref->baseForm ? Capture(id, ref->baseForm->refID) : Identity{};
	}
	TESObjectREFR* Resolve(const Identity& identity)
	{
		if (!identity.id || identity.world != SpawnedActorWorld()) return nullptr;
		Identity current = Capture(identity.id, identity.base);
		return current.pointer == identity.pointer ? current.pointer : nullptr;
	}
	bool Move(const Identity& identity, unsigned anchor, const NiVector3& at)
	{
		TESObjectREFR* ref = Resolve(identity);
		TESForm* form = anchor ? LookupForm(anchor) : nullptr;
		if (!ref || !form || !form->GetIsReference()) return false;
		auto target = static_cast<TESObjectREFR*>(form);
		if (target->IsDeleted() || target->GetDisabled() || !target->GetParentWorld()) return false;
		MoveToRef(ref, target, at.x-target->position.x, at.y-target->position.y, at.z-target->position.z);
		return Resolve(identity) != nullptr;
	}
	static Identity Spawn(unsigned base, unsigned anchor, const NiVector3& at, bool ride)
	{
		TESForm* form = LookupForm(base);
		TESForm* target = LookupForm(anchor);
		if (!form || !target || !target->GetIsReference()) return {};
		unsigned world = SpawnedActorWorld();
		auto origin = static_cast<TESObjectREFR*>(target);
		TESWorldSpace* space = origin->IsDeleted() || origin->GetDisabled() ? nullptr : origin->GetParentWorld();
		UInt8 type = form->typeID;
		//placeatme resolves a levelled base and wakes an actor, a plain ride is created where it stands
		bool moved = !space || type == kFormType_TESNPC || type == kFormType_TESCreature || type == kFormType_TESLevCreature
			|| type == kFormType_TESLevCharacter;
		NiVector3 pos(at.x, at.y, at.z), rot(0, 0, 0);
		//native placeatme is cdecl with six stack arguments, a move re-files the model load it queued. 0x4698A0 assigns the cell before 3d loads
		auto ref = moved ? CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, origin, form, 1u, 0u, 0u, 1.0f)
						 : ThisCall<TESObjectREFR*>(0x4698A0, DataHandler::GetSingleton(), form, &pos, &rot, (TESObjectCELL*)nullptr, space,
							   (TESObjectREFR*)nullptr, 0, (ExtraDataList*)nullptr);
		if (world != SpawnedActorWorld() || !ref) return {};
		RiderOutfit::Dress(ref);
		//placeatme resolves lvln through the engine; retain the resulting npc base, not the list
		Identity result = Capture(ref->refID, ref->baseForm ? ref->baseForm->refID : 0);
		if (!result.id) return {};
		Log("journey: spawned %08X from %08X with base %08X", result.id, base, result.base);
		VehicleAccess::Forget(result.id);
		RiderBrain::ForgetParked(result.id);
		TrafficLeftovers::Forget(result.id);
		TrafficLeftovers::Add(result.id, TrafficLeftovers::kRetiree, ride);
		//setrefpersists updates cell membership and save flags, not just the form bit; thiscall, ret 4
		ThisCall(0x565480, ref, true);
		if (moved && !Move(result, anchor, at)) return {};
		return Resolve(result) ? result : Identity{};
	}
	bool Create(JourneyLedger::Entry& entry, unsigned anchor, const NiVector3& at, const NiVector3& beside)
	{
		Identity bike = Spawn(entry.vehicleBase, anchor, at, true);
		if (!bike.id || bike.base != entry.vehicleBase) {
			Log("journey: bicycle creation or placement failed for %08X", entry.vehicleBase);
			return false;
		}
		Identity rider = Spawn(entry.riderBase, anchor, beside, false);
		if (!rider.id || !Resolve(bike)) {
			Log("journey: rider creation or placement failed for %08X", entry.riderBase);
			return false;
		}
		TESObjectREFR* actor = Resolve(rider);
		if (!actor || !actor->IsCharacter() || !Resolve(bike)) {
			Log("journey: rider is not a live character reference or bicycle disappeared");
			return false;
		}
		entry.vehicle = bike.id; entry.rider = rider.id; entry.riderBase = rider.base;
		return true;
	}
}
