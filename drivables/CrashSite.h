#pragma once

class TESObjectREFR;

namespace Drivables::CrashSite {
	void Reset();
	//an aircraft still in its crash pose is stood on level ground when the site is not the one the pose was fitted to
	void Update(TESObjectREFR* aircraft, TESObjectREFR* wreck, float dt);
	//the repaired aircraft goes to the pad, or to level ground ringed out from it
	bool Recover(TESObjectREFR* aircraft, bool commit, bool* onPad = nullptr);
}
