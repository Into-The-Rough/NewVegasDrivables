#pragma once
#include "../audio/VehicleImpactProfile.h"
#include "RoadsideFx.h"
#include <vector>

namespace Drivables
{
	struct RawConfigKey;
	struct DestructibleSpec
	{
		char editorID[64] = {};
		float breakEnergyKJ = 0;
		float impactWorkKJ = 0;
		int soundClass = VehicleImpact::kClass_None;
	};

	struct PropImpactResult
	{
		const DestructibleSpec* spec = nullptr;
		bool broke = false;
		//broken, or a sign whose replacement is loading with the original's collision off
		bool accepted = false;
		float workKJ = 0;
		bool plant = false;
	};

	PropImpactResult DestroyRoadsideProp(TESObjectREFR* refr, float availableEnergyKJ,
		const RoadsideFx::Impact* impact = nullptr);
	void ClearDestructibles();
	void LoadDestructibles(const std::vector<RawConfigKey>& rawEntries, UInt32& invalid);
	void ResetRoadsideDisables();
	void ProcessDeferredDisables(float dt);
	bool RoadsideProbeDue(float dt);
	void TraceRoadsideProbe(UInt32 vehicleID, int column, bool hit, UInt32 actorID,
		TESObjectREFR* owner, int material, float distance, float reach, float available);
}
