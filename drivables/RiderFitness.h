#pragma once
#include "Config.h"
#include "../dynamics/RiderFitnessPolicy.h"

class Actor;
class TESObjectREFR;
namespace DrivingDynamics { struct Parameters; }

namespace Drivables::RiderFitness
{
	::RiderFitness::Factors Evaluate(Actor* rider, TESObjectREFR* vehicle, const Config& profile);
	bool PowerArmourRefused(Actor* rider, const Config& profile);
	const char* EntryRefusal(Actor* rider, TESObjectREFR* vehicle, const Config& profile);
	//names the crippled legs of a living mount, false when none are
	bool LameLegs(TESObjectREFR* mount, char* out, UInt32 size);
	//every mount says what slows this ride: a lame horse, a heavy load, crippled limbs
	void AnnounceMount(Actor* rider, TESObjectREFR* vehicle, const Config& profile);
	bool DescribeLoad(Actor* mount, const Config& profile, char* out, UInt32 size);
	void ScaleConfig(Config& config, const ::RiderFitness::Factors& factors);
	void ScaleDynamics(DrivingDynamics::Parameters& params, const ::RiderFitness::Factors& factors);
	float Wobble(float amplitude, float speed, float dt);
	//a power armour torso put on mid-ride takes the player off a ride that refuses it
	void Update();
	void Reset();
}
