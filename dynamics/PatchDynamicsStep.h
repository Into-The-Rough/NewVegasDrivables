#pragma once

#include "DynamicsCore.h"

namespace DrivingDynamics
{
	struct PatchStepResult
	{
		bool valid = false;
		float rpm = 0;
		std::uint8_t gear = 1;
		float clutch = 0;
		float driveWheelMS = 0;
		float torqueNorm = 0;
		std::uint32_t invalidCount = 0;
	};

	//state already contains this frame's motion seed; recovery keeps those velocities
	inline PatchStepResult StepPatchFrame(State& state, const Parameters& p,
		const FrameInput& input)
	{
		const float forward = state.forward;
		const float left = state.left;
		const float yawRate = state.yawRate;
		PatchStepResult result;
		result.valid = StepFrame(state, p, input);
		if (result.valid) {
			result.rpm = OmegaToRPM(state.engineOmega);
			result.gear = (std::uint8_t)state.gear;
			result.clutch = state.clutch;
			result.driveWheelMS = (p.bicycle ? state.patch[2].wheelOmega
				: (state.patch[2].wheelOmega + state.patch[3].wheelOmega) * 0.5f)
				* p.wheelRadiusR;
			result.torqueNorm = p.engineTorque > 0 ? state.engineOutputTorque / p.engineTorque : 0;
			return result;
		}
		result.invalidCount = state.nanCount;
		Reset(state, p);
		state.forward = forward;
		state.left = left;
		state.yawRate = yawRate;
		result.rpm = p.engineIdleRPM;
		result.gear = 1;
		result.clutch = state.clutch;
		result.driveWheelMS = forward;
		//torqueNorm is only published on success; failure retains the caller's value
		return result;
	}
}
