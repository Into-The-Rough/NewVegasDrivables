#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "HorseAffinityFeedback.h"
#include "HorseAffinityFeedbackPolicy.h"
#include "HorseOwnership.h"
#include "VehicleProfiles.h"
#include "MountNoun.h"
#include "SceneApi.h"
#include "Config.h"
#include "ConfigMenu.h"
#include "HorseCommandMenu.h"
#include "EngineUI.h"
#include "Hints.h"
#include "Showtime.h"
#include "Log.h"
#include "../audio/CueApi.h"
#include <atomic>
#include <cstdio>
#include <cstring>

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::HorseAffinityFeedback
{
	using namespace HorseAffinityFeedbackPolicy;
	static State s_state;
	static Card s_card, s_published;
	static SRWLOCK s_lock = SRWLOCK_INIT;
	static std::atomic<std::uint64_t> s_rendered { 0 };
	static Mode s_mode = Off;
	static bool s_milestones = true;
	static bool Allowed()
	{
		auto* ui = InterfaceManager::GetSingleton();
		auto* player = PlayerCharacter::GetSingleton();
		//tm toggles this byte at 0x5b9490; player combat is the sdk's +0xdf0 field, not actor +0x104.
		return ui && ui->currentMode == 1 && !ui->pipBoyMode && *(UInt8*)0x118C6F0
			&& player && !player->GetDead() && !player->pcInCombat
			&& !ConsoleIsOpen() && !ConfigMenu::IsOpen() && !HorseCommandMenu::IsOpen()
			&& !MENU_VISIBILITY[kMenuType_Loading] && !MENU_VISIBILITY[kMenuType_Dialog]
			&& !MENU_VISIBILITY[kMenuType_VATS] && !MENU_VISIBILITY[kMenuType_Message];
	}

	static void Publish(const Card& card)
	{
		AcquireSRWLockExclusive(&s_lock);
		s_published = card;
		ReleaseSRWLockExclusive(&s_lock);
	}
	void Reset()
	{
		s_state.Reset(); s_card = {};
		s_rendered.store(0);
		Publish({});
	}
	void Forget(unsigned horse)
	{
		s_state.Forget(horse);
		if (s_card.serial != s_state.serial || !s_state.current.horse) { s_card = {}; Publish({}); }
	}
	static void Settings()
	{
		Mode mode = s_cfgGlobal.ridePopups && s_cfgGlobal.horseAffinity && s_cfgGlobal.horseAffinityFeedback <= Full
			? static_cast<Mode>(s_cfgGlobal.horseAffinityFeedback) : Off;
		if (mode != s_mode || s_milestones != s_cfgGlobal.horseAffinityMilestones) {
			Reset(); s_mode = mode; s_milestones = s_cfgGlobal.horseAffinityMilestones;
		}
	}
	void Report(unsigned horse, const HorseAffinityPolicy::Change& change, bool travel)
	{
		Settings();
		s_state.Record(horse, change, travel, HorseOwnership::AffinityClock(), s_mode, s_milestones);
	}
	static bool Describe()
	{
		auto serial = s_state.serial;
		auto notice = s_state.current;
		HorseOwnership::StableHorseInfo info;
		bool known = HorseOwnership::GetHorseInfo(notice.horse, info);
		if (serial != s_state.serial || s_state.current.horse != notice.horse) return false;
		if (!known || !info.stabled || info.dead) { Forget(notice.horse); return false; }
		Card card;
		card.serial = serial; card.milestone = notice.milestone;
		if (info.name.displayName[0]) strncpy_s(card.name, info.name.displayName, _TRUNCATE);
		else {
			TESForm* form = LookupForm(notice.horse);
			MountNoun::Expand("{Mount}", MountNounOf(form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr), card.name);
		}
		const char* stage = HorseAffinityPolicy::Label(notice.stage);
		if (notice.milestone) {
			strncpy_s(card.title, stage, _TRUNCATE); _strupr_s(card.title);
			const char* text = notice.stage == HorseAffinityPolicy::Familiar ? "%s is getting to know you."
				: notice.stage == HorseAffinityPolicy::Trusted ? "You've earned %s's trust." : "%s feels close to you.";
			sprintf_s(card.detail, text, card.name);
		}
		else {
			strcpy_s(card.title, "Bond strengthened");
			sprintf_s(card.detail, "%s - %.0f%% (+%.2g%%)", stage, notice.after * .01, (notice.after - notice.before) * .01);
		}
		_strupr_s(card.name);
		card.before = Progress(notice.before, notice.stage);
		card.after = Progress(notice.after, notice.stage);
		s_card = card;
		return true;
	}
	void Update(float dt, bool allowed)
	{
		Settings();
		if (!s_state.current.horse && !s_state.count) {
			if (s_card.serial) { s_card = {}; Publish({}); }
			s_rendered.exchange(0);
			return;
		}
		bool show = allowed && s_mode != Off && Allowed() && !Showtime::HasCard() && !Hints::HasPriorityAlert();
		auto cue = s_state.Tick(dt, HorseOwnership::AffinityClock(), show, s_rendered.exchange(0));
		if (s_state.visible && s_card.serial != s_state.serial && !Describe()) { Publish({}); return; }
		if (s_state.visible) {
			s_card.alpha = s_state.Alpha(); s_card.age = s_state.age;
			s_card.reducedMotion = s_cfgGlobal.horseAffinityReducedMotion;
			Publish(s_card);
		}
		else Publish({});
		if (!cue.horse) return;
		float volume = s_cfgGlobal.horseAffinityVolume;
		if (!std::isfinite(volume)) volume = .8f;
		volume = (std::max)(0.f, (std::min)(1.f, volume));
		Log("horse affinity feedback: %08X %s %u -> %u rendered, volume %.2f", cue.horse,
			cue.milestone ? "milestone" : "gain", cue.before, cue.after, volume);
		if (volume <= 0) return;
		//the render acknowledgement is consumed above; audio cannot replay through reentry.
		PlayOneShotVol(cue.milestone ? "Data\\Sound\\fx\\drivables\\hap_horse\\affinity\\milestone.wav"
			: "Data\\Sound\\fx\\drivables\\hap_horse\\affinity\\gain.wav", volume, nullptr);
	}
	bool CurrentCard(Card& card)
	{
		AcquireSRWLockShared(&s_lock);
		card = s_published;
		ReleaseSRWLockShared(&s_lock);
		return card.serial != 0 && Allowed();
	}
	bool HasCard() { Card card; return CurrentCard(card); }
	void Rendered(std::uint64_t serial) { s_rendered.store(serial); }
}
