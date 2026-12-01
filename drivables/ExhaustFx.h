#pragma once

#include "ExhaustPresentation.h"

class NiAVObject;
class TESObjectREFR;

namespace Drivables::ExhaustFx
{
	struct State
	{
		ExhaustPresentation::State presentation;
		unsigned char* sceneRoot = nullptr;
		NiAVObject* smoke[2] = {};
		NiAVObject* heat[2] = {};
		bool sooty = false;
	};

	void ResetScene(State& state, unsigned char* root);
	void Update(State& state, TESObjectREFR* vehicle, ExhaustPresentation::Input input);
}
