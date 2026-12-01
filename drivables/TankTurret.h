#pragma once
#include "DrivingWeapons.h"

class TESObjectREFR;
class PlayerCharacter;
namespace Drivables { struct Config; namespace SceneQueries { struct Context; } }

namespace Drivables::TankTurret
{
	//the turret slews toward the crosshair at a finite rate and the gun elevates within its
	//arc, the main gun fires along the barrel and the payload salvo follows the crosshair
	void Steer(TESObjectREFR* vehicle, const Config& config, float heading, float dt,
		const SceneQueries::Context& context);
	bool Update(TESObjectREFR*& vehicle, PlayerCharacter*& player, const Config& config,
		const DrivingWeapons::Input& input, float& recoil);
	void BeginPlayer();
	float MissileCooldown();
	float Reload();
	float Yaw();				//turret bearing from the hull, radians, positive left
	//poses an ai gunner's turret and gun toward a world aim at the profile's rates, yaw and pitch
	//are the caller's hull-relative state, outBarrel receives the barrel the gun ends up with
	bool Pose(TESObjectREFR* vehicle, const Config& config, const float* worldAim, float& yaw, float& pitch,
		float dt, float* outBarrel);
	float ReloadFraction(const Config& config);	//1 when the main gun is ready
}
