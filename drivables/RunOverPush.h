#pragma once
class Actor;
class TESObjectREFR;

namespace Drivables {
	struct Config;
}

//a body struck by a ride takes the ride's share of its momentum, rider included,
//ragdolled along the travel direction above the damage speed and shoved on its feet below it
namespace Drivables::RunOverPush {
	//share of the launch a body takes while the bonnet interaction carries it
	constexpr float kInteractionShare = 0.15f;
	float LaunchSpeed(float speedMS, float vehicleMass, float victimMass);
	void Strike(Actor* victim, TESObjectREFR* vehicle, float launchMS, float forwardX,
		float forwardY, bool ragdoll, const Config& c);
	//a ride's strike: horses go down or fall with their rider, the bonnet interaction
	//keeps its share of the launch only while it binds
	void Hit(Actor* victim, TESObjectREFR* vehicle, float launchMS, float forwardX,
		float forwardY, bool ragdoll, bool interact, const Config& c);
	void Update(float dt);
	void Reset();
}
