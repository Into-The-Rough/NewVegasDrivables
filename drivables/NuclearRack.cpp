#include "VehicleProfiles.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "NuclearRack.h"
#include "Config.h"
#include "VehiclePersistence.h"
#include "VehicleServiceAccess.h"
#include "MissileRideAccess.h"
#include "SpawnRetirement.h"
#include "SceneApi.h"
#include "PlaneHUDPolicy.h"
#include "DashboardRuntime.h"
#include "Log.h"
#include <algorithm>
#include <cmath>

namespace Drivables::NuclearRack {
	constexpr unsigned kMaxRounds = 12;

	unsigned Capacity(const Config& config)
	{
		return config.fixedWing && config.nukeBay ? (std::min)((unsigned)config.nukeCapacity, kMaxRounds) : 0;
	}

	unsigned Count(UInt32 vehicleID, const Config& config)
	{
		unsigned capacity = Capacity(config);
		if (!capacity) return 0;
		auto& rounds = Persist(vehicleID, config).nuclearRounds;
		if (rounds > capacity) rounds = (UInt8)capacity;
		return rounds;
	}

	bool Parked(const PlaneHUD::Telemetry& telemetry)
	{
		return telemetry.valid && telemetry.grounded && std::isfinite(telemetry.speed)
			&& std::fabs(telemetry.speed) < 1.0f;
	}

	bool Take(UInt32 vehicleID, const Config& config)
	{
		if (!Count(vehicleID, config)) return false;
		--Persist(vehicleID, config).nuclearRounds;
		return true;
	}

	void Refund(UInt32 vehicleID, const Config& config)
	{
		if (Count(vehicleID, config) < Capacity(config)) ++Persist(vehicleID, config).nuclearRounds;
	}

	bool Reload(TESObjectREFR*& vehicle, PlayerCharacter*& player, const Config& config)
	{
		static bool busy = false;
		if (busy || !vehicle || !player) return true;
		busy = true;

		struct Reset {
			~Reset() { busy = false; }
		} reset;

		const auto ride = MissileRideAccess::Capture(vehicle);
		const unsigned capacity = Capacity(config), count = Count(ride.vehicleID, config);
		if (!capacity || count >= capacity) {
			DashboardRuntime::MissileCue("FULL", 1.5f);
			return true;
		}
		TESForm* ammo = LookupForm(VertibirdHardpoints::kNukeAmmo);
		const int before = ammo ? RefItemCount(player, ammo) : 0;
		if (before <= 0) {
			DashboardRuntime::MissileCue("NO AMMO", 1.5f);
			return true;
		}
		const int requested = (std::min)(before, (int)(capacity - count));
		const UInt32 world = SpawnedActorWorld(), playerFormID = player->refID;
		RefRemoveItem(player, ammo, requested);
		//removeitem dispatches scripts; re-resolve every participant before settling the rack
		if (world != SpawnedActorWorld() || PlayerCharacter::GetSingleton() != player
			|| LookupForm(playerFormID) != player || LookupForm(VertibirdHardpoints::kNukeAmmo) != ammo) return false;
		const int removed = before - RefItemCount(player, ammo);
		vehicle = MissileRideAccess::Resolve(ride);
		if (vehicle && Capacity(config) == capacity && Count(ride.vehicleID, config) == count
			&& removed > 0 && removed <= requested) {
			Persist(ride.vehicleID, config).nuclearRounds = (UInt8)(count + removed);
			DashboardRuntime::MissileCue("LOADED", 1.5f);
			Log("nuclear rack: hull %08X loaded %d, stores %u/%u", ride.vehicleID, removed, count + removed, capacity);
			return true;
		}
		if (removed > 0 && removed <= requested) player->AddItem(ammo, nullptr, removed);
		vehicle = MissileRideAccess::Resolve(ride);
		player = PlayerCharacter::GetSingleton();
		if (!vehicle || !player) return false;
		DashboardRuntime::MissileCue("NO LOAD", 1.5f);
		return true;
	}
}
