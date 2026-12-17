#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "internal/jip_core.h"
#include "RiderFitness.h"
#include "RideTransitionAccess.h"
#include "RideContinuation.h"
#include "Trailer.h"
#include "VehicleServiceSnapshot.h"
#include "VehicleReference.h"
#include "../dynamics/DynamicsCore.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables
{
	void CornerMessage(const char* message);
	bool IsLivingMountActor(TESObjectREFR* refr);
	bool DismountPlayer();
}

namespace Drivables::RiderFitness
{
	using namespace ::RiderFitness;

	static float s_wobblePhase = 0;
	static UInt32 s_armourExitVehicle = 0;
	static const UInt32 kMountLegValues[4] = {
		kAVCode_LeftAttackCondition, kAVCode_RightAttackCondition,
		kAVCode_LeftMobilityCondition, kAVCode_RightMobilityCondition
	};

	static float Condition(Actor* actor, UInt32 code)
	{
		float current = actor->avOwner.GetActorValue(code);
		float base = actor->avOwner.GetBaseActorValue(code);
		return base > 0 ? current / base : current / 100.0f;
	}

	static float CarriedWeight(Actor* actor)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		bool hardcore = player && player->isHardcore == 1;
		//TESObjectREFR inventory weight, the InventoryWeight actor value derivation
		return (float)ThisCall<double>(0x577250, actor, hardcore);
	}

	static Settings ReadSettings()
	{
		const Config& global = RideTransitionAccess::DefaultConfig();
		Settings s;
		s.load = global.riderLoad;
		s.limbs = global.riderLimbs;
		s.loadReference = global.loadReference;
		s.minRideDrive = global.minRideDrive;
		s.carSpeedLoss = global.carLoadSpeedLoss;
		s.carSpeedLossMax = global.carLoadSpeedLossMax;
		return s;
	}

	bool DescribeLoad(Actor* mount, const Config& profile, char* out, UInt32 size)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!mount || !player || !ReadSettings().load || profile.maxRiderLoad <= 0) return true;
		static bool busy = false;
		if (busy) return false;
		busy = true;
		struct Guard {
			bool& busy;
			~Guard() { busy = false; }
		} guard{busy};

		float limit = profile.maxRiderLoad, freeLoad = profile.loadFree;
		char cart[64] = {};
		if (profile.cartStall > profile.cartFree) {
			float drawn = Trailer::DrawnWeight(mount->refID);
			if (drawn > 0) sprintf_s(cart, "\nCart %.0f / %.0f lb", drawn, profile.cartStall);
			else sprintf_s(cart, "\nCart stalls at %.0f lb", profile.cartStall);
		}
		//inventory weight can run perk entry points
		auto ride = RideContinuation::Capture(mount);
		auto rider = RideContinuation::Capture(player);
		float bags = 0;
		bool available = VehicleCargoWeight(mount, bags);
		if (!RideContinuation::Current(ride) || !RideContinuation::Current(rider)) return false;
		if (!available) return true;
		float weight = CarriedWeight(player) + bags;
		if (!RideContinuation::Current(ride) || !RideContinuation::Current(rider)) return false;
		if (std::isfinite(weight) && weight >= 0)
			snprintf(out, size, "Rider + bags %.0f / %.0f lb\nSlows over %.0f lb%s", weight, limit, freeLoad, cart);
		return true;
	}

	static Profile ReadProfile(const Config& c)
	{
		Profile p;
		p.loadFree = c.loadFree;
		p.maxLoad = c.maxRiderLoad;
		p.speedLoss = c.loadSpeedLoss;
		p.handlingLoss = c.loadHandlingLoss;
		p.cartFree = c.cartFree;
		p.cartStall = c.cartStall;
		p.driveLegs = c.driveLegs;
		p.driveArms = c.driveArms;
		p.steerArms = c.steerArms;
		p.mountLegs = c.mountLegs;
		p.massKg = c.mass;
		p.wheeled = !c.livingMount && !c.hopper && !c.hoverBike && !c.deckPropulsion
			&& !c.boat && !c.fixedWing;
		return p;
	}

	static bool ReadMount(TESObjectREFR* vehicle, const Config& c, Mount& mount)
	{
		if (!c.livingMount || !vehicle || !vehicle->IsActor()) return false;
		Actor* horse = (Actor*)vehicle;
		mount.present = true;
		for (int i = 0; i < 4; i++) mount.legs[i] = Condition(horse, kMountLegValues[i]);
		return true;
	}

	Factors Evaluate(Actor* rider, TESObjectREFR* vehicle, const Config& profile)
	{
		if (!rider) return Factors();
		Body body;
		//a drawn cart weighs on the mount by its gross weight, a towed trailer on a car is physics
		VehicleReference ride(vehicle);
		body.drawn = vehicle ? Trailer::DrawnWeight(vehicle->refID) : 0;
		body.leftLeg = Condition(rider, kAVCode_LeftMobilityCondition);
		body.rightLeg = Condition(rider, kAVCode_RightMobilityCondition);
		body.leftArm = Condition(rider, kAVCode_LeftAttackCondition);
		body.rightArm = Condition(rider, kAVCode_RightAttackCondition);
		Mount mount;
		bool hasMount = ReadMount(vehicle, profile, mount);
		auto settings = ReadSettings();
		auto config = ReadProfile(profile);
		if (settings.load) {
			body.load = CarriedWeight(rider);
			float bags = 0;
			if (hasMount && vehicle != rider && SaddlebagWeight(ride.Get(), bags)) body.load += bags;
		}
		return ::RiderFitness::Evaluate(settings, config, body, hasMount ? &mount : nullptr);
	}

	bool PowerArmourRefused(Actor* rider, const Config& profile)
	{
		//vtbl+0x6ec reads process+0x128, set by UpdateArmorWorn for an equipped power armour torso
		return profile.noPowerArmor && rider && rider->baseProcess
			&& rider->baseProcess->IsWearingPowerArmorTorso();
	}

	const char* EntryRefusal(Actor* rider, TESObjectREFR* vehicle, const Config& profile)
	{
		if (PowerArmourRefused(rider, profile)) return "You cannot ride this in power armour.";
		VehicleReference ride(vehicle), driver(rider);
		auto refusal = Evaluate(rider, vehicle, profile).refusal;
		if ((vehicle && !ride.Get()) || (rider && !driver.Get())) return "Ride unavailable.";
		switch (refusal) {
			case kLoad: return "You're carrying too much to ride this.";
			case kLegs: return "Your legs are too badly hurt to ride this.";
			case kArms: return "Your arms are too badly hurt to ride this.";
			case kMountLegs: return "Your mount is too lame to carry you.";
			default: return nullptr;
		}
	}

	bool LameLegs(TESObjectREFR* mount, char* out, UInt32 size)
	{
		if (!mount || !mount->IsActor() || !IsLivingMountActor(mount) || !out || !size) return false;
		Actor* horse = (Actor*)mount;
		int lame[4], count = 0;
		for (int i = 0; i < 4; i++)
			if (horse->avOwner.GetActorValue(kMountLegValues[i]) <= 0) lame[count++] = i;
		if (!count) return false;
		if (count == 1) sprintf_s(out, size, "its %s", MountLegName(lame[0]));
		else if (count == 2) sprintf_s(out, size, "its %s and %s", MountLegName(lame[0]), MountLegName(lame[1]));
		else sprintf_s(out, size, "%s legs", count == 3 ? "three" : "all four");
		return true;
	}

	void AnnounceMount(Actor* rider, TESObjectREFR* vehicle, const Config& profile)
	{
		const Config& global = RideTransitionAccess::DefaultConfig();
		float threshold = 1 - global.loadNoticeLoss;
		char legs[96], lame[144] = {};
		if (profile.livingMount && global.riderLimbs && LameLegs(vehicle, legs, sizeof(legs)))
			sprintf_s(lame, "Your %s is lame in %s.", profile.mountNoun, legs);

		char noun[24];
		strcpy_s(noun, profile.livingMount ? profile.mountNoun : "");
		bool armDrive = profile.driveArms > 0;
		Factors f = rider ? Evaluate(rider, vehicle, profile) : Factors();
		bool loaded = f.loadTop < threshold;
		bool cart = f.cartStalled || f.cartTop < threshold;
		unsigned count = (*lame != 0) + loaded + cart + f.legHurt + f.armHurt;
		if (!count) return;
		char load[72] = {}, tow[72] = {}, message[352] = {};
		if (loaded) {
			int percent = (int)(f.loadTop * 100.0f + 0.5f);
			if (*noun && count == 1) sprintf_s(load, "Heavy load slows your %s to %d%% speed.", noun, percent);
			else sprintf_s(load, "Heavy load (%d%% speed).", percent);
		}
		if (f.cartStalled && count == 1) sprintf_s(tow, "The cart is too heavy for your %s to move.", noun);
		else if (f.cartStalled) strcpy_s(tow, "Cart too heavy to move.");
		else if (cart) sprintf_s(tow, "Heavy cart (%d%% speed).", (int)(f.cartTop * 100.0f + 0.5f));
		const char* injury = "";
		if (f.legHurt && f.armHurt) injury = "Crippled arm and leg.";
		else if (f.legHurt) injury = count > 1 ? "Crippled leg." : "Crippled leg reduces power.";
		else if (f.armHurt) injury = count > 1 ? "Crippled arm." : armDrive
			? "Crippled arm reduces power and steering." : "Crippled arm makes steering harder.";
		const char* notes[] = {tow, lame, load, injury};
		for (const char* note : notes) {
			if (!*note) continue;
			if (*message) strcat_s(message, " ");
			strcat_s(message, note);
		}
		CornerMessage(message);
	}

	void ScaleConfig(Config& config, const Factors& f)
	{
		config.topSpeed *= f.topSpeed;
		config.maxForceX *= f.accel;
		config.kickForce *= f.accel;
		config.kickTopSpeed *= f.topSpeed;
	}

	void ScaleDynamics(DrivingDynamics::Parameters& p, const Factors& f)
	{
		if (f.topSpeed >= 1 && f.accel >= 1) return;
		float top = f.topSpeed > 0.3f ? f.topSpeed : 0.3f;
		float accel = f.accel > 0.05f ? f.accel : 0.05f;
		p.engineTorque *= f.accel;
		p.clutchCapacity *= f.accel;
		//a drag-limited top speed goes with the root of torque over drag
		p.aeroDrag *= accel / (top * top);
		p.engineMaxRPM *= top;
		p.shiftUpLightRPM *= top;
		p.shiftUpFullRPM *= top;
		p.shiftDownRPM *= top;
	}

	float Wobble(float amplitude, float speed, float dt)
	{
		return ::RiderFitness::Wobble(s_wobblePhase, amplitude, speed, dt);
	}

	void Update()
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		RideTransitionAccess::Ride ride = RideTransitionAccess::ReadRide();
		if (!player || !ui || ui->currentMode != 1 || !ride.driving || ride.ai) return;
		if (!PowerArmourRefused(player, RideTransitionAccess::CurrentConfig())) {
			s_armourExitVehicle = 0;
			return;
		}
		if (s_armourExitVehicle == ride.vehicleID) return;
		s_armourExitVehicle = ride.vehicleID;
		CornerMessage("You cannot ride this in power armour.");
		DismountPlayer();
	}

	void Reset()
	{
		s_wobblePhase = 0;
		s_armourExitVehicle = 0;
	}
}
