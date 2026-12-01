#include "DrivetrainRuntime.h"
#include "../dynamics/PatchDynamicsStep.h"
#include "../audio/VehicleAudioFrame.h"
#include "../audio/CueApi.h"
#include "DynamicsDiagnostics.h"
#include "Log.h"

namespace Drivables::DrivetrainRuntime
{
	bool Step(State& state, DrivingDynamics::State& dynamics,
		const DrivingDynamics::Parameters& parameters, const DrivingDynamics::FrameInput& input,
		const Config& config, VehicleAudioFrame::State& audio, const float& speed,
		const ShiftServices& services)
	{
		UInt8 oldGear = state.gear;
		const auto result = DrivingDynamics::StepPatchFrame(dynamics, parameters, input);
		if (result.valid) {
			state.rpm = result.rpm;
			state.gear = result.gear;
			state.clutch = result.clutch;
			state.driveWheelMS = result.driveWheelMS;
			state.torqueNorm = result.torqueNorm;
			VehicleAudioFrame::ObserveShift(audio, dynamics.shiftTimer, dynamics.direction);
			if (state.gear != oldGear) {
				services.notifyGear();
				bool pedalShift = config.bicycle && !config.motorcycle;
				if (!audio.dismountAudioStarted && !services.profileAudio()
					&& (state.gear > oldGear || pedalShift))
					PlayAttachedVehicleSound(config.sndClutch, VehicleAudioFrame::kClutchVolume);
				Log("sim: shift %s -> %u reason %s at spd %.0f rpm %.0f next %.0f margin %.0f",
					state.gear > oldGear ? "up" : "down", state.gear,
					DynamicsDiagnostics::ShiftReasonName(dynamics.shiftReason), speed, state.rpm,
					dynamics.nextGearRPM, dynamics.shiftForceMargin);
			}
			return true;
		}
		state.rpm = result.rpm;
		state.gear = result.gear;
		state.clutch = result.clutch;
		state.driveWheelMS = result.driveWheelMS;
		Log("dyn: solver reset, invalid output %u", result.invalidCount);
		return false;
	}

	void ObservePatchLoads(State& state, const DrivingDynamics::State& dynamics)
	{
		state.tireUseFront = dynamics.patch[0].utilization > dynamics.patch[1].utilization
			? dynamics.patch[0].utilization : dynamics.patch[1].utilization;
		state.tireUseRear = dynamics.patch[2].utilization > dynamics.patch[3].utilization
			? dynamics.patch[2].utilization : dynamics.patch[3].utilization;
		if (dynamics.sumLoad > 1.0f) {
			state.tireLoadFront = (dynamics.patch[0].normalLoad
				+ dynamics.patch[1].normalLoad) / dynamics.sumLoad;
			state.tireLoadLeft = (dynamics.patch[0].normalLoad
				+ dynamics.patch[2].normalLoad) / dynamics.sumLoad;
		}
		else state.tireLoadFront = state.tireLoadLeft = 0.5f;
	}
}
