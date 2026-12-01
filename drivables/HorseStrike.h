#pragma once

//a ride striking a horse: a free horse goes down like a pedestrian, the player's ridden
//horse crashes or stumbles through its own fall, a horse held by a ride, tether or care
//is pushed on its feet
namespace Drivables::HorseStrike {
	enum Outcome {
		kNotHorse,
		kKnockDown,
		kRiddenFall,
		kOnFeet
	};

	struct Facts {
		bool horse = false, riddenByPlayer = false, ride = false, tethered = false, cared = false;
		bool knock = false;
	};

	inline Outcome Decide(const Facts& f)
	{
		if (!f.horse) return kNotHorse;
		if (f.riddenByPlayer) return kRiddenFall;
		return f.knock && !f.ride && !f.tethered && !f.cared ? kKnockDown : kOnFeet;
	}

	inline bool Interacts(Outcome outcome, bool interact, bool ragdoll)
	{
		return interact && ragdoll && (outcome == kNotHorse || outcome == kKnockDown);
	}
}
