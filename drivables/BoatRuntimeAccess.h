#pragma once
#include <cstdint>

class hkpRigidBody;
class NiAVObject;

namespace Drivables::BoatRuntimeAccess
{
	struct Physics
	{
		hkpRigidBody* body;
		NiAVObject* root;
		float impulseScale;
	};
	struct Motion
	{
		float forward, left, yawRate, heading;
		std::int32_t direction;
	};
	struct Feedback
	{
		float forward, left, yawRate, engineOmega, rpm, speed, torque, heading;
		std::int32_t direction;
		std::uint32_t gear = 1;
		float clutch = 1;
		bool parkingBrake = false, airborne;
	};
	struct LogMotion { float forward, vertical; };
	Physics ReadPhysics();
	bool Powered();
	int HelmSide(std::uint32_t vehicleRefID);
	Motion ReadMotion();
	void Publish(const Feedback& feedback);
	NiAVObject* Root();
	LogMotion ReadLogMotion();
}
