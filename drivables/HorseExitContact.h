#pragma once

class Actor;
class NiNode;
class NiAVObject;
struct NiVector3;

namespace Drivables::HorseExitContact {
	bool Capture(Actor* player, NiNode* root, NiAVObject* pivot, const NiVector3& landing);
	bool Active();
	bool Applied();
	bool Owns(Actor* player, NiAVObject* pivot);
	float Weight(Actor* player, NiNode* root, NiAVObject* pivot, float pelvisWeight);
	bool Place(Actor* player, NiNode* root, NiAVObject* pivot, float weight, float fade);
	float Floor();
	void Trace(Actor* player, const char* stage, float floor);
#if DRIVABLES_BUILD_MODE == 0
	void TraceBlend(Actor* player, float poseWeight);
#endif
	void Reset();
}
