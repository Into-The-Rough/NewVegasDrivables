#pragma once

class TESObjectREFR;
struct NiVector3;

namespace Drivables::SuspensionSprings { struct State; }

namespace Drivables::SupportRide
{
	//this frame's car stands its springs and tyres on the surface under the body
	bool Enabled();
	//two centre-line tyres with rolling-arc contact and roll balance
	bool SingleTrack();
	//wheels on a surface last pass, so its frame is the car's up
	bool Engaged();
	//probed last pass with every tyre hanging past its travel
	bool Clear();
	//probed last pass with a tyre on the surface within its travel
	bool Touching();
	//average support across tyres touching within their travel
	float TouchingSupport();
	//engaged on a surface steep enough that world height helpers misread it
	bool OffLevel();
	//one while easy roads holds this hull on level ground, zero for any other body
	float EasyLevel(const void* body);
	//body up against the support frame while engaged, the world reading otherwise
	float Up(float worldUp);
	void QueryUp(NiVector3& out);
	//pitch of the surface along the car in degrees, false when not engaged
	bool RoadPitch(float& degrees);
	//world z of the surface's up, false when not engaged
	bool SurfaceUp(float& z);
	void Apply(TESObjectREFR* veh, float dt, float front, float rear, float half);
	void PublishEvidence(SuspensionSprings::State& springs);
	//tyre solver seeds in the support plane, untouched when not engaged
	void SeedSolver(float& forward, float& left, float& speedAlpha);
	void ParkingGravity(float& forward, float& left);
	//world velocity change and angular impulse for a solver delta in the seeded plane
	bool TangentDrive(float dForward, float dLeft, float dYaw, float velocity[3], float angular[3]);
	void Reset();
	//wheel rates, tyre deflection and stop leads sample afresh next frame
	void ForgetRates();
}
