#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "internal/jip_core.h"
#include "RiderFitness.h"
#include "RideTransitionAccess.h"
#include "Trailer.h"
#include "../dynamics/DynamicsCore.h"

#include <cstdio>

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
		body.load = CarriedWeight(rider);
		body.drawn = vehicle ? Trailer::DrawnWeight(vehicle->refID) : 0;
		body.leftLeg = Condition(rider, kAVCode_LeftMobilityCondition);
		body.rightLeg = Condition(rider, kAVCode_RightMobilityCondition);
		body.leftArm = Condition(rider, kAVCode_LeftAttackCondition);
		body.rightArm = Condition(rider, kAVCode_RightAttackCondition);
		Mount mount;
		bool hasMount = ReadMount(vehicle, profile, mount);
		return ::RiderFitness::Evaluate(ReadSettings(), ReadProfile(profile), body, hasMount ? &mount : nullptr);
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
		switch (Evaluate(rider, vehicle, profile).refusal) {
		case kLoad: return "You're carrying too much to ride this.";
		case kLegs: return "Your legs are too badly hurt to ride this.";
		case kArms: return "Your arms are too badly hurt to ride this.";
		case kMountLegs: return "Your horse is too lame to carry you.";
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
		char legs[96], message[160];
		if (profile.livingMount && global.riderLimbs && LameLegs(vehicle, legs, sizeof(legs))) {
			sprintf_s(message, "Your horse is lame in %s.", legs);
			CornerMessage(message);
		}
		if (!rider) return;
		Factors f = Evaluate(rider, vehicle, profile);
		if (f.loadTop < 1 - global.loadNoticeLoss) {
			int percent = (int)(f.loadTop * 100.0f + 0.5f);
			if (profile.livingMount) sprintf_s(message, "Heavy load: your horse is at %d%% speed.", percent);
			else sprintf_s(message, "Heavy load: %d%% speed.", percent);
			CornerMessage(message);
		}
		if (f.cartStalled) CornerMessage("The cart is too heavy for your horse to move.");
		else if (f.cartTop < 1 - global.loadNoticeLoss) {
			sprintf_s(message, "Heavy cart: your horse is at %d%% speed.", (int)(f.cartTop * 100.0f + 0.5f));
			CornerMessage(message);
		}
		if (f.legHurt) CornerMessage("Crippled leg: less power on this ride.");
		if (f.armHurt) CornerMessage(profile.driveArms > 0
			? "Crippled arm: less power and harder to steer." : "Crippled arm: harder to steer.");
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
