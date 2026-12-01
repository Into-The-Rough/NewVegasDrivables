#pragma once

#include "Config.h"

class TESObjectREFR;
namespace Drivables
{
	struct SuspensionContactFrame;
	namespace SuspensionSprings { struct State; }
	namespace ContactSampling { struct State; }
	namespace ChassisPresentation { struct State; }
	namespace WheelClearance { struct State; }
}

namespace Drivables::MountSuspension
{
	struct NodeRest { UInt8* node; float z; const char* name; };
	struct State
	{
		NodeRest nodeRest[24];
		UInt32 nodeRestCount = 0;
		UInt8* nodeRestRoot = nullptr;
		float restingLeanX = 0, restingLeanY = 0;
		bool restingWheelPose = false;
		bool restingSeedPending = false;
		float restingHeaveRest = 0;
		float restingWheelTravel[6] = {};
		float restingWheelLength[6] = {};
		float rigDropAuto = 0;
		float hkRigDrop = -1.0f;
	};

	void Bind(State& state, UInt8* root);
	float RestZ(State& state, UInt8* node, const char* name);
	void Restore(State& state, UInt8* root);
	void InvalidateScene(State& state);
	void RestoreAfterLoad(State& state, UInt32 vehicleID, UInt8* root);
	float RestHover(State& state, TESObjectREFR* vehicle, const Config& config, const float* ground);
	void Capture(State& state, SuspensionSprings::State& springs,
		ChassisPresentation::State& chassis, WheelClearance::State& clearance,
		const Config& config, TESObjectREFR* vehicle);
	void Seed(State& state, SuspensionSprings::State& springs,
		ChassisPresentation::State& chassis, const ContactSampling::State& contacts,
		const Config& config, TESObjectREFR* vehicle,
		const SuspensionContactFrame& frame, const float (&deflate)[6]);
}
