#pragma once

namespace Drivables::PedestrianImpact
{
	unsigned Prepare(TESObjectREFR* vehicle, Actor* actor);
	bool Arm(unsigned ticket);
	void Capture(hkpRigidBody* hull, hkpRigidBody* body, const float* point);
	void Update(float dt);
	void Forget(unsigned vehicleID);
	void Reset();
}
