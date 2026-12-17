#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "Showtime.h"
#include "Config.h"
#include "OneBody.h"
#include "Log.h"
#include "StuntXP.h"
#include "../audio/CueApi.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <vector>

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::Showtime
{
	constexpr UInt32 kRecordVersion = 1;
	constexpr DWORD kCooldownMs = 60000;
	constexpr DWORD kFollowUpMs = 6000;
	constexpr float kBigJumpAir = 0.8f;
	constexpr float kLandCheckSeconds = 1.0f;
	constexpr float kTakeoffHeight = 10.0f;
	constexpr float kGroundedHeight = 2.0f;
	constexpr float kRearmSeconds = 3.0f;
	constexpr float kCardSeconds = 4.5f;
	constexpr float kCardFadeIn = 0.35f;
	constexpr float kCardFadeOut = 0.5f;

	struct CueDef { const char* key; const char* file; bool bypassCooldown; bool duringFights; };
	static const CueDef kCues[(unsigned)Cue::Count] = {
		{"sNewRide", "newride.wav", true, false},
		{"sBigJump", "bigjump.wav", false, false},
		{"sStuckIt", "stuckit.wav", false, false},
		{"sTakeoff", "takeoff.wav", true, false},
		{"sTakeoffBomber", "takeoff_b29.wav", true, false},
		{"sNuke", "nuke.wav", false, true},
		{"sRecord", "record.wav", false, false},
		{"sRaceTick", "race_tick.wav", true, true},
		{"sRaceGo", "race_go.wav", true, true},
		{"sRaceArrive", "race_arrive.wav", true, true},
		{"sWorldArrive", "world_arrive.wav", true, true},
	};

	static char s_paths[(unsigned)Cue::Count][MAX_PATH] = {};
	static bool s_pathsLoaded = false;
	static DWORD s_lastCue = 0;
	static bool s_anyCue = false;
	static Cue s_lastPlayed = Cue::Count;
	static Inputs s_in;

	static std::set<UInt32> s_seen;

	static bool s_jumpScored = false;
	static bool s_jumpLanding = false;
	static float s_landTimer = 0;
	static bool s_flightArmed = false;
	static float s_groundedTime = 0;
	static bool s_wasRiding = false;

	constexpr float kBigSeconds = 0.95f;
	constexpr float kBannerSeconds = 3.0f;
	static Big s_big;
	static float s_bigAge = -1;
	static BannerView s_banner;
	static float s_bannerAge = -1;

	struct QueuedCard { Card card; };
	static std::vector<QueuedCard> s_queue;
	static float s_cardAge = 0;

	static void LoadPaths()
	{
		if (s_pathsLoaded) return;
		s_pathsLoaded = true;
		char ini[MAX_PATH];
		GetModuleFileNameA(nullptr, ini, sizeof(ini));
		if (char* slash = strrchr(ini, '\\')) *slash = 0;
		strcat_s(ini, "\\Data\\config\\NewVegasDrivables.ini");
		for (unsigned i = 0; i < (unsigned)Cue::Count; i++) {
			char fallback[MAX_PATH];
			snprintf(fallback, sizeof(fallback), "Data\\Sound\\fx\\drivables\\stingers\\%s", kCues[i].file);
			GetPrivateProfileStringA("Stingers", kCues[i].key, fallback, s_paths[i], MAX_PATH, ini);
		}
	}

	void Play(Cue cue)
	{
		unsigned index = (unsigned)cue;
		if (index >= (unsigned)Cue::Count || !s_in.stingers || s_in.volume <= 0.001f) return;
		const CueDef& def = kCues[index];
		if (s_in.fighting && !def.duringFights) return;
		DWORD now = GetTickCount();
		bool followUp = cue == Cue::StuckIt && s_lastPlayed == Cue::BigJump && now - s_lastCue < kFollowUpMs;
		if (!def.bypassCooldown && !followUp && s_anyCue && now - s_lastCue < kCooldownMs) return;
		LoadPaths();
		PlayOneShotVol(s_paths[index], s_in.volume, nullptr);
		s_lastCue = now;
		s_anyCue = true;
		s_lastPlayed = cue;
		Log("showtime: cue %s", def.file);
	}

	void ShowCard(const char* eyebrow, const char* title, const char* body)
	{
		if (!s_cfgGlobal.ridePopups) {
			StuntXP::Carded();
			return;
		}
		QueuedCard entry;
		strncpy_s(entry.card.eyebrow, eyebrow ? eyebrow : "", _TRUNCATE);
		strncpy_s(entry.card.title, title ? title : "", _TRUNCATE);
		strncpy_s(entry.card.body, body ? body : "", _TRUNCATE);
		if (s_queue.size() >= 8) return;
		s_queue.push_back(entry);
		StuntXP::Carded();
	}

	void Countdown(unsigned number, bool ticks)
	{
		s_big = Big();
		if (number) snprintf(s_big.text, sizeof(s_big.text), "%u", number);
		else strcpy_s(s_big.text, "GO");
		s_bigAge = 0;
		if (!number) Play(Cue::RaceGo);
		else if (ticks) Play(Cue::RaceTick);
	}

	bool CurrentBig(Big& out)
	{
		if (s_bigAge < 0 || s_bigAge >= kBigSeconds) return false;
		out = s_big;
		float fade = (kBigSeconds - s_bigAge) / 0.35f;
		out.alpha = fade > 1 ? 1 : fade;
		out.grow = s_bigAge / kBigSeconds;
		return true;
	}

	void Banner(const char* line, const char* detail, Tone tone, const char* note)
	{
		if (!s_cfgGlobal.ridePopups) return;
		s_banner = BannerView();
		strncpy_s(s_banner.line, line ? line : "", _TRUNCATE);
		strncpy_s(s_banner.detail, detail ? detail : "", _TRUNCATE);
		strncpy_s(s_banner.note, note ? note : "", _TRUNCATE);
		s_banner.tone = tone;
		s_bannerAge = 0;
	}

	bool CurrentBanner(BannerView& out)
	{
		if (s_bannerAge < 0 || s_bannerAge >= kBannerSeconds || !s_in.calm) return false;
		out = s_banner;
		float in = s_bannerAge / 0.2f, fade = (kBannerSeconds - s_bannerAge) / 0.4f;
		float alpha = in < fade ? in : fade;
		out.alpha = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
		return true;
	}

	static UInt32 ModelKey(TESObjectREFR* vehicle)
	{
		UInt32 profile = OneBody::ProfileFormForRef(vehicle);
		if (!profile && vehicle && vehicle->baseForm) profile = vehicle->baseForm->refID;
		return profile;
	}

	void Mounted(TESObjectREFR* vehicle, const Config& config, const char* name)
	{
		UInt32 key = ModelKey(vehicle);
		if (!key || !s_seen.insert(key).second) return;
		ShowCard(config.rideClass[0] ? config.rideClass : "New ride", name && *name ? name : "Unknown ride", config.tagline);
		Play(Cue::NewRide);
		Log("showtime: first ride of %08X \"%s\"", key, name ? name : "");
	}

	void Update(const Inputs& in, float dt)
	{
		s_in = in;
		if (!s_cfgGlobal.ridePopups) {
			s_queue.clear();
			s_cardAge = 0;
			s_bannerAge = -1;
		}
		if (!(dt >= 0)) dt = 0;
		if (in.riding != s_wasRiding) {
			s_wasRiding = in.riding;
			s_jumpScored = s_jumpLanding = false;
			s_flightArmed = in.riding && in.aircraft && in.altitude >= 0 && in.altitude < kGroundedHeight;
			s_groundedTime = 0;
		}
		if (in.riding && !in.aircraft) {
			if (in.airborne) {
				if (!s_jumpScored && !in.tumbling && in.airTime >= kBigJumpAir && in.airTime >= in.minAir
					&& fabsf(in.verticalSpeed) > in.minVerticalSpeed) {
					s_jumpScored = true;
					Play(Cue::BigJump);
				}
			}
			else if (s_jumpScored && !s_jumpLanding) {
				s_jumpLanding = true;
				s_landTimer = 0;
			}
			if (s_jumpLanding) {
				s_landTimer += dt;
				if (in.tumbling) s_jumpScored = s_jumpLanding = false;
				else if (s_landTimer >= kLandCheckSeconds) {
					s_jumpScored = s_jumpLanding = false;
					Play(Cue::StuckIt);
				}
			}
		}
		if (in.riding && in.aircraft && in.altitude >= 0) {
			if (in.altitude < kGroundedHeight) {
				s_groundedTime += dt;
				if (s_groundedTime >= kRearmSeconds) s_flightArmed = true;
			}
			else s_groundedTime = 0;
			if (s_flightArmed && in.altitude > kTakeoffHeight) {
				s_flightArmed = false;
				Play(in.bomber ? Cue::TakeoffBomber : Cue::Takeoff);
			}
		}
		if (s_bigAge >= 0) s_bigAge += dt;
		if (s_bannerAge >= 0 && in.calm) s_bannerAge += dt;
		if (!s_queue.empty()) {
			if (in.calm) s_cardAge += dt;
			if (s_cardAge >= kCardSeconds) {
				s_queue.erase(s_queue.begin());
				s_cardAge = 0;
			}
		}
	}

	bool HasCard()
	{
		return (!s_queue.empty() && s_in.calm) || (s_bigAge >= 0 && s_bigAge < kBigSeconds)
			|| (s_bannerAge >= 0 && s_bannerAge < kBannerSeconds && s_in.calm);
	}

	bool CurrentCard(Card& out)
	{
		if (s_queue.empty() || !s_in.calm) return false;
		out = s_queue.front().card;
		float in = s_cardAge / kCardFadeIn, fade = (kCardSeconds - s_cardAge) / kCardFadeOut;
		float alpha = in < fade ? in : fade;
		out.alpha = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
		return out.alpha > 0;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord(kRecordType, kRecordVersion)) return;
		ser->WriteRecord32((UInt32)s_seen.size());
		for (UInt32 key : s_seen) ser->WriteRecord32(key);
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version != kRecordVersion || length < sizeof(UInt32)) return;
		UInt32 count = ser->ReadRecord32();
		if (count > (length - sizeof(UInt32)) / sizeof(UInt32)) {
			Log("showtime: rejected malformed record count %u length %u", count, length);
			return;
		}
		for (UInt32 i = 0; i < count; i++) {
			UInt32 key = ser->ReadRecord32(), resolved = 0;
			if (ser->ResolveRefID(key, &resolved) && resolved) s_seen.insert(resolved);
		}
		Log("showtime: %u rides already found", (UInt32)s_seen.size());
	}

	void Clear()
	{
		s_seen.clear();
		s_queue.clear();
		s_cardAge = 0;
		s_jumpScored = s_jumpLanding = s_flightArmed = false;
	}
}
