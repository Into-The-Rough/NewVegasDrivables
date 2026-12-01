#include "nvse/GameSound.h"
#include "drivables/FlatTyreFeel.h"
#include "drivables/Config.h"
#include "audio/LoopApi.h"
#include "dynamics/FlatTyre.h"
#include <cmath>

namespace Drivables::FlatTyreFeel
{
	constexpr float kFlatThreshold = 0.5f;
	constexpr float kFullSpeed = FlatTyre::kPullFullSpeed;
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kLoopFlapsPerSecond = 2.0f;	//flaps per second in the loop sample at 100 percent pitch
	constexpr float kLoopFloorDb = -30.0f;
	static SoundHandle s_loop;

	static float Flatness(const float* deflate, int wheel)
	{
		float flat = deflate[wheel];
		return !std::isfinite(flat) || flat <= 0 ? 0 : flat >= 1 ? 1 : flat;
	}

	static void StopLoop()
	{
		if (s_loop.soundKey == 0xFFFFFFFF) return;
		StopLoopHandle(s_loop);
		s_loop = SoundHandle();
	}

	bool Flat(const float* deflate)
	{
		for (int w = 0; w < 6; w++)
			if (Flatness(deflate, w) >= kFlatThreshold) return true;
		return false;
	}

	float Pull(const Config& c, const Frame& f)
	{
		if (f.airborne || f.aiDriving) return 0;
		return FlatTyre::PullSteer(f.deflate, f.speed, c.flatPullG, f.limitG);
	}

	float RollingMultiplier(const Config& c, const float* deflate)
	{
		if (c.flatDrag <= 0) return 1;
		float total = 0;
		for (int w = 0; w < 6; w++) total += Flatness(deflate, w);
		return 1 + c.flatDrag * total;
	}

	void Update(const Config& c, const Frame& f)
	{
		if (!f.playerRide) return;
		float worst = 0;
		int worstWheel = -1;
		for (int w = 0; w < 6; w++) {
			float flat = Flatness(f.deflate, w);
			if (flat > worst) { worst = flat; worstWheel = w; }
		}
		float speed = std::isfinite(f.speed) ? std::fabs(f.speed) : 0;
		if (worst < kFlatThreshold || speed < 0.5f) {
			StopLoop();
			return;
		}
		float radius = (worstWheel < 2 ? c.wheelRadF : c.wheelRadR) / kUnitsPerMetre;
		float revolutions = radius > 0.05f ? speed / (6.2831853f * radius) : 0;
		float pace = speed / kFullSpeed;
		if (pace > 1) pace = 1;
		if (SoundDisabled(c.sndFlatLoop)) return;
		if (s_loop.soundKey == 0xFFFFFFFF) StartLoopFile(&s_loop, c.sndFlatLoop, 0);
		if (s_loop.soundKey == 0xFFFFFFFF) return;
		//the loop sits under the engine: it rises from the floor with pace up to the configured level
		float db = c.flatLoopDb + (kLoopFloorDb - c.flatLoopDb) * (1 - pace) + 20.0f * std::log10(worst);
		SetLoopVolDb(s_loop, db < kLoopFloorDb ? kLoopFloorDb : db > c.flatLoopDb ? c.flatLoopDb : db);
		float pitch = revolutions / kLoopFlapsPerSecond * 100.0f;
		//the loop pitch is an offset from the sample's own rate
		SetLoopPitchPct(s_loop, (pitch < 40 ? 40 : pitch > 300 ? 300
															   : pitch)
				- 100.0f);
	}

	void Release()
	{
		StopLoop();
	}
}
