#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "drivables/TrafficGates.h"
#include "drivables/SceneApi.h"
#include "drivables/HorseOwnershipPolicy.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::TrafficGates
{
	//FalloutNV.esm: Ain't That a Kick in the Head, Back in the Saddle, By a Campfire on
	//the Trail, VMapGoodspringsRegion and WastelandNV, the region's worldspace
	constexpr UInt32 kDocMitchellQuest = 0x104C1C;
	constexpr UInt8 kDocMitchellDone = 200;
	constexpr UInt32 kSaddleQuest = 0x10A214;
	constexpr UInt8 kSaddleFailed = 100;
	constexpr UInt32 kCampfireQuest = 0x15D912;
	constexpr UInt8 kCampfireFailed = 255;
	constexpr UInt32 kGoodspringsRegion = 0x15FF5E;
	constexpr UInt32 kMojave = 0xDA726;
	constexpr float kArrivalGrace = 60.0f;
	constexpr float kArrivalJump = 4000.0f;
	constexpr float kLatchCheck = 1.0f;
	constexpr const char* kArrival = "arrival";

	static bool s_unlocked = false, s_before = false;
	static bool s_loading = false;
	static HorseOwnershipPolicy::LoadState s_load;
	static float s_grace = kArrivalGrace;
	static float s_latchTimer = 0;
	static bool s_placed = false;
	static bool s_sleeping = false;
	static UInt32 s_space = 0;
	static float s_lastX = 0, s_lastY = 0;

	static TESQuest* Quest(UInt32 formID)
	{
		TESForm* form = LookupForm(formID);
		return form && form->typeID == kFormType_TESQuest ? (TESQuest*)form : nullptr;
	}

	//0x60D600 = TESQuest::GetStageDone, walks the stage list at +0x44 (stage +0, done +1)
	static bool StageDone(TESQuest* quest, UInt8 stage)
	{
		return quest && ThisCall<bool>(0x60D600, quest, stage);
	}

	static bool Finished(UInt32 questID, UInt8 failStage)
	{
		TESQuest* quest = Quest(questID);
		return quest && ((quest->questFlags & TESQuest::kFlag_Completed)
			|| StageDone(quest, failStage));
	}

	//the region list at +0x764 is the one IsPlayerInRegion (0x5CF490) walks
	static bool OutsideGoodsprings(PlayerCharacter* pc)
	{
		TESObjectCELL* cell = pc->parentCell;
		if (!cell || cell->IsInterior()) return false;
		TESForm* form = LookupForm(kGoodspringsRegion);
		if (!form || form->typeID != kFormType_TESRegion) return false;
		if (!cell->worldSpace || cell->worldSpace->refID != kMojave) return false;
		for (auto node = pc->regionsList.list.Head(); node; node = node->next)
			if (node->data == (TESRegion*)form) return false;
		return true;
	}

	static void TryUnlock(PlayerCharacter* pc)
	{
		if (!StageDone(Quest(kDocMitchellQuest), kDocMitchellDone)) return;
		bool tutorials = Finished(kSaddleQuest, kSaddleFailed)
			&& Finished(kCampfireQuest, kCampfireFailed);
		if (!tutorials && !OutsideGoodsprings(pc)) return;
		s_unlocked = true;
		Log("traffic gate: unlocked, %s", tutorials ? "Goodsprings tutorials finished"
			: "left Goodsprings");
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell) return;
		TESObjectCELL* cell = pc->parentCell;
		UInt32 space = cell->IsInterior() ? cell->refID
			: cell->worldSpace ? cell->worldSpace->refID : 0;
		float dx = pc->position.x - s_lastX, dy = pc->position.y - s_lastY;
		if (!s_placed || space != s_space || dx * dx + dy * dy > kArrivalJump * kArrivalJump) {
			if (s_placed) Log("traffic gate: arrived, spawns wait %.0fs", kArrivalGrace);
			s_grace = kArrivalGrace;
		}
		s_placed = true;
		s_space = space;
		s_lastX = pc->position.x;
		s_lastY = pc->position.y;
		bool sleeping = SleepWaitMenu::Get() != nullptr;
		if (s_sleeping && !sleeping) s_grace = kArrivalGrace;
		s_sleeping = sleeping;
		if (s_grace > 0) s_grace -= dt;
		if (s_unlocked || s_loading) return;
		s_latchTimer -= dt;
		if (s_latchTimer > 0) return;
		s_latchTimer = kLatchCheck;
		TryUnlock(pc);
	}

	//the latch guards the Mojave opening, other worldspaces have no opening to wait for
	static bool StartHeld()
	{
		if (s_unlocked) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectCELL* cell = pc ? pc->parentCell : nullptr;
		return !cell || cell->IsInterior() || !cell->worldSpace || cell->worldSpace->refID == kMojave;
	}

	bool SpawnHeld(const char** why, float* grace)
	{
		const char* reason = nullptr;
		if (StartHeld()) reason = "start gate";
		else if (VATSCameraData::Get()->mode) reason = "vats";
		else if (s_sleeping) reason = "sleeping";
		else if (s_grace > 0) reason = kArrival;
		if (why) *why = reason;
		if (grace) *grace = reason == kArrival ? s_grace : 0;
		return reason != nullptr;
	}

	//arrival is tested last, so naming it means every other hold is clear
	bool AdoptionHeld(bool squadArrivesWithPlayer)
	{
		const char* why = nullptr;
		if (!SpawnHeld(&why)) return false;
		return !(squadArrivesWithPlayer && why == kArrival);
	}

	bool DespawnHeld()
	{
		return VATSCameraData::Get()->mode != 0;
	}

	bool Unlocked()
	{
		return s_unlocked;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (ser->OpenRecord(kRecordType, 1)) ser->WriteRecord8(s_unlocked ? 1 : 0);
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		UInt8 value = 0;
		if (!s_load.ClaimRecord() || version != 1 || length != 1
			|| ser->ReadRecordData(&value, 1) != 1 || value > 1) {
			s_unlocked = false;
			Log("traffic gate: rejected save record version %u length %u", version, length);
			return;
		}
		s_unlocked = value != 0;
	}

	void PrepareLoad()
	{
		s_load.CallbackStarted();
		s_unlocked = false;
	}

	void OnWorldReset(bool loadingSave)
	{
		s_loading = loadingSave;
		s_placed = false;
		s_sleeping = false;
		s_grace = kArrivalGrace;
		s_latchTimer = 0;
		if (loadingSave) {
			s_before = s_unlocked;
			s_load.BeginAttempt();
		}
		else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) s_unlocked = s_before;
		else if (action == HorseOwnershipPolicy::kLoadFinishClear) s_unlocked = false;
		s_loading = false;
		Log("traffic gate: %s after load", s_unlocked ? "unlocked" : "locked");
	}

	void ClearPersistent(bool loadingSave)
	{
		s_unlocked = false;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_before = false;
		s_load.Reset();
	}
}
