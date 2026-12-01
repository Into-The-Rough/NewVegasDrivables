#pragma once
#include "RaceCore.h"

namespace RaceMount
{
	constexpr float kRemountSeconds=25;
	struct Energy { bool resting=false; };
	struct Reins { float forward=0, brake=0; bool boost=false; };
	inline Reins SpeedReins(const RaceCore::Command& cmd, float scale, float run, float top)
	{
		Reins reins; reins.brake=cmd.brake;
		if (cmd.pace<=0 || cmd.reverse>0 || !(top>0)) return reins;
		float wanted=cmd.pace*scale*RaceCore::kUnits;
		reins.boost=run>0 && wanted>run;
		float limit=reins.boost || run<=0 ? top : run;
		reins.forward=RaceCore::Clamp(wanted/limit,0,1);
		//livingmount approaches the requested speed itself; any brake instead requests a full stop.
		reins.brake=0;
		return reins;
	}
	//the stamina fraction is the bank's reading, negative until something has read it.
	//recover below the free gait and keep the sprint rein for the run to the line.
	inline float PaceScale(Energy& energy, float fraction, const RaceCore::Personality& p,
		bool finish, float sprintScale, float trotScale)
	{
		if (!std::isfinite(fraction) || fraction<0) return 1;
		if (finish && fraction>.15f) return sprintScale;
		float rest=.22f+.13f*(1-RaceCore::Clamp(p.aggression,0,1));
		float resume=.45f+.1f*RaceCore::Clamp(p.composure,0,1);
		if (!energy.resting && fraction<rest) energy.resting=true;
		else if (energy.resting && fraction>resume) energy.resting=false;
		return energy.resting ? trotScale : 1;
	}
}
