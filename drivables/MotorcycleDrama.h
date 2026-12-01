#pragma once
class TESObjectREFR;
class NiAVObject;
namespace Drivables::MotorcycleDramaFx
{
	void HideLight();
	void Reset(NiAVObject* root);
	void Update(TESObjectREFR* vehicle, float dt);
}
