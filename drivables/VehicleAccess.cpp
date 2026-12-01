#ifndef VEHICLE_ACCESS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "VehicleAccess.h"
#include "NativeOwnership.h"
#include "HorseOwnership.h"
#include "OneBody.h"
#include "SceneApi.h"
#include "RideApi.h"
#include "RideClaims.h"
#include "VehicleGarage.h"
#include "VehicleAwards.h"
#include "Racing.h"
#include "Log.h"
#endif
#include "VehicleAccessSavePolicy.h"
#include "HorseOwnershipPolicy.h"
#include "ArenaVehicleAccess.h"

#include <cstring>
#include <map>

namespace Drivables
{
	bool IsRegisteredVehicleActor(TESObjectREFR* ref);
	bool IsLivingMountActor(TESObjectREFR* ref);
}

namespace Drivables::VehicleAccess
{
	using namespace VehicleAccessSavePolicy;
	constexpr int kVehicleTheftValue = 500;
	struct Entry
	{
		UInt32 stolenOwner = 0;
		UInt32 part = 0, repair = 0;
		bool retained = false, pendingTheft = false;
		char fault[kFaultSize] = {};
	};
	static std::map<UInt32, Entry> s_entries, s_beforeLoad;
	static HorseOwnershipPolicy::LoadState s_load;
	static UInt32 s_epoch = 0, s_scanAfter = 0;
	static bool s_busy = false, s_loading = false, s_scan = false;

	static TESObjectREFR* Resolve(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		TESObjectREFR* ref = (TESObjectREFR*)form;
		if (ref->IsDeleted() || !ref->baseForm || IsLivingMountActor(ref)) return nullptr;
		return OneBody::ProfileFormForRef(ref) || IsRegisteredVehicleActor(ref) ? ref : nullptr;
	}

	const char* MountRefusal(UInt32 refID)
	{
		if (const char* fault = Fault(refID)) return fault;
		return !s_entries.count(refID) && s_entries.size() >= kMaxRecords
			? "Too many vehicles are being tracked." : nullptr;
	}

	bool SetFault(UInt32 refID, const char* text)
	{
		if (!Resolve(refID) || !text || std::strlen(text) >= kFaultSize) return false;
		if (text[0] && VehicleBusy(refID))
			return false;
		if (!s_entries.count(refID) && s_entries.size() >= kMaxRecords) return false;
		strcpy_s(s_entries[refID].fault, text);
		Log("access: %08X fault %s", refID, text[0] ? text : "cleared");
		return true;
	}

	bool SetRestoration(UInt32 refID, TESForm* part, UInt32 repair)
	{
		//restoration components are authored misc items, never inventories or leveled lists
		if (!Resolve(refID) || !part || part->typeID != kFormType_TESObjectMISC || repair > 100)
			return false;
		if (!s_entries.count(refID) && s_entries.size() >= kMaxRecords) return false;
		s_entries[refID].part = part->refID;
		s_entries[refID].repair = repair;
		Log("access: %08X restoration part %08X repair %u", refID, part->refID, repair);
		return true;
	}

	UInt32 RestorationPart(UInt32 refID, UInt32& repair)
	{
		auto found = s_entries.find(refID);
		repair = found == s_entries.end() ? 0 : found->second.repair;
		return found != s_entries.end() && found->second.fault[0] ? found->second.part : 0;
	}

	const char* Fault(UInt32 refID)
	{
		auto found = s_entries.find(refID);
		return found != s_entries.end() && found->second.fault[0]
			? found->second.fault : nullptr;
	}

	bool IsRetained(UInt32 refID)
	{
		if (ArenaVehicleAccess::IsLoan(refID)) return false;
		auto found = s_entries.find(refID);
		//living mounts never enter these entries, the horse ledger holds them
		return (found != s_entries.end() && found->second.retained) || HorseOwnership::IsKnown(refID);
	}

	const char* Prompt(TESObjectREFR* vehicle, const char* normal)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!vehicle || !pc) return normal;
		if (Fault(vehicle->refID)) return "Inspect";
		TESForm* owner = vehicle->GetOwner();
		if (!owner || vehicle->IsOwnedByActor(pc, true)) return normal;
		auto found = s_entries.find(vehicle->refID);
		if (found != s_entries.end() && found->second.stolenOwner == owner->refID) return normal;
		return "Steal";
	}

	UInt32 StolenFrom(UInt32 refID)
	{
		auto found = s_entries.find(refID);
		return found != s_entries.end() ? found->second.stolenOwner : HorseOwnership::StolenFrom(refID);
	}

	bool NpcMayUse(TESObjectREFR* vehicle, Actor* driver)
	{
		if (!vehicle || Fault(vehicle->refID) || RideClaims::PlayerClaims(vehicle->refID)) return false;
		if (!driver) return !IsRetained(vehicle->refID);
		TESForm* owner = vehicle->GetOwner();
		UInt32 stolenFrom = StolenFrom(vehicle->refID);
		if (owner && stolenFrom && stolenFrom == owner->refID)
			return false;
		return !owner || vehicle->IsOwnedByActor(driver, true);
	}

	bool LentToCompanion(TESObjectREFR* vehicle, Actor* driver)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		return vehicle && driver && pc && driver->isTeammate && !Fault(vehicle->refID)
			&& !RideClaims::PlayerClaims(vehicle->refID) && vehicle->GetOwner() == pc->baseForm;
	}

	static bool Acquire(UInt32 refID, bool gift)
	{
		if (s_busy || s_loading || Racing::IsLoanVehicle(refID) || ArenaVehicleAccess::IsLoan(refID)) return false;
		TESObjectREFR* vehicle = Resolve(refID);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!vehicle || !pc || Fault(refID)) return false;
		if (!s_entries.count(refID) && s_entries.size() >= kMaxRecords) {
			Log("access: record capacity reached for %08X", refID);
			return false;
		}
		UInt32 epoch = s_epoch, baseID = vehicle->baseForm->refID;
		TESForm* owner = vehicle->GetOwner();
		UInt32 ownerID = owner ? owner->refID : 0;
		bool theft = !gift && owner && !vehicle->IsOwnedByActor(pc, true);
		bool fresh = !s_entries[refID].retained;
		s_entries[refID].retained = true;
		if (theft && fresh) {
			s_entries[refID].stolenOwner = ownerID;
			s_entries[refID].pendingTheft = true;
		}
		if (gift) {
			s_entries[refID].stolenOwner = 0;
			s_entries[refID].pendingTheft = false;
		}
		s_busy = true;
		//native setrefpersists maintains the persistent-cell extra and save change
		if (!vehicle->IsPersistent()) ThisCall<void>(0x565480, vehicle, true);
		vehicle = epoch == s_epoch ? Resolve(refID) : nullptr;
		pc = PlayerCharacter::GetSingleton();
		if (vehicle && pc && vehicle->baseForm->refID == baseID && !theft) NativeOwnership::Set(vehicle, pc->baseForm);
		s_busy = false;
		if (epoch != s_epoch) return false;
		vehicle = Resolve(refID);
		if (!vehicle || vehicle->baseForm->refID != baseID) {
			if (fresh) s_entries[refID].retained = false;
			return false;
		}
		s_scan = true;
		s_scanAfter = 0;
		if (s_entries[refID].pendingTheft) return true;
		pc = PlayerCharacter::GetSingleton();
		bool acquired = pc && vehicle->GetOwner() == pc->baseForm && VehicleGarage::Track(refID);
		if (!acquired && fresh) s_entries[refID].retained = false;
		return acquired;
	}

	void Mounted(UInt32 refID)
	{
		Acquire(refID, false);
	}

	bool GiveToPlayer(UInt32 refID)
	{
		bool fresh = !IsRetained(refID);
		bool given = Acquire(refID, true);
		if (given && fresh) VehicleAwards::NotifyGift(refID);
		return given;
	}

	void Update()
	{
		if (s_busy || s_loading || !s_scan) return;
		for (unsigned n = 0; n < 16 && s_scan; ++n) {
			auto found = s_entries.upper_bound(s_scanAfter);
			if (found == s_entries.end()) {
				s_scan = false;
				break;
			}
			UInt32 id = found->first, epoch = s_epoch;
			Entry entry = found->second;
			s_scanAfter = id;
			if (!entry.retained || Racing::IsLoanVehicle(id) || ArenaVehicleAccess::IsLoan(id)) continue;
			TESObjectREFR* vehicle = Resolve(id);
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!vehicle || !pc) continue;
			UInt32 baseID = vehicle->baseForm->refID;
			TESForm* owner = vehicle->GetOwner();
			//consume before dispatch and keep the guard through ownership callbacks
			s_entries[id].pendingTheft = false;
			s_busy = true;
			if (entry.pendingTheft && owner && owner->refID == entry.stolenOwner && !vehicle->IsOwnedByActor(pc, true))
				NativeOwnership::ReportTheft(pc, vehicle, owner, kVehicleTheftValue);
			vehicle = epoch == s_epoch ? Resolve(id) : nullptr;
			if (vehicle && vehicle->baseForm->refID == baseID && !vehicle->IsPersistent())
				ThisCall<void>(0x565480, vehicle, true);
			vehicle = epoch == s_epoch ? Resolve(id) : nullptr;
			pc = PlayerCharacter::GetSingleton();
			if (vehicle && pc && vehicle->baseForm->refID == baseID && vehicle->GetOwner() != pc->baseForm)
				NativeOwnership::Set(vehicle, pc->baseForm);
			s_busy = false;
			if (epoch != s_epoch) return;
			vehicle = Resolve(id);
			if (vehicle && vehicle->baseForm->refID == baseID) VehicleGarage::Track(id);
		}
	}

	UInt32 CopyRetainedAfter(UInt32 after, UInt32* ids, UInt32 capacity)
	{
		if (!ids || s_loading) return 0;
		UInt32 count = 0;
		for (auto it = s_entries.upper_bound(after); it != s_entries.end() && count < capacity; ++it)
			if (it->second.retained) ids[count++] = it->first;
		return count;
	}

	void Forget(UInt32 refID)
	{
		s_entries.erase(refID);
		++s_epoch;
		VehicleGarage::Forget(refID);
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord(kRecordType, 2)) return;
		ser->WriteRecord32((UInt32)s_entries.size());
		for (const auto& [id, entry] : s_entries) {
			ser->WriteRecord32(id);
			ser->WriteRecord32(entry.stolenOwner);
			ser->WriteRecord32(entry.part);
			ser->WriteRecord32(entry.repair);
			ser->WriteRecord8(entry.retained ? 1 : 0);
			ser->WriteRecordData(entry.fault, kFaultSize);
		}
	}

	bool IsLegacyRecord(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		//drva was already parked poses; peek so those records keep their original reader
		UInt32 count = 0;
		return length >= sizeof(count) && ser->PeekRecordData(&count, sizeof(count)) == sizeof(count)
			&& count && Matches(version, length, count);
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if ((version != 1 && version != 2) || length < 4) return;
		UInt32 count = ser->ReadRecord32();
		if (!Matches(version, length, count)) {
			Log("access: malformed save count %u length %u", count, length);
			return;
		}
		if (!s_load.ClaimRecord()) return;
		std::map<UInt32, Entry> restored;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 savedID = ser->ReadRecord32(), savedOwner = ser->ReadRecord32();
			UInt32 savedPart = version >= 2 ? ser->ReadRecord32() : 0;
			UInt32 repair = version >= 2 ? ser->ReadRecord32() : 0;
			UInt8 retained = ser->ReadRecord8();
			Entry entry;
			if (ser->ReadRecordData(entry.fault, kFaultSize) != kFaultSize) return;
			UInt32 id = 0;
			if (retained > 1 || !memchr(entry.fault, 0, kFaultSize)
				|| !ser->ResolveRefID(savedID, &id) || !id) continue;
			if (savedOwner) ser->ResolveRefID(savedOwner, &entry.stolenOwner);
			if (savedPart) ser->ResolveRefID(savedPart, &entry.part);
			entry.repair = repair <= 100 ? repair : 100;
			entry.retained = retained != 0;
			if (!restored.emplace(id, entry).second) return;
		}
		s_entries.swap(restored);
		Log("access: loaded %u vehicles", (UInt32)s_entries.size());
	}

	void PrepareLoad()
	{
		s_loading = true;
		s_load.CallbackStarted();
		s_entries.clear();
		++s_epoch;
		s_scanAfter = 0;
	}

	void OnWorldReset(bool loadingSave)
	{
		s_loading = loadingSave;
		s_scan = false;
		if (loadingSave) {
			s_beforeLoad = s_entries;
			s_load.BeginAttempt();
		}
		else { s_entries.clear(); s_beforeLoad.clear(); s_load.Reset(); }
		++s_epoch;
		s_scanAfter = 0;
	}

	void OnPostLoad(bool succeeded)
	{
		++s_epoch;
		s_loading = false;
		s_scan = true;
		s_scanAfter = 0;
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) s_entries = s_beforeLoad;
		else if (action == HorseOwnershipPolicy::kLoadFinishClear) s_entries.clear();
		if (action != HorseOwnershipPolicy::kLoadFinishNone) s_beforeLoad.clear();
	}

	void ClearPersistent(bool loadingSave)
	{
		s_entries.clear();
		++s_epoch;
		s_scanAfter = 0;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_loading = false;
		s_scan = false;
		s_beforeLoad.clear();
		s_load.Reset();
	}
}
