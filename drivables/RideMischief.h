#pragma once

class OSInputGlobals;
class TESObjectCELL;
struct NiVector3;

namespace Drivables::RideMischief {
	void FilterInput(OSInputGlobals* input);
	void Update(float dt);
	void OnHornBlast(const NiVector3& origin, TESObjectCELL* cell, float radius);
	void OnGunshot(const NiVector3& origin, TESObjectCELL* cell, float radius);
	void OnWorldReset();
}
