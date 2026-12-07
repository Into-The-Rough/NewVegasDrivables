#ifndef VEHICLE_GARAGE_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "VehicleAccess.h"
#include "CarriedBoard.h"
#include "VehicleDelivery.h"
#include "SceneApi.h"
#include "RideApi.h"
#include "OneBody.h"
#include "SeatOccupancy.h"
#include "VehicleInteractionAccess.h"
#include "Trailer.h"
#include "Racing.h"
#include "Log.h"
#endif
#include "VehicleGarage.h"
#include "ArenaVehicleAccess.h"
#include "HorseOwnershipPolicy.h"
#include <cmath>
#include <algorithm>

namespace Drivables {
	bool VehicleBurning(UInt32 refID);
	bool IsLivingMountActor(TESObjectREFR* ref);
}

namespace Drivables::VehicleGarage {
	struct Entry {
		Row row;
		uint32_t cell = 0;
		bool seen = false, detached = false;
	};

	static Entry s_entries[kCapacity], s_beforeLoad[kCapacity];
	static uint32_t s_count = 0, s_beforeCount = 0, s_cursor = 0, s_epoch = 0, s_revision = 0;
	static bool s_busy = false, s_loading = false;
	static float s_poll = 0;
	static HorseOwnershipPolicy::LoadState s_load;

	static uint32_t Find(uint32_t id)
	{
		auto* entry = std::lower_bound(s_entries, s_entries + s_count, id,
			[](const Entry& item, uint32_t key) { return item.row.id < key; });
		return entry != s_entries + s_count && entry->row.id == id ? static_cast<uint32_t>(entry - s_entries) : kCapacity;
	}

	static void Insert(Entry entry)
	{
		uint32_t slot = s_count++;
		while (slot && s_entries[slot - 1].row.id > entry.row.id) {
			s_entries[slot] = s_entries[slot - 1];
			--slot;
		}
		s_entries[slot] = entry;
	}

	static TESObjectREFR* Resolve(Row row)
	{
		TESForm* form = row.id ? LookupForm(row.id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto* ref = static_cast<TESObjectREFR*>(form);
		if (ref->IsDeleted() || !ref->baseForm || IsLivingMountActor(ref)
			|| (row.base && ref->baseForm->refID != row.base)) return nullptr;
		return ref;
	}

	static bool Occupied(uint32_t id)
	{
		return VehicleBusy(id) || RideVehicleRidden(id) || SeatOccupancy::Count(id)
			|| IsUnoccupiedCoasting(id) || OneBody::IsBumped(id) || Trailer::IsHitched(id)
			|| VehicleBurning(id);
	}

	static bool Unloaded(TESObjectCELL* cell)
	{
		return cell->loadingStage == TESObjectCELL::kState_NotLoaded || cell->loadingStage == TESObjectCELL::kState_Loaded;
	}

	//drawn or in a cell still loading, so it is pointed at rather than collected
	static bool Nearby(TESObjectREFR* ref) { return ref->GetRefNiNode() || (ref->parentCell && !Unloaded(ref->parentCell)); }

	//parked discovery adopts every hull drawn nearby, so a seen hull disabled without a record was swapped for a hulk
	static bool Wrecked(const Entry& entry, TESObjectREFR* ref)
	{
		return VehicleWrecked(entry.row.id) || (entry.row.status == Status::World && entry.seen && ref->GetDisabled() && OneBody::ProfileFormForRef(ref) && !OneBody::IsHull(entry.row.id));
	}

	bool Track(uint32_t refID)
	{
		if (!refID || s_loading || s_busy || Racing::IsLoanVehicle(refID) || ArenaVehicleAccess::IsLoan(refID)) return false;
		if (Find(refID) != kCapacity) return true;
		TESObjectREFR* ref = Resolve({refID});
		if (!ref || !ref->IsPersistent() || !VehicleAccess::IsRetained(refID) || s_count == kCapacity) return false;
		Entry entry;
		entry.row = {refID, ref->baseForm->refID, Status::World};
		//parentCell is the physical cell, unlike GetParentCell's persistent-cell fallback
		if (ref->parentCell && ref->parentCell->IsAttached() && ref->GetRefNiNode()) {
			entry.cell = ref->parentCell->refID;
			entry.seen = true;
		}
		Insert(entry);
		++s_revision;
		Log("garage: %08X owned", refID);
		return true;
	}

	bool StoreAward(uint32_t refID)
	{
		if (!Track(refID)) return false;
		uint32_t slot = Find(refID);
		if (slot == kCapacity || s_entries[slot].row.status == Status::Unavailable) return false;
		TESObjectREFR* ref = Resolve(s_entries[slot].row);
		if (!ref || !ref->GetDisabled() || Occupied(refID) || Wrecked(s_entries[slot], ref)) return false;
		s_entries[slot].row.status = Status::Stored;
		s_entries[slot].detached = false;
		++s_revision;
		return true;
	}

	bool IsStored(uint32_t refID)
	{
		uint32_t slot = Find(refID);
		return slot != kCapacity && s_entries[slot].row.status == Status::Stored;
	}

	bool Parked(uint32_t refID)
	{
		uint32_t slot = Find(refID);
		if (s_loading || s_busy || slot == kCapacity || s_entries[slot].row.status != Status::World) return false;
		TESObjectREFR* ref = Resolve(s_entries[slot].row);
		return ref && !ref->GetDisabled() && Nearby(ref) && GetPlayerVehicle() != refID;
	}

	uint32_t GetOwnedRows(Row* rows, uint32_t capacity)
	{
		if (!rows) return s_count;
		uint32_t count = s_count < capacity ? s_count : capacity;
		for (uint32_t i = 0; i < count; ++i) rows[i] = s_entries[i].row;
		return count;
	}

	uint32_t Revision() { return s_revision; }

	static void Store(uint32_t slot, Entry entry, TESObjectREFR* ref)
	{
		uint32_t epoch = s_epoch;
		//reserve before native disable, which may dispatch callbacks through scene teardown
		s_entries[slot].row.status = Status::Stored;
		s_busy = true;
		ThisCall<void>(kAddr_RefrDisable, ref);
		s_busy = false;
		if (epoch != s_epoch) return;
		slot = Find(entry.row.id);
		if (slot == kCapacity) return;
		ref = Resolve(entry.row);
		s_entries[slot].row.status = !ref ? Status::Unavailable : ref->GetDisabled() ? Status::Stored
																					 : Status::World;
		s_entries[slot].detached = false;
		++s_revision;
		Log("garage: %08X %s", entry.row.id, s_entries[slot].row.status == Status::Stored ? "stored" : "store failed");
	}

	const char* Refusal(uint32_t refID)
	{
		if (s_loading || s_busy) return "The garage is busy.";
		if (CarriedBoard::IsPacked(refID)) return "This skateboard is packed.";
		uint32_t slot = Find(refID);
		if (slot == kCapacity) return "You do not own this vehicle.";
		Row row = s_entries[slot].row;
		TESObjectREFR* ref = Resolve(row);
		if (row.status == Status::Unavailable || !ref) return "This vehicle is unavailable.";
		if (GetPlayerVehicle() == refID) return "You are riding this vehicle.";
		if (GetPlayerVehicle()) return "Leave your vehicle before retrieving another.";
		if (Occupied(refID)) return "This vehicle is in use.";
		if (row.status == Status::World && !ref->GetDisabled() && Nearby(ref)) return "This vehicle is parked nearby.";
		if (Wrecked(s_entries[slot], ref)) return "This vehicle has been destroyed.";
		if (const char* fault = VehicleAccess::Fault(refID)) return fault;
		return VehicleDelivery::Refusal(row.base);
	}

	bool Retrieve(uint32_t refID, const char*& failure)
	{
		failure = Refusal(refID);
		if (failure) return false;
		uint32_t slot = Find(refID), epoch = s_epoch;
		Row row = s_entries[slot].row;
		if (row.status == Status::World) {
			Store(slot, s_entries[slot], Resolve(row));
			slot = Find(refID);
			if (epoch != s_epoch || slot == kCapacity || s_entries[slot].row.status != Status::Stored) {
				failure = "The vehicle could not be collected.";
				Log("garage: %08X could not be collected from the world", refID);
				return false;
			}
			epoch = s_epoch;
		}
		s_busy = true;
		bool delivered = VehicleDelivery::Retrieve(refID, failure);
		s_busy = false;
		if (epoch != s_epoch) {
			failure = "The world changed during retrieval.";
			return false;
		}
		slot = Find(refID);
		TESObjectREFR* ref = Resolve(row);
		if (slot == kCapacity || !ref || ref->GetDisabled() || !delivered) {
			if (!failure) failure = "The vehicle could not be retrieved.";
			Log("garage: %08X stays stored, %s", refID, failure);
			return false;
		}
		s_entries[slot].row.status = Status::World;
		s_entries[slot].seen = false;
		s_entries[slot].detached = false;
		s_entries[slot].cell = 0;
		++s_revision;
		Log("garage: %08X retrieved", refID);
		return true;
	}

	static void Poll(uint32_t slot)
	{
		Entry entry = s_entries[slot];
		if (entry.row.status == Status::Unavailable) return;
		TESObjectREFR* ref = Resolve(entry.row);
		if (!ref || Wrecked(entry, ref)) {
			s_entries[slot].row.status = Status::Unavailable;
			++s_revision;
			Log("garage: %08X unavailable", entry.row.id);
			return;
		}
		if (entry.row.status == Status::Stored) {
			if (!ref->GetDisabled() && !Occupied(entry.row.id)) Store(slot, entry, ref);
			return;
		}
		if (ref->GetDisabled() || Racing::IsLoanVehicle(entry.row.id)) {
			s_entries[slot].detached = false;
			return;
		}
		TESObjectCELL* cell = ref->parentCell;
		if (cell) {
			if (entry.cell != cell->refID) {
				s_entries[slot].seen = false;
				entry.detached = false;
			}
			s_entries[slot].cell = cell->refID;
			if (cell->IsAttached() && ref->GetRefNiNode()) s_entries[slot].seen = true;
		} else {
			TESForm* form = entry.cell ? LookupForm(entry.cell) : nullptr;
			cell = form && form->typeID == kFormType_TESObjectCELL ? static_cast<TESObjectCELL*>(form) : nullptr;
		}
		if (Occupied(entry.row.id)) {
			s_entries[slot].detached = false;
			return;
		}
		bool detached = s_entries[slot].seen && cell && !ref->GetRefNiNode() && Unloaded(cell);
		s_entries[slot].detached = detached;
		if (!detached || !entry.detached) return;
		Store(slot, entry, ref);
	}

	void Update(float dt)
	{
		if (s_loading || s_busy || !s_count || !std::isfinite(dt) || dt <= 0) return;
		s_poll += dt;
		if (s_poll < 0.25f) return;
		s_poll = 0;
		uint32_t epoch = s_epoch, count = s_count < 16 ? s_count : 16;
		for (uint32_t i = 0; i < count && epoch == s_epoch && s_count; ++i) {
			if (s_cursor >= s_count) s_cursor = 0;
			Poll(s_cursor++);
		}
	}

	//a hulk swap erases the hull record the wrecked test reads
	void MarkDestroyed(uint32_t refID)
	{
		uint32_t slot = Find(refID);
		//a theft still waiting on the access scan is filed now, or the scan files the disabled wreck as retrievable
		if (slot == kCapacity && Track(refID)) slot = Find(refID);
		if (slot == kCapacity || s_entries[slot].row.status == Status::Unavailable) return;
		s_entries[slot].row.status = Status::Unavailable;
		++s_revision;
		Log("garage: %08X unavailable", refID);
	}

	void Forget(uint32_t refID)
	{
		uint32_t slot = Find(refID);
		if (slot == kCapacity) return;
		--s_count;
		for (uint32_t i = slot; i < s_count; ++i) s_entries[i] = s_entries[i + 1];
		++s_epoch;
		++s_revision;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord(kRecordType, 1)) return;
		ser->WriteRecord32(s_count);
		for (uint32_t i = 0; i < s_count; ++i) {
			Entry entry = s_entries[i];
			ser->WriteRecord32(entry.row.id);
			ser->WriteRecord32(entry.row.base);
			ser->WriteRecord32(entry.cell);
			ser->WriteRecord8(static_cast<uint8_t>(entry.row.status));
			ser->WriteRecord8(entry.seen ? 1 : 0);
		}
	}

	void Load(NVSESerializationInterface* ser, uint32_t version, uint32_t length)
	{
		if (version != 1 || length < 4) return;
		UInt32 count = ser->ReadRecord32();
		if (count > kCapacity || length != 4 + count * 14 || !s_load.ClaimRecord()) return;
		s_count = 0;
		for (uint32_t i = 0; i < count; ++i) {
			UInt32 id = ser->ReadRecord32(), base = ser->ReadRecord32(), cell = ser->ReadRecord32();
			uint8_t status = ser->ReadRecord8(), seen = ser->ReadRecord8();
			if (!id || !base || status > static_cast<uint8_t>(Status::Unavailable) || seen > 1) {
				s_count = 0;
				return;
			}
			if (!ser->ResolveRefID(id, &id) || !id || ArenaVehicleAccess::IsLoan(id)) continue;
			if (Find(id) != kCapacity) {
				s_count = 0;
				return;
			}
			if (!ser->ResolveRefID(base, &base) || !base) status = static_cast<uint8_t>(Status::Unavailable);
			//a base record retired since the save is taken from the reference, which carries its successor
			else if (!LookupForm(base)) {
				TESForm* form = LookupForm(id);
				auto* ref = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
				if (ref && ref->baseForm) base = ref->baseForm->refID;
			}
			if (cell && !ser->ResolveRefID(cell, &cell)) cell = 0;
			Insert({{id, base, static_cast<Status>(status)}, cell, seen != 0, false});
		}
		++s_revision;
	}

	void PrepareLoad()
	{
		++s_epoch;
		s_loading = true;
		s_load.CallbackStarted();
		s_count = s_cursor = 0;
		++s_revision;
	}

	void OnWorldReset(bool loadingSave)
	{
		++s_epoch;
		s_loading = loadingSave;
		s_poll = 0;
		if (loadingSave) {
			s_beforeCount = s_count;
			for (uint32_t i = 0; i < s_count; ++i) s_beforeLoad[i] = s_entries[i];
			s_load.BeginAttempt();
		} else {
			s_count = s_beforeCount = 0;
			s_load.Reset();
		}
		s_cursor = 0;
		++s_revision;
	}

	void OnPostLoad(bool succeeded)
	{
		++s_epoch;
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) {
			s_count = s_beforeCount;
			for (uint32_t i = 0; i < s_count; ++i) s_entries[i] = s_beforeLoad[i];
		} else if (action == HorseOwnershipPolicy::kLoadFinishClear) s_count = 0;
		s_beforeCount = 0;
		s_loading = false;
		s_cursor = 0;
		for (uint32_t i = 0; i < s_count; ++i) s_entries[i].detached = false;
		++s_revision;
	}

	void ClearPersistent(bool loadingSave)
	{
		++s_epoch;
		s_count = s_cursor = 0;
		++s_revision;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_beforeCount = 0;
		s_loading = false;
		s_load.Reset();
	}
}
