#pragma once

#include "../audio/SoundPlayback.h"
#include "../dynamics/MotorcycleDrama.h"

class NiAVObject;
class TESObjectREFR;

namespace Drivables::MotorcycleDramaFx
{
	struct State
	{
		MotorcycleDrama::State policy;
		NiAVObject* root = nullptr;
		bool backfireOutlet = false;
	};

	struct Binding
	{
		SoundPlayback::Source audio;
		Sound& scrapeSound;
		float& scrapeRetry;
		unsigned lightSlot;
	};

	struct ContactState
	{
		const bool& havokLive;
		unsigned char* const& havokBody;
		const bool& airborne;
	};

	void HideLight(unsigned lightSlot);
	void Reset(State& state, const Binding& binding, NiAVObject* root);
	bool PrepareFrame(State& state, const Binding& binding, TESObjectREFR* vehicle, float dt);
	void Present(State& state, const Binding& binding, TESObjectREFR* vehicle,
		const MotorcycleDrama::Input& input, const ContactState& contact, const float& engineRPM);
}
