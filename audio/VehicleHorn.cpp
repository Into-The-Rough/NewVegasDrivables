#include "nvse/GameAPI.h"
#include "nvse/GameSound.h"
#include "VehicleHorn.h"
#include "SoundPlayback.h"
#include "../drivables/Log.h"
#include <cstring>

namespace VehicleHorn
{
	static Sound s_sound, s_blast;
	static unsigned s_vehicle = 0;
	static bool s_down = false;
	constexpr unsigned kReleaseMs = 40;

	void Reset()
	{
		if (s_sound.soundKey != 0xFFFFFFFF) ThisCall<bool>(0xAD88F0, &s_sound);
		s_sound = Sound();
		s_down = false;
		s_vehicle = 0;
	}

	void Silence()
	{
		Reset();
		if (s_blast.soundKey != 0xFFFFFFFF) ThisCall<bool>(0xAD88F0, &s_blast);
		s_blast = Sound();
	}

	void Release()
	{
		if (s_sound.soundKey != 0xFFFFFFFF) {
			Log("horn: release vehicle %08X key %08X", s_vehicle, s_sound.soundKey);
			//native fade-and-release queues its own final stop, including a still-loading sound.
			ThisCall<bool>(0xAD8DA0, &s_sound, kReleaseMs);
			s_sound = Sound();
		}
		s_down = false;
	}

	//a one-shot horn is one voice, a press cuts the blast still sounding
	static void Blast(unsigned vehicle, const char* path, float db)
	{
		char picked[260];
		if (path[strlen(path) - 1] == '\\') {
			if (!Drivables::SoundPlayback::PickFromFolder(path, picked)) return;
			path = picked;
		}
		if (s_blast.soundKey != 0xFFFFFFFF) ThisCall<bool>(0xAD8DA0, &s_blast, kReleaseMs);
		s_blast = Sound();
		Drivables::SoundPlayback::StartCue(s_blast, path, db, false);
		Log("horn: blast vehicle %08X key %08X %s at %.1f dB", vehicle, s_blast.soundKey, path, db);
	}

	bool Press(unsigned vehicle, const char* loopPath, const char* blastPath, float db)
	{
		if (s_vehicle != vehicle) Silence();
		s_vehicle = vehicle;
		if (s_down) return false;
		s_down = true;
		if (loopPath && *loopPath) {
			Drivables::SoundPlayback::StartCueLoop(s_sound, loopPath, db);
			Log("horn: press vehicle %08X key %08X loop %s at %.1f dB", vehicle, s_sound.soundKey, loopPath, db);
		}
		if (!Looping() && blastPath && *blastPath) Blast(vehicle, blastPath, db);
		return true;
	}

	bool Looping() { return s_sound.soundKey != 0xFFFFFFFF; }
}
