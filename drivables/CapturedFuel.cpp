#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "CapturedFuel.h"
#include "Config.h"
#include "RiderJourneys.h"
#include "SceneApi.h"
#include "Traffic.h"
#include "TrafficLeftovers.h"
#include "VehicleAccess.h"
#include "VehiclePersistence.h"
#include "VehicleProfiles.h"
#include "Log.h"
#include <cstdlib>

namespace Drivables::CapturedFuel {
	static float s_least = 0.02f;
	static float s_most = 0.08f;

	void ReadSettings(const char* path)
	{
		char value[64];
		GetPrivateProfileStringA("Traffic", "fCapturedFuelMin", "0.02", value, sizeof value, path);
		s_least = (float)atof(value);
		GetPrivateProfileStringA("Traffic", "fCapturedFuelMax", "0.08", value, sizeof value, path);
		s_most = (float)atof(value);
		if (Share(s_least, s_most, 0) < 0) Log("captured fuel: off, a ride taken from traffic keeps its tank");
		else Log("captured fuel: a ride taken from traffic keeps %.0f%% to %.0f%% of a tank", 100.0f * Share(s_least, s_most, 0),
			100.0f * Share(s_least, s_most, 1));
	}

	void PlayerMounts(UInt32 vehRefID)
	{
		if (!vehRefID || VehicleAccess::IsRetained(vehRefID)) return;
		if (!Traffic::Tracks(vehRefID) && !RiderJourneys::Owns(vehRefID) && !TrafficLeftovers::Tracks(vehRefID)) return;
		float share = Share(s_least, s_most, (float)rand() / ((float)RAND_MAX + 1.0f));
		TESForm* form = LookupForm(vehRefID);
		TESObjectREFR* vehicle = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		Config* profile = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		//a reactor's coolant is lost through damage, never used up by its rider
		if (share < 0 || !profile || !profile->fuelOn || profile->reactorCoolant) return;
		VehPersist& tank = Persist(vehRefID, *profile);
		float left = Left(tank.fuel, profile->fuelCap, share);
		if (left == tank.fuel) return;
		Log("captured fuel: %08X taken from traffic, tank %.1f -> %.1f of %.0f", vehRefID, tank.fuel, left, profile->fuelCap);
		tank.fuel = left;
	}
}
