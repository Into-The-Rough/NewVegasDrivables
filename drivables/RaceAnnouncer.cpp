#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "RaceAnnouncer.h"
#include "RaceSettings.h"
#include "RoadWetness.h"
#include "HeadlightRuntime.h"
#include "Log.h"
#include "audio/SoundSourcePolicy.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace Drivables::RaceAnnouncer {
	using namespace RaceAnnouncerCore;

	constexpr UInt32 kStop = 0xAD88F0, kSetVolume = 0xAD89E0, kLength = 0xAD8B30;
	//the clips are ogg, opened as the twin of a .wav path and only under the ogg flag
	constexpr UInt32 kFlags2D = BSGameSound::kFlag_2D | BSGameSound::kFlag_UnkBit8 | VehicleAudio::SoundSourcePolicy::kOggFlag;
	//0x705210 queues a hud subtitle behind bGeneralSubtitles, FalloutRadio::PipboyUpdate 0x8338FA calls it the same way
	using QueueSubtitle = void(__cdecl*)(const char* text, Sound sound, float x, float y, float z, TESObjectREFR* speaker, bool always);
	static const auto kQueueSubtitle = (QueueSubtitle)0x705210;

	struct Clip {
		float seconds = 0;
		std::string text;
	};

	struct ClipTable : Clips {
		std::unordered_map<std::string, Clip> clips;

		bool Find(const char* name, float& seconds) const override
		{
			auto found = clips.find(name);
			if (found == clips.end()) return false;
			seconds = found->second.seconds;
			return true;
		}
	};

	static Director s_director;
	static ClipTable s_table;
	static std::unordered_map<std::string, std::string> s_rides;
	static std::unordered_set<std::string> s_missing;
	static Sound s_voice;
	static Phase s_phase = Phase::Idle;
	static bool s_racing = false, s_lengthLogged = false;
	static float s_volume = .8f;

	static struct {
		RaceAnnouncerCore::Moment kind;
		unsigned racer;
	} s_moments[8];

	static unsigned s_momentCount = 0;

	static void Silence()
	{
		if (s_voice.soundKey != 0xFFFFFFFF) ThisCall<bool>(kStop, &s_voice);
		s_voice = Sound();
	}

	static void Split(char* line, char** fields, unsigned count)
	{
		for (unsigned i = 0; i < count; ++i) fields[i] = nullptr;
		line[strcspn(line, "\r\n")] = 0;
		fields[0] = line;
		for (unsigned i = 1; i < count && fields[i - 1]; ++i) {
			char* tab = strchr(fields[i - 1], '\t');
			if (!tab) break;
			*tab = 0;
			fields[i] = tab + 1;
		}
	}

	static void LoadTables()
	{
		s_table.clips.clear();
		s_rides.clear();
		char line[1024];
		FILE* file = nullptr;
		if (!fopen_s(&file, "Data\\config\\drivables\\announcer\\clips.txt", "r") && file) {
			while (fgets(line, sizeof line, file)) {
				char* fields[3];
				Split(line, fields, 3);
				if (!fields[1] || !*fields[0]) continue;
				Clip clip;
				clip.seconds = (float)atof(fields[1]);
				clip.text = fields[2] ? fields[2] : "";
				if (clip.seconds > 0) s_table.clips[fields[0]] = std::move(clip);
			}
			fclose(file);
		}
		file = nullptr;
		if (!fopen_s(&file, "Data\\config\\drivables\\announcer\\rides.txt", "r") && file) {
			while (fgets(line, sizeof line, file)) {
				char* fields[2];
				Split(line, fields, 2);
				if (!fields[1] || !*fields[0]) continue;
				std::string name = fields[1];
				for (char& c : name) c = (char)tolower((unsigned char)c);
				s_rides[name] = fields[0];
			}
			fclose(file);
		}
	}

	static void Summary()
	{
		if (!s_racing) return;
		s_racing = false;
		const Stats& stats = s_director.Totals();
		Log("race announcer: race over, spoken %u, dropped as stale %u, dropped by budget %u, outranked %u, missing clips %u",
			stats.spoken, stats.stale, stats.budget, stats.outranked, stats.missing);
	}

	static void Begin(const Facts& facts)
	{
		Summary();
		LoadTables();
		Names names;
		CourseSlug(facts.course, names.course, sizeof names.course);
		std::string ride = facts.ride ? facts.ride : "";
		for (char& c : ride) c = (char)tolower((unsigned char)c);
		auto found = s_rides.find(ride);
		Copy(names.ride, sizeof names.ride, found != s_rides.end() ? found->second.c_str() : "the_challenger");
		for (unsigned i = 1; i < facts.entrants && i < RaceCore::kRacers; ++i) Slug(facts.racers[i].name, names.drivers[i], sizeof names.drivers[i]);
		s_director.Begin(names, &s_table, GetTickCount());
		s_racing = true;
		s_lengthLogged = false;
		Log("race announcer: %u clips, course %s, ride \"%s\" as %s, level %u volume %.0f%%", (unsigned)s_table.clips.size(),
			names.course, facts.ride, names.ride, s_director.Level(), s_volume * 100);
		for (unsigned i = 1; i < facts.entrants && i < RaceCore::kRacers; ++i)
			Log("race announcer: driver %s as %s%s", facts.racers[i].name, names.drivers[i], s_director.Known(i) ? "" : ", nameless");
	}

	static void Play(const Speech& speech)
	{
		char path[160];
		snprintf(path, sizeof path, "Data\\Sound\\fx\\drivables\\announcer\\%s.wav", speech.clip);
		Sound voice;
		BSAudioManager::Get()->InitSoundPath(voice, path, kFlags2D);
		if (voice.soundKey == 0xFFFFFFFF) {
			Log("race announcer: %s could not open", path);
			return;
		}
		ThisCall<bool>(kSetVolume, &voice, s_volume);
		voice.Play();
		s_voice = voice;
		Log("race announcer: %s (%s)", speech.clip, kLines[speech.line].why);
		auto clip = s_table.clips.find(speech.clip);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || clip == s_table.clips.end() || clip->second.text.empty()) return;
		//the subtitle shows for the handle's length, 0xAD8B30 in ms, or for its text length while that is zero
		if (!s_lengthLogged) Log("race announcer: subtitle length %u ms for a %.2f s clip", ThisCall<UInt32>(kLength, &voice), clip->second.seconds);
		s_lengthLogged = true;
		kQueueSubtitle(clip->second.text.c_str(), voice, pc->position.x, pc->position.y, pc->position.z, pc, false);
	}

	void ReloadSettings(const char* path)
	{
		using namespace RaceSettings;
		const auto &level = kDefinitions[Announcer], &volume = kDefinitions[AnnouncerVolume];
		s_director.SetLevel(Normalize(Announcer, GetPrivateProfileIntA("Race", level.key, level.initial, path)));
		s_volume = Normalize(AnnouncerVolume, GetPrivateProfileIntA("Race", volume.key, volume.initial, path)) * .01f;
		Log("race announcer: %s, volume %.0f%%", kAnnouncerChoices[s_director.Level()], s_volume * 100);
	}

	void Moment(RaceAnnouncerCore::Moment kind, unsigned racer)
	{
		if (s_momentCount < sizeof s_moments / sizeof *s_moments) s_moments[s_momentCount++] = {kind, racer};
	}

	void Update(Facts& facts, bool playing, float dt)
	{
		bool fresh = facts.phase == Phase::Grid && s_phase != Phase::Grid;
		s_phase = facts.phase;
		if (facts.phase == Phase::Idle) {
			Summary();
			s_momentCount = 0;
		}
		if (fresh) Begin(facts);
		if (!playing) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		facts.wetness = RoadWetness::g_amount;
		facts.wet = RoadWetness::Raining() || RoadWetness::g_amount > kWetRoad;
		facts.dark = pc && AutomaticHeadlightsWanted(pc);
		facts.momentCount = s_momentCount;
		for (unsigned i = 0; i < s_momentCount; ++i) {
			facts.moments[i].kind = s_moments[i].kind;
			facts.moments[i].racer = s_moments[i].racer;
		}
		s_momentCount = 0;
		if (s_volume <= 0) return;
		Output out;
		s_director.Update(facts, dt, true, out);
		for (unsigned i = 0; i < out.missingCount; ++i)
			if (s_missing.insert(out.missing[i]).second) Log("race announcer: no clip %s, said nothing", out.missing[i]);
		if (out.speak) Play(out.speech);
	}

	void Reset()
	{
		Summary();
		Silence();
		s_director.Reset();
		s_phase = Phase::Idle;
		s_momentCount = 0;
	}
}
