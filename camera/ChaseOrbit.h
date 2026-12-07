#pragma once

struct NiVector3;
class TESObjectREFR;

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
		float heightOffset = 0, bool airborne = false, float dt = 0);
	void Disarm();
	//reshapes the engine's planned camera before its collision sweep, the look-at point moves with it,
	//a framed ride's sweep runs from the orbit centre over its top
	bool Reshape(NiVector3& desired, const NiVector3& anchor, NiVector3& look, NiVector3& centre, bool& framed);
	//turns the engine's look-at point onto the ride once the collision has placed the camera
	void Aim(const NiVector3& camera, NiVector3& look, bool advance = true);
}
