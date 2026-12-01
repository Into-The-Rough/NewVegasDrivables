#pragma once

#include <cstdint>

class TESObjectREFR;
struct NiVector3;
struct NiMatrix33;

namespace Drivables {
	struct Config;

	namespace DrivingCameraMotion {
		struct Motion;
	}
}

//the player's ride steadied for its rider and its chase camera, each behind its own per-vehicle flag
namespace Drivables::SteadyFrame {
	//once a frame after the ride's node sync and before its rider is placed, travel in metres a second
	void Update(const Config& config, TESObjectREFR* vehicle, float dt, float heading, float travelX, float travelY, bool airborne);
	//the rider's frame node in the world, steadied in place when the ride's rider flag is set
	void Rider(NiVector3& position, NiMatrix33& rotation);
	//the height the rider's frame took this frame over its node, 0 when the rider is not steadied
	float RiderLift();
	//the ride's hull in the world as its chase camera follows it, false keeps the hull's own
	bool Camera(uint32_t vehicleRefID, const NiVector3& position, const NiMatrix33& rotation, NiVector3& outPosition,
		NiMatrix33& outRotation);
	//height to add to the engine's camera anchor, which already carries the rider's lift
	bool AnchorLift(float& lift);
	//the camera motion follows the steadied heading and height and takes no roll from the ride
	bool CameraMotion(DrivingCameraMotion::Motion& motion);
}
