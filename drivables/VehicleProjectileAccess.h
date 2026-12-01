#pragma once

namespace Drivables::VehicleProjectileAccess
{
	bool ProbeFlameRay(const NiVector3& from, const NiVector3& to,
		UInt32 filterInfo, float& fraction, TESObjectREFR*& owner);
}
