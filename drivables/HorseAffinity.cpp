#include "nvse/GameAPI.h"
#include "HorseAffinity.h"
#include "HorseJourney.h"
#include "HorseAffinityFeedback.h"
#include "HorseOwnership.h"
#include "Config.h"
#include "Log.h"
#include <cstdio>

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::HorseAffinity
{
	struct Pending {
		unsigned horse = 0; Token token = 0; Care kind = Care::Pat;
		HorseAffinityPolicy::Clock expires = 0;
		Scene scene;
	};
	static Pending s_pending[8];
	static Token s_next = 0;
	static HorseAffinityTravel::State s_travel;
	static HorseAffinityPolicy::Clock s_sampleTime = 0;
	static double s_fraction = 0;
	static unsigned s_loggedHorse = 0;
	static HorseAffinityPolicy::Clock s_logAt = 0;
	static bool s_badCap = false;
	static unsigned Gain()
	{
		float gain = s_cfgGlobal.horseAffinityGain;
		return std::isfinite(gain) && gain >= .25f && gain <= 2.f
			? static_cast<unsigned>(gain * 1000.f + .5f) : 1000;
	}
	static void Report(unsigned horse, const HorseAffinityPolicy::Change& change, const char* reason)
	{
		if (change.before == change.after) return;
		auto now = HorseOwnership::AffinityClock();
		bool travel = !reason;
		if (!travel || change.milestone || s_loggedHorse != horse || now >= s_logAt) {
			Log("horse affinity: %08X %s %u -> %u stage %s", horse,
				reason ? reason : "travel", change.before, change.after, HorseAffinityPolicy::Label(change.stage));
			s_loggedHorse = horse; s_logAt = now + 60 * HorseAffinityPolicy::kSecond;
		}
		HorseAffinityFeedback::Report(horse, change, travel);
	}
	void Update(float dt, bool gameplay)
	{
		if (!gameplay || !std::isfinite(dt) || dt <= 0 || dt > 1) HorseJourney::Pause();
		HorseAffinityFeedback::Update(dt, gameplay);
		if (!gameplay || !std::isfinite(dt) || dt <= 0 || dt > 1) {
			s_travel = {}; s_sampleTime = 0; return;
		}
		double micros = dt * double(HorseAffinityPolicy::kSecond) + s_fraction;
		auto elapsed = static_cast<HorseAffinityPolicy::Clock>(micros);
		s_fraction = micros - elapsed;
		HorseOwnership::AdvanceAffinityClock(elapsed);
		s_sampleTime += elapsed;
		if (s_sampleTime < HorseAffinityPolicy::kSecond / 4) return;
		elapsed = s_sampleTime; s_sampleTime = 0;
		auto sample = ReadRide();
		HorseJourney::Travel(sample, elapsed);
		if (!s_cfgGlobal.horseAffinity) { s_travel = {}; return; }
		bool badCap = sample.horse && (!std::isfinite(sample.walkCap) || sample.walkCap <= 0);
		if (badCap && !s_badCap) Log("horse affinity: %08X invalid walk cap; travel credit suspended", sample.horse);
		s_badCap = badCap;
		auto units = HorseAffinityTravel::Observe(s_travel, sample, elapsed, Gain());
		if (units) Report(sample.horse, HorseOwnership::AdvanceAffinityTravel(sample.horse, units), nullptr);
	}
	Token BeginCare(unsigned horse, Care kind)
	{
		if (!horse || !HorseOwnership::IsStabled(horse)) return 0;
		auto scene = ReadCareScene(horse);
		if (!scene.horse) return 0;
		Pending* slot = nullptr;
		auto now = HorseOwnership::AffinityClock();
		for (auto& pending : s_pending) {
			if (pending.horse && now >= pending.expires) pending = {};
			if (pending.horse == horse) { slot = &pending; break; }
			if (!pending.horse && !slot) slot = &pending;
		}
		if (!slot || s_next == (std::numeric_limits<Token>::max)()) return 0;
		*slot = { horse, ++s_next, kind, now + 60 * HorseAffinityPolicy::kSecond, scene };
		Log("horse affinity: %08X care token %llu kind %u begun", horse,
			static_cast<unsigned long long>(slot->token), static_cast<unsigned>(kind));
		return slot->token;
	}
	bool CompleteCare(unsigned horse, Token token, bool completed, bool restored)
	{
		if (!horse || !token) return false;
		for (auto& pending : s_pending) {
			if (pending.horse != horse || pending.token != token) continue;
			Care kind = pending.kind;
			completed = completed && HorseOwnership::AffinityClock() < pending.expires;
			auto scene = pending.scene;
			pending = {};
			completed = completed && scene == ReadCareScene(horse);
			if (!s_cfgGlobal.horseAffinity) return false;
			auto result = HorseOwnership::CommitAffinityCare(horse, kind, completed, restored, Gain());
			Log("horse affinity: %08X care token %llu completed %u restored %u award %u", horse,
				static_cast<unsigned long long>(token), completed ? 1u : 0u, restored ? 1u : 0u,
				result.after - result.before);
			Report(horse, result, kind == Care::Feed ? "feed" : kind == Care::Brush ? "brush" : "care");
			return result.after > result.before;
		}
		return false;
	}
	View Get(unsigned horse) { return HorseOwnership::AffinityView(horse); }
	bool SetForDebug(unsigned horse, float percent)
	{
		if (!HorseOwnership::SetBondForDebug(horse, percent)) return false;
		for (auto& pending : s_pending) if (pending.horse == horse) pending = {};
		if (s_travel.previous.horse == horse) { s_travel = {}; s_sampleTime = 0; }
		HorseAffinityFeedback::Forget(horse);
		return true;
	}
	void Reset()
	{
		HorseJourney::Reset();
		for (auto& pending : s_pending) pending = {};
		s_travel = {}; s_sampleTime = 0; s_fraction = 0;
		s_loggedHorse = 0; s_logAt = 0; s_badCap = false;
		HorseAffinityFeedback::Reset();
	}
}
