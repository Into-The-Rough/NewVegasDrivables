#pragma once

#include "VehicleWater.h"

class TESObjectREFR;
namespace Drivables { struct Config; }

namespace Drivables::VehicleWaterRuntime
{
	//read callbacks must not mutate tracks; damage/wreck callbacks may reenter
	struct Services
	{
		bool (*isDriving)(UInt32);
		Config* (*profile)(TESObjectREFR*);
		float (*health)(TESObjectREFR*);
		void (*damage)(TESObjectREFR*, float, bool);
		void (*swapWreck)(TESObjectREFR*);
	};

	bool WaterHeight(TESObjectREFR* vehicle, float& height);
	bool Sample(TESObjectREFR* vehicle, const Config& config, float& fraction,
		float& waterZ, float& minZ, float& maxZ);
	VehicleWater::Result ObserveDriven(TESObjectREFR* vehicle, const Config& config, float dt);
	bool MountBlocked(TESObjectREFR* vehicle, const Config& config);
	void UpdateTracked(float dt, const Services& services);
	bool TakeWreckCause(UInt32 refID);
	void Forget(UInt32 refID);
	void Reset();
}
