#pragma once

namespace Drivables::Searchlight
{
	void Cycle(TESObjectREFR* hull);
	//a passenger's lamp has no switch: aimed while lit is asked for, off otherwise
	void Follow(TESObjectREFR* hull, bool lit);
	void Gate(bool allowed);
	void Update(TESObjectREFR* hull, const NiVector3* aim, float dt, bool missileCamera);
	void Reset();
}
