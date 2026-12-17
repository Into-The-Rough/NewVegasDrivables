#include "DynamicsDiagnostics.h"
#include "ProfileConfig.h"
#include "Log.h"
#include <cmath>

namespace Drivables::DynamicsDiagnostics
{
	struct DynamicsTelemetry {
		float summaryTimer = 0;
		float traceTimer = 0;
		UInt32 baseFormID = 0;
		signed char motorcycleCommandSign = 0;
		bool motorcycleCommandInitialized = false;
		bool motorcycleRecovering = false;
		bool motorcycleSaturated = false;
	};
	static DynamicsTelemetry s_dynamicsTelemetry;
	static float s_dynTraceTimer = 0;
	static UInt32 s_suspThuds = 0, s_suspStops = 0, s_suspThudsLogged = 0;

	const char* ShiftReasonName(UInt32 reason)
	{
		switch (reason) {
		case DrivingDynamics::kShiftLightLoad: return "light";
		case DrivingDynamics::kShiftFullLoad: return "full";
		case DrivingDynamics::kShiftLimiterEscape: return "limiter";
		case DrivingDynamics::kShiftLowRPM: return "low";
		case DrivingDynamics::kShiftKickdown: return "kickdown";
		case DrivingDynamics::kShiftReversal: return "reverse";
		case DrivingDynamics::kShiftCrawl: return "crawl";
		default: return "none";
		}
	}

	static const char* InputSourceName(DriveInputSource source)
	{
		switch (source) {
			case kInputKeyboard: return "key";
			case kInputController: return "pad";
			case kInputMixed: return "mix";
			default: return "none";
		}
	}

	void Trace(const Frame& frame, const Forces& forces, float dt)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!frame.config.dynamicsTrace) return;
		float hz = frame.config.dynamicsTraceHz;
		if (hz < 1.0f) hz = 1.0f; else if (hz > 20.0f) hz = 20.0f;
		s_dynTraceTimer += dt;
		if (s_dynTraceTimer < 1.0f / hz) return;
		s_dynTraceTimer = 0;
		float roadMS = frame.motion.roadFollow < 0 ? -frame.motion.roadFollow / (70.0f * 0.0699219f) : 0;
		Log("dyn0: in %s auth merged t %.2f b %.2f r %.2f h %.2f s %.2f bst %u pad raw %.2f/%.2f/%.2f shp %.2f/%.2f/%.2f state u %.2f v %.2f yaw %.3f true %.2f vz %.2f cmd %.2f gnd %u%u%u%u terr %.3f/%.3f road %.2f force x %.2f/%.2f y %.2f/%.2f",
			InputSourceName(frame.actions.source), frame.actions.throttle, frame.actions.brake, frame.actions.reverse, frame.actions.handbrake,
			frame.actions.steer, frame.actions.boost ? 1 : 0,
			frame.actions.padRawThrottle, frame.actions.padRawBrake, frame.actions.padRawSteer,
			frame.actions.padThrottle, frame.actions.padBrake, frame.actions.padSteer,
			forces.velocityX, forces.velocityY, frame.motion.yaw, frame.motion.speed, frame.motion.verticalSpeed, forces.commandedSpeed,
			frame.motion.grounded[0] ? 1 : 0, frame.motion.grounded[1] ? 1 : 0, frame.motion.grounded[2] ? 1 : 0, frame.motion.grounded[3] ? 1 : 0,
			frame.motion.terrainPitch, frame.motion.terrainRoll, roadMS, forces.requestedX, forces.actualX, forces.requestedY, forces.actualY);
	}

	static void LogMotorcycleControl(const DrivingDynamics::State& dynamics, const Frame& frame,
		const char* reason, float acceptedLong,
		float acceptedLat, float canonicalYaw)
	{
		Log("motoctl: %s mode %s in %.2f cmd %.3f speed %.2f/%.2f/%.2f blend %.2f beta %.3f accel %.2f/%.2f yaw %.3f/%.3f err %.3f steer %.3f/%.3f/%+.3f/%+.3f/%+.3f/%.3f lean %.3f/%.3f/%.3f tire %.3f/%.3f use %.2f/%.2f tc %.2f gnd %u%u",
			reason, HandlingPresetName(frame.config.handlingPreset), frame.actions.steer,
			dynamics.motorcycleRiderCommand,
			acceptedLong, acceptedLat,
			sqrtf(acceptedLong * acceptedLong + acceptedLat * acceptedLat),
			dynamics.motorcycleBalanceBlend,
			dynamics.motorcycleSideslip,
			dynamics.motorcycleTargetAcceleration,
			dynamics.contactAccelerationLat,
			dynamics.motorcycleTargetYaw, canonicalYaw,
			dynamics.motorcycleYawError,
			dynamics.motorcycleCrawlSteer,
			dynamics.motorcycleSteerFeedForward,
			dynamics.motorcycleSteerYawFeedback,
			dynamics.motorcycleSteerSideslipFeedback,
			dynamics.motorcycleSteerCorrection,
			dynamics.motorcycleSteerOutput,
			dynamics.motorcycleLeanTarget,
			dynamics.leanAngle, dynamics.leanRate,
			dynamics.patch[0].slipAngle, dynamics.patch[2].slipAngle,
			dynamics.patch[0].utilization, dynamics.patch[2].utilization,
			dynamics.motorcycleThrottleScale,
			dynamics.patch[0].supported ? 1 : 0,
			dynamics.patch[2].supported ? 1 : 0);
	}

	static void UpdateLoad(const DrivingDynamics::State& dynamics, const Frame& frame, LoadWindow& load, float dt, float speed)
	{
		float sample = dynamics.hiddenSample;
		if (!load.samples || sample < load.low) load.low = sample;
		if (!load.samples || sample > load.high) load.high = sample;
		load.sum += sample;
		load.squares += sample * sample;
		load.samples++;
		if (load.gear && dynamics.gear != load.gear)
			Log("load: veh %08X %s gear %u>%u at %.2f hidden %.2f held %.2f sample %.2f cruise %.2f pedal %.2f taken %u@%.2f landed %.2f/%u refused %u@%.2f/%.2f",
				frame.vehicle, frame.driver, load.gear, dynamics.gear, speed,
				dynamics.hiddenAccel, dynamics.hiddenAccelHeld, sample,
				dynamics.cruiseLoad, dynamics.pedal, dynamics.takenGear, dynamics.takenSpeed,
				dynamics.landedSpeed, dynamics.landing ? 1 : 0,
				dynamics.refusedGear, dynamics.refusedLoad, dynamics.refusedPedal);
		load.gear = dynamics.gear;
		load.timer += dt;
		if (load.timer < 1.0f) return;
		float mean = load.sum / load.samples;
		float spread = load.squares / load.samples - mean * mean;
		//raw is the per-frame havok reading over the last second, hidden and held are what the gearbox judged on
		Log("load: veh %08X %s hidden %.2f held %.2f raw %.2f sd %.2f min %.2f max %.2f n %u cruise %.2f pedal %.2f taken %u@%.2f landed %.2f/%u refused %u@%.2f/%.2f",
			frame.vehicle, frame.driver, dynamics.hiddenAccel, dynamics.hiddenAccelHeld, mean,
			spread > 0 ? sqrtf(spread) : 0, load.low, load.high, load.samples,
			dynamics.cruiseLoad, dynamics.pedal, dynamics.takenGear, dynamics.takenSpeed,
			dynamics.landedSpeed, dynamics.landing ? 1 : 0,
			dynamics.refusedGear, dynamics.refusedLoad, dynamics.refusedPedal);
		load = LoadWindow();
		load.gear = dynamics.gear;
	}

	void Update(DrivingDynamics::State& dynamics, const Frame& frame, LoadWindow& load,
		float dt, float acceptedLong, float acceptedLat)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!frame.motion.calibrated || dt <= 0) return;
		const float canonicalYaw = -frame.motion.yaw;
		if ((frame.config.motorcycle || frame.config.balanceSteering) && frame.config.dynamicsTrace) {
			float command = dynamics.motorcycleRiderCommand;
			signed char commandSign = command > 0.05f ? 1 : (command < -0.05f ? -1 : 0);
			if (!s_dynamicsTelemetry.motorcycleCommandInitialized
				|| commandSign != s_dynamicsTelemetry.motorcycleCommandSign) {
				LogMotorcycleControl(dynamics, frame, "input", acceptedLong, acceptedLat, canonicalYaw);
				s_dynamicsTelemetry.motorcycleCommandInitialized = true;
				s_dynamicsTelemetry.motorcycleCommandSign = commandSign;
			}
			float correction = fabsf(dynamics.motorcycleSteerCorrection);
			bool recovering = s_dynamicsTelemetry.motorcycleRecovering
				? correction > 0.01f : correction > 0.02f;
			if (recovering != s_dynamicsTelemetry.motorcycleRecovering) {
				LogMotorcycleControl(dynamics, frame, recovering ? "recovery_on" : "recovery_off",
					acceptedLong, acceptedLat, canonicalYaw);
				s_dynamicsTelemetry.motorcycleRecovering = recovering;
			}
			float tireUse = dynamics.patch[0].utilization > dynamics.patch[2].utilization
				? dynamics.patch[0].utilization : dynamics.patch[2].utilization;
			bool saturated = s_dynamicsTelemetry.motorcycleSaturated
				? tireUse > 0.85f : tireUse > 0.95f;
			if (saturated != s_dynamicsTelemetry.motorcycleSaturated) {
				LogMotorcycleControl(dynamics, frame, saturated ? "saturation_on" : "saturation_off",
					acceptedLong, acceptedLat, canonicalYaw);
				s_dynamicsTelemetry.motorcycleSaturated = saturated;
			}
		}

		UpdateLoad(dynamics, frame, load, dt, acceptedLong);
		s_dynamicsTelemetry.summaryTimer += dt;
		if (s_dynamicsTelemetry.summaryTimer >= 1.0f) {
			s_dynamicsTelemetry.summaryTimer = 0;
			Log("dyn: base %08X v %.2f u/r %.2f/%.3f a %.2f/%.2f ar %.3f Mz %.0f load %.0f %.0f/%.0f/%.0f/%.0f use %.2f/%.2f/%.2f/%.2f sub %u bad %u/%u/%u/%u/%u pwr %.0f/%.0f loadc %u/%u/%u m%X %.0f/%.0f>%.0f x%.2f err %.2f/%.2f/%.2f",
				s_dynamicsTelemetry.baseFormID, sqrtf(acceptedLong * acceptedLong + acceptedLat * acceptedLat),
				acceptedLong, canonicalYaw, dynamics.accelerationLong, dynamics.accelerationLat,
				dynamics.yawAcceleration, dynamics.yawMoment,
				dynamics.sumLoad,
				dynamics.patch[0].normalLoad, dynamics.patch[1].normalLoad,
				dynamics.patch[2].normalLoad, dynamics.patch[3].normalLoad,
				dynamics.patch[0].utilization, dynamics.patch[1].utilization,
				dynamics.patch[2].utilization, dynamics.patch[3].utilization,
				dynamics.maxSubsteps, dynamics.nanCount, dynamics.negativeLoadCount,
				dynamics.capacityCount, dynamics.powerCount, dynamics.lateralSignCount,
				dynamics.power, dynamics.unexplainedPower,
				frame.config.conservePartialTireLoad ? 1 : 0,
				dynamics.partialLoadMeasured ? 1 : 0,
				dynamics.partialLoadCoupled ? 1 : 0,
				dynamics.partialLoadMask,
				dynamics.partialLoadRaw, dynamics.partialLoadSource,
				dynamics.partialLoadTarget, dynamics.partialLoadScale,
				dynamics.partialLoadForceResidual,
				dynamics.partialLoadRollResidual,
				dynamics.partialLoadPitchResidual);
			if (s_suspThuds + s_suspStops != s_suspThudsLogged) {
				s_suspThudsLogged = s_suspThuds + s_suspStops;
				Log("susp: thuds %u stops %u", s_suspThuds, s_suspStops);
			}
			if (dynamics.sprungValid)
				Log("sprung: h %.3f/%.2f p %.3f/%.2f r %.3f/%.2f avg %.0f/%.0f/%.0f/%.0f resets %u",
					dynamics.sprungHeave, dynamics.sprungHeaveVel,
					dynamics.sprungPitch, dynamics.sprungPitchVel,
					dynamics.sprungRoll, dynamics.sprungRollVel,
					dynamics.sprungLoadAvg[0], dynamics.sprungLoadAvg[1],
					dynamics.sprungLoadAvg[2], dynamics.sprungLoadAvg[3],
					dynamics.sprungResets);
			DrivingDynamics::Parameters dp = BuildDynamicsParameters(frame.config);
			if (dp.allWheelDrive)
				Log("awd: tc %.3f torque %.0f/%.0f/%.0f/%.0f slipvel %.2f/%.2f/%.2f/%.2f",
					dynamics.carTractionScale,
					dynamics.driveTorque[0], dynamics.driveTorque[1],
					dynamics.driveTorque[2], dynamics.driveTorque[3],
					dynamics.patch[0].wheelOmega * dp.wheelRadiusF - dynamics.patch[0].velocityLong,
					dynamics.patch[1].wheelOmega * dp.wheelRadiusF - dynamics.patch[1].velocityLong,
					dynamics.patch[2].wheelOmega * dp.wheelRadiusR - dynamics.patch[2].velocityLong,
					dynamics.patch[3].wheelOmega * dp.wheelRadiusR - dynamics.patch[3].velocityLong);
			Log("drive: rpm %.0f g %u dir %d cl %.2f sliprpm %.0f chat %u tq %.0f/%.0f axle %.0f boost %u/%.0f wh %.1f/%.1f/%.1f/%.1f slip %.3f/%.3f brake %.0f/%.0f/%.0f/%.0f resist %.0f/%.0f grade %.0f park %u/%.0f pwr %.0f/%.0f/%.0f",
					DrivingDynamics::OmegaToRPM(dynamics.engineOmega),
					dynamics.gear, dynamics.direction, dynamics.clutch,
					dynamics.clutchSlipRPM, dynamics.clutchChatterCount,
					dynamics.engineOutputTorque, dynamics.clutchTorque,
					dynamics.axleTorque,
					frame.presentation.boost ? 1 : 0, frame.presentation.boostCharge,
					dynamics.patch[0].wheelOmega * dp.wheelRadiusF,
					dynamics.patch[1].wheelOmega * dp.wheelRadiusF,
					dynamics.patch[2].wheelOmega * dp.wheelRadiusR,
					dynamics.patch[3].wheelOmega * dp.wheelRadiusR,
					dynamics.patch[2].slipRatio, dynamics.patch[3].slipRatio,
					dynamics.brakeTorque[0], dynamics.brakeTorque[1],
					dynamics.brakeTorque[2], dynamics.brakeTorque[3],
					dynamics.rollingForce, dynamics.dragForce, dynamics.gradeForce,
					dynamics.parkingBrake ? 1 : 0,
					dynamics.contactAccelerationLong * dp.mass,
					dynamics.combustionPower, dynamics.brakePower,
					dynamics.clutchLoss);
			float currentRatio = DrivingDynamics::TransmissionRatio(dynamics, dp);
			float roadRPM = DrivingDynamics::RoadCoupledRPM(
				dynamics.forward, dp.wheelRadiusR, currentRatio);
			UInt32 gearCount = DrivingDynamics::GearCount(dp);
			float topRatio = dp.gearRatio[gearCount - 1] * dp.finalDrive;
			float targetRPM = DrivingDynamics::RoadCoupledRPM(
				frame.config.topSpeed / 70.0f, dp.wheelRadiusR, topRatio);
			Log("gear: g %u>%u/%u reason %s rpm %.0f road %.0f target %.0f threshold %.0f next %.0f margin %.0f sync %.0f/%.0f cut %.2f timer %.2f cool %.2f kick %.2f last %.2f/%u/%u limiter %u/%.2f slipblock %u reversegov %.2f",
				dynamics.gear, dynamics.pendingGear, gearCount,
				ShiftReasonName(dynamics.shiftReason),
				DrivingDynamics::OmegaToRPM(dynamics.engineOmega), roadRPM, targetRPM,
				dynamics.selectedShiftRPM, dynamics.nextGearRPM,
				dynamics.shiftForceMargin, dynamics.shiftTargetRPM,
				dynamics.shiftSyncTorque, dynamics.shiftTorqueScale,
				dynamics.shiftTimer,
				dynamics.shiftCooldown, dynamics.kickdownIntent,
				dynamics.previousThrottle, dynamics.previousBoost ? 1 : 0,
				dynamics.kickdownArmed ? 1 : 0,
				dynamics.limiterActive ? 1 : 0,
				dynamics.limiterDwell, dynamics.shiftSlipBlocked ? 1 : 0,
				dynamics.reverseGovernor);
			Log("surf: cls %u/%u/%u/%u mat %d/%d/%d/%d mu %.2f/%.2f/%.2f/%.2f loadF/L %.3f/%.3f acc %.2f/%.2f lean %.3f/%.3f smoke %u%u%u%u%u%u dust %u%u%u%u%u%u fxS %.2f/%.2f/%.2f/%.2f/%.2f/%.2f fxD %.2f/%.2f/%.2f/%.2f/%.2f/%.2f",
					frame.presentation.surface[0], frame.presentation.surface[1], frame.presentation.surface[2], frame.presentation.surface[3],
					frame.presentation.material[0], frame.presentation.material[1], frame.presentation.material[2], frame.presentation.material[3],
					dynamics.patch[0].mu, dynamics.patch[1].mu,
					dynamics.patch[2].mu, dynamics.patch[3].mu,
					frame.presentation.loadFront, frame.presentation.loadLeft,
					dynamics.loadAccelLong, dynamics.loadAccelLat,
					frame.presentation.pitch, frame.presentation.roll,
					frame.presentation.smoke[0] ? 1 : 0, frame.presentation.smoke[1] ? 1 : 0,
					frame.presentation.smoke[2] ? 1 : 0, frame.presentation.smoke[3] ? 1 : 0,
					frame.presentation.smoke[4] ? 1 : 0, frame.presentation.smoke[5] ? 1 : 0,
					frame.presentation.dust[0] ? 1 : 0, frame.presentation.dust[1] ? 1 : 0,
					frame.presentation.dust[2] ? 1 : 0, frame.presentation.dust[3] ? 1 : 0,
					frame.presentation.dust[4] ? 1 : 0, frame.presentation.dust[5] ? 1 : 0,
					frame.presentation.smokeScale[0], frame.presentation.smokeScale[1],
					frame.presentation.smokeScale[2], frame.presentation.smokeScale[3],
					frame.presentation.smokeScale[4], frame.presentation.smokeScale[5],
					frame.presentation.dustScale[0], frame.presentation.dustScale[1],
					frame.presentation.dustScale[2], frame.presentation.dustScale[3],
					frame.presentation.dustScale[4], frame.presentation.dustScale[5]);
			Log("esc: mode %s active %u blend %.2f beta %.1f yaw %.3f/%.3f err %.3f counter %u steer %.2f/%.1f rate %.2f brake %u/%.3f throttle %.2f",
				HandlingPresetName(frame.config.handlingPreset), frame.stability.active ? 1 : 0,
				frame.stability.blend, frame.stability.sideslip * 57.2957795f,
				frame.stability.desiredYaw, canonicalYaw, frame.stability.yawError,
				frame.stability.counterSteering ? 1 : 0, frame.stability.steeringAssist,
				frame.stability.steeringLimit * 57.2957795f, frame.stability.steeringRate,
				frame.stability.brakePatch, frame.stability.brakeFraction,
				frame.stability.throttleScale);
			//newton = lateral tyre force over the centripetal acceleration the path is
			//actually taking. 1.0 means the force the tyres make is the force that turns
			//the car, anything else means it is being lost or double counted on the way
			float latLoad = dynamics.sumLoad > 1.0f ? dynamics.sumLoad : 1.0f;
			float centripetal = dynamics.forward * dynamics.yawRate;
			float achievedG = fabsf(dynamics.sumLeft) / latLoad;
			float maxUtil = 0, maxSlip = 0;
			for (int w = 0; w < 4; w++) {
				if (dynamics.patch[w].utilization > maxUtil)
					maxUtil = dynamics.patch[w].utilization;
				float sa = fabsf(dynamics.patch[w].slipAngle);
				if (sa > maxSlip) maxSlip = sa;
			}
			float sideslip = frame.stability.sideslip * 57.2957795f;
			Log("grip: cmd %.2f ach %.2f newton %.2f util %.2f slip %.1f scale %.2f "
				"speed %.1f beta %.1f lock %.1f/%.1f base %.1f align %.1f esc %u",
				frame.steering.envelopeG, achievedG,
				fabsf(centripetal) > 0.5f
					? (dynamics.sumLeft / frame.config.mass) / centripetal : 0,
				maxUtil, maxSlip * 57.2957795f, frame.config.lateralGripScale, frame.motion.speed,
				sideslip, frame.steering.angle, frame.steering.cap, frame.steering.baseCap, frame.steering.alignAngle,
				frame.stability.active ? 1 : 0);
			dynamics.nanCount = dynamics.negativeLoadCount = dynamics.capacityCount = 0;
			dynamics.powerCount = dynamics.lateralSignCount = 0;
			dynamics.clutchChatterCount = 0;
			dynamics.maxSubsteps = 0;
			dynamics.unexplainedPower = 0;
		}
		if (!frame.config.dynamicsTrace) return;
		float traceHz = frame.config.dynamicsTraceHz;
		if (traceHz < 1.0f) traceHz = 1.0f; else if (traceHz > 5.0f) traceHz = 5.0f;
		s_dynamicsTelemetry.traceTimer += dt;
		if (s_dynamicsTelemetry.traceTimer < 1.0f / traceHz) return;
		s_dynamicsTelemetry.traceTimer = 0;
		Log("tire: base %08X in %.2f/%.2f/%.2f/%.2f/%.2f/%u state %.2f/%.2f/%.3f FL %u%u/%.2f %.0f %.3f %.2f/%.2f %.3f/%.3f %.0f/%.0f %.2f FR %u%u/%.2f %.0f %.3f %.2f/%.2f %.3f/%.3f %.0f/%.0f %.2f RL %u%u/%.2f %.0f %.3f %.2f/%.2f %.3f/%.3f %.0f/%.0f %.2f RR %u%u/%.2f %.0f %.3f %.2f/%.2f %.3f/%.3f %.0f/%.0f %.2f sum %.0f/%.0f/%.0f ar %.3f true %.2f",
			s_dynamicsTelemetry.baseFormID, frame.actions.throttle, frame.actions.brake, frame.actions.reverse, frame.actions.steer,
			frame.actions.handbrake, frame.actions.boost ? 1 : 0,
			acceptedLong, acceptedLat, canonicalYaw,
			dynamics.patch[0].hit ? 1 : 0, dynamics.patch[0].supported ? 1 : 0,
			dynamics.patch[0].support,
			dynamics.patch[0].normalLoad, dynamics.patch[0].steer,
			dynamics.patch[0].velocityLong, dynamics.patch[0].velocityLat,
			dynamics.patch[0].slipRatio, dynamics.patch[0].slipAngle,
			dynamics.patch[0].forceLong, dynamics.patch[0].forceLat, dynamics.patch[0].utilization,
			dynamics.patch[1].hit ? 1 : 0, dynamics.patch[1].supported ? 1 : 0,
			dynamics.patch[1].support,
			dynamics.patch[1].normalLoad, dynamics.patch[1].steer,
			dynamics.patch[1].velocityLong, dynamics.patch[1].velocityLat,
			dynamics.patch[1].slipRatio, dynamics.patch[1].slipAngle,
			dynamics.patch[1].forceLong, dynamics.patch[1].forceLat, dynamics.patch[1].utilization,
			dynamics.patch[2].hit ? 1 : 0, dynamics.patch[2].supported ? 1 : 0,
			dynamics.patch[2].support,
			dynamics.patch[2].normalLoad, dynamics.patch[2].steer,
			dynamics.patch[2].velocityLong, dynamics.patch[2].velocityLat,
			dynamics.patch[2].slipRatio, dynamics.patch[2].slipAngle,
			dynamics.patch[2].forceLong, dynamics.patch[2].forceLat, dynamics.patch[2].utilization,
			dynamics.patch[3].hit ? 1 : 0, dynamics.patch[3].supported ? 1 : 0,
			dynamics.patch[3].support,
			dynamics.patch[3].normalLoad, dynamics.patch[3].steer,
			dynamics.patch[3].velocityLong, dynamics.patch[3].velocityLat,
			dynamics.patch[3].slipRatio, dynamics.patch[3].slipAngle,
			dynamics.patch[3].forceLong, dynamics.patch[3].forceLat, dynamics.patch[3].utilization,
			dynamics.sumForward, dynamics.sumLeft, dynamics.yawMoment,
			dynamics.yawAcceleration, frame.motion.speed);
		if (frame.config.motorcycle || frame.config.balanceSteering)
			LogMotorcycleControl(dynamics, frame, "sample", acceptedLong, acceptedLat, canonicalYaw);
	}

	void Reset(UInt32 baseFormID)
	{
		s_dynamicsTelemetry = DynamicsTelemetry();
		s_dynamicsTelemetry.baseFormID = baseFormID;
	}
	void ResetTraceTimer() { s_dynTraceTimer = 0; }
	UInt32 BaseFormID() { return s_dynamicsTelemetry.baseFormID; }
	void NoteSuspensionStop() { s_suspStops++; }
	void NoteSuspensionThud() { s_suspThuds++; }
}
