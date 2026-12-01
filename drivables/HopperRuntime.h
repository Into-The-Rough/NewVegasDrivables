#pragma once
#include "../dynamics/HopperDynamics.h"
#include "../dynamics/HopperFeel.h"

class TESObjectREFR;
namespace Drivables { struct Config; namespace ControllerSupport { struct State; } }
namespace Drivables::HopperRuntime
{
	struct State
	{
		HopperDynamics::State bounce;
		HopperDynamics::TouchState touch;
		HopperFeel::State feel;
		bool contact = false;
		float charge = 0;
	};
	struct Frame
	{
		TESObjectREFR* vehicle;
		const float (&ground)[4];
		float dt, throttle, verticalSpeed, airDuration;
		bool airborne, rollover, physicalRollover, flight, frontGround, rearGround;
		int aiSlot;
		float forwardSpeed, lateralSpeed;
		UInt8* worldObject;
	};
	void Advance(State& state, ControllerSupport::State& jump, const Config& c, const Frame& frame);
	void Charge(State& state, ControllerSupport::State& jump, const Config& c,
		bool aiDriving, bool mountPhase, bool airborne, float dt);
	bool SettledForGate(const State& state, const ControllerSupport::State& jump,
		float forward, float sideways, float vertical, bool airborne, bool rollover);
}
