#pragma once
#include "Config.h"
#include "../dynamics/DynamicsCore.h"
#include "../dynamics/HopperDynamics.h"
#include "../dynamics/HoverDynamics.h"

namespace Drivables::PlanarMotionRuntime
{
	struct State
	{
		float fAlpha = 0;
		float fSpeedAlpha = 0;
		float lastTireFx = 0;
		float lastTireFy = 0;
		float fvWX = 0;
		float fvWY = 0;
		float speed = 0;
		float prevSpeedCmd = 0;
	};
	struct Motion
	{
		float forward, left;
	};
	struct Heading { float sine, cosine; };
	struct Tumble { bool active, grounded, recovering; };
	Heading Publish(State& state, DrivingDynamics::State& dynamics, Motion body, float dt, Tumble tumble);
	struct Command
	{
		float dt, throttle, brake, handbrake, steering, wheelbase;
		bool boost, valid;
		const bool &flightAuthority, &airborne, &rollover;
		float riderSteering = 0;
		float station = 0;	//0..1 station keeping: a fraction of the stick, a brake when idle, more drift damping
	};
	Motion Advance(State& state, DrivingDynamics::State& dynamics,
		HopperDynamics::State& hopper, HoverDynamics::State& hover,
		const Config& config, Motion seed, Motion body, Command command);
}
