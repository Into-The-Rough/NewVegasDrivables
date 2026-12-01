#pragma once
#include "Config.h"
#include "../dynamics/MotorcyclePitch.h"
#include "../dynamics/HoverBikeDodge.h"
#include "../dynamics/HopperFeel.h"

class TESObjectREFR;
class NiAVObject;

namespace Drivables::ChassisPresentation
{
	struct State
	{
		float fCarPitch = 0;
		float fCarRoll = 0;
		float sprungVisZOut = 0;
		float sprungSwayOut = 0;
		float sprungNodOut = 0;
		float railDistance = 0;
		float railBlend[4] = {};
		float leanRockPhase = 0;
		float hoverLeanPitch = 0;
		float hoverLeanRoll = 0;
		float hoverLeanPrevV = 0;
		float hoverWobblePhase = 0;
		float hkPresPrevVz = 0;
		UInt32 hkNoise = 0x12345;
		float hkPresZ = 0;
		float hkPresVel = 0;
		float hkLeanTrim = 0;
		float hkMountChassisZ = 0;
		float hkMountCompression = 0;
		float hkMountTime = 0;
		float hkMountStableTime = 0;
		bool hkMountAlignValid = false;
		float hkMountVisualTime = 0;
		bool hkMountVisualActive = false;
		float hkMountWheelZ[4] = {};
		float hkLenPark[4] = {};
		float hkWheelPark[4] = {};
		bool hkWheelParkValid = false;
		bool hkWheelBaselinePending = false;
		float hkBaseRest = 0;
		bool hkBaseRestValid = false;
	};
	struct Motion
	{
		float speed, heading, worldX, worldY, vertical, yawRate, dt;
		unsigned surface;
	};
	struct Support
	{
		const float (&ground)[4], (&wheel)[4], (&spring)[4], (&lengthRest)[4];
		float rigDrop, fallbackDrop, heaveRest, leanX, leanY, clearanceLift;
		bool calibrated, resting;
	};
	struct Rider
	{
		const MotorcyclePitch::State& motorcyclePitch;
		const HoverBikeDodge::State& hoverDodge;
		float deckFlipTime, deckManualTime, wheelieTime, bicycleLean, hoverAscend;
		bool passive, flight, rollover, physicalRollover, supportSeen;
		float supportGap;
		float station = 0;	//0..1, the sway stops while the craft holds station
		const HopperFeel::State* hopper = nullptr;
		float whipYaw = 0, whipRoll = 0; //rad, the tail thrown out in the air and the bar wag after a crooked landing
		float spinYaw = 0; //rad, a deck spun in the air about its own upright
		float grindSink = 0; //units a deck is drawn under its body to rest on a rail
	};
	struct ForceLean { float pitch, roll; };
	ForceLean AdvanceForceLean(State& state, const Config& config,
		const DrivingDynamics::State& dynamics, float dt,
		float maxLongitudinalForce, float maxLateralForce, float rpm);
	void Apply(State& state, TESObjectREFR* veh, NiAVObject* bodyRoot,
		UInt32& diagnostic, const Config& config, const Motion& motion,
		const Support& support, const Rider& rider);
	struct RailFrame
	{
		const float (&forward)[4];
		const bool (&onRail)[4];
		float speed, dt;
		bool active, airborne;
	};
	struct RailPose { float travel[4] = {}; float body = 0; float tick = 0; };
	void AdvanceSprung(State& state, float& blend, const Config& config,
		const DrivingDynamics::State& dynamics, float dt);
	RailPose AdvanceRails(State& state, const Config& c, const RailFrame& frame,
		float& peakAmplitude, UInt32& activeFrames);
}
