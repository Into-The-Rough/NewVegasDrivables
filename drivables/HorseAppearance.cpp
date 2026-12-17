#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/PluginAPI.h"
#include "HorseAppearance.h"
#include "HorseCoat.h"
#include "HorseMount.h"
#include "HorseTackPolicy.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "MountAbility.h"
#include "Log.h"

#include <set>

namespace Drivables::HorseAppearance
{
	constexpr UInt32 kMaxBases = 32;
	constexpr UInt32 kLoadSlots = 64;
	constexpr UInt32 kReconcileBatch = 8;
	constexpr UInt32 kPublishRetryCount = 60;
	constexpr UInt32 kOverflowReconcilePasses = 8;
	constexpr UInt32 kRecordVersion = 2;
	constexpr UInt32 kMaxSavedRefs = 4096;
	constexpr LONG kLoadSlotClaimed = -1;

	struct PendingApply
	{
		UInt32 refID = 0;
		UInt32 rootID = 0;
		UInt32 retries = 0;
	};

	struct RecordWriter
	{
		NVSESerializationInterface* ser;
		void Write32(UInt32 value) { ser->WriteRecord32(value); }
		void Write8(UInt8 value) { ser->WriteRecord8(value); }
	};

	struct RecordReader
	{
		NVSESerializationInterface* ser;
		UInt32 Read32() { return ser->ReadRecord32(); }
		UInt8 Read8() { return ser->ReadRecord8(); }
		bool ResolveRefID(std::uint32_t refID, std::uint32_t& resolved)
		{
			UInt32 out = 0;
			bool valid = ser->ResolveRefID((UInt32)refID, &out);
			resolved = (std::uint32_t)out;
			return valid;
		}
	};

	static volatile LONG s_baseIDs[kMaxBases] = {};
	static volatile LONG s_baseTackVisible[kMaxBases] = {};
	static volatile LONG s_baseCount = 0;
	static volatile LONG s_loadRefs[kLoadSlots] = {};
	static volatile LONG s_loadRoots[kLoadSlots] = {};
	static volatile LONG s_loadPending = 0;
	static volatile LONG s_reconcileRequested = 0;
	static HorseTackPolicy::State s_state;
	static std::set<UInt32> s_knownRefs;
	static HorseTackPolicy::State s_preLoadState;
	static std::set<UInt32> s_preLoadKnownRefs;
	static HorseTackPolicy::LoadState s_loadState;
	static PendingApply s_pendingApplies[kLoadSlots] = {};
	static UInt32 s_pendingCount = 0;
	static UInt32 s_pendingCursor = 0;
	static bool s_reconcileActive = false;
	static UInt32 s_reconcileCursor = 0;
	static UInt32 s_reconcilePasses = 0;

	static void RequestReconcile(LONG passes)
	{
		LONG current = InterlockedCompareExchange(&s_reconcileRequested, 0, 0);
		while (current < passes) {
			LONG observed = InterlockedCompareExchange(&s_reconcileRequested, passes, current);
			if (observed == current) return;
			current = observed;
		}
	}

	static bool BaseTackVisible(UInt32 formID, bool& visible)
	{
		if (!formID) return false;
		LONG count = InterlockedCompareExchange(&s_baseCount, 0, 0);
		if (count < 0) return false;
		if (count > (LONG)kMaxBases) count = kMaxBases;
		for (LONG i = 0; i < count; i++)
			if ((UInt32)InterlockedCompareExchange(&s_baseIDs[i], 0, 0) == formID) {
				visible = InterlockedCompareExchange(&s_baseTackVisible[i], 0, 0) != 0;
				return true;
			}
		return false;
	}

	static bool RememberRef(UInt32 refID, bool prioritizeOverride = false)
	{
		if (!refID) return false;
		if (s_knownRefs.find(refID) != s_knownRefs.end()) return true;
		if (prioritizeOverride && s_knownRefs.size() >= kMaxSavedRefs)
			for (auto it = s_knownRefs.begin(); it != s_knownRefs.end(); ++it)
				if (!s_state.HasOverride(*it)) {
					if (s_reconcileCursor == *it) s_reconcileCursor = 0;
					s_knownRefs.erase(it);
					break;
				}
		if (s_knownRefs.size() >= kMaxSavedRefs) {
			Log("horse tack: observed reference registry full, ignored %08X", refID);
			return false;
		}
		s_knownRefs.insert(refID);
		return true;
	}

	static TESObjectREFR* ResolveHorse(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->GetIsReference() || !form->IsActor()) return nullptr;
		TESObjectREFR* horse = (TESObjectREFR*)form;
		if (horse->IsDeleted() || !horse->baseForm || !IsBase(horse->baseForm->refID))
			return nullptr;
		return horse;
	}

	static bool Apply(TESObjectREFR* horse, bool hidden)
	{
		if (!horse || horse->IsDeleted() || !horse->baseForm
			|| !IsBase(horse->baseForm->refID))
			return false;
		NiNode* root = horse->GetRefNiNode();
		if (!root) return false;
		static const char* shapes[] = { "Saddle", "Reins Head" };
		NiAVObject* tack[2] = {};
		for (UInt32 i = 0; i < 2; i++) {
			tack[i] = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)((UInt8*)root, shapes[i]);
			if (!tack[i] || !tack[i]->GetTriShape()) {
				Log("horse tack: %08X has no %s trishape", horse->refID, shapes[i]);
				return false;
			}
		}
		bool changed = false;
		for (UInt32 i = 0; i < 2; i++) {
			bool current = (tack[i]->m_flags & NiAVObject::kNiFlag_Hidden) != 0;
			if (current == hidden) continue;
			tack[i]->SetHidden(hidden);
			UpdateSceneObject((UInt8*)tack[i]);
			changed = true;
		}
		if (changed)
			Log("horse tack: %08X %s", horse->refID, hidden ? "hidden" : "shown");
		return true;
	}

	static bool DesiredHidden(TESObjectREFR* horse)
	{
		bool defaultVisible = true;
		if (!horse || !horse->baseForm
			|| !BaseTackVisible(horse->baseForm->refID, defaultVisible))
			return false;
		return !s_state.Visible(horse->refID, defaultVisible);
	}

	static void RestoreAll()
	{
		for (UInt32 refID : s_knownRefs)
			if (TESObjectREFR* horse = ResolveHorse(refID)) Apply(horse, false);
	}

	bool HasTack(TESObjectREFR* horse)
	{
		const Config* profile = horse ? ProfileForVehicle(horse) : nullptr;
		return profile && MountAbility::Tack(*profile);
	}

	bool TackVisible(TESObjectREFR* horse)
	{
		return HasTack(horse) && !DesiredHidden(horse);
	}

	unsigned Known(UInt32* out, unsigned capacity)
	{
		unsigned count = 0;
		for (UInt32 refID : s_knownRefs) {
			if (count >= capacity) break;
			out[count++] = refID;
		}
		return count;
	}

	static void ResetTransient()
	{
		for (UInt32 i = 0; i < kLoadSlots; i++) {
			InterlockedExchange(&s_loadRefs[i], 0);
			InterlockedExchange(&s_loadRoots[i], 0);
			s_pendingApplies[i] = PendingApply();
		}
		InterlockedExchange(&s_loadPending, 0);
		InterlockedExchange(&s_reconcileRequested, 0);
		s_pendingCursor = 0;
		s_pendingCount = 0;
		s_reconcileActive = false;
		s_reconcileCursor = 0;
		s_reconcilePasses = 0;
	}

	void ClearBases()
	{
		HorseCoat::ResetVisuals();
		HorseMount::ResetAutonomous();
		RestoreAll();
		InterlockedExchange(&s_baseCount, 0);
	}

	void RegisterBase(UInt32 formID, bool tackVisibleByDefault)
	{
		if (!formID) return;
		LONG count = InterlockedCompareExchange(&s_baseCount, 0, 0);
		if (count < 0) count = 0;
		if (count > (LONG)kMaxBases) count = kMaxBases;
		for (LONG i = 0; i < count; i++)
			if ((UInt32)InterlockedCompareExchange(&s_baseIDs[i], 0, 0) == formID) {
				InterlockedExchange(&s_baseTackVisible[i], tackVisibleByDefault ? 1 : 0);
				return;
			}
		if (count == (LONG)kMaxBases) {
			Log("horse tack: base registry full, ignored %08X", formID);
			return;
		}
		InterlockedExchange(&s_baseTackVisible[count], tackVisibleByDefault ? 1 : 0);
		InterlockedExchange(&s_baseIDs[count], (LONG)formID);
		InterlockedExchange(&s_baseCount, count + 1);
	}

	void FinishBaseRegistration()
	{
		RequestReconcile(1);
		Log("horse tack: %ld appearance bases registered",
			InterlockedCompareExchange(&s_baseCount, 0, 0));
	}

	bool IsBase(UInt32 formID)
	{
		bool visible = true;
		return BaseTackVisible(formID, visible);
	}

	void Queue3DLoaded(UInt32 refID, UInt32 rootID)
	{
		if (!refID || !rootID) return;
		UInt32 start = (refID ^ (refID >> 12)) & (kLoadSlots - 1);
		for (UInt32 probe = 0; probe < kLoadSlots; probe++) {
			UInt32 index = (start + probe) & (kLoadSlots - 1);
			volatile LONG* slot = &s_loadRefs[index];
			LONG found = InterlockedCompareExchange(slot, kLoadSlotClaimed, 0);
			if (!found) {
				InterlockedExchange(&s_loadRoots[index], (LONG)rootID);
				InterlockedExchange(slot, (LONG)refID);
				InterlockedExchange(&s_loadPending, 1);
				return;
			}
			if ((UInt32)found != refID) continue;
			if (InterlockedCompareExchange(slot, kLoadSlotClaimed, found) != found)
				continue;
			InterlockedExchange(&s_loadRoots[index], (LONG)rootID);
			InterlockedExchange(slot, (LONG)refID);
			InterlockedExchange(&s_loadPending, 1);
			return;
		}
		RequestReconcile((LONG)kOverflowReconcilePasses);
	}

	static void ScheduleApply(UInt32 refID, UInt32 rootID)
	{
		for (UInt32 i = 0; i < kLoadSlots; i++)
			if (s_pendingApplies[i].refID == refID) {
				s_pendingApplies[i].rootID = rootID;
				s_pendingApplies[i].retries = kPublishRetryCount;
				return;
			}
		for (UInt32 i = 0; i < kLoadSlots; i++)
			if (!s_pendingApplies[i].refID) {
				s_pendingApplies[i].refID = refID;
				s_pendingApplies[i].rootID = rootID;
				s_pendingApplies[i].retries = kPublishRetryCount;
				s_pendingCount++;
				return;
			}
		RequestReconcile((LONG)kOverflowReconcilePasses);
	}

	static void ClearPending(PendingApply& pending)
	{
		if (pending.refID && s_pendingCount) s_pendingCount--;
		pending = PendingApply();
	}

	void Update()
	{
		TimeGlobal* time = TimeGlobal::Get();
		HorseMount::UpdateAutonomous(time ? time->secondsPassed : 0);
		if (InterlockedExchange(&s_loadPending, 0))
			for (UInt32 i = 0; i < kLoadSlots; i++) {
				LONG current = InterlockedCompareExchange(&s_loadRefs[i], 0, 0);
				if (!current || current == kLoadSlotClaimed) continue;
				LONG found = InterlockedCompareExchange(
					&s_loadRefs[i], kLoadSlotClaimed, current);
				if (found != current) continue;
				UInt32 rootID = (UInt32)InterlockedExchange(&s_loadRoots[i], 0);
				InterlockedExchange(&s_loadRefs[i], 0);
				UInt32 refID = (UInt32)found;
				if (ResolveHorse(refID)) {
					RememberRef(refID);
					HorseCoat::Observe(refID);
					HorseMount::ObserveAutonomousHorse(refID);
					ScheduleApply(refID, rootID);
				}
			}

		for (UInt32 visited = 0, applied = 0; s_pendingCount
			&& visited < kLoadSlots && applied < kReconcileBatch; visited++) {
			PendingApply& pending = s_pendingApplies[s_pendingCursor];
			s_pendingCursor = (s_pendingCursor + 1) & (kLoadSlots - 1);
			if (!pending.refID) continue;
			applied++;
			TESObjectREFR* horse = ResolveHorse(pending.refID);
			NiNode* root = horse ? horse->GetRefNiNode() : nullptr;
			if (root && HorseTackPolicy::RootPublished(
				pending.rootID, (UInt32)root) && Apply(horse, DesiredHidden(horse))) {
				ClearPending(pending);
				continue;
			}
			if (!--pending.retries) {
				Log("horse tack: %08X did not publish expected root %08X",
					pending.refID, pending.rootID);
				ClearPending(pending);
			}
		}

		LONG requested = InterlockedExchange(&s_reconcileRequested, 0);
		if (requested) {
			s_reconcileActive = true;
			s_reconcileCursor = 0;
			if ((UInt32)requested > s_reconcilePasses)
				s_reconcilePasses = (UInt32)requested;
		}
		for (UInt32 i = 0; s_reconcileActive && i < kReconcileBatch; i++) {
			auto it = s_reconcileCursor ? s_knownRefs.upper_bound(s_reconcileCursor)
				: s_knownRefs.begin();
			if (it == s_knownRefs.end()) {
				s_reconcileCursor = 0;
				if (s_reconcilePasses) s_reconcilePasses--;
				s_reconcileActive = s_reconcilePasses != 0;
				break;
			}
			s_reconcileCursor = *it;
			if (TESObjectREFR* horse = ResolveHorse(*it)) {
				HorseCoat::Observe(*it);
				if (horse->GetRefNiNode()) HorseMount::ObserveAutonomousHorse(*it);
				Apply(horse, DesiredHidden(horse));
			}
		}
	}

	bool SetTack(TESObjectREFR* horse, bool visible)
	{
		if (!horse || !horse->IsActor() || horse->IsDeleted() || !horse->baseForm || !HasTack(horse))
			return false;
		bool defaultVisible = true;
		if (!BaseTackVisible(horse->baseForm->refID, defaultVisible)) return false;
		if (visible != defaultVisible && !s_state.HasOverride(horse->refID)
			&& s_state.Size() >= kMaxSavedRefs)
			return false;
		s_state.SetTack(horse->refID, visible, defaultVisible);
		if (!RememberRef(horse->refID, s_state.HasOverride(horse->refID))) return false;
		Apply(horse, !visible);
		return true;
	}

	bool SetTetherBridle(TESObjectREFR* horse, bool tethered)
	{
		if (!horse || !horse->IsActor() || horse->IsDeleted() || !horse->baseForm
			|| !IsBase(horse->baseForm->refID))
			return false;
		NiNode* root = horse->GetRefNiNode();
		if (!root) return false;
		NiAVObject* bridle = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)root, "Reins Head");
		if (!bridle || !bridle->GetTriShape()) return false;
		bool hidden = tethered ? false : DesiredHidden(horse);
		bool current = (bridle->m_flags & NiAVObject::kNiFlag_Hidden) != 0;
		if (current != hidden) {
			bridle->SetHidden(hidden);
			UpdateSceneObject((UInt8*)bridle);
		}
		return true;
	}

	void Forget(UInt32 refID)
	{
		HorseCoat::Forget(refID);
		HorseMount::ForgetAutonomous(refID);
		s_state.Forget(refID);
		s_knownRefs.erase(refID);
		if (s_reconcileCursor == refID) s_reconcileCursor = 0;
		for (UInt32 i = 0; i < kLoadSlots; i++)
			if (s_pendingApplies[i].refID == refID)
				ClearPending(s_pendingApplies[i]);
	}

	void Save(NVSESerializationInterface* ser)
	{
		HorseCoat::Save(ser);
		if (!ser || !ser->OpenRecord('DRVT', kRecordVersion)) return;
		RecordWriter writer = { ser };
		HorseTackPolicy::WriteRecordBody(writer, s_state);
	}

	bool LoadRecord(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (!ser) return false;
		RecordReader reader = { ser };
		auto loaded = HorseTackPolicy::ReadRecordBody(reader, s_loadState, s_state,
			version, length, kMaxSavedRefs,
			[](UInt32 refID) { RememberRef(refID, true); });
		if (loaded.status == HorseTackPolicy::kRecordDuplicate) {
			Log("horse tack: ignored duplicate state record");
			return true;
		}
		if (loaded.status == HorseTackPolicy::kRecordUnsupported) return false;
		if (loaded.status == HorseTackPolicy::kRecordMalformed) {
			Log("horse tack: rejected malformed state count %u length %u",
				loaded.count, length);
			return true;
		}
		RequestReconcile(1);
		Log("horse tack: loaded %u/%u reference overrides",
			loaded.loaded, loaded.count);
		return true;
	}

	void PrepareLoad()
	{
		HorseCoat::PrepareLoad();
		s_loadState.CallbackStarted();
		s_state.Clear();
		s_reconcileActive = false;
		s_reconcileCursor = 0;
		s_reconcilePasses = 0;
		for (UInt32 i = 0; i < kLoadSlots; i++)
			s_pendingApplies[i] = PendingApply();
		s_pendingCount = 0;
	}

	void ClearPersistent(bool loadingSave)
	{
		HorseCoat::ClearPersistent(loadingSave);
		if (loadingSave && s_loadState.SyntheticNewGame()) {
			//keep the new world's queued 3d and the old snapshot until postload decides
			s_state.Clear();
			return;
		}
		s_state.Clear();
		s_knownRefs.clear();
		s_preLoadState.Clear();
		s_preLoadKnownRefs.clear();
		s_loadState.Reset();
		ResetTransient();
	}

	void OnWorldReset(bool loadingSave)
	{
		HorseCoat::OnWorldReset(loadingSave);
		if (loadingSave) {
			s_preLoadState = s_state;
			s_preLoadKnownRefs = s_knownRefs;
			s_loadState.BeginAttempt();
		}
		RestoreAll();
		if (!loadingSave) {
			s_state.Clear();
			s_knownRefs.clear();
			s_preLoadState.Clear();
			s_preLoadKnownRefs.clear();
			s_loadState.Reset();
		}
		ResetTransient();
	}

	void OnPostLoad(bool succeeded)
	{
		HorseCoat::OnPostLoad(succeeded);
		HorseTackPolicy::LoadFinishAction action = s_loadState.Finish(succeeded);
		if (action != HorseTackPolicy::kLoadFinishNone) {
			if (action == HorseTackPolicy::kLoadFinishRestore) {
				s_state = s_preLoadState;
				s_knownRefs = s_preLoadKnownRefs;
			}
			else if (action == HorseTackPolicy::kLoadFinishClear) s_state.Clear();
			s_preLoadState.Clear();
			s_preLoadKnownRefs.clear();
		}
		RequestReconcile(1);
	}
}
