#include "../dynamics/CarAnimPolicy.h"
#include "../dynamics/DynamicsCore.h"
#include <cassert>
#include <cstdio>

namespace CarAnim { using Signals = CarAnimPolicy::Signals; }
static DrivingDynamics::State s_dynamics;
static struct { float steer=0, brake=0, handbrake=0, reverse=0; } s_actions;
static float s_engStartTimer = 0;

static CarAnim::Signals ReadSignals()
{
#include <CarAnimSignalsImplementation.inc>
	return sig;
}

int main()
{
	using namespace CarAnimPolicy;
	Available have;
	for (bool& group : have.group) group = true;
	Machine machine;
	machine.state = kSIdle;
	DrivingDynamics::Parameters parameters;
	DrivingDynamics::FrameInput input;
	input.engineOn = true;
	input.driveDirection = -1;
	input.throttle = 1;
	s_actions.reverse = 1;
	s_dynamics.forward = 8;
	DrivingDynamics::PrepareDrivetrain(s_dynamics, parameters, input, 1.0f/60);
	assert(s_dynamics.direction == 1);
	auto signals = ReadSignals();
	assert(signals.reverse && !signals.reverseGear);
	assert(!Step(machine, signals, 1.0f/60, have).request);

	s_dynamics.forward = 0;
	DrivingDynamics::PrepareDrivetrain(s_dynamics, parameters, input, 1.0f/60);
	assert(s_dynamics.direction == -1 && s_dynamics.gear == 1);
	signals = ReadSignals();
	assert(signals.reverse && signals.reverseGear);
	auto decision = Step(machine, signals, 1.0f/60, have);
	assert(decision.request && decision.state == kSReverseLoop);
	assert(!Step(machine, signals, 1.0f/60, have).request);

	s_dynamics.forward = -8;
	s_actions.reverse = 0;
	signals = ReadSignals();
	assert(!signals.reverse && signals.reverseGear);
	decision = Step(machine, signals, 1.0f/60, have);
	assert(decision.request && decision.interrupt && decision.state == kSIdle);
	assert(!Step(machine, signals, 1.0f/60, have).request);

	s_actions.brake = 0.3f;
	s_actions.handbrake = 0.8f;
	s_actions.steer = -0.4f;
	s_engStartTimer = 1;
	signals = ReadSignals();
	assert(signals.brake == 0.8f && signals.steer == -0.4f && signals.igniting);
	std::puts("production signals distinguish back-braking from selected reverse and leave other inputs intact");
}
