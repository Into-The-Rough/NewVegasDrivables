#pragma once
#include "Config.h"
#include "VehicleServicePolicy.h"

class TESObjectREFR;

namespace Drivables
{
	bool InteractionKeyPresent(TESObjectREFR* vehicle, const Config& config,
		TESObjectREFR* activator, bool immediate);
	bool RobbableProfile(const Config& config);
	bool RobbableRider(TESObjectREFR* ref, unsigned* outSlot);
	VehicleServicePolicy::InteractionAction ClassifyVehicleInteraction(
		TESObjectREFR* vehicle, const Config& config, TESObjectREFR* activator,
		VehicleServicePolicy::VehicleFrame vehicleFrame, bool immediateKey);
	void BuildActivatePromptText(char* out, UInt32 outSize,
		VehicleServicePolicy::InteractionAction action, const char* prompt,
		const char* vehicleName);
	void EnsureActivatePromptFor(TESObjectREFR* ref, const Config& config);
	void ClearActivatePrompt(TESObjectREFR* ref);
	void UpdateOneBodyPrompt(TESObjectREFR* ref);
	void ClearRobPrompt(UInt32 refID);
	void UpdateRobPrompt(TESObjectREFR* ref);
	void UpdateRobProximity(TESObjectREFR* ref);
	void ResetRobPrompts();
}
