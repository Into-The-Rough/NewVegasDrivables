#include "../audio/VehicleAudioRouter.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace VehicleAudio;

namespace {
	struct Device {
		float gain[kDeviceSlots] = {};
		const char* sample[kDeviceSlots] = {};
		bool delay = false;

		float Gain(const char* path) const
		{
			for (int slot = 0; slot < kMaxVoices; ++slot)
				if (sample[slot] && std::strcmp(sample[slot], path) == 0) return gain[slot];
			return 0;
		}

		AudioDevice Bind()
		{
			AudioDevice device;
			device.context = this;
			device.acquire = [](void* ctx, int slot, const char* path, bool) {
				static_cast<Device*>(ctx)->sample[slot] = path;
				return true;
			};
			device.isPlaying = [](void* ctx, int slot) {
				auto& d = *static_cast<Device*>(ctx);
				return d.sample[slot] && (!d.delay || std::strcmp(d.sample[slot], "high") != 0);
			};
			device.setGain = [](void* ctx, int slot, float gain) {
				static_cast<Device*>(ctx)->gain[slot] = gain;
			};
			device.stop = [](void* ctx, int slot) {
				auto& d = *static_cast<Device*>(ctx);
				assert(d.gain[slot] == 0);
				d.sample[slot] = nullptr;
			};
			return device;
		}
	};

	void Run(float dt, bool load, bool delayed, bool switchNodes)
	{
		Profile profile;
		profile.switchNodes = switchNodes;
		profile.busTrimDb = 0;
		profile.rpmSmoothing = 0;
		profile.loadSmoothing = 0;
		profile.loadCrossfadeWidth = 0.35f;
		profile.banks[kBank_EngineOn] = {{1000, 1, "low"}, {2000, 1, "high"}};
		profile.banks[kBank_EngineOff] = {{1000, 1, "coast"}, {2000, 1, "coast_high"}};

		Device device;
		VoiceRouter router;
		router.Configure(device.Bind());
		Mixer mixer;
		mixer.Begin(&profile, false);
		Controls c;
		c.dt = dt;
		c.rpm = 1000;
		c.throttle = c.torqueNorm = 1;
		c.gateByPlaying = true;
		Frame frame;
		auto tick = [&]() {
			router.RefreshPlaying();
			c.playingMask = router.PlayingMask();
			mixer.Update(c, frame);
			router.Apply(frame, 1, dt);
		};
		for (int i = 0; i < 60; ++i) tick();
		assert(device.Gain("low") == 1);
		device.delay = delayed;
		if (load) c.throttle = c.torqueNorm = 0;
		else c.rpm = 2000;
		for (int i = 0; i < 40; ++i) {
			if (i == 4) device.delay = false;
			float previous[kMaxVoices];
			std::memcpy(previous, device.gain, sizeof(previous));
			tick();
			float total = 0;
			for (int slot = 0; slot < kMaxVoices; ++slot) {
				assert(std::fabs(device.gain[slot] - previous[slot]) <= (load ? 0.251f : 0.334f));
				total += device.gain[slot];
			}
			assert(std::fabs(total - 1) < 0.06f);
			if (delayed && i < 4) assert(device.Gain("low") == 1 && device.Gain("high") == 0);
			if (load && i == 18) assert(device.Gain("coast") == 1);
			if (load && i == 19) c.throttle = c.torqueNorm = 1;
		}
		assert(device.Gain(load ? "low" : "high") == 1);
		assert(router.AudibleCuts() == 0);
	}
}

int main()
{
	for (float dt : {0.1f, 1.f / 30, 1.f / 60, 1.f / 144}) {
		Run(dt, false, false, true);
		Run(dt, false, true, true);
		Run(dt, true, false, true);
		Run(dt, true, false, false);
	}
	std::puts("PASS engine loop swaps, delayed playback and throttle reversals");
}
