#include "ProfileConfig.h"
#include "ConfigKeys.h"
#include "DashboardPolicy.h"
#include "../camera/CameraMotionPolicy.h"
#include "Log.h"
#include "../src/BicycleMass.h"

namespace Drivables
{
	const char* HandlingPresetName(UInt32 preset)
	{
		if (preset == DrivingDynamics::kHandlingArcade) return "Arcade";
		if (preset == DrivingDynamics::kHandlingSim) return "Sim";
		return "Balanced";
	}

	void ApplyHandlingPreset(Config& c)
	{
		if (c.handlingPreset > DrivingDynamics::kHandlingSim)
			c.handlingPreset = DrivingDynamics::kHandlingBalanced;
		DrivingDynamics::HandlingPresetBundle p =
			DrivingDynamics::ResolveHandlingPreset(c.handlingPreset);
		c.chassisPitchBumpScale *= p.chassisBump;
		//balanced is the authored profile but for its bump scale
		if (c.handlingPreset == DrivingDynamics::kHandlingBalanced) return;
		c.rackInputRate *= p.steeringInputRate;
		c.rackCenterRate *= p.steeringReturnRate;
		c.steerLateralG *= p.steeringAuthority;
		c.steerHighSpeedG *= p.steeringAuthority;
		c.steerHighSpeedRate = DrivingDynamics::Clamp(
			c.steerHighSpeedRate * p.highSpeedInputRate, 0.08f, 1.0f);
		c.tireCornerStiffnessF *= p.tireResponse;
		c.tireCornerStiffnessR *= p.tireResponse;
		c.gripSoft *= p.surfaceGrip;
		c.gripHard *= p.surfaceGrip;
		c.gripMetal *= p.surfaceGrip;
		c.gripWood *= p.surfaceGrip;
		c.tripThreshold = DrivingDynamics::Clamp(c.tripThreshold * p.tripThreshold, 0.60f, 1.0f);
		c.rolloverRecoveryChance = DrivingDynamics::Clamp(
			c.rolloverRecoveryChance * p.recoveryChance, 0, 1.0f);
		c.rolloverRecoveryDelay *= p.recoveryDelay;
	}

	void ValidateGlobalConfig(const Config& config)
	{
		if (config.sndRoll > 1 || config.sndPitch > 1 || config.sndIdle > 1)
			Log("config: global audio controls must be 0 or 1");
		if (config.speedUnits > DashboardPolicy::kKmh)
			Log("config: iSpeedUnits %u is invalid; MPH will be used", config.speedUnits);
		if (config.roadDashboardMode > DashboardPolicy::kOff)
			Log("config: iRoadDashboardMode %u is invalid; Full will be used",
				config.roadDashboardMode);
		if (config.cameraMotion > CameraMotionPolicy::kOff)
			Log("config: iCameraMotion %u is invalid; Full will be used",
				config.cameraMotion);
		if (config.cameraDirectorEnabled > 1 || config.cameraRoadShakeEnabled > 1
			|| config.cameraImpactEffectsEnabled > 1 || config.cameraDynamicFovEnabled > 1
			|| config.cameraRollEnabled > 1 || config.cameraJumpSlowmoEnabled > 1)
			Log("config: camera effect controls must be 0 or 1");
		if (config.lateralGripScale < 0.5f || config.lateralGripScale > 1.5f)
			Log("config: global lateral grip scale %.2f is outside 0.5..1.5", config.lateralGripScale);
	}

	Config FinishLoadedProfile(const char* section, const Config& authored)
	{
		ValidateLoadedProfile(section, authored);
		Config config = authored;
		ApplyHandlingPreset(config);
		ApplyDeformationGate(config);
		return config;
	}
	DrivingDynamics::Parameters BuildDynamicsParameters(const Config& config, bool occupied)
	{
		DrivingDynamics::Parameters p;
		p.bicycle = config.bicycle != 0;
		p.motorcycle = config.motorcycle != 0;
		p.balanceSteering = config.balanceSteering != 0;
		p.deckCarve = config.deckPropulsion && p.balanceSteering;
		p.motorcycleBalanceSpeed = config.balanceSpeed;
		p.motorcycleBalanceFloor = config.balanceFloor;
		if (p.motorcycle || p.deckCarve) p.motorcycleSteerLimit = config.steerMax * 0.0174532925f;
		p.differentialSteering = config.differentialSteering != 0
			&& !p.bicycle && !p.motorcycle;
		p.tracked = p.differentialSteering && config.tracked;
		p.directDrive = config.directDrive != 0;
		bool pedalBike = IsPedalBike(config);
		float minimumMass = p.bicycle ? 15.0f : 100.0f;
		p.mass = config.mass > minimumMass ? config.mass : minimumMass;
		p.mass += BicycleMass::RiderMass(config, occupied);
		p.frontDistance = EffectiveDynamicsFrontDistance(config) / 70.0f;
		p.rearDistance = EffectiveDynamicsRearDistance(config) / 70.0f;
		p.halfTrack = p.bicycle ? 0 : EffectiveDynamicsHalfTrack(config) / 70.0f;
		p.cgHeight = (config.dynamicsCGHeight > 5.0f
			? config.dynamicsCGHeight : 42.0f) / 70.0f;
		p.inertiaScale = config.dynamicsInertiaScale > 0.2f
			? config.dynamicsInertiaScale : 1.45f;
		p.suspensionLoadBlend = config.suspensionLoadBlend;
		p.conservePartialTireLoad = UsesPartialTireLoadConservation(config);
		p.rideFrequencyHz = config.rideFrequencyHz;
		p.tractionControl = config.tractionControl;
		p.allWheelDrive = config.allWheelDrive && !p.bicycle && !p.motorcycle
			&& (!p.differentialSteering || config.tracked);
		p.rideDampingRatio = config.rideDampingRatio;
		p.sprungLoadAuthority = config.sprungLoadAuthority;
		p.springTravelF = config.travelF / 70.0f;
		p.springTravelR = config.travelR / 70.0f;
		p.wheelRadiusF = config.wheelRadF / 70.0f;
		p.wheelRadiusR = config.wheelRadR / 70.0f;
		p.loadSensitivity = config.tireLoadSensitivity;
		p.lateralGripScale = DrivingDynamics::Clamp(config.lateralGripScale, 0.5f, 1.5f);
		float differentialYawRateLow = DrivingDynamics::Clamp(
			config.differentialYawRateLow, 5.0f, 90.0f);
		p.differentialYawRateLow = differentialYawRateLow * 0.0174532925f;
		p.differentialYawRateHigh = DrivingDynamics::Clamp(
			config.differentialYawRateHigh, 5.0f, differentialYawRateLow) * 0.0174532925f;
		p.differentialYawFadeSpeed = DrivingDynamics::Clamp(
			config.differentialYawFadeSpeed, 0.5f, 20.0f);
		p.differentialYawResponse = DrivingDynamics::Clamp(
			config.differentialYawResponse, 0.5f, 12.0f);
		p.differentialYawAcceleration = DrivingDynamics::Clamp(
			config.differentialYawAcceleration, 5.0f, 180.0f) * 0.0174532925f;
		p.differentialRearCasterSpeed = DrivingDynamics::Clamp(config.differentialRearCasterSpeed, 0, 10.0f);
		if (DrivingDynamics::Finite(config.tireLongitudinalStiffness) && config.tireLongitudinalStiffness >= 1000.0f)
			p.longitudinalStiffness = config.tireLongitudinalStiffness;
		if (DrivingDynamics::Finite(config.wheelInertia) && config.wheelInertia > 0)
			p.wheelInertiaF = p.wheelInertiaR = config.wheelInertia;
		if (DrivingDynamics::Finite(config.tireLowSpeedStiffness) && config.tireLowSpeedStiffness >= 100.0f)
			p.lowSpeedStiffness = config.tireLowSpeedStiffness;
		p.cornerStiffnessF = DrivingDynamics::Finite(config.tireCornerStiffnessF)
			&& config.tireCornerStiffnessF > 1000.0f
			? DrivingDynamics::Clamp(config.tireCornerStiffnessF, 5000.0f, 200000.0f)
			: 60000.0f;
		p.cornerStiffnessR = DrivingDynamics::Finite(config.tireCornerStiffnessR)
			&& config.tireCornerStiffnessR > 1000.0f
			? DrivingDynamics::Clamp(config.tireCornerStiffnessR, 5000.0f, 200000.0f)
			: 65000.0f;
		p.engineIdleRPM = config.engineIdleRPM;
		p.engineMaxRPM = config.engineRedlineRPM;
		p.shiftUpLightRPM = config.shiftUpLightRPM;
		p.shiftUpFullRPM = config.shiftUpFullRPM;
		p.shiftDownRPM = config.shiftDownRPM;
		p.shiftUpTime = config.shiftUpTime;
		p.shiftDownTime = config.shiftDownTime;
		p.shiftCooldown = config.shiftCooldown;
		p.limiterShiftDwell = config.limiterShiftDwell;
		p.reverseGovernorGain = config.reverseGovernorGain;
		if (pedalBike) {
			p.engineFriction = 0.30f;
			p.engineFrictionRPM = 0.10f;
			p.engineIdleTorque = 0;
			p.engineIdleGain = 0;
			p.wheelInertiaF = config.humanPowered ? 0.02f : 0.20f;
			p.wheelInertiaR = 0.25f;
			p.wheelDamping = config.humanPowered ? 0.005f : 0.02f;
		}
		p.gearCount = config.gears;
		if (p.gearCount < 1) p.gearCount = 1;
		else if (p.gearCount > DrivingDynamics::kMaxGears)
			p.gearCount = DrivingDynamics::kMaxGears;
		if (p.directDrive) p.gearCount = 1;
		p.finalDrive = config.finalDrive;
		for (UInt32 gear = 0; gear < DrivingDynamics::kMaxGears; gear++)
			p.gearRatio[gear] = config.gearRatio[gear];
		p.reverseRatio = config.reverseRatio;
		float topSpeed = config.topSpeed / 70.0f;
		float minimumTopSpeed = (pedalBike || config.industrialMachine) ? 1.0f : 8.0f;
		if (topSpeed < minimumTopSpeed) topSpeed = minimumTopSpeed;
		bool paddle = config.paddleReverse != 0;
		p.paddleAccel = paddle ? config.paddleAccel : 0;
		float reverseSpeed = paddle ? config.paddleSpeed : config.reverseMax / 70.0f;
		float minimumReverseSpeed = (pedalBike || config.industrialMachine || paddle) ? 0.25f : 3.0f;
		if (reverseSpeed < minimumReverseSpeed) reverseSpeed = minimumReverseSpeed;
		p.reverseMaxSpeed = reverseSpeed;
		float firstCombined = p.gearRatio[0] * p.finalDrive;
		float targetAccel = config.maxForceX * 0.95f;
		if (targetAccel < 6.0f) targetAccel = 6.0f;
		else if (targetAccel > 10.0f) targetAccel = 10.0f;
		p.engineTorque = config.engineTorque > 0 ? config.engineTorque
			: p.mass * targetAccel * p.wheelRadiusR
				/ (firstCombined * p.drivelineEfficiency);
		VehicleTorqueLimits torqueLimits = GetVehicleTorqueLimits(config);
		if (p.engineTorque < torqueLimits.minimum) p.engineTorque = torqueLimits.minimum;
		else if (p.engineTorque > torqueLimits.maximum) p.engineTorque = torqueLimits.maximum;
		p.engineInertia = pedalBike ? 0.15f : 0.32f + p.engineTorque * 0.0002f;
		if (!p.bicycle && !pedalBike && p.engineTorque < 110.0f) {
			//car-sized pumping losses would consume a small engine's entire output
			float engineScale = p.engineTorque / 110.0f;
			p.engineFriction *= engineScale;
			p.engineFrictionRPM *= engineScale;
			p.engineIdleTorque *= engineScale;
			p.engineIdleGain *= engineScale;
			p.engineInertia *= engineScale;
		}
		p.clutchCapacity = p.engineTorque * 1.65f;
		p.clutchEngage = config.clutchEngage;
		p.shiftClutchTorque = config.shiftClutchTorque;
		p.shiftClutchRelease = config.shiftClutchRelease;
		p.differentialLock = config.diffLock;
		//a pedal sprint boosts leg torque the same way nitro boosts an engine
		p.boostTorque = config.power > 0.01f ? config.boostPower / config.power : 1.5f;
		if (p.boostTorque < 1.0f) p.boostTorque = 1.0f;
		else if (p.boostTorque > 2.0f) p.boostTorque = 2.0f;
		p.brakeTorque = config.brakeTorque > 0 ? config.brakeTorque
			: p.mass * 9.81f * 0.95f * p.wheelRadiusR;
		//at a share of one the handbrake locks the rear axle under its static load at peak grip
		float wheelbase = p.frontDistance + p.rearDistance;
		if (config.handbrakeLock > 0 && !p.bicycle && wheelbase > .01f) {
			float rearLock = p.mass * 9.81f * p.frontDistance / wheelbase
				* (std::max)(config.gripSoft, config.gripHard) * p.wheelRadiusR;
			if (DrivingDynamics::Finite(rearLock) && rearLock > 0) p.handbrakeTorque = config.handbrakeLock * rearLock;
		}
		p.aeroDrag = DrivingDynamics::CalibrateAeroDrag(p, topSpeed, !config.industrialMachine);
		return p;
	}
}
