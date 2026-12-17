#pragma once

struct NiVector3;
class TESObjectREFR;
class PlayerCharacter;

namespace Drivables {
	struct Config;
}

namespace Drivables::ChaseOrbit {
	//boom length for a chase view framed from the ride's hull bounds, false when the ride has none
	bool FramedBoom(const Config& config, TESObjectREFR* vehicle, float gap, float speedShare, float fovScale, float& boom);
	//the ride's hull bounds are known, its chase views can be framed
	bool HasBounds(unsigned vehicleRefID);
	//the ride's third-person camera owns the next engine placement, a framed ride orbits its own top,
	//the view looks at the ride, or over its top while the rider has a weapon drawn or a plane's aim is held
	void Arm(const Config& config, unsigned framedVehicleRefID, unsigned rideRefID, bool planeAim,
		float heightOffset = 0, bool airborne = false, float dt = 0, bool holdHorseEye = false,
		float exitWeight = 0, const NiVector3* exitLanding = nullptr);
	void Disarm();
	void ResumeHorse(unsigned horse, float boom);
	bool RestoreResumeAnchor(unsigned owner, PlayerCharacter* player, NiVector3& anchor, NiVector3& desired, NiVector3& look);
	void SampleFootAnchor(PlayerCharacter* player, const NiVector3& anchor);
	//reshapes the engine's planned camera before its collision sweep, the look-at point moves with it,
	//a framed ride's sweep runs from the orbit centre over its top
	bool Reshape(NiVector3& desired, const NiVector3& anchor, NiVector3& look, NiVector3& centre, bool& framed);
	//turns the engine's look-at point onto the ride once the collision has placed the camera
	void Aim(const NiVector3& camera, NiVector3& look, bool advance = true);
	//what the last reshape followed and where it put the orbit, read by the camera trace
	struct Plan {
		float hull[3] = {}, frameZ = 0, pivotIn[3] = {}, pivotOut[3] = {}, orbitZ = 0, floorLift = 0;
		unsigned frame = 0;
	};
	const Plan& LastPlan();
}
