#pragma once

namespace Drivables::JourneyPackages
{
	enum class Kind { Travel, Activity, Hold };
	//busy: the engine put one of its own created packages on the rider, it ends on its own
	enum class Result { Installed, Unavailable, Foreign, Busy, Interrupted };
	//journey leases belong to the spawned world, hold leases outlive the player's trips away, walk leases carry a
	//rider that left its ride on to where it was going
	enum class Pool {
		Journey,
		Hold,
		Walk
	};
	//run: the rider makes for the target at a run
	Result Set(unsigned rider, unsigned base, Kind kind, unsigned target, unsigned radius, Pool pool = Pool::Journey, bool run = false);
	bool Owns(unsigned rider, Pool pool = Pool::Journey);
	//a package a script assigned to the rider, the one order the journey yields to
	bool ScriptOrdered(unsigned rider);
	void End(unsigned rider, Pool pool = Pool::Journey);
	//the reference is about to go: every lease aimed at it ends first, in every pool
	void EndFor(unsigned target);
	void End(Pool pool = Pool::Journey);
	void Reset(Pool pool = Pool::Journey);
}
