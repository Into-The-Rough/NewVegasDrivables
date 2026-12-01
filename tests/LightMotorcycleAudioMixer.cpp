#include "../audio/VehicleAudioMixer.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>

int main()
{
	VehicleAudio::ParseResult parsed;
	assert(VehicleAudio::ParseProfileFile("config/NewVegasDrivablesAudio.ini", parsed));
	assert(parsed.rejected.empty() && parsed.unknownKeys == 0);
	for (const char* name : {"shuriken", "scrambler"}) {
		auto* profile = VehicleAudio::FindProfile(parsed.profiles, name);
		assert(profile && profile->physicalIdleRPM == 1500 && profile->physicalRedlineRPM == 9000);
		assert(profile->banks[VehicleAudio::kBank_EngineOff].size() == 8);
		assert(profile->banks[VehicleAudio::kBank_EngineOn].size() == 8);
		VehicleAudio::Mixer mixer;
		mixer.Begin(profile, false, false, false);
		std::ofstream schedule(std::string("build/light_bike_donors/") + name + "-voices.csv");
		schedule << "frame,slot,path,gain,pitch\n";
		for (int frame = 0; frame < 1200; ++frame) {
			float t = frame / 50.0f;
			float fraction = t < 3 ? 0 : t < 11 ? (t - 3) / 8
				: t < 14                        ? 1
				: t < 22                        ? (22 - t) / 8
												: 0;
			VehicleAudio::Controls input;
			input.dt = .02f;
			input.rpm = 1500 + 7500 * fraction;
			input.throttle = t >= 3 && t < 14 ? 1 : 0;
			input.torqueNorm = input.throttle;
			VehicleAudio::Frame output;
			mixer.Update(input, output);
			float total = 0;
			for (int slot = 0; slot < VehicleAudio::kMaxVoices; ++slot) {
				const auto& voice = output.voices[slot];
				if (!voice.active || !voice.path || voice.gain <= 0) continue;
				assert(std::isfinite(voice.gain) && voice.gain <= 1);
				assert(voice.speed >= profile->pitchMin - .001f && voice.speed <= profile->pitchMax + .001f);
				assert(std::string(voice.path).find(std::string("\\") + name + "\\engine\\") != std::string::npos);
				total += voice.gain;
				schedule << frame << ',' << slot << ',' << voice.path << ',' << voice.gain << ',' << voice.speed << '\n';
			}
			if (frame > 20) assert(total > .05f);
		}
		std::cout << name << ": production parser/mixer, bounded pitch/gain, separate donor paths, no silent gaps passed\n";
	}
}
