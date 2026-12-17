#pragma once
#include "Config.h"
#include "../dynamics/DynamicsCore.h"

namespace Drivables::SteeringRuntime
{
	struct State
	{
		float fSteerDeg = 0;
		float steerCapDeg = 0;
		float steerBaseCap = 0;
		float motorcycleIntent = 0;
		float motorcycleControl = 0;
		float steerEnvelopeG = 0;
		float steerAlignAngle = 0;
		DrivingDynamics::StabilityState stability;
	};
	struct Motion
	{
		float forward, left, headingRate, frontSteer;
	};
	struct Request
	{
		float dt, steering, throttle, handbrake;
		bool analogue, inhibited, plannedBicycle;
		float response = 1, wobble = 0;
		float flatAxleGrip = 0;	//mean grip of the worst flat axle, 0 with no flat
		float footDown = 0; //0..1, a planted foot opens the motorcycle crawl lock toward steerMax
		float legOut = 0; //0..1, a leg thrown out at speed scales the motorcycle lateral envelope
		float pull = 0; //steer share the flats offset the wheels by, right positive, never a key press
		UInt32 handlingPreset = DrivingDynamics::kHandlingBalanced; //the rider's assists for this frame
	};
	struct Support
	{
		const bool (&grounded)[4];
		const float (&amount)[4];
	};
	struct Frame
	{
		float command, wheelAngle, differential, rider;
		float referenceSpeed, wheelbase, maxAngle, rackRate;
		DrivingDynamics::SteeringEnvelope envelope;
	};
	Frame Advance(State& state, const Config& config, Motion motion,
		Request request, Support support);
}
