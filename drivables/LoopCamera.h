#pragma once

class TESObjectREFR;
struct NiVector3;

namespace Drivables::LoopCamera
{
	void Update(TESObjectREFR* vehicle, float dt);
	bool View(NiVector3& position, NiVector3& target, float& weight);
	void Reset();
}
