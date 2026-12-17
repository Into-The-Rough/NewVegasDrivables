#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "HorseTetherRest.h"
#include "HorseTetherRestPolicy.h"
#include "HorseCareAccess.h"
#include "HorseOwnership.h"
#include "HorseTethers.h"
#include "HorseStaminaRuntime.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "MountNoun.h"
#include "Config.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <map>

namespace Drivables {
	void CornerMessage(const char* message);
	extern Config s_cfgGlobal;
}

namespace Drivables::HorseTetherRest {
	static std::map<UInt32, HorseTetherRestPolicy::Entry> s_entries;

	void BeginHitch(UInt32 horseRefID)
	{
		auto it = s_entries.find(horseRefID);
		if (it == s_entries.end()) return;
		it->second.lastGameDays = -1.0f;
		it->second.realSeconds = 0;
	}

	static float CurrentGameDays()
	{
		GameTimeGlobals* time = GameTimeGlobals::Get();
		if (!time || !time->daysPassed) return -1.0f;
		float days = time->daysPassed->data;
		return std::isfinite(days) && days >= 0 ? days : -1.0f;
	}

	void Update(float dt)
	{
		UInt32 ids[32];
		UInt32 count = HorseTethers::ListTethered(ids, 32);
		for (UInt32 i = 0; i < count; i++) {
			TESForm* form = LookupForm(ids[i]);
			Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
			if (horse) UpdateHitched(horse, dt);
		}
	}

	void UpdateHitched(Actor* horse, float dt)
	{
		if (!horse || horse->IsDeleted() || horse->GetDead() || !horse->baseForm) return;
		UInt32 refID = horse->refID;
		bool safe = !LivingMountHostile(horse) && !horse->IsInCombat(false)
			&& !AnySessionDriving(refID) && !ActorInWater(horse);
		auto& entry = s_entries[refID];
		auto step = HorseTetherRestPolicy::StepHitched(entry, dt, CurrentGameDays(), safe);
		if (!safe) return;

		auto lease = RideContinuation::Capture(horse);
		auto current = [&]() {
			return RideContinuation::Current(lease) && !horse->IsDeleted() && !horse->GetDead();
		};

		float maxHealth = VehicleBaseHealth(horse);
		float curHealth = VehicleCurrentHealth(horse);
		if (step.fullRest) {
			if (std::isfinite(maxHealth) && std::isfinite(curHealth) && maxHealth > curHealth + 0.1f) {
				//0x88B740 restores an actor value up to base
				ThisCall<void>(0x88B740, horse, kAVCode_Health, maxHealth - curHealth);
				if (!current()) return;
			}
			for (UInt32 code = kAVCode_PerceptionCondition; code <= kAVCode_BrainCondition; code++) {
				ThisCall<void>(0x88B740, horse, code, 1000.0f);
				if (!current()) return;
			}
			Config* profile = ProfileForForm(horse->baseForm->refID);
			HorseStaminaRuntime::Feed(horse, kHorseStaminaCapacity, profile ? *profile : s_cfgGlobal);
			Log("tether rest: %08X fully rested after time advance", refID);
		} else {
			if (step.healthRestore > 0 && std::isfinite(maxHealth) && std::isfinite(curHealth)
				&& maxHealth > curHealth + 0.1f) {
				float heal = step.healthRestore;
				if (heal > maxHealth - curHealth) heal = maxHealth - curHealth;
				ThisCall<void>(0x88B740, horse, kAVCode_Health, heal);
				if (!current()) return;
			}
			if (step.extraStaminaSeconds > 0) {
				Config* profile = ProfileForForm(horse->baseForm->refID);
				const Config& cfg = profile ? *profile : s_cfgGlobal;
				float regen = HorseStamina::SafeRate(cfg.mountStaminaRegenIdle, 0.06f);
				float extra = regen * kHorseStaminaCapacity * step.extraStaminaSeconds;
				if (extra > 0.001f) HorseStaminaRuntime::Feed(horse, extra, cfg);
			}
			if (step.newlyEarned)
				Log("tether rest: %08X earned well-rested bonus", refID);
		}
	}

	float StepRiding(UInt32 horseRefID, float dt)
	{
		if (!horseRefID) return 1.0f;
		auto it = s_entries.find(horseRefID);
		if (it == s_entries.end()) return 1.0f;
		float scale = HorseTetherRestPolicy::StepRiding(it->second, dt);
		if (it->second.wellRestedRemaining <= 0 && !it->second.earned)
			s_entries.erase(it);
		return scale;
	}

	float DrainScale(UInt32 horseRefID)
	{
		if (!horseRefID) return 1.0f;
		auto it = s_entries.find(horseRefID);
		return it == s_entries.end() ? 1.0f : HorseTetherRestPolicy::DrainScale(it->second);
	}

	bool IsWellRested(UInt32 horseRefID)
	{
		return DrainScale(horseRefID) < 0.99f;
	}

	void NotifyMountOrUntether(UInt32 horseRefID, const char* horseName)
	{
		if (!horseRefID) return;
		auto it = s_entries.find(horseRefID);
		if (it == s_entries.end()) return;
		if (!HorseTetherRestPolicy::TakeAnnouncement(it->second)) return;
		float remaining = it->second.wellRestedRemaining;
		TESForm* form = LookupForm(horseRefID);
		char fallback[32];
		const char* name = horseName && horseName[0] ? horseName
													 : MountNoun::Expand("{Mount}", MountNounOf(form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr), fallback);
		char msg[128];
		snprintf(msg, sizeof(msg), "%s is well rested (-25%% stamina drain).", name);
		CornerMessage(msg);
		Log("tether rest: %08X well-rested active for %.0fs", horseRefID, remaining);
	}

	void Forget(UInt32 horseRefID)
	{
		if (horseRefID) s_entries.erase(horseRefID);
	}

	void Reset()
	{
		s_entries.clear();
	}
}
