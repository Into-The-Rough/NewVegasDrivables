#pragma once
#include "HorseLife.h"
class Actor;
class TESObjectREFR;
class NiNode;
class NiAVObject;
struct AnimData;

namespace HorseInertia
{
	enum class Mode {
		Off,
		Riding,
		Blend,
		Air
	};

	struct Stride {
		unsigned gait = HorseLife::Idle;
		float phase = -1;
		float speed = 0;
	};

	void BeginFrame();
	void RestoreAll();
	void ClearAll();
	void Clear(unsigned slot);
	void Update(unsigned slot, Actor* rider, TESObjectREFR* horse, AnimData* animation, float dt, Mode mode, Stride stride = {});
	void Apply(unsigned slot, Actor* rider, NiNode* root, NiAVObject* frame);
}
