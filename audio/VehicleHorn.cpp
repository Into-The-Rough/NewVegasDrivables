#include "nvse/GameAPI.h"
#include "nvse/GameSound.h"
#include "VehicleHorn.h"
#include "SoundPlayback.h"
#include "../drivables/Log.h"

namespace VehicleHorn
{
	static Sound s_sound;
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

	bool Press(unsigned vehicle, const char* loopPath, float loopDb)
	{
		if (s_vehicle != vehicle) Reset();
		s_vehicle = vehicle;
		if (s_down) return false;
		s_down = true;
		if (loopPath && *loopPath) {
			Drivables::SoundPlayback::StartCueLoop(s_sound, loopPath, loopDb);
			Log("horn: press vehicle %08X key %08X loop %s at %.1f dB", vehicle, s_sound.soundKey, loopPath, loopDb);
		}
		return true;
	}

	bool Looping() { return s_sound.soundKey != 0xFFFFFFFF; }
}
