#pragma once

class Actor;
struct NiVector3;

//a body struck by a ride takes its share of the ride's momentum and is heard doing it
namespace Drivables::OrganicHits
{
	float ActorMass(Actor* actor);
	//speed in m/s at contact, at is where the body was struck
	void Hit(UInt32 vehicleID, float victimMass, float speed, const NiVector3& at);
	//mass struck since the ride's last step, cleared by the call
	float TakeMass(UInt32 vehicleID);
	//share of the ride's speed kept after striking this much mass, within its loss budget
	float Retain(UInt32 vehicleID, float vehicleMass, float struck);
	//a body clawing at a ride: its swing and the knock on the bodywork
	void Claw(const NiVector3& at);
	void Reset();
}
