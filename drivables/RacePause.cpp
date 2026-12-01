#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "drivables/RacePause.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::RacePause
{
	constexpr UInt32 kSetTimeMultiplier = 0xAA4DB0;
	constexpr UInt32 kTimeMultiplierCurrent = 0x11AC3A0, kTimeMultiplierTarget = 0x11AC3A4;
	constexpr float kTolerance = 0.0001f;
	//never zero, the engine rescales the frame delta by dividing through the previous multiplier
	constexpr float kHeld = 0.02f;

	static bool s_owned = false;

	static void Set(float scale) { ThisCall<void>(kSetTimeMultiplier, TimeGlobal::Get(), scale, (char)1); }

	bool Holding() { return s_owned; }

	void Update(bool wanted)
	{
		float current = *(float*)kTimeMultiplierCurrent, target = *(float*)kTimeMultiplierTarget;
		if (s_owned) {
			//a clock someone else changed is theirs, it is only put back while it still reads ours
			bool ours = std::fabs(target - kHeld) < kTolerance;
			if (wanted && ours) return;
			s_owned = false;
			if (ours) Set(1.0f);
			Log("race pause: time %s", ours ? "restored" : "yielded");
			return;
		}
		if (!wanted || !std::isfinite(current) || !std::isfinite(target)
			|| std::fabs(current - 1.0f) >= kTolerance || std::fabs(target - 1.0f) >= kTolerance) return;
		s_owned = true;
		Set(kHeld);
		Log("race pause: time held at %.2f", kHeld);
	}
}
