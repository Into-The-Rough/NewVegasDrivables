#pragma once

namespace Drivables
{
	bool CameraAimRay(NiVector3& origin, NiVector3& direction);
	bool CameraAimPoint(NiVector3& point);
	TESObjectREFR* NearestKnownVehicle(const NiVector3& position, float maxDistance);
	bool ShatterGlassPanel(TESObjectREFR* vehicle, UInt8 panel, const char* why);
}

namespace Drivables::ProjectileImpactAccess
{
	enum class Part { Glass, Door, Hood, Tyres };
	bool Enabled(Part part);
}
