#pragma once
#include "LandingRuntime.h"
class bhkCharacterController;
class Actor;
namespace Drivables::ControllerSupport
{
	struct State
	{
		float jumpGrace = 0;
		float launchMS = 0;
		float pushUX = 0;
		float pushUY = 0;
		float roadFollowHk = 0;
		float tumbleBounceHk = 0;	//contact bounce waiting to reach the controller
	};
	struct Support
	{
		const float (&ground)[4];
		const bool (&hit)[4];
		float pitch, roll, restHeight;
	};
	struct Frame
	{
		float dt, z, forwardSpeed, leftSpeed, sinHeading, cosHeading;
		bool airborne, rollover;
	};
	struct Diagnostics
	{
		UInt32 &zCaps, &roadGapFrames, &airTethers, &assists;
		float &roadGap, &roadPlane, &pushXY, &pushZ;
	};
	void TryBodyLaunch(State& state, const Config& c, bool blocked, bool supported);
	bool BeginLaunch(State& state, Actor* actor, bhkCharacterController* controller, const Config& c,
		bool playerHorse = false);
	void Apply(State& state, bhkCharacterController* controller, const Config& c,
		const LandingRuntime::State& landing, const Support& support, Frame frame,
		float heaveVelocity, Diagnostics diagnostics);
}
