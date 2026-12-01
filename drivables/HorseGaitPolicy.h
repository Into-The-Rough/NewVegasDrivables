#pragma once
#include "drivables/Config.h"

//the gait ladder's rungs. each rung sits above its clip's authored speed so the legs
//move a little quicker than the bake, held under the next gait's threshold so the
//clip never flickers. forward alone rides the canter, faster than the courier on foot
namespace HorseGaitPolicy
{
	constexpr unsigned kRungs = 4, kDefaultRung = 2;
	constexpr float kPush = 1.2f, kThresholdGap = 10.0f;

	inline float Rung(float clip, float nextThreshold)
	{
		float cap = clip > 0 ? clip * kPush : 0;
		if (nextThreshold > 0 && cap > nextThreshold - kThresholdGap) cap = nextThreshold - kThresholdGap;
		return cap > 0 ? cap : clip;
	}

	inline void Caps(const Drivables::Config& c, float caps[kRungs])
	{
		caps[0] = c.animSpeedBase;
		caps[1] = Rung(c.mountRunAnimSpeed, c.mountCanterThreshold);
		caps[2] = Rung(c.mountCanterAnimSpeed, c.mountGallopThreshold);
		caps[3] = Rung(c.mountGallopAnimSpeed, c.mountSprintThreshold);
	}

	inline bool Enabled(const Drivables::Config& c, bool ladder)
	{
		return ladder && c.mountCanterAnimSpeed > 0 && c.mountGallopAnimSpeed > 0;
	}

	//the run clip's speed, or the top speed when the profile has no run gait
	inline float NormalTop(const Drivables::Config& c)
	{
		bool run = c.mountRunAnimSpeed > 0 && c.mountRunThreshold > 0 && c.mountRunThreshold < c.topSpeed;
		return run && c.mountRunAnimSpeed < c.topSpeed ? c.mountRunAnimSpeed : c.topSpeed;
	}

	//with the ladder the canter is the free gait, only the gallop and the sprint strain
	inline bool LadderActive(const Drivables::Config& c, bool ladder)
	{
		float caps[kRungs];
		Caps(c, caps);
		return Enabled(c, ladder) && caps[2] > NormalTop(c) && caps[2] < c.topSpeed;
	}

	//fastest units per second a horse holds before the stamina counts the rein a sprint
	inline float FreeTop(const Drivables::Config& c, bool ladder)
	{
		float caps[kRungs];
		Caps(c, caps);
		return LadderActive(c, ladder) ? caps[2] : NormalTop(c);
	}

	//m/s an ai ride cruises at on this rung, or the nearest rung below it the profile has,
	//held to the free top while stamina counts so the ride never asks for a sprint
	inline float CruiseMS(const Drivables::Config& c, unsigned rung, bool ladder)
	{
		if (rung >= kRungs) return 0;
		float caps[kRungs];
		Caps(c, caps);
		while (rung > 0 && !(caps[rung] > 0)) rung--;
		float cap = caps[rung];
		float free = FreeTop(c, ladder);
		if (c.mountStamina && free > 0 && cap > free) cap = free;
		return cap > 0 ? cap / 70.0f : 0;
	}
}
