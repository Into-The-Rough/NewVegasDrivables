#pragma once

class Actor;
class NiNode;
class NiAVObject;

namespace Drivables::HorseExitPose {
	bool Capture(Actor* player, NiNode* root, NiAVObject* pivot);
	float Apply(Actor* player, NiNode* root, NiAVObject* pivot, float elapsedSeconds);
	void Clear(Actor* player, NiNode* root, NiAVObject* pivot);
}
