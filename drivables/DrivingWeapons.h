#pragma once
#include "dynamics/VertibirdHardpoints.h"

class TESObjectREFR;
class PlayerCharacter;
struct NiVector3;
struct Sound;
namespace Drivables { struct Config; namespace SceneQueries { struct Context; } }

namespace Drivables::DrivingWeapons
{
	struct Input
	{
		float dt;
		UInt32 vehicleID;
		const float& heading;
		const UInt32& mountPhase;
		const bool& aiDriving;
		float groundHeight;	//metres, negative when unmeasured
	};

	void Steer(TESObjectREFR* vehicle, float heading, float dt,
		const SceneQueries::Context& context);
	//the crosshair ray from the camera, clipped by the world, as a direction from the muzzle
	bool CameraAim(TESObjectREFR* vehicle, const NiVector3* muzzle, float* out, float heading,
		const SceneQueries::Context& context);
	bool Update(TESObjectREFR*& vehicle, PlayerCharacter*& player, const Config& config,
		const Input& input, Sound& gunLoop, float& recoil);
	void BeginPlayer();
	bool Stowed();
	float MissileCooldown();
	const NiVector3* AimPoint();
	VertibirdHardpoints::Payload Payload(const Config& config);
	int PayloadStores(VertibirdHardpoints::Payload payload, TESObjectREFR* holder);
	bool PayloadFitted(const Config& config);
}
