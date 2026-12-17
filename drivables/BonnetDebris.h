#pragma once

class TESObjectREFR;
class NiAVObject;
struct NiTransform;
struct NiVector3;

namespace Drivables::BonnetDebris
{
	void ShowImmediately(NiAVObject* root);
	bool Spawn(TESObjectREFR* vehicle, unsigned int propLow,
		const NiTransform& pose, const NiVector3& velocity, const NiVector3& angularVelocity,
		const char* shatteredGlass = nullptr);
	void Update(float dt);
	void Reset();
}
