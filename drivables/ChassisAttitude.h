#pragma once
#include "Config.h"
namespace Drivables::ChassisAttitude
{
	struct State
	{
		DrivingDynamics::AirborneAttitude airAttitude;
		DrivingDynamics::AirbornePresentation airPresentation;
		float rollWash = 0;
		bool rollWashInit = false;
		float fPitchApply = 0;
		float fRollApply = 0;
		float fPitchVel = 0;
		float fRollVel = 0;
		float fAddPitchF = 0;
		float fAddPitchR = 0;
		float fAddRollL = 0;
		float fAddRollR = 0;
		float fFired = 0;
		float fFiringAngle = 0;
		float fVertTimer = 0;
		float fVertVel = 0;
	};
	struct Support
	{
		const float (&length)[4], (&previousLength)[4];
		const bool (&grounded)[4];
		float pitch, roll;
	};
	struct Frame
	{
		float dt, speed, verticalSpeed, wheelbase, track, captureTime;
		bool flight, airborne, landed, ai, selfRighting, stabilized;
	};
	struct Pose
	{
		float compF, compR, compL, compRt, pitch, roll;
	};
	Pose Advance(State& state, const Config& c, const DrivingDynamics::State& dynamics,
		const DrivingDynamics::Parameters& dp, const Support& support, Frame frame);
	struct ReleaseSupport
	{
		const float (&support)[4], (&force)[4], (&velocity)[4];
	};
	struct Launch
	{
		float rearDistance, wheelbase, track, verticalSpeed;
		bool ai, selfRighting, stabilized;
	};
	void BeginFlight(State& state, const Config& c, const ReleaseSupport& support, Launch launch);
}
