#include "../audio/VehicleAudioMixer.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>

namespace {
	void CheckRejectedSettings()
	{
		for (const char* settings : {"fMidrangeLift=0.1", "fNodeSwitchFraction=0.6",
				 "sNodeBlend=switch\nfNodeSwitchFraction=0.5", "sNodeBlend=switch\nfNodeSwitchFraction=1",
				 "fSourceIdleRPM=2300\nfSourceRedlineRPM=11000\nfPhysicalIdleRPM=1300\nfPhysicalRedlineRPM=10500\nfMidrangeLift=0.21"}) {
			std::string text = "[AudioProfile.test]\nsVehicleProfile=Vehicle4\nengine.on.count=1\n"
							   "engine.on.0=2300|Data\\Sound\\fx\\test.wav|1\n";
			VehicleAudio::ParseResult parsed;
			VehicleAudio::ParseProfileText((text + settings + "\n").c_str(), parsed);
			assert(parsed.profiles.empty() && parsed.rejected.size() == 1);
			const auto& reason = parsed.rejected.front().reason;
			assert(reason == "midrange-lift-invalid" || reason == "node-switch-fraction-invalid");
		}
	}

	void CheckPitchRise()
	{
		for (const char* settings : {"fPitchRise=0.25", "fPitchRise=0.6\nfPitchRiseEndRPM=5000",
				 "fPitchRise=.25\nfPitchRiseStartRPM=5000\nfPitchRiseEndRPM=4500"}) {
			std::string text = "[AudioProfile.test]\nsVehicleProfile=Vehicle4\nengine.on.count=1\n"
							   "engine.on.0=2300|Data\\Sound\\fx\\test.wav|1\n";
			VehicleAudio::ParseResult parsed;
			VehicleAudio::ParseProfileText((text + settings + "\n").c_str(), parsed);
			assert(parsed.profiles.empty() && parsed.rejected.size() == 1);
			assert(parsed.rejected.front().reason == "pitch-rise-invalid");
		}
	}

	void CheckMap(const VehicleAudio::Profile& profile)
	{
		float span = profile.physicalRedlineRPM - profile.physicalIdleRPM;
		float sourceSpan = profile.sourceRedlineRPM - profile.sourceIdleRPM;
		float last = 0;
		for (int i = 0; i <= 1000; ++i) {
			float fraction = i / 1000.0f;
			float rpm = VehicleAudio::MapSourceRPM(profile, profile.physicalIdleRPM + fraction * span);
			assert(rpm > last);
			if (i <= 200 || i == 1000 || profile.midrangeLift == 0)
				assert(std::fabs(rpm - (profile.sourceIdleRPM + fraction * sourceSpan)) < .01f);
			last = rpm;
		}
	}

	void CheckPull(const VehicleAudio::Profile& profile, float entry, float target, float landing,
		const char* recording, int hz)
	{
		VehicleAudio::Mixer mixer;
		mixer.Begin(&profile, false, false, false);
		VehicleAudio::Controls input;
		input.dt = 1.0f / hz;
		input.throttle = input.torqueNorm = 1;
		input.shiftDuration = .16f;
		input.shiftTargetRPM = target;
		input.pendingGear = 2;
		float idle = profile.physicalIdleRPM;
		float peak = 0;
		for (int i = -2 * hz; i <= 2 * hz; ++i) {
			float time = i * input.dt;
			input.shiftStarted = i == 0;
			input.shiftActive = input.shiftTargetValid = i >= 0 && time < input.shiftDuration;
			input.shiftProgress = input.shiftActive ? time / input.shiftDuration : 1;
			input.gear = time < input.shiftDuration ? 1 : 2;
			if (i < 0) {
				input.rpm = entry + (entry - idle) * time / 2;
			} else if (input.shiftActive) {
				input.rpm = entry + (landing - entry) * input.shiftProgress;
			} else {
				input.throttle = input.torqueNorm = 0;
				input.rpm = idle + (landing - idle) * std::fmax(0.0f, 1 - (time - input.shiftDuration));
			}
			VehicleAudio::Frame output;
			mixer.Update(input, output);
			float total = 0;
			float expected = 0;
			for (const auto& voice : output.voices) {
				if (!voice.active || !voice.path || voice.gain <= 0) continue;
				assert(voice.speed >= profile.pitchMin && voice.speed <= profile.pitchMax);
				total += voice.gain;
				if (i == -1 && std::strstr(voice.path, recording)) {
					expected += voice.gain;
					if (profile.pitchRise > 0) {
						float rpm = mixer.SmoothedRPM();
						float t = std::fmin(1.0f, (rpm - 3300) / 4600);
						float reference = std::strstr(recording, "8000") ? 8000.0f : 9500.0f;
						assert(std::fabs(voice.speed * reference - rpm * (1 + .25f * t * t * (3 - 2 * t))) < .01f);
					}
				}
				if (i == 2 * hz && profile.idleSample == voice.path) expected += voice.gain;
			}
			if (time > -1.75f) assert(total > .05f);
			if (i == -1 || i == 2 * hz) assert(expected > total * .5f);
			if (i == -1) peak = mixer.SmoothedRPM();
			if (input.shiftActive && input.shiftProgress >= .7f) assert(mixer.SmoothedRPM() < peak);
		}
		assert(mixer.ShiftClamps() == 0);
	}

	void CheckTuning(const VehicleAudio::ParseResult& parsed)
	{
		const auto* road = VehicleAudio::FindProfile(parsed.profiles, "motorcycle");
		const auto* enduro = VehicleAudio::FindProfile(parsed.profiles, "shuriken");
		const auto* scrambler = VehicleAudio::FindProfile(parsed.profiles, "scrambler");
		const auto* tank = VehicleAudio::FindProfile(parsed.profiles, "commonwealth_hetzer");
		assert(road && enduro && scrambler && tank);
		assert(scrambler->midrangeLift == .12f && scrambler->nodeSwitchFraction == 0);
		float mid = scrambler->sourceIdleRPM + .72f * (scrambler->sourceRedlineRPM - scrambler->sourceIdleRPM);
		assert(std::fabs(VehicleAudio::MapSourceRPM(*scrambler, 6000) - mid) < .01f);
		assert(tank->pitchRise == .10f && tank->pitchRiseStartRPM == 840 && tank->pitchRiseEndRPM == 2408);
		CheckPitchRise();
		assert(road->pitchRise == .25f && road->pitchRiseStartRPM == 3300 && road->pitchRiseEndRPM == 7900);
		for (const auto& profile : parsed.profiles) {
			if (&profile != road && &profile != tank) assert(profile.pitchRise == 0);
			if (&profile != road && &profile != enduro && &profile != scrambler)
				assert(profile.midrangeLift == 0 && profile.nodeSwitchFraction == 0);
			if (profile.MapsRPM()) CheckMap(profile);
		}
		for (int hz : {30, 60, 75, 120}) {
			CheckPull(*road, 6055, 4168, 5390, "rpm_8000_on.wav", hz);
			CheckPull(*road, 6994, 5041, 6591, "rpm_9500_on.wav", hz);
			CheckPull(*enduro, 6249, 4281, 5594, "med_high_on.wav", hz);
			CheckPull(*scrambler, 6659, 4620, 6130, "med_high_on.wav", hz);
		}
		std::cout << "bike audio: monotonic pitch, pull, shift and idle return passed\n";
	}
}

int main()
{
	VehicleAudio::ParseResult parsed;
	assert(VehicleAudio::ParseProfileFile("config/NewVegasDrivablesAudio.ini", parsed));
	assert(parsed.rejected.empty() && parsed.unknownKeys == 0);
	CheckRejectedSettings();
	CheckTuning(parsed);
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
