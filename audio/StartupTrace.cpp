#include "nvse/GameAPI.h"
#include "nvse/GameSound.h"
#include "StartupTrace.h"
#include "../drivables/Log.h"
#include <cmath>

namespace StartupTrace
{
	constexpr unsigned kWindowMs = 8000;
	constexpr unsigned kPollMs = 20;
	constexpr unsigned kCapacity = 24;
	struct Voice
	{
		unsigned key = 0xFFFFFFFF, queued = 0, gains = 0, gainLogs = 0;
		float gain = 1;
		bool seen = false, playing = false, warned = false, stopped = false;
	};
	static Voice s_voices[kCapacity];
	static unsigned s_count = 0, s_begin = 0, s_poll = 0, s_vehicle = 0;
	static unsigned s_context = 0xFFFFFFFF;
	static bool s_active = false, s_full = false;
	struct BackfireVoice
	{
		unsigned key = 0xFFFFFFFF, vehicle = 0, queued = 0, began = 0;
		bool bang = false, seen = false, playing = false;
	};
	constexpr unsigned kBackfireCapacity = 12;
	constexpr unsigned kBackfireTimeoutMs = 10000;
	static BackfireVoice s_backfires[kBackfireCapacity];
	static unsigned s_backfireNext = 0, s_backfirePoll = 0;

	void ClearBackfires()
	{
		for (auto& voice : s_backfires) voice = {};
		s_backfireNext = s_backfirePoll = 0;
	}

	void Backfire(unsigned key, unsigned vehicle, bool bang, bool accepted, float gain, bool spatial)
	{
#if DRIVABLES_BUILD_MODE == 2
		return;
#endif
		Log("backfire audio: %s key %08X vehicle %08X queued %u gain %.3f spatial %u tick %u",
			bang ? "bang" : "pop", key, vehicle, accepted, gain, spatial, GetTickCount());
		if (!accepted || key == 0xFFFFFFFF) return;
		BackfireVoice* slot = nullptr;
		for (auto& voice : s_backfires)
			if (voice.key == 0xFFFFFFFF) { slot = &voice; break; }
		if (!slot) {
			slot = &s_backfires[s_backfireNext++ % kBackfireCapacity];
			Log("backfire audio: trace replaced key %08X (sound left running)", slot->key);
		}
		*slot = {};
		slot->key = key;
		slot->vehicle = vehicle;
		slot->bang = bang;
		slot->queued = GetTickCount();
	}

	static void PollBackfires(unsigned menuMode, bool pipBoy)
	{
		unsigned now = GetTickCount();
		if (now - s_backfirePoll < kPollMs) return;
		s_backfirePoll = now;
		if (!BSWin32Audio::Get()) return;
		for (auto& voice : s_backfires) {
			if (voice.key == 0xFFFFFFFF) continue;
			Sound sound;
			sound.soundKey = voice.key;
			bool playing = sound.IsPlaying();
			if (playing != voice.playing) {
				if (playing && !voice.seen) voice.began = now;
				Log("backfire audio: %s key %08X vehicle %08X %s age %ums since-start %ums menu %u pip %u",
					voice.bang ? "bang" : "pop", voice.key, voice.vehicle,
					playing ? "playing" : "not-playing", now - voice.queued,
					voice.seen || playing ? now - voice.began : 0, menuMode, pipBoy);
				voice.playing = playing;
				voice.seen |= playing;
			}
			//play queues asynchronously; false before the first true is still pending.
			if (voice.seen && !playing && menuMode == 1 && !pipBoy) voice = {};
			else if (now - voice.queued >= kBackfireTimeoutMs) {
				Log("backfire audio: trace expired key %08X observed %u playing %u (sound untouched)",
					voice.key, voice.seen, playing);
				voice = {};
			}
		}
	}

	bool Active() { return s_active; }

	static Voice* Find(unsigned key)
	{
		if (!s_active || key == 0xFFFFFFFF) return nullptr;
		for (unsigned i = 0; i < s_count; ++i)
			if (s_voices[i].key == key) return &s_voices[i];
		return nullptr;
	}

	void End(const char* reason)
	{
		if (!s_active) return;
		unsigned elapsed = GetTickCount() - s_begin;
		for (unsigned i = 0; i < s_count; ++i) {
			const Voice& v = s_voices[i];
			Log("audio-start: +%ums summary key %08X observed %u playing %u stop-request %u gain %.3f submissions %u",
				elapsed, v.key, v.seen, v.playing, v.stopped, v.gain, v.gains);
		}
		Log("audio-start: +%ums end vehicle %08X (%s)", elapsed, s_vehicle, reason);
		s_active = false;
	}

	void Begin(unsigned vehicle, bool resume)
	{
#if DRIVABLES_BUILD_MODE == 2
		return;
#endif
		End("next session");
		s_count = 0;
		s_vehicle = vehicle;
		s_begin = s_poll = GetTickCount();
		s_context = 0xFFFFFFFF;
		s_active = true;
		s_full = false;
		Log("audio-start: +0ms begin vehicle %08X %s tick %u", vehicle,
			resume ? "save-resume" : "entry/ignition", s_begin);
	}

	void Mark(const char* event)
	{
		if (s_active) Log("audio-start: +%ums %s", GetTickCount() - s_begin, event);
	}

	void Track(unsigned key, const char* path, const char* kind, float gain)
	{
		if (!s_active) return;
		unsigned now = GetTickCount();
		if (now - s_begin >= kWindowMs) { End("window elapsed"); return; }
		Log("audio-start: +%ums acquire %s key %08X gain %.3f path %s",
			now - s_begin, kind, key, gain, path ? path : "none");
		if (key == 0xFFFFFFFF || Find(key)) return;
		if (s_count == kCapacity) {
			if (!s_full) Mark("voice tracking capacity reached");
			s_full = true;
			return;
		}
		Voice& v = s_voices[s_count++];
		v = Voice();
		v.key = key;
		v.queued = now;
		v.gain = gain;
	}

	void Gain(unsigned key, float gain)
	{
		Voice* v = Find(key);
		if (!v || !std::isfinite(gain)) return;
		++v->gains;
		if (v->gainLogs < 12 && (v->gains == 1 || (v->gain <= 0.0001f) != (gain <= 0.0001f)
			|| (int)(v->gain * 4) != (int)(gain * 4))) {
			Log("audio-start: +%ums gain key %08X %.3f -> %.3f queued",
				GetTickCount() - s_begin, key, v->gain, gain);
			++v->gainLogs;
		}
		v->gain = gain;
	}

	void Event(unsigned key, const char* event, bool stop)
	{
		Voice* v = Find(key);
		if (!v) return;
		v->stopped |= stop;
		Log("audio-start: +%ums %s key %08X observed %u gain %.3f age %ums",
			GetTickCount() - s_begin, event, key, v->seen, v->gain,
			GetTickCount() - v->queued);
	}

	void Tick(bool driving, unsigned menuMode, bool pipBoy, unsigned mountPhase,
		bool engineOn, float ignitionTimer)
	{
#if DRIVABLES_BUILD_MODE == 2
		return;
#endif
		PollBackfires(menuMode, pipBoy);
		if (!s_active) return;
		unsigned now = GetTickCount();
		if (now - s_begin >= kWindowMs) { End("window elapsed"); return; }
		unsigned context = (menuMode << 16) | (mountPhase << 3)
			| (driving ? 1u : 0u) | (pipBoy ? 2u : 0u) | (engineOn ? 4u : 0u);
		if (context != s_context) {
			Log("audio-start: +%ums context driving %u menu-mode %u pip-boy %u mount %u engine %u ignition %.3f",
				now - s_begin, driving, menuMode, pipBoy, mountPhase, engineOn, ignitionTimer);
			s_context = context;
		}
		if (now - s_poll < kPollMs) return;
		s_poll = now;
		if (!BSWin32Audio::Get()) return;
		for (unsigned i = 0; i < s_count; ++i) {
			Voice& v = s_voices[i];
			if (v.stopped && !v.playing) continue;
			//query by id with the sdk's zero success byte; local handle state cannot prove playback.
			Sound sound;
			sound.soundKey = v.key;
			bool playing = sound.IsPlaying();
			if (playing != v.playing) {
				Log("audio-start: +%ums %s key %08X age %ums gain %.3f",
					now - s_begin, playing ? (v.seen ? "playing again" : "first playing") : "not playing",
					v.key, now - v.queued, v.gain);
				v.playing = playing;
				v.seen |= playing;
			}
			if (!v.seen && !v.warned && now - v.queued >= 1000) {
				Log("audio-start: +%ums still pending key %08X age %ums", now - s_begin, v.key, now - v.queued);
				v.warned = true;
			}
		}
	}
}
