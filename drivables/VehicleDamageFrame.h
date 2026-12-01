#pragma once
#include "VehicleDamageFx.h"

namespace Drivables
{
	struct DamageFrame
	{
		NiAVObject* root = nullptr;
		bool hullFrame = false;
		float sinYaw = 0, cosYaw = 1;
		VehicleDamageFx::FlameBox box;
	};

	bool BuildDamageFrame(TESObjectREFR* vehicle, DamageFrame& frame);
	NiVector3 DamageFrameLocal(const DamageFrame& frame, const NiVector3& world, bool point);
}
