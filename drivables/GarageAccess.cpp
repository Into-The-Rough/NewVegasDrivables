#include "GarageAccess.h"
#include "VehicleGarage.h"
#include "VehicleAwards.h"
#include "VehicleDelivery.h"
#include "CrashMarker.h"
#include "VehicleProfiles.h"
#include "RaceRewards.h"
#include "AlienRecovery.h"
#include "ConfigMenu.h"
#include "Config.h"
#include <cstring>

namespace Drivables::GarageAccess {
	bool Debug()
	{
		Config global;
		return ConfigMenu::GetGlobalConfig(global) && global.spawnDebug;
	}

	View Snapshot(uint32_t base, uint32_t ref)
	{
		constexpr uint32_t kHoverBike = 0xB2D, kB29 = 0xC39, kNcrTrailer = 0xD90;
		constexpr uint32_t kNcrBalloon = 0xDC2, kLegionBalloon = 0xDC3, kBrotherhoodBalloon = 0xDC4;
		View view;
		bool debug = Debug();
		bool formula = RaceRewards::IsFormula(base), award = VehicleAwards::Handles(base);
		bool alien = AlienRecovery::IsCraft(base);
		view.visible = true;
		view.offers = ref || debug || formula || award || alien;
		if (!ref && !debug) {
			if (formula) view.visible = !RaceRewards::Refusal(base);
			else if (award) view.visible = VehicleAwards::Available(base);
			else if (alien) view.visible = !AlienRecovery::Refusal(base);
			else switch (BuiltinVehicleLow(base)) {
					case kHoverBike:
					case kB29:
					case kNcrTrailer:
					case kNcrBalloon:
					case kLegionBalloon:
					case kBrotherhoodBalloon:
						view.visible = false;
						break;
				}
		}
		const char* refusal = nullptr;
		const char* action = "SPAWN";
		const char* status = "DEBUG VEHICLE SPAWNING";
		bool parked = ref && VehicleGarage::Parked(ref);
		if (parked) {
			action = "LOCATE";
			status = "PARKED IN THE WORLD";
		} else if (ref) {
			action = "RETRIEVE";
			refusal = VehicleGarage::Refusal(ref);
			status = VehicleGarage::IsStored(ref) ? "IN YOUR GARAGE" : "OUT IN THE WORLD";
		} else if (debug) {
			refusal = VehicleDelivery::DebugRefusal(base);
		} else if (alien) {
			action = "RECOVER UFO";
			refusal = AlienRecovery::Refusal(base);
			status = "Repair 100 and two carried Car Repair Tools. No fuel required.";
		} else if (formula) {
			action = "CLAIM PRIZE";
			refusal = RaceRewards::Refusal(base);
			status = RaceRewards::Status(base);
		} else if (award) {
			action = "COLLECT AWARD";
			refusal = VehicleAwards::Refusal(base);
			status = VehicleAwards::Status(base);
		} else refusal = "FIND AND DRIVE THIS VEHICLE TO OWN IT";
		if (!refusal && !parked) refusal = VehicleDelivery::Refusal(base);
		view.allowed = view.visible && !refusal;
		strncpy_s(view.action, action, _TRUNCATE);
		strncpy_s(view.status, refusal ? refusal : status, _TRUNCATE);
		return view;
	}

	uint32_t Arrange(const View* catalogue, uint32_t count, const uint32_t* owners, uint32_t owned, uint32_t* order)
	{
		uint32_t listed = 0;
		for (uint32_t row = 0; row < count; ++row) {
			bool held = false;
			for (uint32_t i = 0; i < owned && !held; ++i) held = owners[i] == row;
			//a row with nothing of its own gives its place to the first copy owned
			if (catalogue[row].visible && (catalogue[row].offers || !held)) order[listed++] = row;
			for (uint32_t i = 0; i < owned; ++i)
				if (owners[i] == row) order[listed++] = count + i;
		}
		return listed;
	}

	bool Locate(uint32_t ref)
	{
		return ref && VehicleGarage::Parked(ref) && CrashMarker::Place(ref, CrashMarker::kLocate);
	}

	uint32_t Deliver(uint32_t base, uint32_t ref, const char** failure)
	{
		if (ref) {
			const char* reason = nullptr;
			bool delivered = VehicleGarage::Retrieve(ref, reason);
			if (failure) *failure = reason;
			return delivered ? ref : 0;
		}
		if (Debug()) return VehicleDelivery::Deliver(base, failure);
		if (RaceRewards::IsFormula(base)) return RaceRewards::Claim(base, failure);
		if (VehicleAwards::Handles(base))
			return VehicleAwards::Claim(base, failure);
		if (failure) *failure = "FIND AND DRIVE THIS VEHICLE TO OWN IT";
		return 0;
	}
}
