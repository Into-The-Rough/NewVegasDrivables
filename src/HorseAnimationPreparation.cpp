#include "nvse/GameAPI.h"
#include "nvse/GameTasks.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/HorseLife.h"
#include "drivables/HorseMotion.h"
#include "HorseAnimationPreparation.h"
#include "drivables/Log.h"

namespace HorseAnimationPreparation {
	static bool s_available = false, s_busy = false, s_pending = false, s_motionFirst = false;
	static uint32_t s_depth = 0;
	static uint64_t s_profiles = UINT64_MAX;
	static LARGE_INTEGER s_frequency = {};

	struct Timing {
		uint32_t count = 0;
		int64_t total = 0, peak = 0;
	};

	static Timing s_timings[static_cast<unsigned>(Stage::Count)];

	Work::Work() : acquired(s_available && !s_busy)
	{
		if (acquired) {
			s_available = false;
			s_busy = true;
		}
	}

	Work::~Work()
	{
		if (acquired) s_busy = false;
	}

	Timer::Timer(Stage value) : stage(value)
	{
		LARGE_INTEGER now = {};
		if (s_frequency.QuadPart && QueryPerformanceCounter(&now)) start = now.QuadPart;
	}

	Timer::~Timer()
	{
		auto& timing = s_timings[static_cast<unsigned>(stage)];
		++timing.count;
		LARGE_INTEGER now = {};
		if (!start || !QueryPerformanceCounter(&now) || now.QuadPart < start) return;
		int64_t elapsed = now.QuadPart - start;
		timing.total += elapsed;
		if (elapsed > timing.peak) timing.peak = elapsed;
	}

	void Report()
	{
		static const char* const names[] = {"load", "validate", "clone", "bind", "activate"};
		for (unsigned i = 0; i < static_cast<unsigned>(Stage::Count); ++i) {
			const auto& timing = s_timings[i];
			if (!timing.count) continue;
			double scale = s_frequency.QuadPart ? 1000.0 / s_frequency.QuadPart : 0;
			Log("horse preparation: %s %u calls total %.3f ms peak %.3f ms", names[i],
				timing.count, timing.total * scale, timing.peak * scale);
		}
	}

	void BeginFrame()
	{
		if (s_depth++) return;
		if (s_busy) return;
		s_available = true;
		uint64_t generation = Drivables::VehicleProfiles::LifetimeGeneration();
		if (s_profiles == generation) return;
		s_profiles = generation;
		if (!s_frequency.QuadPart) QueryPerformanceFrequency(&s_frequency);
		bool motion = false, life = false, balance = false;
		for (const auto& profile : Drivables::VehicleProfiles::Entries()) {
			const auto& config = profile.cfg;
			if (!config.livingMount || !config.mountRiderAnim || !config.mountRiderPhaseCarry) continue;
			motion = true;
			if (config.mountLife) {
				life = true;
				balance = balance || !config.mountRiderInertia;
			}
		}
		if (motion) HorseMotion::RequestSources();
		if (life) HorseLife::RequestSources(!balance);
		s_pending = motion || life;
	}

	void FinishFrame()
	{
		if (!s_depth || --s_depth) return;
		if (s_busy) return;
		bool pending;
		if (s_motionFirst) {
			pending = HorseMotion::PrepareSource();
			pending = HorseLife::PrepareSource() || pending;
		} else {
			pending = HorseLife::PrepareSource();
			pending = HorseMotion::PrepareSource() || pending;
		}
		s_motionFirst = !s_motionFirst;
		if (s_pending && !pending) {
			Log("horse preparation: requested sources complete");
			Report();
		}
		s_pending = pending;
		s_available = false;
	}

	void CancelFrame()
	{
		s_available = false;
	}

	void ReleaseSource(ModelLoader* loader, const char* path)
	{
		//loadkf acquires the model use at +0x10, native release also handles cache eviction
		ThisCall(0x445370, loader, path, true);
	}
}
