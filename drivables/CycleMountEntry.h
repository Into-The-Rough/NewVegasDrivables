#pragma once

class Actor;
class NiNode;
class NiAVObject;

namespace Drivables::CycleMountEntry {
	void Begin(Actor* actor);
	void Apply(Actor* actor, NiNode* root, NiAVObject* pivot);
}
