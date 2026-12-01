#pragma once
#include "drivables/Config.h"

struct NiVector3;
class TESObjectREFR;

namespace Drivables::BeamStation
{
	//focus is the carried body when there is one, the view keeps it in frame as it rises
	void Update(float dt, bool held, TESObjectREFR* vehicle, const Config& config, const NiVector3* focus);
	float Hold();
	bool CameraActive();
	bool CameraView(NiVector3& position, NiVector3& target, float& blend);
	void Release();
	void Reset();
}
