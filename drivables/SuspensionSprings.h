#pragma once
#include "Config.h"
#include "SuspensionSpringState.h"

class TESObjectREFR;
namespace Drivables
{
	struct SuspensionContactFrame;
	namespace ContactSampling { struct State; }
	namespace MountSuspension { struct State; }
	namespace ChassisPresentation { struct State; }
	namespace ChassisAttitude { struct State; }
	namespace WheelSurfacePresentation { struct State; }
}
namespace Drivables::SuspensionSprings
{
	struct Statistics
	{
		float minimum = 999.0f, maximum = 0;
		UInt32 rearGraceMasked = 0, rearGraceReleased = 0, contactLeash = 0;
	};
	const Statistics& Stats();
	void ResetRange();
	void ResetRearGrace();
	void ResetContactLeash();
	void ResetTandem(State& state, ContactSampling::State& contacts,
		const Config& config, float groundZ);
	bool BeginFrame(State& state, ContactSampling::State& contacts,
		const Config& config, TESObjectREFR* vehicle, SuspensionContactFrame& frame);
	struct WheelInput
	{
		float dt, vehicleZ, bodyOffset, jumpGrace;
		bool hasBody, eligible, rearGraceInhibited;
	};
	struct WheelResult { bool landed, onGround, kick; };
	WheelResult SolveWheel(State& state, ContactSampling::State& contacts,
		const Config& config, const MountSuspension::State& mount,
		const ChassisPresentation::State& chassis, SuspensionContactFrame& frame,
		int wheel, bool authority, const WheelInput& input, const float (&deflate)[6]);
	void PresentWheel(State& state, ChassisAttitude::State& attitude,
		WheelSurfacePresentation::State& surface, const Config& config, int wheel, const WheelResult& result,
		float dt, float verticalSpeed, const float& jumpGrace);
	void SolveTandem(State& state, const ContactSampling::State& contacts,
		const Config& config, const MountSuspension::State& mount,
		const SuspensionContactFrame& frame, const WheelInput& input);
}
