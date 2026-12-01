#pragma once

namespace Drivables
{
	struct Config;
	Config* ProfileForForm(UInt32 formID);
	Config* ProfileForVehicle(TESObjectREFR* vehicle);
	bool IsRegisteredVehicleActor(TESObjectREFR* ref);

	namespace ExposedEngineFx
	{
		void Impact(TESObjectREFR* vehicle, const NiVector3& position, float strength);
	}

	namespace VehicleFlameAccess
	{
		void VisitKnown(void (*visit)(UInt32, void*), void* context);
		bool IsSource(TESObjectREFR* vehicle, Projectile* projectile);
	}
}
