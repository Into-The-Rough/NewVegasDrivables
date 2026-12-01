#pragma once
class Actor;
class TESObjectREFR;
class NiNode;
class NiAVObject;
struct AnimData;

namespace HorseInertia
{
	void BeginFrame();
	void RestoreAll();
	void ClearAll();
	void Clear(unsigned slot);
	void Update(unsigned slot, Actor* rider, TESObjectREFR* horse, AnimData* animation, float dt, bool eligible);
	void Apply(unsigned slot, Actor* rider, NiNode* root, NiAVObject* frame);
}
