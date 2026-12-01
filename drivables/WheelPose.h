#pragma once
#include "ChassisPresentation.h"
#include "SuspensionRuntime.h"

namespace Drivables::WheelPose
{
	constexpr float kMountVisualDuration = 0.45f;
	struct State
	{
		float steerVis = 0;
		float wheelAng = 0;
		float rearWheelAng = 0;
		float crankAng = 0;
		NiVector3 motorcycleRearContact = {};
		bool motorcycleRearContactValid = false;
		MotorcyclePitch::ForkPose motorcycleFork;
		UInt8 motorcycleTyreMeasured = 0;
		float motorcycleTyreGap[2] = {};
		float motorcycleTyreResidual[2] = {};
	};
	struct Suspension
	{
		const float* travel;
		const bool* hit;
		const float* ground;
		const float* support;
		const float* tandemTravel;
		const bool* tandemHit;
		const float* tandemGround;
		const float* tandemSupport;
		const float* airOffset;
		const float* deflate;
		float dt;
		bool passive;
	};
	struct ContactMode
	{
		bool airborne, rollover, havokRollover;
		float upDot;
	};
	UInt8* Node(const Config& config, const float* deflate, UInt8* root, const char* name, float spinAng, float travel);
	void Steer(State& state, const Config& config, TESObjectREFR* veh, float steer, float dt);
	void Place(State& state, ChassisPresentation::State& chassis, const Config& config,
		const Suspension& suspension, UInt8* root, const float railTravel[4],
		SuspensionWheelVisualFrame& frame);
	bool Contacts(State& state, const Config& config, const MotorcyclePitch::State& pitch,
		const ContactMode& mode,
		TESObjectREFR* veh, TESObjectREFR* ignore, UInt32 filterInfo,
		SuspensionWheelVisualFrame& frame);
}
