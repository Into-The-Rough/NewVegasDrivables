#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "TankFlamer.h"
#include "TankFlamerPolicy.h"
#include "TankFlameStream.h"
#include "Config.h"
#include "SceneApi.h"
#include "VehiclePersistence.h"
#include "OneBody.h"
#include "VehicleServiceAccess.h"
#include "DrivingWeaponsAccess.h"
#include "MissileRideAccess.h"
#include "audio/LoopApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::TankFlamer
{
	static TankFlamerPolicy::State s_state;
	static SoundHandle s_loop;
	static UInt32 s_generation;
	static bool s_dispatching;

	static void StopSound()
	{
		if (s_loop.soundKey != 0xFFFFFFFF) StopLoopHandle(s_loop);
	}

	void Stop()
	{
		++s_generation;
		s_state.releaseRequired = true;
		StopSound();
	}

	void BeginPlayer()
	{
		Stop();
		s_state = {};
	}

	bool Update(TESObjectREFR*& vehicle, PlayerCharacter*& player, const Config& config,
		float dt, bool held, bool allowed)
	{
		if (s_dispatching) return false;
		if (!vehicle || !player || !config.flamerLow) { Stop(); return true; }
		UInt32 vehicleID = vehicle->refID;
		float fuel = Persist(vehicleID, config).fuel;
		NiAVObject* nozzle = (NiAVObject*)FindWheelNode(GetVehicleNode(vehicle), "ProjectileNode");
		ShipWeapons::LaunchOptions options;
		options.overrideOrigin = true;
		float direction[3] = {};
		bool aimValid = false;
		if (nozzle) {
			const auto& pose = nozzle->m_transformWorld;
			options.origin = { pose.translate.x, pose.translate.y, pose.translate.z };
			for (unsigned i = 0; i < 3; ++i) direction[i] = pose.rotate.cr[i][0];
			float length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1]
				+ direction[2] * direction[2]);
			aimValid = std::isfinite(length) && length > 0.5f
				&& std::isfinite(options.origin.x) && std::isfinite(options.origin.y)
				&& std::isfinite(options.origin.z);
			if (aimValid) for (float& component : direction) component /= length;
		}
		auto status = TankFlamerPolicy::Advance(s_state, dt, held,
			allowed && aimValid && TankFlameStream::Ready(), fuel);
		if (status != TankFlamerPolicy::Status::Ready) {
			if (status != TankFlamerPolicy::Status::Waiting) StopSound();
			return true;
		}
		TESForm* weapon = LookupForm(SiblingFormID(vehicle, config.flamerLow));
		if (!weapon || weapon->typeID != kFormType_TESObjectWEAP) {
			Log("tank flame: weapon %08X unavailable", config.flamerLow);
			Stop();
			return true;
		}
		if (!TankFlameStream::BeginLaunch(vehicle, player->refID)) { StopSound(); return true; }
		struct Dispatch
		{
			Dispatch() { s_dispatching = true; }
			~Dispatch() { TankFlameStream::EndLaunch(); s_dispatching = false; }
		} dispatch;
		UInt32 generation = s_generation;
		auto ride = MissileRideAccess::Capture(vehicle);
		auto before = s_state;
		float fuelCap = config.fuelCap;
		UInt32 fuelOwner = config.oneBody ? OneBody::HullFor(vehicleID) : 0;
		if (!fuelOwner) fuelOwner = vehicleID;
		if (!TankFlamerPolicy::Reserve(s_state, fuel)) return true;
		ServiceSetFuel(vehicleID, config, fuel);
		auto shot = FireAimedVehicleWeapon(vehicle, weapon, direction, true, false, 0, options);
		//native fire can dispatch scripts which replace the ride or reset this controller
		TESObjectREFR* current = MissileRideAccess::Resolve(ride);
		if (!current || generation != s_generation) {
			if (generation == s_generation) Stop();
			return false;
		}
		vehicle = current;
		player = PlayerCharacter::GetSingleton();
		if (!player) { Stop(); return false; }
		if (!shot.refID) {
			s_state = before;
			VehiclePersistence::RefundFuel(fuelOwner, TankFlamerPolicy::kFuelPerPulse, fuelCap);
			Log("tank flame: native launch failed for %08X", vehicleID);
			Stop();
			return true;
		}
		if (s_state.overheated) {
			StopSound();
			Log("tank flame: overheated %08X", vehicleID);
		}
		else if (s_loop.soundKey == 0xFFFFFFFF)
			StartLoopFile(&s_loop, "Data\\Sound\\fx\\wpn\\flamer\\fire\\wpn_flamer_fire_3d_lpm.wav", 1.0f);
		return true;
	}

	float Heat() { return s_state.heat; }
	bool Overheated() { return s_state.overheated; }
}
