#pragma once
#include "Config.h"
namespace Drivables
{
	struct LandingImpact {
		float vertical = 0, horizontal = 0, energyKJ = 0, severity = 0, flight = 0;
		float pitch = 0, roll = 0, pitchRate = 0, rollRate = 0, upDot = 1.0f;
		signed char axle = 0, side = 0;
		bool bottomed = false, chassis = false, tumbled = false;
	};
}
namespace Drivables::LandingRuntime
{
	struct State
	{
		LandingImpact landImpact;
		LandingImpact landCandidateImpact;
		DrivingDynamics::LandingContactGate landingGate;
		float airDur = 0;
		float airSpd = 0;
		float airTerr = 0;
		float landCaptureHk = 0;
		float landCaptureTime = 0;
		float landReboundHk = 0;
		float landReboundTime = 0;
		bool landReboundPending = false;
		DrivingDynamics::LandingResponseState landResponse;
	};
	struct Support
	{
		const float (&length)[4];
		const bool (&grounded)[4];
		bool front, rear, chassis;
		float total;
		bool airValid;
		const DrivingDynamics::AirborneContact& air;
		float airGap;
	};
	void Capture(State& state, const Config& c, const DrivingDynamics::AirborneAttitude& attitude,
		const Support& support, DrivingDynamics::LandingContactEvent contactEvent,
		float verticalSpeed, float speed);
	bool QueueResponse(State& state, DrivingDynamics::AirborneAttitude& attitude,
		const Config& c, UInt32 vehicleID, float frontDistance, float rearDistance, float halfTrack,
		void (*queueDetonation)(UInt32));
	void Settle(State& state, bool airborne, bool front, bool rear, float supportTotal, float dt);
}
