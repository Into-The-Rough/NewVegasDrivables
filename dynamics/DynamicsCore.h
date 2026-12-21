#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "ContactGrip.h"
#include "DeckCarve.h"
#include "MotorcycleDab.h"
#include "PaddleReverse.h"

namespace DrivingDynamics
{
	constexpr int kPatchCount = 4;
	constexpr int kMaxGears = 6;

	enum ShiftReason : std::uint32_t
	{
		kShiftNone,
		kShiftLightLoad,
		kShiftFullLoad,
		kShiftLimiterEscape,
		kShiftLowRPM,
		kShiftKickdown,
		kShiftReversal,
		kShiftCrawl
	};

	enum HandlingPreset : std::uint32_t
	{
		kHandlingArcade,
		kHandlingBalanced,
		kHandlingSim
	};

	struct HandlingPresetBundle
	{
		float steeringInputRate;
		float steeringReturnRate;
		float steeringAuthority;
		float highSpeedInputRate;
		float tireResponse;
		float surfaceGrip;
		float tripThreshold;
		float recoveryChance;
		float recoveryDelay;
		float chassisBump;
	};

	inline HandlingPresetBundle ResolveHandlingPreset(std::uint32_t preset)
	{
		if (preset == kHandlingArcade)
			return { 1.22f, 1.15f, 1.12f, 1.25f, 0.92f, 1.04f, 1.08f, 1.25f, 0.75f, 0.82f };
		if (preset == kHandlingSim)
			return { 0.88f, 0.92f, 0.90f, 0.85f, 1.08f, 0.98f, 0.95f, 0.55f, 1.25f, 1.10f };
		return {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.82f};
	}

	struct MotorcycleControlPreset
	{
		float linearity;
		float crawlLinearity;
		float lowSpeedSteerDegrees;
		float yawFeedback;
		float sideslipFeedback;
		float feedbackLimit;
		float leanFrequencyScale;
	};

	inline MotorcycleControlPreset ResolveMotorcycleControlPreset(std::uint32_t preset,
		bool motorcycle = false)
	{
		if (preset == kHandlingSim)
			return { 1.00f, 1.00f, 38.0f, 0.05f, 0.18f, 0.08f, 1.111111f };
		MotorcycleControlPreset result = preset == kHandlingArcade
			? MotorcycleControlPreset{ 0.60f, 0.35f, 28.0f, 0.10f, 0.35f, 0.14f, 1.50f }
			: MotorcycleControlPreset{ 0.45f, 0.00f, 24.0f, 0.08f, 0.25f, 0.10f, 1.333333f };
		if (motorcycle) {
			result.lowSpeedSteerDegrees = preset == kHandlingArcade ? 36.0f : 32.0f;
			result.yawFeedback *= 1.25f;
			result.sideslipFeedback *= 1.4f;
			result.feedbackLimit *= 1.4f;
		}
		return result;
	}

	struct StabilityPreset
	{
		float armSideslip = 0;
		float fullSideslip = 0;
		float yawErrorArm = 0;
		float armTime = 0;
		float releaseSideslip = 0;
		float releaseTime = 0;
		float alignTime = 1.0f;
		float responseRate = 0;
		float correctionRate = 0;
		float counterSteerLimit = 0;
		float counterSteerRate = 1.0f;
		float autoCounterSteer = 0;
		float maxBrake = 0;
		float minimumThrottle = 1.0f;
	};

	inline StabilityPreset ResolveStabilityPreset(std::uint32_t preset)
	{
		if (preset == kHandlingSim) return {};
		if (preset == kHandlingArcade)
			return { 0.10472f, 0.34907f, 0.12f, 0.06f, 0.05236f, 0.45f,
				0.42f, 7.0f, 10.0f, 0.10472f, 3.0f, 0.25f, 0.28f, 0.10f };
		return { 0.22689f, 0.48869f, 0.25f, 0.14f, 0.08727f, 0.32f,
			0.55f, 4.5f, 7.0f, 0.06981f, 2.25f, 0, 0.18f, 0.55f };
	}

	struct StabilityState
	{
		float armTimer = 0;
		float releaseTimer = 0;
		float blend = 0;
		float correction = 0;
		float sideslip = 0;
		float desiredYaw = 0;
		float yawError = 0;
		float steeringAssist = 0;
		float steeringLimit = 0;
		float steeringRate = 1.0f;
		float throttleScale = 1.0f;
		float brakeFraction = 0;
		std::uint32_t brakePatch = kPatchCount;
		bool counterSteering = false;
		bool active = false;
	};

	struct StabilityInput
	{
		float dt = 0;
		float forward = 0;
		float left = 0;
		float yawRate = 0;
		float steering = 0;
		float playerSteering = 0;
		float wheelbase = 0;
		float throttle = 0;
		float handbrake = 0;
		bool grounded = false;
		bool inhibited = false;
		bool singleTrack = false;
	};

	struct Parameters
	{
		bool bicycle = false;
		bool motorcycle = false;
		bool balanceSteering = false;
		bool differentialSteering = false;
		bool tracked = false;
		bool directDrive = false;
		bool deckCarve = false;
		float mass = 1500.0f;
		float frontDistance = 120.0f / 70.0f;
		float rearDistance = 90.0f / 70.0f;
		float halfTrack = 1.0f;
		float cgHeight = 0.60f;
		float inertiaScale = 1.45f;
		float wheelRadiusF = 30.5f / 70.0f;
		float wheelRadiusR = 34.5f / 70.0f;
		float loadSensitivity = 0.82f;
		float friction = 0.95f;
		float lateralGripScale = 1.0f;
		float longitudinalStiffness = 55000.0f;
		float cornerStiffnessF = 60000.0f;
		float cornerStiffnessR = 65000.0f;
		float stiffnessLoadExponent = 0.40f;
		float relaxationLength = 0.45f;
		float transferResponse = 0.18f;
		float suspensionLoadBlend = 0.20f;
		bool conservePartialTireLoad = false;
		//sprung body: 0 frequency disables, damping is a ratio, authority blends the
		//time-averaged spring loads into the patch distribution (total stays analytic)
		float rideFrequencyHz = 0;
		float rideDampingRatio = 0.32f;
		float sprungLoadAuthority = 0.35f;
		bool tractionControl = false;
		//grip use a governed driven tyre is held at, under saturation so it keeps sideways grip
		float tractionSlipQ = 3.0f;
		//a standing launch spins the driven tyres at idle, this slip allowance fades out by the fade speed
		float tractionLaunchSlip = 2.8f;
		float tractionLaunchFade = 6.0f;
		bool allWheelDrive = false;
		float springTravelF = 0.20f;
		float springTravelR = 0.20f;
		float contactRiseRate = 14.0f;
		float lowSpeedReference = 1.50f;
		float lowSpeedStiffness = 5000.0f;
		std::uint32_t gearCount = 3;
		float gearRatio[kMaxGears] = { 6.8f, 4.2f, 2.8f, 2.1f, 1.6f, 1.3f };
		float finalDrive = 3.55f;
		float reverseRatio = 7.2f;
		float drivelineEfficiency = 0.90f;
		float differentialLock = 0.68f;
		float differentialStiffness = 18.0f;
		float engineIdleRPM = 800.0f;
		float engineMaxRPM = 6300.0f;
		float engineTorque = 180.0f;
		float engineInertia = 0.35f;
		float engineFriction = 24.0f;
		float engineFrictionRPM = 18.0f;
		float engineIdleTorque = 85.0f;
		float engineIdleGain = 1.25f;
		float boostTorque = 1.50f;
		float clutchCapacity = 280.0f;
		float clutchEngage = 5.0f;
		float shiftClutchTorque = 0.5f;
		float shiftClutchRelease = 0.2f;
		float shiftUpLightRPM = 3600.0f;
		float shiftUpFullRPM = 5700.0f;
		float shiftDownRPM = 2400.0f;
		float shiftUpTime = 0.30f;
		float shiftDownTime = 0.20f;
		float shiftCooldown = 0.30f;
		float limiterShiftDwell = 0.20f;
		//a downshift holds the clutch open until the revs are this close to the new gear, at most this long
		float revMatchToleranceRPM = 100.0f;
		float revMatchMaxTime = 0.50f;
		float reverseMaxSpeed = 6.5f;
		float reverseGovernorGain = 5.0f;
		float paddleAccel = 0; //m/s^2 the rider's feet push the bike backward, 0 reverses on the engine
		float wheelInertiaF = 1.80f;
		float wheelInertiaR = 2.00f;
		float wheelDamping = 0.08f;
		float brakeTorque = 5400.0f;
		float brakeBias = 0.62f;
		float handbrakeTorque = 3400.0f;
		float rollingResistance = 0.015f;
		float aeroDrag = 1.50f;
		float differentialYawRateLow = 1.151917f;
		float differentialYawRateHigh = 0.488692f;
		float differentialYawFadeSpeed = 8.0f;
		float differentialYawResponse = 3.5f;
		float differentialYawAcceleration = 1.48353f;
		float differentialCasterRate = 6.283185f;
		float differentialCasterLimit = 1.43117f;
		float differentialRearCasterSpeed = 0;
		float motorcycleRollFrequency = 0.90f;
		float motorcycleRollDamping = 0.95f;
		float motorcycleMaxLean = 0.65f;
		float motorcycleBalanceSpeed = 5.0f;
		float motorcycleBalanceFloor = 1.5f;
		float motorcycleSteerLimit = 0.52f;
	};

	struct ContactPatch
	{
		bool hit = false;
		bool supported = false;
		float support = 0;
		float contactTarget = 0;
		bool contactInitialized = false;
		float x = 0;
		float y = 0;
		float steer = 0;
		float normalLoad = 0;
		float velocityLong = 0;
		float velocityLat = 0;
		float wheelOmega = 0;
		float slipRatio = 0;
		float slipAngle = 0;
		float slipPower = 0;
		float mu = 0;
		float forceLong = 0;
		float forceLat = 0;
		float relaxedLong = 0;
		float relaxedLat = 0;
		float utilization = 0;
		float capacity = 0;
		float longitudinalGain = 0;		//newtons per m/s of tread speed this substep, the wheel step takes it implicitly
		float slipGain = 0; //newtons per m/s of slip velocity before the tyre saturates
	};

	struct FrameInput
	{
		float dt = 0;
		float steering = 0;
		float differentialSteering = 0;
		float loadTargetLong = 0;
		float loadTargetLat = 0;
		float longitudinalRequest[kPatchCount] = {};
		float treadSpeed[kPatchCount] = {};
		bool freeRolling[kPatchCount] = {};
		bool longitudinalEnabled[kPatchCount] = {};
		bool hit[kPatchCount] = {};
		bool supported[kPatchCount] = {};
		float support[kPatchCount] = {};
		float suspensionLoad[kPatchCount] = {};
		bool suspensionLoadMeasured = false;
		bool suspensionLoadAuthority = false;
		float surfaceFriction[kPatchCount] = {};
		//newtons a driven tyre can push along a climbable face it is pressed against
		float climbCapacity[kPatchCount] = {};
		//metres of spring deflection from authored rest, positive compressed, plus its
		//rate; sprungMeasured gates the sprung body so unfed paths stay byte-identical
		float springDeflection[kPatchCount] = {};
		float springDeflectionRate[kPatchCount] = {};
		bool sprungMeasured = false;
		bool prescribedLongitudinal = false;
		bool drivetrain = false;
		bool integrate = false;
		bool positivePowerAllowed = false;
		bool engineOn = false;
		bool boost = false;
		float throttle = 0;
		float brake = 0;
		float handbrake = 0;
		float driveDirection = 0;
		float paddle = 0; //0..1 reverse request carried by the feet instead of the engine
		float gradeAcceleration = 0;
		//body acceleration along forward that the solver did not command, read back from havok
		float observedAccelerationLong = 0;
		float externalAccelerationLong = 0;
		float externalAccelerationLat = 0;
		float normalAcceleration = 9.81f;
		bool parkHold = false;
		//out of gear: the clutch stays open and the throttle revs the engine free of the wheels
		bool neutral = false;
		float stabilityBrake = 0;
		std::uint32_t stabilityBrakePatch = kPatchCount;
		float motorcycleTractionControl = 0;
		//0 to 1 of the slip governor lent to a profile that has none of its own
		float tractionAid = 0;
		//the grip use the lent governor holds a driven tyre at, a profile's own higher hold comes down to it by the share lent
		float tractionAidSlipQ = 3.0f;
		bool motorcycleAbs = false;
		bool motorcycleDonutAllowed = false;
		float motorcycleRiderCommand = 0;
		float motorcycleLateralG = 0;
		std::uint32_t motorcycleHandlingPreset = kHandlingBalanced;
		float motorcycleFootDown = 0; //0..1, a planted foot opens the crawl lock toward the profile lock
	};

	struct SurfaceMemory
	{
		std::uint8_t stable = 0;
		std::uint8_t candidate = 0;
		float candidateTime = 0;
		bool initialized = false;
	};

	struct ContactReleaseGrace
	{
		float remaining = 0;
	};

	enum LandingContactEvent : std::uint8_t
	{
		kLandingContactNone,
		kLandingContactTakeoff,
		kLandingContactCandidate,
		kLandingContactAbort,
		kLandingContactCommit
	};

	struct LandingContactGate
	{
		bool flight = false;
		bool candidate = false;
		bool clearAir = false;
		//origin above the highest fresh wheel probe hit while in flight, game units, negative unknown
		float groundGap = -1;
		float contactTime = 0;
		float releaseTime = 0;
	};

	struct LandingImpulseInput
	{
		float verticalSpeed = 0;
		float mass = 1500.0f;
		float frontDistance = 120.0f / 70.0f;
		float rearDistance = 90.0f / 70.0f;
		float halfTrack = 1.0f;
		float inertiaScale = 1.45f;
		std::int8_t axle = 0;
		std::int8_t side = 0;
		bool chassis = false;
		bool bottomed = false;
	};

	struct LandingImpulse
	{
		float reboundSpeed = 0;
		float pitchRate = 0;
		float rollRate = 0;
		float restitution = 0;
		bool valid = false;
	};

	struct LandingResponseState
	{
		float strongestImpact = 0;
		float servicedImpact = 0;
		float reboundSpeedSquared = 0;
		float reboundBudgetSquared = 0;
		float separationTime = 0;
		float settledTime = 0;
		std::uint8_t responseCount = 0;
		bool rearmed = false;
	};

	struct TumbleDamageState
	{
		float peakEnergyKJ = 0;
		float peakRequested = 0;
		float spent = 0;
		bool active = false;
	};

	struct AirborneAttitude
	{
		float pitch = 0;
		float roll = 0;
		float pitchRate = 0;
		float rollRate = 0;
		bool tumbling = false;
	};

	struct AirborneAttitudeInput
	{
		float dt = 0;
		float horizontalSpeed = 0;
		float verticalSpeed = 0;
		float mass = 1500.0f;
		float wheelbase = 3.0f;
		float track = 2.0f;
		float inertiaScale = 1.45f;
		bool selfRighting = false;
		bool stabilized = false;
	};

	struct AirborneContact
	{
		float upDot = 1.0f;
		float verticalRadius = 0;
		float contactGap = 0;
		bool wheelEligible = true;
		bool chassisContact = false;
		bool inverted = false;
	};

	struct AirbornePresentation
	{
		float cameraLag = 0;
		float cameraVelocity = 0;
		float heave = 0;
		float heaveRate = 0;
		float pitchJiggle = 0;
		float rollJiggle = 0;
		float pitchJiggleRate = 0;
		float rollJiggleRate = 0;
		float wheelOffset[4] = {};
		float wheelRate[4] = {};
		bool flight = false;
	};

	struct GroundedPitchState
	{
		float angle = 0;
		float rate = 0;
	};

	struct GroundedPitchInput
	{
		float dt = 0;
		float target = 0;
		float frequency = 2.663f;
		float damping = 0.117f;
		float rateImpulse = 0;
		float angularAcceleration = 0;
	};

	struct MotorcycleDonut
	{
		float held = 0;
		float blend = 0;
		bool active = false;
		bool blocked = false;
		float yawMoment = 0;
	};

	struct State
	{
		MotorcycleDonut donut;
		ContactPatch patch[kPatchCount];
		float forward = 0;
		float left = 0;
		float yawRate = 0;
		float leanAngle = 0;
		float leanRate = 0;
		float motorcycleRiderCommand = 0;
		float motorcycleBalanceBlend = 0;
		float motorcycleCrawlSteer = 0;
		float motorcycleTargetAcceleration = 0;
		float motorcycleTargetYaw = 0;
		float motorcycleSideslip = 0;
		float motorcycleYawError = 0;
		float motorcycleSteerFeedForward = 0;
		float motorcycleSteerYawFeedback = 0;
		float motorcycleSteerSideslipFeedback = 0;
		float motorcycleSteerCorrection = 0;
		float motorcycleSteerOutput = 0;
		float motorcycleLeanTarget = 0;
		float motorcycleThrottleScale = 1.0f;
		float carTractionScale = 1.0f;
		//slip velocity the traction control brake holds each rear tyre under, negative while it holds none
		float tractionHold[kPatchCount] = {-1.0f, -1.0f, -1.0f, -1.0f};
		float differentialTargetYaw = 0;
		float differentialYawMoment = 0;
		float heading = 0;
		float positionX = 0;
		float positionY = 0;
		float headingDelta = 0;
		float loadAccelLong = 0;
		float loadAccelLat = 0;
		float sumLoad = 0;
		float measuredLoad = 0;
		float partialLoadRaw = 0;
		float partialLoadSource = 0;
		float partialLoadTarget = 0;
		float partialLoadScale = 1.0f;
		float partialLoadForceResidual = 0;
		float partialLoadRollResidual = 0;
		float partialLoadPitchResidual = 0;
		std::uint32_t partialLoadMask = 0;
		bool partialLoadMeasured = false;
		bool partialLoadCoupled = false;
		float sumForward = 0;
		float sumLeft = 0;
		float yawMoment = 0;
		float accelerationLong = 0;
		float accelerationLat = 0;
		float contactAccelerationLong = 0;
		float contactAccelerationLat = 0;
		float sprungHeave = 0;
		float sprungHeaveVel = 0;
		float sprungPitch = 0;
		float sprungPitchVel = 0;
		float sprungRoll = 0;
		float sprungRollVel = 0;
		float sprungLoad[kPatchCount] = {};
		float sprungLoadAvg[kPatchCount] = {};
		float sprungRest[kPatchCount] = {};
		float sprungRestTime = 0;
		float sprungGapTime = 0;
		bool sprungValid = false;
		std::uint32_t sprungResets = 0;
		float yawAcceleration = 0;
		float power = 0;
		float unexplainedPower = 0;
		float engineOmega = 0;
		float engineOutputTorque = 0;
		float clutch = 1.0f;
		float clutchTorque = 0;
		float clutchSlipRPM = 0;
		float axleTorque = 0;
		float driveTorque[kPatchCount] = {};
		float climbCapacity[kPatchCount] = {};
		float climbForce[kPatchCount] = {};
		float brakeTorque[kPatchCount] = {};
		float dragForce = 0;
		float rollingForce = 0;
		float gradeForce = 0;
		float paddleForce = 0;
		float parkingForce = 0;
		float parkingLateralForce = 0;
		float externalForward = 0;
		float externalLeft = 0;
		float combustionPower = 0;
		float brakePower = 0;
		float clutchLoss = 0;
		float shiftTimer = 0;
		float shiftDuration = 0;
		float shiftCooldown = 0;
		float limiterDwell = 0;
		float selectedShiftRPM = 0;
		float nextGearRPM = 0;
		float shiftForceMargin = 0;
		float shiftTargetRPM = 0;
		float shiftSyncTorque = 0;
		float shiftTorqueScale = 1.0f;
		float revMatchTime = 0;
		float previousThrottle = 0;
		float kickdownIntent = 0;
		float reverseGovernor = 0;
		float pedal = 0; //driver throttle before the traction trims
		float hiddenSample = 0;
		float hiddenAccel = 0;
		float hiddenAccelHeld = 0;
		float cruiseLoad = 0;
		float takenSpeed = 0;
		float takenPedal = 0;
		float easedPedal = 0;
		float landedSpeed = 0;
		float refusedLoad = 0;
		float refusedPedal = 0;
		std::uint32_t takenGear = 0;
		std::uint32_t refusedGear = 0;
		bool landing = false;
		std::uint32_t gear = 1;
		std::uint32_t pendingGear = 1;
		std::uint32_t shiftFromGear = 1;
		std::uint32_t shiftReason = kShiftNone;
		std::int32_t direction = 1;
		bool parkingBrake = false;
		bool shiftChanged = false;
		bool shiftEngaging = false;
		bool revMatching = false;
		bool shiftSlipBlocked = false;
		bool kickdownArmed = true;
		bool previousBoost = false;
		bool limiterActive = false;
		std::uint32_t clutchChatterCount = 0;
		std::uint32_t nanCount = 0;
		std::uint32_t negativeLoadCount = 0;
		std::uint32_t capacityCount = 0;
		std::uint32_t powerCount = 0;
		std::uint32_t lateralSignCount = 0;
		std::uint32_t maxSubsteps = 0;
		std::uint32_t lastSubsteps = 0;
	};

	inline bool Finite(float value)
	{
		return std::isfinite(value);
	}

	inline float Smooth(float value)
	{
		if (value <= 0) return 0;
		if (value >= 1.0f) return 1.0f;
		return value * value * (3.0f - 2.0f * value);
	}

	inline bool ParkingHoldRequested(bool engineOn, float throttle, float handbrake)
	{
		return !engineOn || std::fabs(throttle) < 0.001f || handbrake > 0.001f;
	}

	inline float Clamp(float value, float low, float high)
	{
		if (value < low) return low;
		if (value > high) return high;
		return value;
	}

	inline float ApproachLinear(float value, float target, float rate, float step)
	{
		float change = rate * step;
		if (value < target) {
			value += change;
			if (value > target) value = target;
		}
		else if (value > target) {
			value -= change;
			if (value < target) value = target;
		}
		return value;
	}

	inline void UpdateStabilityController(StabilityState& state,
		const StabilityPreset& preset, const StabilityInput& input)
	{
		if (preset.armSideslip <= 0 || !Finite(input.dt) || input.dt <= 0
			|| !Finite(input.forward) || !Finite(input.left) || !Finite(input.yawRate)
			|| !Finite(input.steering) || !Finite(input.playerSteering)
			|| !Finite(input.wheelbase) || !Finite(input.throttle)
			|| !Finite(input.handbrake)) {
			state = StabilityState();
			return;
		}
		float step = input.dt < 0.0666667f ? input.dt : 0.0666667f;
		float speed = std::fabs(input.forward);
		float reference = speed > 2.5f ? speed : 2.5f;
		state.sideslip = std::atan2(input.left, reference);
		float wheelbase = input.wheelbase > 0.5f ? input.wheelbase : 0.5f;
		float normalYaw = input.forward * std::tan(input.steering) / wheelbase;
		float alignTime = preset.alignTime > 0.1f ? preset.alignTime : 0.1f;
		float recoveryYaw = Clamp(state.sideslip / alignTime, -1.6f, 1.6f);
		float absSlip = std::fabs(state.sideslip);
		float severityRange = preset.fullSideslip - preset.armSideslip;
		if (severityRange < 0.01f) severityRange = 0.01f;
		float severity = Smooth((absSlip - preset.armSideslip) / severityRange);
		state.desiredYaw = normalYaw + (recoveryYaw - normalYaw) * severity;
		state.yawError = state.desiredYaw - input.yawRate;
		float absError = std::fabs(state.yawError);
		float minimumSpeed = input.singleTrack ? 2.5f : 5.0f;
		bool usable = input.grounded && !input.inhibited && input.handbrake < 0.05f
			&& input.forward > minimumSpeed;
		bool slide = absSlip >= preset.armSideslip
			|| (absSlip >= preset.armSideslip * 0.80f
				&& absError >= preset.yawErrorArm * 2.5f);
		if (!usable) {
			state.active = false;
			state.armTimer = state.releaseTimer = 0;
		}
		else if (!state.active) {
			state.armTimer = slide ? state.armTimer + step : 0;
			if (state.armTimer >= preset.armTime) {
				state.active = true;
				state.releaseTimer = 0;
			}
		}
		else {
			bool settled = absSlip < preset.releaseSideslip
				&& absError < preset.yawErrorArm * 0.60f;
			state.releaseTimer = settled ? state.releaseTimer + step : 0;
			if (state.releaseTimer >= preset.releaseTime) {
				state.active = false;
				state.armTimer = state.releaseTimer = 0;
			}
		}
		float yawSeverity = preset.yawErrorArm > 0
			? Smooth((absError - preset.yawErrorArm) / (preset.yawErrorArm * 3.0f)) : 0;
		float targetBlend = state.active ? (severity > yawSeverity ? severity : yawSeverity) : 0;
		if (state.active && targetBlend < 0.25f) targetBlend = 0.25f;
		state.blend = ApproachLinear(state.blend, targetBlend,
			state.active ? preset.responseRate : preset.responseRate * 1.5f, step);
		float correctionTarget = state.active && preset.yawErrorArm > 0
			? Clamp(state.yawError / (preset.yawErrorArm * 3.0f), -1.0f, 1.0f)
				* state.blend : 0;
		state.correction = ApproachLinear(state.correction, correctionTarget,
			preset.correctionRate, step);
		state.counterSteering = input.playerSteering * state.sideslip > 0.001f;
		state.steeringAssist = 0;
		bool automatic = state.active && preset.autoCounterSteer > 0 && state.blend > 0;
		if (automatic) {
			float target = (state.sideslip < 0 ? -1.0f : 1.0f)
				* preset.autoCounterSteer * state.blend;
			//added to the driver's demand, a driver steering the other way keeps the rest of the lock
			if (target * input.playerSteering <= 0) state.steeringAssist = target;
			else if (std::fabs(input.playerSteering) < std::fabs(target))
				state.steeringAssist = target - input.playerSteering;
		}
		//the wider lock and faster rack are for steering that reaches the rack against the slide
		bool countering = (input.playerSteering + state.steeringAssist) * state.sideslip > 0.001f;
		if (state.active && countering && state.blend > 0) {
			state.steeringLimit = preset.counterSteerLimit * state.blend;
			state.steeringRate = 1.0f
				+ (preset.counterSteerRate - 1.0f) * state.blend;
		} else {
			state.steeringLimit = 0;
			state.steeringRate = 1.0f;
		}
		state.throttleScale = state.active
			? 1.0f - (1.0f - preset.minimumThrottle) * state.blend : 1.0f;
		state.brakeFraction = 0;
		state.brakePatch = kPatchCount;
		if (!input.singleTrack && state.active && std::fabs(state.correction) > 0.01f) {
			state.brakeFraction = preset.maxBrake * std::fabs(state.correction);
			bool left = state.correction > 0;
			bool opposeYaw = state.correction * input.yawRate < 0;
			state.brakePatch = (opposeYaw ? 0u : 2u) + (left ? 0u : 1u);
		}
	}

	inline bool AdvanceSurface(SurfaceMemory& memory, std::uint8_t observed,
		bool valid, float step, float holdTime)
	{
		if (!valid || !Finite(step) || step <= 0) {
			memory.candidate = memory.stable;
			memory.candidateTime = 0;
			return false;
		}
		if (!memory.initialized) {
			memory.stable = memory.candidate = observed;
			memory.candidateTime = 0;
			memory.initialized = true;
			return true;
		}
		if (observed == memory.stable) {
			memory.candidate = memory.stable;
			memory.candidateTime = 0;
			return false;
		}
		if (observed != memory.candidate) {
			memory.candidate = observed;
			memory.candidateTime = step;
		}
		else memory.candidateTime += step;
		if (memory.candidateTime < holdTime) return false;
		memory.stable = observed;
		memory.candidateTime = 0;
		return true;
	}

	inline float ContactSupport(float distance, float fullDistance, float releaseDistance)
	{
		if (!Finite(distance) || !Finite(fullDistance) || !Finite(releaseDistance)) return 0;
		if (distance <= fullDistance) return 1.0f;
		if (distance >= releaseDistance || releaseDistance <= fullDistance) return 0;
		return 1.0f - Smooth((distance - fullDistance) / (releaseDistance - fullDistance));
	}

	inline float PlaneRideHeight(float frontRide, float rearRide,
		float frontDistance, float rearDistance)
	{
		float wheelbase = frontDistance + rearDistance;
		if (!Finite(frontRide) || !Finite(rearRide) || !Finite(wheelbase)
			|| frontDistance <= 0 || rearDistance <= 0) return 0;
		return (frontRide * rearDistance + rearRide * frontDistance) / wheelbase;
	}

	inline bool PlaneRideDatum(float frontRide, float rearRide,
		float frontDistance, float rearDistance, float minRide, float maxRide,
		float maxGrade, float& ride)
	{
		float wheelbase = frontDistance + rearDistance;
		if (!Finite(frontRide) || !Finite(rearRide) || !Finite(wheelbase)
			|| frontDistance <= 0 || rearDistance <= 0) return false;
		ride = PlaneRideHeight(frontRide, rearRide, frontDistance, rearDistance);
		float grade = std::atan((frontRide - rearRide) / wheelbase);
		return Finite(ride) && Finite(grade) && ride >= minRide && ride <= maxRide
			&& std::fabs(grade) <= maxGrade;
	}

	inline float PlaneNormalDistance(float bodyZ, float anchor, float groundZ,
		float forwardOffset, float lateralOffset, float pitch, float roll)
	{
		float forwardSlope = std::tan(pitch);
		float lateralSlope = std::tan(roll);
		float vertical = bodyZ + anchor + forwardSlope * forwardOffset
			- lateralSlope * lateralOffset - groundZ;
		return vertical / std::sqrt(1.0f + forwardSlope * forwardSlope
			+ lateralSlope * lateralSlope);
	}

	inline void PlaneCarrierInput(float forward, float left, float pitch, float roll,
		float& carrierForward, float& carrierLeft)
	{
		float pitchSlope = std::tan(pitch);
		float rollSlope = std::tan(roll);
		float pitchLength = std::sqrt(1.0f + pitchSlope * pitchSlope);
		float planeLength = std::sqrt(1.0f + pitchSlope * pitchSlope + rollSlope * rollSlope);
		float leftLength = pitchLength * planeLength;
		float targetForward = forward / pitchLength - left * rollSlope * pitchSlope / leftLength;
		float targetLeft = left * (1.0f + pitchSlope * pitchSlope) / leftLength;
		float targetVertical = forward * pitchSlope / pitchLength + left * rollSlope / leftLength;
		carrierForward = targetForward + pitchSlope * targetVertical;
		carrierLeft = targetLeft + rollSlope * targetVertical;
	}

	inline LandingContactEvent AdvanceLandingContact(LandingContactGate& gate,
		bool anyContact, bool bothAxles, float totalSupport, float step)
	{
		constexpr float kTakeoffSeparationTime = 0.08f;
		if (!Finite(step) || step <= 0) return kLandingContactNone;
		if (!Finite(totalSupport) || totalSupport < 0) totalSupport = 0;
		if (!Finite(gate.releaseTime) || gate.releaseTime < 0) gate.releaseTime = 0;
		if (!gate.flight) {
			if (anyContact) {
				gate.releaseTime = 0;
				return kLandingContactNone;
			}
			gate.releaseTime += step;
			if (gate.releaseTime + 0.000001f < kTakeoffSeparationTime)
				return kLandingContactNone;
			gate.flight = true;
			gate.candidate = false;
			gate.contactTime = 0;
			gate.releaseTime = 0;
			return kLandingContactTakeoff;
		}
		gate.releaseTime = 0;
		if (!anyContact) {
			if (!gate.candidate) return kLandingContactNone;
			gate.candidate = false;
			gate.contactTime = 0;
			return kLandingContactAbort;
		}
		if (!gate.candidate) {
			gate.candidate = true;
			gate.contactTime = step;
			return kLandingContactCandidate;
		}
		gate.contactTime += step;
		bool stableAxles = bothAxles && totalSupport >= 0.35f
			&& gate.contactTime >= 0.04f;
		bool stablePartial = totalSupport >= 0.12f
			&& gate.contactTime >= 0.12f;
		if (!stableAxles && !stablePartial) return kLandingContactNone;
		gate.flight = false;
		gate.candidate = false;
		gate.contactTime = 0;
		gate.releaseTime = 0;
		return kLandingContactCommit;
	}

	inline float AdvanceContinuousFallTimer(float elapsed, float verticalSpeed,
		bool airborne, float step)
	{
		if (!Finite(elapsed) || elapsed < 0 || !Finite(verticalSpeed)) return 0;
		if (!airborne || verticalSpeed >= 0) return 0;
		if (!Finite(step) || step <= 0 || verticalSpeed >= -2.0f) return elapsed;
		float next = elapsed + step;
		return Finite(next) ? next : 0;
	}

	inline LandingImpulse ResolveLandingImpulse(const LandingImpulseInput& input)
	{
		LandingImpulse result;
		if (!Finite(input.verticalSpeed) || input.verticalSpeed <= 0
			|| !Finite(input.mass) || input.mass <= 0
			|| !Finite(input.frontDistance) || input.frontDistance <= 0
			|| !Finite(input.rearDistance) || input.rearDistance <= 0
			|| !Finite(input.halfTrack) || input.halfTrack <= 0
			|| !Finite(input.inertiaScale) || input.inertiaScale <= 0)
			return result;
		float severity = Smooth(Clamp((input.verticalSpeed - 2.0f) / 12.0f, 0, 1));
		if (input.chassis || input.bottomed)
			result.restitution = 0.11f + severity * 0.03f + (input.bottomed ? 0.02f : 0);
		else if (input.axle || input.side)
			result.restitution = 0.08f + severity * 0.03f;
		else result.restitution = 0.10f + severity * 0.03f;
		result.restitution = Clamp(result.restitution, 0.07f, 0.18f);
		result.reboundSpeed = Clamp(input.verticalSpeed * result.restitution, 0, 2.2f);

		float wheelbase = input.frontDistance + input.rearDistance;
		float track = input.halfTrack * 2.0f;
		float impulse = input.mass * (input.verticalSpeed + result.reboundSpeed);
		float angularScale = (input.chassis || input.bottomed) ? 0.25f : 1.0f;
		if (input.axle) {
			float arm = input.axle < 0 ? input.frontDistance : input.rearDistance;
			float pitchInertia = input.mass * (wheelbase * wheelbase + track * track)
				* input.inertiaScale / 12.0f;
			float radians = impulse * arm / pitchInertia * 0.025f * angularScale;
			result.pitchRate = Clamp(-input.axle * radians * 57.2957795f, -20.0f, 20.0f);
		}
		if (input.side) {
			float rollInertia = input.mass * (track * track + wheelbase * wheelbase * 0.16f)
				* input.inertiaScale / 12.0f;
			float radians = impulse * input.halfTrack / rollInertia * 0.018f * angularScale;
			result.rollRate = Clamp(-input.side * radians * 57.2957795f, -16.0f, 16.0f);
		}
		result.valid = Finite(result.reboundSpeed) && Finite(result.pitchRate)
			&& Finite(result.rollRate) && Finite(result.restitution);
		if (!result.valid) result = LandingImpulse();
		return result;
	}

	inline float LandingResponseBudgetSpeedSquared(const LandingResponseState& state)
	{
		if (!Finite(state.reboundBudgetSquared) || state.reboundBudgetSquared <= 0)
			return 0;
		return state.reboundBudgetSquared;
	}

	inline bool AdvanceLandingResponseSeparation(LandingResponseState& state,
		bool separated, float step)
	{
		constexpr float kSeparationTime = 0.08f;
		if (!state.responseCount || state.rearmed) return false;
		if (!Finite(step) || step <= 0 || !separated) {
			state.separationTime = 0;
			return false;
		}
		state.separationTime += step;
		if (state.separationTime + 0.000001f < kSeparationTime) return false;
		state.separationTime = kSeparationTime;
		state.rearmed = true;
		return true;
	}

	inline bool AdvanceLandingResponseSettling(LandingResponseState& state,
		bool settled, float step)
	{
		constexpr float kSettledTime = 0.60f;
		if (!state.responseCount) return false;
		if (!Finite(step) || step <= 0 || !settled) {
			state.settledTime = 0;
			return false;
		}
		state.settledTime += step;
		if (state.settledTime + 0.000001f < kSettledTime) return false;
		state = LandingResponseState();
		return true;
	}

	inline float AuthorizeLandingResponse(LandingResponseState& state,
		float impactSpeed, float requestedRebound)
	{
		constexpr float kStrongerRatio = 1.20f;
		constexpr float kStrongerDelta = 1.50f;
		if (!Finite(impactSpeed) || impactSpeed <= 0
			|| !Finite(requestedRebound) || requestedRebound <= 0
			|| !Finite(state.strongestImpact) || !Finite(state.servicedImpact)
			|| !Finite(state.reboundSpeedSquared) || !Finite(state.reboundBudgetSquared)
			|| state.strongestImpact < 0 || state.servicedImpact < 0
			|| state.reboundSpeedSquared < 0 || state.reboundBudgetSquared < 0)
			return 0;
		if (state.responseCount) {
			bool materiallyStronger = impactSpeed >= state.servicedImpact * kStrongerRatio
				&& impactSpeed - state.servicedImpact >= kStrongerDelta;
			if (!state.rearmed || !materiallyStronger) return 0;
		}
		float nextBudget = requestedRebound * requestedRebound;
		if (nextBudget < state.reboundBudgetSquared)
			nextBudget = state.reboundBudgetSquared;
		float remaining = nextBudget - state.reboundSpeedSquared;
		if (remaining <= 0) return 0;
		float allowed = std::sqrt(remaining);
		if (allowed > requestedRebound) allowed = requestedRebound;
		if (!Finite(allowed) || allowed <= 0) return 0;
		if (impactSpeed > state.strongestImpact) state.strongestImpact = impactSpeed;
		state.reboundBudgetSquared = nextBudget;
		state.reboundSpeedSquared += allowed * allowed;
		state.servicedImpact = impactSpeed;
		state.separationTime = 0;
		state.settledTime = 0;
		state.rearmed = false;
		if (state.responseCount < 0xFF) state.responseCount++;
		return allowed;
	}

	inline float AuthorizeTumbleDamage(TumbleDamageState& state,
		float energyKJ, float requestedDamage, float damageBudget)
	{
		if (!Finite(energyKJ) || energyKJ <= 0
			|| !Finite(requestedDamage) || requestedDamage <= 0
			|| !Finite(damageBudget) || damageBudget <= 0
			|| !Finite(state.peakEnergyKJ) || !Finite(state.peakRequested)
			|| !Finite(state.spent) || state.peakEnergyKJ < 0
			|| state.peakRequested < 0 || state.spent < 0)
			return 0;
		if (state.active) {
			float threshold = state.peakEnergyKJ * 1.18f;
			if (threshold < state.peakEnergyKJ + 20.0f)
				threshold = state.peakEnergyKJ + 20.0f;
			if (energyKJ < threshold) return 0;
		}
		float incremental = state.active ? requestedDamage - state.peakRequested : requestedDamage;
		float remaining = damageBudget - state.spent;
		if (incremental > remaining) incremental = remaining;
		if (incremental <= 0) {
			if (energyKJ > state.peakEnergyKJ) state.peakEnergyKJ = energyKJ;
			if (requestedDamage > state.peakRequested) state.peakRequested = requestedDamage;
			return 0;
		}
		state.active = true;
		state.peakEnergyKJ = energyKJ;
		state.peakRequested = requestedDamage;
		state.spent += incremental;
		return incremental;
	}

	inline float LandingCollisionSpeed(float verticalSpeed, float fallTime, bool tumbled)
	{
		if (!Finite(verticalSpeed) || !Finite(fallTime)
			|| verticalSpeed < 0 || fallTime < 0)
			return 0;
		if (verticalSpeed > 0)
			return verticalSpeed * (tumbled ? 1.15f : 1.70f);
		return fallTime * 20.0f;
	}

	inline bool AirborneAttitudeTumbled(float pitch, float roll,
		float pitchRate, float rollRate, bool selfRighting)
	{
		float pitchRadians = pitch * 0.0174532925f;
		float rollRadians = roll * 0.0174532925f;
		if (selfRighting)
			return std::cos(pitchRadians) <= 0.17f || std::cos(rollRadians) <= 0.17f;
		return std::cos(pitchRadians) <= 0.42f || std::cos(rollRadians) <= 0.42f
			|| (std::fabs(pitchRate) > 32.0f && std::fabs(pitch) > 12.0f)
			|| (std::fabs(rollRate) > 22.0f && std::fabs(roll) > 8.0f);
	}

	inline void BeginAirborneAttitude(AirborneAttitude& state, float pitch, float roll,
		float pitchRate, float rollRate, bool selfRighting = false,
		bool stabilized = false)
	{
		state.pitch = Clamp(pitch, -360.0f, 360.0f);
		state.roll = Clamp(roll, -360.0f, 360.0f);
		state.pitchRate = Clamp(pitchRate, -180.0f, 180.0f);
		state.rollRate = Clamp(rollRate, -180.0f, 180.0f);
		state.tumbling = !stabilized && AirborneAttitudeTumbled(state.pitch,
			state.roll, state.pitchRate, state.rollRate, selfRighting);
	}

	inline AirborneContact EvaluateAirborneContact(const AirborneAttitude& state,
		float groundGap, float verticalSpeed, float frontDistance, float rearDistance,
		float halfTrack, float halfHeight, bool roundedSupport = false)
	{
		AirborneContact result;
		if (!Finite(state.pitch) || !Finite(state.roll) || !Finite(groundGap)
			|| !Finite(verticalSpeed) || !Finite(frontDistance) || frontDistance <= 0
			|| !Finite(rearDistance) || rearDistance <= 0
			|| !Finite(halfTrack) || halfTrack < 0
			|| !Finite(halfHeight) || halfHeight <= 0)
			return result;
		float pitch = state.pitch * 0.0174532925f;
		float roll = state.roll * 0.0174532925f;
		float cp = std::cos(pitch), sp = std::sin(pitch);
		float cr = std::cos(roll), sr = std::sin(roll);
		result.upDot = cp * cr;
		float halfLength = frontDistance > rearDistance ? frontDistance : rearDistance;
		result.verticalRadius = std::fabs(sp) * halfLength
			+ std::fabs(cp * sr) * halfTrack + std::fabs(result.upDot) * halfHeight;
		float closingSpeed = verticalSpeed < 0 ? -verticalSpeed : 0;
		float prediction = Clamp(closingSpeed * 70.0f * 0.04f, 0, 70.0f);
		float rotationReach = result.verticalRadius - halfHeight;
		if (rotationReach < 0) rotationReach = 0;
		result.contactGap = 18.0f + rotationReach + prediction;
		float axisLimit = roundedSupport ? 0.20f : 0.42f;
		float upLimit = roundedSupport ? 0.12f : 0.45f;
		result.wheelEligible = cp > axisLimit && cr > axisLimit && result.upDot > upLimit;
		result.chassisContact = !result.wheelEligible && groundGap <= result.contactGap;
		result.inverted = result.upDot < 0;
		return result;
	}

	//a hull this far beyond its own contact reach is flying, so its tilt is attitude, not a rollover
	constexpr float kClearAirMargin = 70.0f;
	inline bool InClearAir(const LandingContactGate& gate) { return gate.flight && gate.clearAir; }

	//airborne pitch and roll in degrees from a body matrix, columns forward, left, up, row major
	inline AirborneAttitude BodyAttitude(const float* m, const AirborneAttitude& fallback)
	{
		AirborneAttitude result = fallback;
		if (!m || !Finite(m[6]) || !Finite(m[7]) || !Finite(m[8])) return result;
		result.pitch = std::asin(Clamp(-m[6], -1.0f, 1.0f)) * 57.2957795f;
		result.roll = std::atan2(m[7], m[8]) * 57.2957795f;
		return result;
	}

	//signed speed along the contact plane normal, negative closing; flat ground returns the vertical speed
	inline float SurfaceNormalSpeed(float verticalSpeed, float forward, float left,
		float planePitch, float planeRoll)
	{
		if (!Finite(verticalSpeed)) return 0;
		if (!Finite(forward) || !Finite(left) || !Finite(planePitch) || !Finite(planeRoll))
			return verticalSpeed;
		float tp = std::tan(planePitch), tr = std::tan(planeRoll);
		return (verticalSpeed - (forward * tp + left * tr)) / std::sqrt(1.0f + tp * tp + tr * tr);
	}

	//lowest hull point below an origin at the upright hull's base, from the world z of the body axes
	inline float HullReachBelow(float forwardZ, float leftZ, float upZ,
		float halfLength, float halfTrack, float halfHeight)
	{
		if (!Finite(forwardZ) || !Finite(leftZ) || !Finite(upZ)) return 1e30f;
		return std::fabs(forwardZ) * halfLength + std::fabs(leftZ) * halfTrack
			+ (upZ < 0 ? -upZ * 2.0f * halfHeight : 0.0f);
	}

	inline bool AdvanceAirborneAttitude(AirborneAttitude& state,
		const AirborneAttitudeInput& input)
	{
		if (!Finite(input.dt) || input.dt <= 0 || !Finite(input.horizontalSpeed)
			|| !Finite(input.verticalSpeed) || !Finite(input.mass)
			|| !Finite(input.wheelbase) || !Finite(input.track)
			|| !Finite(input.inertiaScale) || !Finite(state.pitch)
			|| !Finite(state.roll) || !Finite(state.pitchRate) || !Finite(state.rollRate))
			return false;
		float massScale = Clamp(input.mass / 1500.0f, 0.40f, 3.0f);
		float wheelbaseScale = Clamp(input.wheelbase / 3.0f, 0.65f, 1.80f);
		float trackScale = Clamp(input.track / 2.0f, 0.65f, 1.80f);
		float inertia = Clamp(input.inertiaScale, 0.50f, 3.0f);
		float pitchResponse = 1.0f / (massScale * inertia * wheelbaseScale * wheelbaseScale);
		float rollResponse = 1.0f / (massScale * inertia * trackScale * trackScale);
		float horizontalSpeed = std::fabs(input.horizontalSpeed);
		float speedBlend = Smooth(Clamp((horizontalSpeed - 3.0f) / 22.0f, 0, 1));
		float flightPitch = std::atan2(input.verticalSpeed,
			horizontalSpeed > 1.0f ? horizontalSpeed : 1.0f) * 57.2957795f;
		bool selfRighting = input.selfRighting || input.stabilized;
		float targetPitch = selfRighting
			? Clamp(flightPitch * 0.06f, -3.0f, 3.0f)
			: Clamp(flightPitch * 0.35f, -14.0f, 8.0f);
		float remaining = input.dt > 0.1f ? 0.1f : input.dt;
		while (remaining > 0) {
			float step = remaining > 1.0f / 120.0f ? 1.0f / 120.0f : remaining;
			if (input.stabilized) state.tumbling = false;
			else if (!state.tumbling && AirborneAttitudeTumbled(state.pitch, state.roll,
				state.pitchRate, state.rollRate, selfRighting))
				state.tumbling = true;
			float pitchAcceleration = 0;
			float rollAcceleration = 0;
			if (!state.tumbling) {
				if (selfRighting) {
					pitchAcceleration = (targetPitch - state.pitch) * 10.0f;
					rollAcceleration = -state.roll * 12.0f;
				}
				else {
					pitchAcceleration = (targetPitch - state.pitch)
						* (0.19f * speedBlend) * pitchResponse;
					rollAcceleration = -state.roll * (0.10f * speedBlend) * rollResponse;
				}
			}
			state.pitchRate += pitchAcceleration * step;
			state.rollRate += rollAcceleration * step;
			if (selfRighting && !state.tumbling) {
				state.pitchRate *= std::exp(-5.0f * step);
				state.rollRate *= std::exp(-5.5f * step);
			}
			else {
				float pitchDamping = state.tumbling ? 0.04f + 0.04f * speedBlend
					: 0.05f + 0.12f * speedBlend;
				float rollDamping = state.tumbling ? 0.04f + 0.05f * speedBlend
					: 0.04f + 0.16f * speedBlend;
				state.pitchRate *= std::exp(-pitchDamping * pitchResponse * step);
				state.rollRate *= std::exp(-rollDamping * rollResponse * step);
			}
			//180 read as sluggish, 720 let ordinary jumps spin too freely. Tumbling is unbounded,
			//this bound only governs flight.
			state.pitchRate = Clamp(state.pitchRate, -360.0f, 360.0f);
			state.rollRate = Clamp(state.rollRate, -360.0f, 360.0f);
			state.pitch += state.pitchRate * step;
			state.roll += state.rollRate * step;
			if (std::fabs(state.pitch) > 3600.0f) state.pitch = std::fmod(state.pitch, 360.0f);
			if (std::fabs(state.roll) > 3600.0f) state.roll = std::fmod(state.roll, 360.0f);
			remaining -= step;
		}
		return Finite(state.pitch) && Finite(state.roll)
			&& Finite(state.pitchRate) && Finite(state.rollRate);
	}

	inline void BeginAirbornePresentation(AirbornePresentation& state,
		float verticalSpeed, float pitchJiggleRate, float rollJiggleRate,
		const float* wheelBias)
	{
		state = AirbornePresentation();
		state.flight = true;
		state.heaveRate = Clamp(verticalSpeed * 6.0f, -36.0f, 36.0f);
		state.pitchJiggleRate = Clamp(pitchJiggleRate, -6.0f, 6.0f);
		state.rollJiggleRate = Clamp(rollJiggleRate, -5.0f, 5.0f);
		for (int w = 0; w < 4; w++) {
			float bias = wheelBias ? Clamp(wheelBias[w], -1.0f, 1.0f) : 0;
			state.wheelOffset[w] = bias * 1.5f;
			state.wheelRate[w] = -bias * 9.0f;
		}
	}

	inline bool AdvanceAirbornePresentation(AirbornePresentation& state,
		float dt, float verticalSpeed, bool flight)
	{
		if (!Finite(dt) || dt <= 0 || !Finite(verticalSpeed)
			|| !Finite(state.cameraLag) || !Finite(state.cameraVelocity)
			|| !Finite(state.heave) || !Finite(state.heaveRate)
			|| !Finite(state.pitchJiggle) || !Finite(state.rollJiggle)
			|| !Finite(state.pitchJiggleRate) || !Finite(state.rollJiggleRate))
			return false;
		for (int w = 0; w < 4; w++)
			if (!Finite(state.wheelOffset[w]) || !Finite(state.wheelRate[w])) return false;
		state.flight = flight;
		float remaining = dt > 0.1f ? 0.1f : dt;
		while (remaining > 0) {
			float step = remaining > 1.0f / 120.0f ? 1.0f / 120.0f : remaining;
			float vehicleVelocity = flight ? Clamp(verticalSpeed * 70.0f, -840.0f, 840.0f) : 0;
			float targetCameraVelocity = flight
				? vehicleVelocity + state.cameraLag * 2.4f : state.cameraLag * 4.5f;
			float cameraResponse = 1.0f - std::exp(-(flight ? 1.7f : 7.0f) * step);
			state.cameraVelocity += (targetCameraVelocity - state.cameraVelocity) * cameraResponse;
			state.cameraLag += (vehicleVelocity - state.cameraVelocity) * step;
			if (state.cameraLag > 42.0f) {
				state.cameraLag = 42.0f;
				if (state.cameraVelocity < vehicleVelocity) state.cameraVelocity = vehicleVelocity;
			}
			else if (state.cameraLag < -42.0f) {
				state.cameraLag = -42.0f;
				if (state.cameraVelocity > vehicleVelocity) state.cameraVelocity = vehicleVelocity;
			}

			float heaveOmega = flight ? 9.0f : 13.0f;
			float heaveDamping = flight ? 0.30f : 0.85f;
			state.heaveRate += (-heaveOmega * heaveOmega * state.heave
				- 2.0f * heaveDamping * heaveOmega * state.heaveRate) * step;
			state.heave += state.heaveRate * step;

			float pitchOmega = flight ? 7.5f : 12.0f;
			float rollOmega = flight ? 9.0f : 13.0f;
			float angularDamping = flight ? 0.22f : 0.90f;
			state.pitchJiggleRate += (-pitchOmega * pitchOmega * state.pitchJiggle
				- 2.0f * angularDamping * pitchOmega * state.pitchJiggleRate) * step;
			state.rollJiggleRate += (-rollOmega * rollOmega * state.rollJiggle
				- 2.0f * angularDamping * rollOmega * state.rollJiggleRate) * step;
			state.pitchJiggle += state.pitchJiggleRate * step;
			state.rollJiggle += state.rollJiggleRate * step;

			float wheelOmega = flight ? 10.0f : 15.0f;
			float wheelDamping = flight ? 0.28f : 0.95f;
			for (int w = 0; w < 4; w++) {
				state.wheelRate[w] += (-wheelOmega * wheelOmega * state.wheelOffset[w]
					- 2.0f * wheelDamping * wheelOmega * state.wheelRate[w]) * step;
				state.wheelOffset[w] += state.wheelRate[w] * step;
			}
			remaining -= step;
		}
		bool finite = Finite(state.cameraLag) && Finite(state.cameraVelocity)
			&& Finite(state.heave) && Finite(state.heaveRate)
			&& Finite(state.pitchJiggle) && Finite(state.rollJiggle)
			&& Finite(state.pitchJiggleRate) && Finite(state.rollJiggleRate);
		for (int w = 0; w < 4; w++)
			finite = finite && Finite(state.wheelOffset[w]) && Finite(state.wheelRate[w]);
		return finite;
	}

	inline bool AdvanceGroundedPitch(GroundedPitchState& state,
		const GroundedPitchInput& input)
	{
		if (!Finite(state.angle) || !Finite(state.rate)
			|| !Finite(input.dt) || input.dt <= 0
			|| !Finite(input.target) || !Finite(input.frequency) || input.frequency <= 0
			|| !Finite(input.damping) || input.damping < 0
			|| !Finite(input.rateImpulse) || !Finite(input.angularAcceleration))
			return false;
		state.rate += input.rateImpulse;
		float omega = input.frequency * 6.28318531f;
		float remaining = input.dt > 0.1f ? 0.1f : input.dt;
		while (remaining > 0) {
			float step = remaining > 1.0f / 120.0f ? 1.0f / 120.0f : remaining;
			state.rate += ((input.target - state.angle) * omega * omega
				+ input.angularAcceleration) * step;
			state.rate *= std::exp(-2.0f * input.damping * omega * step);
			state.angle += state.rate * step;
			remaining -= step;
		}
		return Finite(state.angle) && Finite(state.rate);
	}

	inline float MeasuredGroundLift(const float* clearance, const bool* valid,
		int count, float maximum)
	{
		if (!clearance || !valid || count <= 0 || !Finite(maximum) || maximum <= 0)
			return 0;
		float lift = 0;
		for (int i = 0; i < count; i++) {
			if (!valid[i] || !Finite(clearance[i]) || clearance[i] >= 0) continue;
			float penetration = -clearance[i];
			if (penetration > lift) lift = penetration;
		}
		return lift < maximum ? lift : maximum;
	}

	inline bool TandemBogieHeight(bool firstHit, float firstHeight,
		bool secondHit, float secondHeight, float& height)
	{
		firstHit = firstHit && Finite(firstHeight);
		secondHit = secondHit && Finite(secondHeight);
		if (!firstHit && !secondHit) return false;
		height = firstHit && secondHit ? (firstHeight + secondHeight) * 0.5f
			: (firstHit ? firstHeight : secondHeight);
		return Finite(height);
	}

	struct RecoveryGroundFit
	{
		float height = 0;
		float maximum = 0;
		float pitch = 0;
		float roll = 0;
		float roughness = 0;
		float wheelResidual = 0; //the largest wheel distance from the plane
	};

	inline bool FitRecoveryGround(const float* ground, float front, float rear,
		float halfTrack, float maximumTilt, float maximumRoughness,
		RecoveryGroundFit& fit)
	{
		if (!ground || !Finite(front) || !Finite(rear) || !Finite(halfTrack)
			|| !Finite(maximumTilt) || !Finite(maximumRoughness)
			|| front <= 0 || rear <= 0 || halfTrack <= 0
			|| maximumTilt <= 0 || maximumRoughness < 0)
			return false;
		for (int i = 0; i < 5; i++)
			if (!Finite(ground[i])) return false;
		float wheelbase = front + rear;
		float track = halfTrack * 2.0f;
		float frontHeight = (ground[0] + ground[1]) * 0.5f;
		float rearHeight = (ground[2] + ground[3]) * 0.5f;
		float rightRise = ((ground[1] + ground[3]) - (ground[0] + ground[2])) * 0.5f;
		float forwardSlope = (frontHeight - rearHeight) / wheelbase;
		float rightSlope = rightRise / track;
		fit.height = (frontHeight * rear + rearHeight * front) / wheelbase;
		fit.pitch = std::atan(forwardSlope);
		fit.roll = -std::atan(rightSlope);
		fit.maximum = ground[0];
		fit.roughness = 0;
		for (int i = 0; i < 5; i++) {
			if (ground[i] > fit.maximum) fit.maximum = ground[i];
			float forward = i < 2 ? front : (i < 4 ? -rear : 0);
			float lateral = (i == 0 || i == 2) ? -halfTrack
				: (i == 1 || i == 3 ? halfTrack : 0);
			float plane = fit.height + forwardSlope * forward + rightSlope * lateral;
			//the centre is clearance evidence, not a fifth wheel
			float residual = ground[i] - plane;
			if (i < 4) residual = std::fabs(residual);
			if (residual > fit.roughness) fit.roughness = residual;
			if (i < 4 && residual > fit.wheelResidual) fit.wheelResidual = residual;
		}
		return std::fabs(fit.pitch) <= maximumTilt
			&& std::fabs(fit.roll) <= maximumTilt
			&& fit.roughness <= maximumRoughness;
	}

	struct SupportPoint
	{
		float forward = 0;
		float left = 0;
		float up = 0;
	};

	struct SupportPose
	{
		float rotation[9] = { 1,0,0, 0,1,0, 0,0,1 };
		float scale = 1;
		float worldX = 0;
		float worldY = 0;
		float worldZ = 0;
		float vehicleX = 0;
		float vehicleY = 0;
		float groundZ = 0;
		float groundSlopeX = 0;
		float groundSlopeY = 0;
	};

	inline float SupportHullClearance(const SupportPoint* points, int count,
		const SupportPose& pose)
	{
		if (!points || count <= 0 || !Finite(pose.scale)
			|| !Finite(pose.worldX) || !Finite(pose.worldY) || !Finite(pose.worldZ)
			|| !Finite(pose.vehicleX) || !Finite(pose.vehicleY)
			|| !Finite(pose.groundZ) || !Finite(pose.groundSlopeX)
			|| !Finite(pose.groundSlopeY))
			return 1000.0f;
		for (int i = 0; i < 9; i++)
			if (!Finite(pose.rotation[i])) return 1000.0f;
		float minimum = 1000.0f;
		for (int i = 0; i < count; i++) {
			const SupportPoint& point = points[i];
			if (!Finite(point.forward) || !Finite(point.left) || !Finite(point.up))
				continue;
			float x = pose.worldX + pose.scale * (pose.rotation[0] * point.forward
				+ pose.rotation[1] * point.left + pose.rotation[2] * point.up);
			float y = pose.worldY + pose.scale * (pose.rotation[3] * point.forward
				+ pose.rotation[4] * point.left + pose.rotation[5] * point.up);
			float z = pose.worldZ + pose.scale * (pose.rotation[6] * point.forward
				+ pose.rotation[7] * point.left + pose.rotation[8] * point.up);
			float ground = pose.groundZ + pose.groundSlopeX * (x - pose.vehicleX)
				+ pose.groundSlopeY * (y - pose.vehicleY);
			float clearance = z - ground;
			if (Finite(clearance) && clearance < minimum) minimum = clearance;
		}
		return minimum;
	}

	inline bool ChooseRolloverRecovery(float sample, float chance)
	{
		if (!Finite(sample) || !Finite(chance) || sample < 0 || sample >= 1)
			return false;
		return sample < Clamp(chance, 0, 1);
	}

	inline bool RolloverRecoveryReady(float timer, float horizontalSpeed,
		float verticalSpeed, float rollRate, std::uint32_t groundHits,
		float delay, bool flight, bool landingTransient)
	{
		if (!Finite(timer) || !Finite(horizontalSpeed) || !Finite(verticalSpeed)
			|| !Finite(rollRate) || !Finite(delay) || delay < 0)
			return false;
		return !flight && !landingTransient && groundHits >= 3 && timer >= delay
			&& std::fabs(horizontalSpeed) < 2.8f
			&& std::fabs(verticalSpeed) < 1.6f
			&& std::fabs(rollRate) < 4.0f;
	}

	inline float RolloverRecoveryTarget(float roll, float rollRate)
	{
		if (!Finite(roll) || !Finite(rollRate)) return 0;
		if (std::fabs(roll) < 150.0f) return 0;
		//still turning, carry on the way it is already going
		if (std::fabs(rollRate) > 2.0f)
			return rollRate < 0 ? std::floor(roll / 360.0f) * 360.0f
				: std::ceil(roll / 360.0f) * 360.0f;
		//stopped, take the short way up. Rounding away from zero keeps a body resting at exactly
		//180 continuing onto its wheels rather than reversing back the way it came.
		float turns = roll / 360.0f;
		float nearest = turns >= 0 ? std::floor(turns + 0.5f) : std::ceil(turns - 0.5f);
		return nearest * 360.0f;
	}

	inline bool AdvanceRolloverRecovery(float& roll, float& rollRate,
		float target, float dt)
	{
		if (!Finite(roll) || !Finite(rollRate) || !Finite(target)
			|| !Finite(dt) || dt <= 0)
			return false;
		float remaining = dt > 0.1f ? 0.1f : dt;
		while (remaining > 0) {
			float step = remaining > 1.0f / 120.0f ? 1.0f / 120.0f : remaining;
			rollRate += (target - roll) * 20.0f * step;
			rollRate *= std::exp(-9.0f * step);
			rollRate = Clamp(rollRate, -160.0f, 160.0f);
			roll += rollRate * step;
			if (roll > 378.0f) {
				roll = 378.0f;
				if (rollRate > 0) rollRate *= -0.2f;
			}
			else if (roll < -378.0f) {
				roll = -378.0f;
				if (rollRate < 0) rollRate *= -0.2f;
			}
			remaining -= step;
		}
		if (std::fabs(target - roll) < 0.5f && std::fabs(rollRate) < 1.0f) {
			roll = target;
			rollRate = 0;
		}
		return Finite(roll) && Finite(rollRate);
	}

	inline void AdvanceContact(ContactPatch& patch, float riseRate, float step)
	{
		if (!patch.contactInitialized) {
			patch.support = patch.contactTarget;
			patch.contactInitialized = true;
		}
		else if (patch.contactTarget <= patch.support)
			patch.support = patch.contactTarget;
		else {
			float amount = (riseRate > 0 ? riseRate : 14.0f) * step;
			if (amount > 1.0f) amount = 1.0f;
			patch.support += (patch.contactTarget - patch.support) * amount;
		}
		patch.supported = patch.support > 0.0001f;
	}

	inline bool AdvanceContactReleaseGrace(ContactReleaseGrace& grace, bool contact,
		bool anchorContact, bool inhibited, float step, float duration)
	{
		if (!(step > 0) || !(duration > 0) || !anchorContact || inhibited) {
			grace.remaining = 0;
			return contact;
		}
		if (contact) {
			grace.remaining = duration;
			return true;
		}
		grace.remaining -= step;
		if (grace.remaining > 0) return true;
		grace.remaining = 0;
		return false;
	}

	inline float RoadGradeSupport(float frontLeft, float frontRight,
		float rearLeft, float rearRight)
	{
		float front = Clamp(frontLeft > frontRight ? frontLeft : frontRight, 0, 1);
		float rear = Clamp(rearLeft > rearRight ? rearLeft : rearRight, 0, 1);
		return front < rear ? front : rear;
	}

	inline float SpeedSensitiveSteeringLimit(float speed, float wheelbase,
		float lateralG, float lowLimit, float minimumLimit)
	{
		if (!Finite(lowLimit) || lowLimit <= 0) return 0;
		if (!Finite(minimumLimit) || minimumLimit < 0) minimumLimit = 0;
		if (lowLimit < minimumLimit) return minimumLimit;
		if (!Finite(speed)) speed = 0;
		speed = std::fabs(speed);
		if (speed < 0.01f || !Finite(wheelbase) || wheelbase <= 0
			|| !Finite(lateralG) || lateralG <= 0) return lowLimit;
		float lockRadians = Clamp(lowLimit, 0.01f, 89.0f) * 0.0174532925f;
		float lockTangent = std::tan(lockRadians);
		if (!Finite(lockTangent) || lockTangent <= 0) return lowLimit;
		float fullLockSpeed = std::sqrt(wheelbase * lateralG * 9.81f / lockTangent);
		if (!Finite(fullLockSpeed) || fullLockSpeed <= 0 || speed <= fullLockSpeed)
			return lowLimit;
		float limit = lowLimit * fullLockSpeed / speed;
		if (limit > lowLimit) return lowLimit;
		if (limit < minimumLimit) return minimumLimit;
		return limit;
	}

	struct SteeringEnvelope
	{
		float blend = 0;
		float lateralG = 0.72f;
		float inputRateScale = 1.0f;
	};

	inline SteeringEnvelope ResolveSteeringEnvelope(float speed, float lowG,
		float highG, float blendStart, float blendEnd, float highRateScale)
	{
		SteeringEnvelope result;
		if (!Finite(speed)) speed = 0;
		speed = std::fabs(speed);
		result.lateralG = Finite(lowG) && lowG > 0 ? Clamp(lowG, 0.05f, 2.0f) : 0.72f;
		float targetG = Finite(highG) && highG > 0
			? Clamp(highG, 0.05f, 2.0f) : result.lateralG;
		float rateScale = Finite(highRateScale) && highRateScale > 0
			? Clamp(highRateScale, 0.05f, 2.0f) : 1.0f;
		if (Finite(blendStart) && Finite(blendEnd) && blendEnd > blendStart)
			result.blend = Smooth((speed - blendStart) / (blendEnd - blendStart));
		result.lateralG += (targetG - result.lateralG) * result.blend;
		result.inputRateScale += (rateScale - result.inputRateScale) * result.blend;
		return result;
	}

	inline bool IsCoherentWallPair(float lowDistance, float highDistance,
		float lowReach, float highReach, float depthTolerance)
	{
		return lowDistance >= 0 && highDistance >= 0
			&& lowDistance < lowReach && highDistance < highReach
			&& std::fabs(highDistance - lowDistance) <= depthTolerance;
	}

	//a wall needs a face at bumper height that cannot be driven up, the low face may be either
	inline bool IsWallColumn(float lowDistance, float highDistance, bool highSupport,
		float lowReach, float highReach, float depthTolerance)
	{
		return !highSupport && IsCoherentWallPair(lowDistance, highDistance,
			lowReach, highReach, depthTolerance);
	}

	struct WallEnvelope
	{
		bool blocked = false;
		bool center = false;
		bool left = false;
		bool right = false;
		bool stacked = false;
		float centerDistance = 4096.0f;
		float leftDistance = 4096.0f;
		float rightDistance = 4096.0f;
	};

	inline WallEnvelope ResolveWallEnvelope(const float* lowDistance,
		const float* highDistance, int columnCount, float lowReach,
		float highReach, float depthTolerance, const bool* highSupport = nullptr)
	{
		WallEnvelope result;
		if (!lowDistance || !highDistance || columnCount < 1 || !(columnCount & 1))
			return result;
		int center = columnCount / 2;
		for (int column = 0; column < columnCount; column++) {
			bool stacked = lowDistance[column] >= 0 && highDistance[column] >= 0
				&& lowDistance[column] < lowReach && highDistance[column] < highReach;
			if (stacked) result.stacked = true;
			if (!IsWallColumn(lowDistance[column], highDistance[column],
				highSupport && highSupport[column], lowReach, highReach, depthTolerance)) continue;
			result.blocked = true;
			if (column == center) {
				result.center = true;
				result.centerDistance = lowDistance[column];
			}
			else if (column < center) {
				result.right = true;
				if (lowDistance[column] < result.rightDistance)
					result.rightDistance = lowDistance[column];
			}
			else {
				result.left = true;
				if (lowDistance[column] < result.leftDistance)
					result.leftDistance = lowDistance[column];
			}
		}
		return result;
	}

	inline float ResolveWallProbeDirection(float forwardVelocity,
		float driveRequest, float previousDirection, float velocityDeadband = 0.2f)
	{
		float direction = previousDirection < 0 ? -1.0f : 1.0f;
		if (!Finite(forwardVelocity)) forwardVelocity = 0;
		if (!Finite(driveRequest)) driveRequest = 0;
		if (!Finite(velocityDeadband) || velocityDeadband < 0)
			velocityDeadband = 0.2f;
		if (forwardVelocity > velocityDeadband) return 1.0f;
		if (forwardVelocity < -velocityDeadband) return -1.0f;
		if (driveRequest > 0.05f) return 1.0f;
		if (driveRequest < -0.05f) return -1.0f;
		return direction;
	}

	struct WallContactState
	{
		bool active = false;
		float clearTime = 0;
	};

	struct WallContactDecision
	{
		bool entered = false;
		bool impact = false;
		bool separated = false;
	};

	inline WallContactDecision UpdateWallContact(WallContactState& state,
		bool blocked, float incomingNormal, float dt,
		float minimumImpact = 0.5f, float separationTime = 0.04f)
	{
		WallContactDecision result;
		if (!Finite(incomingNormal) || incomingNormal < 0) incomingNormal = 0;
		if (!Finite(dt) || dt < 0) dt = 0;
		if (!Finite(minimumImpact) || minimumImpact < 0) minimumImpact = 0;
		if (!Finite(separationTime) || separationTime < 0) separationTime = 0;
		if (!Finite(state.clearTime) || state.clearTime < 0) state.clearTime = 0;
		if (!blocked) {
			if (!state.active) return result;
			state.clearTime += dt;
			if (state.clearTime >= separationTime) {
				state = WallContactState();
				result.separated = true;
			}
			return result;
		}
		state.clearTime = 0;
		if (!state.active) {
			state.active = true;
			result.entered = true;
			result.impact = incomingNormal >= minimumImpact;
		}
		return result;
	}

	struct PlanarContact
	{
		float velocityX = 0;
		float velocityY = 0;
		float removedNormal = 0;
		bool valid = false;
	};

	inline PlanarContact ConstrainPlanarContact(float velocityX, float velocityY,
		float normalX, float normalY)
	{
		PlanarContact result;
		if (!Finite(velocityX) || !Finite(velocityY)
			|| !Finite(normalX) || !Finite(normalY))
			return result;
		float normalLength = std::sqrt(normalX * normalX + normalY * normalY);
		if (normalLength < 0.001f) return result;
		normalX /= normalLength;
		normalY /= normalLength;
		float incoming = velocityX * normalX + velocityY * normalY;
		result.velocityX = velocityX;
		result.velocityY = velocityY;
		if (incoming > 0) {
			result.velocityX -= normalX * incoming;
			result.velocityY -= normalY * incoming;
			result.removedNormal = incoming;
		}
		result.valid = Finite(result.velocityX) && Finite(result.velocityY)
			&& Finite(result.removedNormal);
		if (!result.valid) result = PlanarContact();
		return result;
	}

	struct PlanarImpact
	{
		float velocityX = 0;
		float velocityY = 0;
		float incomingNormal = 0;
		float rebound = 0;
		float tangent = 0;
		bool valid = false;
	};

	inline PlanarImpact ResolvePlanarImpact(float velocityX, float velocityY,
		float normalX, float normalY, float restitution,
		float tangentRetention, float maximumRebound)
	{
		PlanarImpact result;
		if (!Finite(velocityX) || !Finite(velocityY)
			|| !Finite(normalX) || !Finite(normalY)
			|| !Finite(restitution) || !Finite(tangentRetention)
			|| !Finite(maximumRebound) || maximumRebound < 0)
			return result;
		float normalLength = std::sqrt(normalX * normalX + normalY * normalY);
		if (normalLength < 0.001f) return result;
		normalX /= normalLength;
		normalY /= normalLength;
		float incoming = velocityX * normalX + velocityY * normalY;
		if (incoming < 0) {
			normalX = -normalX;
			normalY = -normalY;
			incoming = -incoming;
		}
		float tangentX = velocityX - normalX * incoming;
		float tangentY = velocityY - normalY * incoming;
		restitution = Clamp(restitution, 0, 1.0f);
		tangentRetention = Clamp(tangentRetention, 0, 1.0f);
		result.rebound = Clamp(incoming * restitution, 0, maximumRebound);
		result.velocityX = tangentX * tangentRetention - normalX * result.rebound;
		result.velocityY = tangentY * tangentRetention - normalY * result.rebound;
		result.incomingNormal = incoming;
		result.tangent = std::sqrt(tangentX * tangentX + tangentY * tangentY);
		result.valid = Finite(result.velocityX) && Finite(result.velocityY)
			&& Finite(result.incomingNormal) && Finite(result.rebound)
			&& Finite(result.tangent);
		if (!result.valid) result = PlanarImpact();
		return result;
	}

	struct PlanarBodyImpact
	{
		float velocityX = 0;
		float velocityY = 0;
		float yawRateDelta = 0;
		float incomingNormal = 0;
		float rebound = 0;
		float tangent = 0;
		bool valid = false;
	};

	//contact impulse against mass and yaw inertia, world planar frame, ccw-positive yaw
	//velocity-only supplement, the character controller owns the contact and any position term
	inline PlanarBodyImpact ResolvePlanarBodyImpact(float velocityX, float velocityY,
		float yawRate, float armX, float armY, float mass, float yawInertia,
		float normalX, float normalY, float restitution, float friction,
		float maximumRebound)
	{
		PlanarBodyImpact result;
		if (!Finite(velocityX) || !Finite(velocityY) || !Finite(yawRate)
			|| !Finite(armX) || !Finite(armY)
			|| !Finite(normalX) || !Finite(normalY)
			|| !Finite(mass) || mass < 1.0f
			|| !Finite(yawInertia) || yawInertia < 1.0f
			|| !Finite(restitution) || !Finite(friction)
			|| !Finite(maximumRebound) || maximumRebound < 0)
			return result;
		float normalLength = std::sqrt(normalX * normalX + normalY * normalY);
		if (normalLength < 0.001f) return result;
		normalX /= normalLength;
		normalY /= normalLength;
		float contactX = velocityX - yawRate * armY;
		float contactY = velocityY + yawRate * armX;
		float incoming = contactX * normalX + contactY * normalY;
		if (incoming < 0) {
			normalX = -normalX;
			normalY = -normalY;
			incoming = -incoming;
		}
		restitution = Clamp(restitution, 0, 1.0f);
		if (friction < 0) friction = 0;
		result.rebound = Clamp(incoming * restitution, 0, maximumRebound);
		float armCrossN = armX * normalY - armY * normalX;
		float normalTerm = 1.0f / mass + armCrossN * armCrossN / yawInertia;
		float jn = (incoming + result.rebound) / normalTerm;
		float tangentX = -normalY, tangentY = normalX;
		float alongTangent = contactX * tangentX + contactY * tangentY;
		float armCrossT = armX * tangentY - armY * tangentX;
		float tangentTerm = 1.0f / mass + armCrossT * armCrossT / yawInertia;
		float jt = alongTangent / tangentTerm;
		float jtLimit = friction * jn;
		jt = Clamp(jt, -jtLimit, jtLimit);
		float impulseX = -(jn * normalX + jt * tangentX);
		float impulseY = -(jn * normalY + jt * tangentY);
		result.velocityX = velocityX + impulseX / mass;
		result.velocityY = velocityY + impulseY / mass;
		result.yawRateDelta = (armX * impulseY - armY * impulseX) / yawInertia;
		result.incomingNormal = incoming;
		result.tangent = std::fabs(alongTangent);
		result.valid = Finite(result.velocityX) && Finite(result.velocityY)
			&& Finite(result.yawRateDelta) && Finite(result.incomingNormal)
			&& Finite(result.rebound) && Finite(result.tangent);
		if (!result.valid) result = PlanarBodyImpact();
		return result;
	}

	//a key asks for the whole lock, a partial demand holds its share of it
	inline float AdvanceDigitalSteering(float current, float input,
		float steerRate, float returnRate, float step, float lock)
	{
		float target = Clamp(input, -1.0f, 1.0f) * lock;
		float amount = returnRate * step;
		if (target > 0 && current >= 0) {
			if (current <= target) {
				current += steerRate * step;
				return current < target ? current : target;
			}
			current -= amount;
			return current > target ? current : target;
		}
		if (target < 0 && current <= 0) {
			if (current >= target) {
				current -= steerRate * step;
				return current > target ? current : target;
			}
			current += amount;
			return current < target ? current : target;
		}
		if (current > amount) return current - amount;
		if (current < -amount) return current + amount;
		return 0;
	}

	inline float RPMToOmega(float rpm)
	{
		return rpm * 0.104719755f;
	}

	inline float OmegaToRPM(float omega)
	{
		return omega * 9.54929659f;
	}

	inline float Approach(float value, float target, float rate, float step)
	{
		float amount = rate * step;
		if (amount > 1.0f) amount = 1.0f;
		return value + (target - value) * amount;
	}

	inline float TorqueCurve(const Parameters& p, float omega)
	{
		float rpm = OmegaToRPM(omega);
		float span = p.engineMaxRPM - p.engineIdleRPM;
		float x = span > 1.0f ? (rpm - p.engineIdleRPM) / span : 0;
		x = Clamp(x, 0, 1);
		if (x < 0.35f) return 0.72f + x * (0.28f / 0.35f);
		if (x < 0.75f) return 1.0f - (x - 0.35f) * (0.04f / 0.40f);
		return 0.96f - (x - 0.75f) * (0.24f / 0.25f);
	}

	inline float EngineFrictionTorque(const Parameters& p, float rpm)
	{
		float fraction = p.engineMaxRPM > 1.0f ? rpm / p.engineMaxRPM : 0;
		return p.engineFriction + p.engineFrictionRPM * Clamp(fraction, 0, 1.2f);
	}

	inline float NetEngineTorque(const Parameters& p, float rpm, float throttle, bool boost)
	{
		float torque = p.engineTorque * TorqueCurve(p, RPMToOmega(rpm))
			* Clamp(throttle, 0, 1);
		if (boost) torque *= p.boostTorque;
		torque -= EngineFrictionTorque(p, rpm);
		return torque > 0 ? torque : 0;
	}

	inline std::uint32_t GearCount(const Parameters& p)
	{
		if (p.directDrive) return 1;
		if (p.gearCount < 1) return 1;
		if (p.gearCount > kMaxGears) return kMaxGears;
		return p.gearCount;
	}

	inline float RoadPitchGradeAcceleration(float pitch)
	{
		return -9.81f * std::sin(pitch);
	}

	inline float CoastGovernorBrake(float forward, float gradeAcceleration,
		float throttle, float serviceBrake, float handbrake,
		float targetSpeed, float gain)
	{
		float base = Finite(serviceBrake) ? Clamp(serviceBrake, 0, 1) : 0;
		if (!Finite(forward) || !Finite(gradeAcceleration) || !Finite(throttle)
			|| !Finite(handbrake) || !Finite(targetSpeed) || !Finite(gain)
			|| targetSpeed <= 0 || gain <= 0 || gradeAcceleration <= 0
			|| throttle > 0.05f || handbrake > 0.05f || forward <= targetSpeed)
			return base;
		float governed = Clamp((forward - targetSpeed) * gain, 0, 1);
		return governed > base ? governed : base;
	}

	inline float RoadCoupledRPM(float forward, float wheelRadius, float ratio)
	{
		if (wheelRadius < 0.05f) wheelRadius = 0.05f;
		return std::fabs(OmegaToRPM(forward / wheelRadius * ratio));
	}

	//road speed where first idles with a margin, an upshift may land down to it
	inline float LandingSpeedFloor(const Parameters& p, float rearRadius)
	{
		float firstRatio = p.gearRatio[0] * p.finalDrive;
		if (!Finite(firstRatio) || firstRatio <= 0) return 1.25f;
		float firstSpeed = RPMToOmega(p.shiftDownRPM * 1.05f) * rearRadius / firstRatio;
		return Clamp(firstSpeed, 0.25f, 4.0f);
	}

	//below this road speed a settled gear drops back to first
	inline float CrawlSpeedFloor(const Parameters& p, float rearRadius)
	{
		return (std::max)(LandingSpeedFloor(p, rearRadius), 1.25f);
	}

	inline float TractiveForceAtRPM(const Parameters& p, float rpm, float ratio,
		float throttle, bool boost)
	{
		float radius = p.wheelRadiusR > 0.05f ? p.wheelRadiusR : 0.05f;
		return NetEngineTorque(p, rpm, throttle, boost)
			* std::fabs(ratio) * p.drivelineEfficiency / radius;
	}

	inline float ShiftLoad(float throttle, float clutchLoad)
	{
		return Clamp(throttle * 0.75f + clutchLoad * 0.25f, 0, 1);
	}

	inline float UpshiftRPM(const Parameters& p, float load)
	{
		return p.shiftUpLightRPM + (p.shiftUpFullRPM - p.shiftUpLightRPM) * load;
	}

	inline float KickdownRPM(const Parameters& p)
	{
		return p.shiftDownRPM + (p.shiftUpLightRPM - p.shiftDownRPM) * 0.45f;
	}

	//an upshift is refused unless the higher gear lands above this
	inline float UpshiftFloorRPM(const Parameters& p)
	{
		return KickdownRPM(p) * (p.bicycle && !p.motorcycle ? 1.02f : 1.12f);
	}

	inline float CalibrateAeroDrag(const Parameters& p, float targetSpeed, bool limitDrag = true)
	{
		if (!Finite(targetSpeed) || targetSpeed <= 0.5f) return 0.05f;
		std::uint32_t count = GearCount(p);
		float ratio = p.gearRatio[count - 1] * p.finalDrive;
		float rpm = RoadCoupledRPM(targetSpeed, p.wheelRadiusR, ratio);
		float force = TractiveForceAtRPM(p, rpm, ratio, 1.0f, false);
		float rolling = p.rollingResistance * p.mass * 9.81f;
		float drag = (force - rolling) / (targetSpeed * targetSpeed);
		//the ceiling keeps a light rig from an absurd drag, a heavy hull needs more to be
		//held at its top speed at all, so above car masses it grows with the mass
		float ceiling = p.mass > 3000.0f ? 16.0f * p.mass / 1500.0f : 16.0f;
		//industrial gearing needs more resistance at walking speed without losing hill torque
		return limitDrag ? Clamp(drag, 0.05f, ceiling) : (std::max)(drag, 0.05f);
	}

	inline float TransmissionRatioForGear(const Parameters& p, std::uint32_t gear,
		std::int32_t direction = 1)
	{
		if (direction < 0) return -p.reverseRatio * p.finalDrive;
		std::uint32_t count = GearCount(p);
		if (gear < 1) gear = 1;
		else if (gear > count) gear = count;
		return p.gearRatio[gear - 1] * p.finalDrive;
	}

	inline float TransmissionRatio(const State& state, const Parameters& p)
	{
		return TransmissionRatioForGear(p, state.gear, state.direction);
	}

	//the clutch an upshift waits for
	constexpr float kShiftClutchClosed = 0.85f;
	constexpr float kShiftHandoverStart = 0.20f;
	constexpr float kShiftHandoverSpan = 0.50f;
	//share of an upshift the drive is out for
	constexpr float kShiftDriveGap = kShiftHandoverStart + kShiftHandoverSpan * 0.5f;
	constexpr float kLaunchClutchSpeed = 2.0f;
	constexpr float kHiddenLoadTime = 0.35f;
	constexpr float kHiddenLoadRelease = 1.5f;
	//a taken gear stays under the crawl floor until it has lost this share of its landing speed
	constexpr float kLandingKeep = 0.80f;
	constexpr float kGearMemoryPedal = 0.10f;
	constexpr float kGearMemoryEased = 0.05f;
	constexpr float kGearMemoryPedalRise = 0.15f;
	constexpr float kGearMemoryLoadDrop = 0.25f;

	//mean acceleration gained over staying in gear until a kickdown has climbed back to the present gear
	inline float KickdownGain(const State& state, const Parameters& p, float rearRadius, std::uint32_t lowerGear,
		float throttle, bool boost, float opposingForce)
	{
		std::uint32_t presentGear = state.gear;
		float speed = std::fabs(state.forward);
		float perRPM = RPMToOmega(1.0f) * rearRadius;
		float grip = state.patch[2].capacity + (p.bicycle ? 0 : state.patch[3].capacity);
		float gripLoad = state.patch[2].normalLoad + (p.bicycle ? 0 : state.patch[3].normalLoad);
		if (p.allWheelDrive) grip += state.patch[0].capacity + state.patch[1].capacity;
		//acceleration loads the driven rear tyres and their capacity follows
		float transfer = p.allWheelDrive || gripLoad <= 1.0f
			? 0
			: p.cgHeight / (p.frontDistance + p.rearDistance) / gripLoad;
		auto force = [&](float v, float ratio) {
			float engine = TractiveForceAtRPM(p, v * ratio / perRPM, ratio, throttle, boost);
			if (grip <= 0 || engine <= grip) return engine;
			float shifted = (grip - opposingForce - p.mass * state.loadAccelLong) * transfer;
			float capacity = grip * std::pow((std::max)(1.0f + shifted, 0.1f), Clamp(p.loadSensitivity, 0.5f, 1.0f));
			return (std::min)(engine, capacity);
		};
		float presentRatio = TransmissionRatioForGear(p, presentGear);
		float presentForce = force(speed, presentRatio);
		//the upshift waits on the same force margin, so a gear that cannot pull is never returned to
		if (presentForce <= opposingForce) return 1.0e30f;
		float drag = opposingForce > 0 ? opposingForce / p.mass : 0;
		float engage = (std::max)(p.clutchEngage, 0.1f);
		float closing = -std::log(1.0f - kShiftClutchClosed) / engage;
		float v = (std::max)(speed - drag * p.shiftDownTime, 0.0f);
		float elapsed = p.shiftDownTime;
		for (std::uint32_t gear = lowerGear; gear < presentGear; gear++) {
			float ratio = TransmissionRatioForGear(p, gear);
			float load = p.clutchCapacity > 1.0f
				? Clamp(std::fabs(NetEngineTorque(p, v * ratio / perRPM, throttle, boost)) / p.clutchCapacity, 0.01f, 0.95f)
				: 0.01f;
			//drive lost while the closing clutch cannot yet carry the engine
			float dead = gear == lowerGear
				? -std::log(1.0f - load) / engage * (1.0f - 1.0f / load) + 1.0f / engage
				: 0;
			float limiter = p.engineMaxRPM * 0.965f * perRPM / ratio;
			//the change up needs its own rpm and the next gear over the upshift floor, else the limiter dwell
			float upshift = (std::max)(UpshiftRPM(p, ShiftLoad(throttle, load)) * perRPM / ratio,
				UpshiftFloorRPM(p) * perRPM / TransmissionRatioForGear(p, gear + 1) + drag * p.shiftUpTime * kShiftDriveGap);
			float reach = (std::max)((std::min)(upshift, limiter), v);
			float mid = (v + reach) * 0.5f;
			float opposing = opposingForce + p.aeroDrag * (mid * mid - speed * speed);
			float accel = ((force(v, ratio) + force(reach, ratio)) * 0.5f - opposing) / p.mass;
			if (accel <= 0) return -1.0e30f;
			float held = dead + (reach - v) / accel + (upshift > limiter ? p.limiterShiftDwell : 0);
			held = (std::max)(held, (std::max)(p.shiftCooldown, closing));
			v = (std::min)(v + accel * (held - dead), limiter) - drag * p.shiftUpTime * kShiftDriveGap;
			elapsed += held + p.shiftUpTime;
		}
		float mid = (speed + (std::max)(v, speed)) * 0.5f;
		presentForce = (presentForce + force((std::max)(v, speed), presentRatio)) * 0.5f;
		float opposing = opposingForce + p.aeroDrag * (mid * mid - speed * speed);
		return (v - speed) / elapsed - (presentForce - opposing) / p.mass;
	}

	inline void BeginShift(State& state, std::uint32_t gear, float duration,
		std::uint32_t reason = kShiftNone, float cooldown = 0)
	{
		if (state.shiftTimer > 0 || gear == state.gear) return;
		state.pendingGear = gear;
		state.shiftDuration = duration > 0.02f ? duration : 0.02f;
		state.shiftTimer = state.shiftDuration;
		state.shiftCooldown = state.shiftDuration + (cooldown > 0 ? cooldown : 0);
		state.shiftFromGear = state.gear;
		state.shiftReason = reason;
		state.shiftChanged = false;
		state.shiftEngaging = gear > state.shiftFromGear;
		state.revMatching = gear < state.shiftFromGear;
		state.revMatchTime = 0;
	}

	inline void UpdateShift(State& state, float step, float handoverPoint = 0.65f)
	{
		if (state.shiftCooldown > 0) {
			state.shiftCooldown -= step;
			if (state.shiftCooldown < 0) state.shiftCooldown = 0;
		}
		if (state.shiftTimer > 0) {
			state.shiftTimer -= step;
			if (!state.shiftChanged && state.shiftTimer <= state.shiftDuration * handoverPoint) {
				state.gear = state.pendingGear;
				state.shiftChanged = true;
			}
			if (state.shiftTimer < 0) state.shiftTimer = 0;
		}
	}

	inline float YawInertia(const Parameters& p)
	{
		float wheelbase = p.frontDistance + p.rearDistance;
		float track = p.halfTrack * 2.0f;
		return p.mass * (wheelbase * wheelbase + track * track) / 12.0f * p.inertiaScale;
	}

	inline float SteeringReferenceSpeed(float forward, float left)
	{
		if (!Finite(forward) || !Finite(left)) return 0;
		return std::sqrt(forward * forward + left * left);
	}

	inline float SingleTrackLeanTarget(float forward, float rackAngle,
		float wheelbase, float maximumLean)
	{
		if (!Finite(forward) || !Finite(rackAngle) || !Finite(wheelbase)
			|| !Finite(maximumLean) || wheelbase <= 0.1f || maximumLean <= 0)
			return 0;
		float target = std::atan(forward * std::fabs(forward) * std::tan(rackAngle)
			/ (9.81f * wheelbase));
		return Clamp(target, -maximumLean, maximumLean);
	}

	inline float MotorcycleBalanceBlend(float speed, const Parameters& p)
	{
		if (!Finite(speed)) return 0;
		float floor = p.motorcycleBalanceFloor >= 0 ? p.motorcycleBalanceFloor : 1.5f;
		float balanceSpeed = p.motorcycleBalanceSpeed > floor + 0.5f
			? p.motorcycleBalanceSpeed : floor + 0.5f;
		return Smooth((std::fabs(speed) - floor) / (balanceSpeed - floor));
	}

	inline bool BalanceSteeringEnabled(const Parameters& p)
	{
		return p.motorcycle || p.balanceSteering;
	}

	inline float ShapeMotorcycleRiderIntent(float intent,
		const MotorcycleControlPreset& preset)
	{
		if (!Finite(intent)) return 0;
		intent = Clamp(intent, -1.0f, 1.0f);
		float magnitude = std::fabs(intent);
		float linearity = Clamp(preset.linearity, 0, 1.0f);
		return intent * (linearity + (1.0f - linearity) * magnitude);
	}

	inline float MotorcycleLowSpeedSteering(float riderIntent,
		const MotorcycleControlPreset& preset)
	{
		if (!Finite(riderIntent)) return 0;
		riderIntent = Clamp(riderIntent, -1.0f, 1.0f);
		float magnitude = std::fabs(riderIntent);
		float linearity = Clamp(preset.crawlLinearity, 0, 1.0f);
		float control = riderIntent * (linearity + (1.0f - linearity) * magnitude);
		float lock = Clamp(preset.lowSpeedSteerDegrees, 10.0f, 42.0f)
			* 0.0174532925f;
		return control * lock;
	}

	constexpr float kReferenceWheelLoad = 1500.0f * 9.81f * 0.25f;
	constexpr float kWheelInertiaPerLoad = 0.0075f; //kg m2 per newton carried past the reference and m2 of wheel radius

	//unauthored running gear is the reference car's, grown with the weight a heavier vehicle puts on each wheel
	inline void FitRunningGear(Parameters& p, float mass, bool tyre, bool crawlTyre, bool wheel)
	{
		float load = mass * 9.81f / (p.bicycle ? 2.0f : 4.0f);
		if (load <= kReferenceWheelLoad) return;
		if (tyre) p.longitudinalStiffness *= load / kReferenceWheelLoad;
		if (crawlTyre) p.lowSpeedStiffness *= load / kReferenceWheelLoad;
		if (!wheel) return;
		float extra = kWheelInertiaPerLoad * (load - kReferenceWheelLoad);
		p.wheelInertiaF += extra * p.wheelRadiusF * p.wheelRadiusF;
		p.wheelInertiaR += extra * p.wheelRadiusR * p.wheelRadiusR;
	}

	//the traction control brake lets a rear tyre lead its partner's slip by its own slip target and no more,
	//a tyre earns the launch allowance by the share of its standing weight it carries
	inline void HoldRearTyres(State& state, float radius, float sense, float hold, float launch, float standingLoad)
	{
		float slip[2] = {};
		float own[2] = {};
		for (int side = 0; side < 2; side++) {
			const ContactPatch& patch = state.patch[2 + side];
			float lead = (patch.wheelOmega * radius - patch.velocityLong) * sense;
			if (lead > 0) slip[side] = lead;
			if (patch.slipGain <= 0 || patch.capacity <= 0) continue;
			float share = standingLoad > 1.0f ? Clamp(patch.normalLoad / standingLoad, 0, 1) : 1.0f;
			float grip = hold * patch.capacity / patch.slipGain;
			own[side] = grip > launch * share ? grip : launch * share;
		}
		state.tractionHold[2] = slip[1] + own[0];
		state.tractionHold[3] = slip[0] + own[1];
	}

	inline bool PatchActive(const Parameters& p, int wheel)
	{
		return !p.bicycle || wheel == 0 || wheel == 2;
	}

	inline void Reset(State& state, const Parameters& p)
	{
		state = State();
		state.engineOmega = RPMToOmega(p.engineIdleRPM);
		state.clutch = 0.12f;
		for (int w = 0; w < kPatchCount; w++) {
			state.patch[w].x = w < 2 ? p.frontDistance : -p.rearDistance;
			state.patch[w].y = p.bicycle ? 0 : ((w & 1) ? -p.halfTrack : p.halfTrack);
		}
	}

	inline void ResetTyreMemory(State& state)
	{
		for (int w = 0; w < kPatchCount; w++) {
			ContactPatch& patch = state.patch[w];
			patch.relaxedLong = patch.relaxedLat = 0;
			patch.forceLong = patch.forceLat = patch.utilization = 0;
			patch.slipRatio = patch.slipAngle = patch.slipPower = 0;
			patch.longitudinalGain = patch.slipGain = 0;
		}
	}

	inline void Ackermann(const Parameters& p, float centre, float* left, float* right)
	{
		if (p.bicycle) {
			*left = centre;
			*right = 0;
			return;
		}
		float wheelbase = p.frontDistance + p.rearDistance;
		float track = p.halfTrack * 2.0f;
		float magnitude = std::fabs(centre);
		if (magnitude < 0.0001f) {
			*left = *right = centre;
			return;
		}
		float turnRadius = wheelbase / std::tan(magnitude);
		float inner = std::atan(wheelbase / (turnRadius - track * 0.5f));
		float outer = std::atan(wheelbase / (turnRadius + track * 0.5f));
		if (centre > 0) {
			*left = inner;
			*right = outer;
		}
		else {
			*left = -outer;
			*right = -inner;
		}
	}

	inline float CasterAlignment(float forward, float left, float limit)
	{
		if (!Finite(forward) || !Finite(left)) return 0;
		if (forward * forward + left * left < 0.0025f) return 0;
		float angle = std::atan2(left, forward);
		if (angle > 1.57079633f) angle -= 3.14159265f;
		else if (angle < -1.57079633f) angle += 3.14159265f;
		limit = Finite(limit) && limit > 0
			? Clamp(limit, 0.1745329f, 1.553343f) : 1.43117f;
		return Clamp(angle, -limit, limit);
	}

	inline bool DifferentialRearCasters(const Parameters& p)
	{
		return p.differentialSteering && !p.tracked && Finite(p.differentialRearCasterSpeed)
			&& p.differentialRearCasterSpeed > 0;
	}

	//the rear contacts caster too below the rear caster speed, so a crawling skid
	//steer pivots about its centre instead of its rear axle, and firm up with speed
	inline void AdvanceDifferentialCasters(State& state, const Parameters& p, float step)
	{
		float rate = Finite(p.differentialCasterRate) && p.differentialCasterRate > 0
			? p.differentialCasterRate : 6.283185f;
		float rearBlend = 0;
		if (DifferentialRearCasters(p))
			rearBlend = 1.0f - Smooth(SteeringReferenceSpeed(state.forward, state.left)
				/ p.differentialRearCasterSpeed);
		for (int w = 0; w < kPatchCount; w++) {
			if (w >= 2 && rearBlend <= 0) break;
			ContactPatch& patch = state.patch[w];
			float forward = state.forward - state.yawRate * patch.y;
			float left = state.left + state.yawRate * patch.x;
			float target = CasterAlignment(forward, left, p.differentialCasterLimit);
			if (w >= 2) target *= rearBlend;
			patch.steer = ApproachLinear(patch.steer, target, rate, step);
		}
	}

	inline void ApplyDifferentialSteering(State& state, const Parameters& p,
		float command, float inertia)
	{
		state.differentialTargetYaw = 0;
		state.differentialYawMoment = 0;
		if (!p.differentialSteering || !Finite(command) || !Finite(inertia)
			|| inertia <= 0) return;
		float leftSupport = state.patch[2].support, rightSupport = state.patch[3].support;
		if (p.allWheelDrive) {
			//a continuous track can grip at either end when it bridges uneven ground
			leftSupport = std::fmax(leftSupport, state.patch[0].support);
			rightSupport = std::fmax(rightSupport, state.patch[1].support);
		}
		float support = std::fmin(leftSupport, rightSupport);
		if (support <= 0) return;
		float speed = SteeringReferenceSpeed(state.forward, state.left);
		float fadeSpeed = Finite(p.differentialYawFadeSpeed)
			&& p.differentialYawFadeSpeed > 0.1f ? p.differentialYawFadeSpeed : 8.0f;
		float blend = Smooth(speed / fadeSpeed);
		float lowRate = Finite(p.differentialYawRateLow) && p.differentialYawRateLow > 0
			? p.differentialYawRateLow : 1.151917f;
		float highRate = Finite(p.differentialYawRateHigh) && p.differentialYawRateHigh > 0
			? p.differentialYawRateHigh : 0.488692f;
		float yawLimit = lowRate + (highRate - lowRate) * blend;
		state.differentialTargetYaw = Clamp(command, -1.0f, 1.0f) * yawLimit;
		float response = Finite(p.differentialYawResponse) && p.differentialYawResponse > 0
			? p.differentialYawResponse : 3.5f;
		float acceleration = (state.differentialTargetYaw - state.yawRate) * response;
		float maxAcceleration = Finite(p.differentialYawAcceleration)
			&& p.differentialYawAcceleration > 0
			? p.differentialYawAcceleration : 1.48353f;
		acceleration = Clamp(acceleration, -maxAcceleration, maxAcceleration) * support;
		state.differentialYawMoment = acceleration * inertia;
		state.yawMoment += state.differentialYawMoment;
		state.power += state.differentialYawMoment * state.yawRate;
	}

	struct MotorcycleRiderOutput
	{
		float balanceBlend = 0;
		float crawlSteer = 0;
		float targetAcceleration = 0;
		float targetYaw = 0;
		float sideslip = 0;
		float yawError = 0;
		float feedForward = 0;
		float yawFeedback = 0;
		float sideslipFeedback = 0;
		float correction = 0;
		float steering = 0;
	};

	inline MotorcycleRiderOutput MotorcycleRiderControl(const State& state,
		const Parameters& p, float crawlCommand, float riderCommand, float lateralG,
		bool supported, const MotorcycleControlPreset& preset, float footDown = 0)
	{
		MotorcycleRiderOutput output;
		float wheelbase = p.frontDistance + p.rearDistance;
		if (!BalanceSteeringEnabled(p) || wheelbase <= 0.1f) {
			output.steering = crawlCommand;
			return output;
		}
		if (!Finite(crawlCommand) || !Finite(riderCommand) || !Finite(lateralG))
			return output;
		output.crawlSteer = crawlCommand;
		float speed = SteeringReferenceSpeed(state.forward, state.left);
		float speedSquared = speed * speed;
		if (speedSquared < 1.0f) speedSquared = 1.0f;
		float steerLimit = Clamp(p.motorcycleSteerLimit, 0.10f, 0.75f);
		float riderLock = MotorcycleDab::CrawlLock(
			Clamp(preset.lowSpeedSteerDegrees, 10.0f, 42.0f) * 0.0174532925f, steerLimit, footDown);
		if (riderLock < steerLimit) steerLimit = riderLock;
		float accelerationLimit = speedSquared * std::tan(steerLimit) / wheelbase;
		float requestedAcceleration = Clamp(riderCommand, -1.0f, 1.0f)
			* Clamp(lateralG, 0.05f, 2.0f) * 9.81f;
		output.targetAcceleration = Clamp(requestedAcceleration,
			-accelerationLimit, accelerationLimit);
		float yawSpeed = speed > 1.0f ? speed : 1.0f;
		output.targetYaw = output.targetAcceleration / yawSpeed;
		float forwardReference = std::fabs(state.forward);
		if (forwardReference < 1.0f) forwardReference = 1.0f;
		output.sideslip = std::atan2(state.left, forwardReference);
		output.yawError = output.targetYaw - state.yawRate;
		output.feedForward = std::atan(
			wheelbase * output.targetAcceleration / speedSquared);
		if (supported) {
			output.yawFeedback = Clamp(preset.yawFeedback, 0, 0.30f)
				* output.yawError;
			output.sideslipFeedback = Clamp(preset.sideslipFeedback, 0, 1.50f)
				* output.sideslip;
			float feedbackLimit = Clamp(preset.feedbackLimit, 0, 0.35f);
			output.correction = Clamp(output.yawFeedback + output.sideslipFeedback,
				-feedbackLimit, feedbackLimit);
		}
		float controlled = Clamp(output.feedForward + output.correction,
			-steerLimit, steerLimit);
		output.balanceBlend = MotorcycleBalanceBlend(speed, p);
		output.steering = crawlCommand
			+ (controlled - crawlCommand) * output.balanceBlend;
		output.steering = Clamp(output.steering, -steerLimit, steerLimit);
		return output;
	}

	inline void ApplyMotorcycleRiderOutput(State& state, float riderCommand,
		const MotorcycleRiderOutput& output)
	{
		state.motorcycleRiderCommand = Clamp(riderCommand, -1.0f, 1.0f);
		state.motorcycleBalanceBlend = output.balanceBlend;
		state.motorcycleCrawlSteer = output.crawlSteer;
		state.motorcycleTargetAcceleration = output.targetAcceleration;
		state.motorcycleTargetYaw = output.targetYaw;
		state.motorcycleSideslip = output.sideslip;
		state.motorcycleYawError = output.yawError;
		state.motorcycleSteerFeedForward = output.feedForward;
		state.motorcycleSteerYawFeedback = output.yawFeedback;
		state.motorcycleSteerSideslipFeedback = output.sideslipFeedback;
		state.motorcycleSteerCorrection = output.correction;
		state.motorcycleSteerOutput = output.steering;
	}

	inline void AdvanceRiderLean(State& state, const Parameters& p, float targetLean,
		float maxLean, float frequencyScale, float step)
	{
		state.motorcycleLeanTarget = targetLean;
		float frequency = p.motorcycleRollFrequency > 0.20f
			? p.motorcycleRollFrequency : 0.90f;
		frequency *= frequencyScale;
		float omega = 6.283185307f * frequency;
		float damping = Clamp(p.motorcycleRollDamping, 0.20f, 2.0f);
		float leanAcceleration = omega * omega * (targetLean - state.leanAngle)
			- 2.0f * damping * omega * state.leanRate;
		state.leanRate += leanAcceleration * step;
		state.leanAngle += state.leanRate * step;
		if (state.leanAngle > maxLean) {
			state.leanAngle = maxLean;
			if (state.leanRate > 0) state.leanRate = 0;
		}
		else if (state.leanAngle < -maxLean) {
			state.leanAngle = -maxLean;
			if (state.leanRate < 0) state.leanRate = 0;
		}
	}

	inline void AdvanceMotorcycleLean(State& state, const Parameters& p,
		bool supported, const MotorcycleControlPreset& preset, float step)
	{
		if (!BalanceSteeringEnabled(p) || step <= 0) return;
		float maxLean = Clamp(p.motorcycleMaxLean, 0.20f, 0.90f);
		if (!supported) {
			state.motorcycleLeanTarget = state.leanAngle;
			state.leanRate = ApproachLinear(state.leanRate, 0, 2.5f, step);
			return;
		}
		constexpr float gravity = 9.81f;
		//positive lateral acceleration is left; positive chassis roll is right-side-down
		float targetLean = Clamp(-std::atan(state.contactAccelerationLat / gravity),
			-maxLean, maxLean);
		AdvanceRiderLean(state, p, targetLean, maxLean, Clamp(preset.leanFrequencyScale, 0.50f, 2.50f), step);
	}

	//deviation-coordinate sprung body: u = measured deflection from rest, z = body
	//displacement at that corner, force deviation k(u - z) + d(du - dz); equilibrium
	//is exact at u = z by construction so gravity stays with the analytic static split
	inline void AdvanceSprungBody(State& state, const Parameters& p,
		const FrameInput& input, float step)
	{
		if (p.rideFrequencyHz <= 0.05f || p.bicycle) {
			state.sprungValid = false;
			return;
		}
		if (!input.sprungMeasured) {
			state.sprungValid = false;
			state.sprungGapTime += step;
			return;
		}
		if (state.sprungGapTime > 2.0f) {
			//a long gap means a new stance, relearn the rest offsets from scratch
			state.sprungRestTime = 0;
			state.sprungHeave = state.sprungHeaveVel = 0;
			state.sprungPitch = state.sprungPitchVel = 0;
			state.sprungRoll = state.sprungRollVel = 0;
		}
		state.sprungGapTime = 0;
		int active = 0, planted = 0;
		for (int w = 0; w < kPatchCount; w++) {
			if (!PatchActive(p, w)) continue;
			active++;
			if (state.patch[w].supported && Finite(input.springDeflection[w]))
				planted++;
		}
		int required = active < 3 ? active : 3;
		if (planted < required) {
			//a body on one or two corners is ill-posed, hold the state and fall back
			state.sprungValid = false;
			return;
		}
		if (state.sprungRestTime < 0.75f) {
			//the running rest is self-measured at mount, authored rest lengths are not it
			if (planted == active) {
				float grow = step / (state.sprungRestTime + step);
				for (int w = 0; w < kPatchCount; w++)
					if (PatchActive(p, w))
						state.sprungRest[w] += (input.springDeflection[w]
							- state.sprungRest[w]) * grow;
				state.sprungRestTime += step;
			}
			state.sprungValid = false;
			return;
		}
		float wheelbase = p.frontDistance + p.rearDistance;
		float track = p.halfTrack * 2.0f;
		float omega = 6.2831853f * Clamp(p.rideFrequencyHz, 0.3f, 4.0f);
		float zeta = Clamp(p.rideDampingRatio, 0.05f, 1.2f);
		float staticFront = p.mass * 9.81f * p.rearDistance / wheelbase * 0.5f;
		float staticRear = p.mass * 9.81f * p.frontDistance / wheelbase * 0.5f;
		//heavy bodies work deeper into their springs, give the stops and the escape room
		bool heavy = p.mass > 2500.0f;
		float travelScale = heavy ? 1.3f : 1.0f;
		float pitchInertia = p.mass * wheelbase * wheelbase / 12.0f * p.inertiaScale;
		float rollInertia = p.mass * track * track / 12.0f * p.inertiaScale;
		if (pitchInertia < 1.0f) pitchInertia = 1.0f;
		bool rollActive = !p.motorcycle && rollInertia >= 1.0f;
		float sumForce = 0, pitchMoment = 0, rollMoment = 0;
		bool healthy = true;
		for (int w = 0; w < kPatchCount; w++) {
			if (!PatchActive(p, w) || !state.patch[w].supported) {
				state.sprungLoad[w] = 0;
				continue;
			}
			bool front = w < 2;
			float staticLoad = front ? staticFront : staticRear;
			float corner = staticLoad / 9.81f;
			float k = corner * omega * omega;
			float d = 2.0f * zeta * std::sqrt(k * corner);
			float px = front ? p.frontDistance : -p.rearDistance;
			float py = ((w & 1) ? -p.halfTrack : p.halfTrack);
			float bodyZ = state.sprungHeave + px * state.sprungPitch
				+ (rollActive ? py * state.sprungRoll : 0);
			float bodyZVel = state.sprungHeaveVel + px * state.sprungPitchVel
				+ (rollActive ? py * state.sprungRollVel : 0);
			float u = input.springDeflection[w] - state.sprungRest[w];
			float uVel = input.springDeflectionRate[w];
			if (!Finite(u) || !Finite(uVel)) { healthy = false; break; }
			float travel = (front ? p.springTravelF : p.springTravelR) * travelScale;
			float deviation = u - bodyZ;
			float force = k * deviation + d * (uVel - bodyZVel);
			float over = deviation - travel * 0.85f;
			if (over > 0)
				force += k * over * (1.0f + over / (0.15f * travel + 0.01f)) * 3.0f;
			if (force < -staticLoad) force = -staticLoad;
			if (force > staticLoad * 6.0f) force = staticLoad * 6.0f;
			state.sprungLoad[w] = staticLoad + force;
			sumForce += force;
			pitchMoment += px * force;
			rollMoment += py * force;
		}
		if (healthy) {
			state.sprungHeaveVel += sumForce / p.mass * step;
			state.sprungPitchVel += pitchMoment / pitchInertia * step;
			state.sprungHeave += state.sprungHeaveVel * step;
			state.sprungPitch += state.sprungPitchVel * step;
			if (rollActive) {
				state.sprungRollVel += rollMoment / rollInertia * step;
				state.sprungRoll += state.sprungRollVel * step;
			}
			else state.sprungRoll = state.sprungRollVel = 0;
			healthy = Finite(state.sprungHeave) && Finite(state.sprungPitch)
				&& Finite(state.sprungRoll)
				&& std::fabs(state.sprungHeave) < (heavy ? 0.65f : 0.5f)
				&& std::fabs(state.sprungPitch) < 0.45f
				&& std::fabs(state.sprungRoll) < 0.45f;
		}
		if (!healthy) {
			state.sprungHeave = state.sprungHeaveVel = 0;
			state.sprungPitch = state.sprungPitchVel = 0;
			state.sprungRoll = state.sprungRollVel = 0;
			for (int w = 0; w < kPatchCount; w++)
				state.sprungLoadAvg[w] = 0;
			state.sprungValid = false;
			state.sprungResets++;
			return;
		}
		float average = 1.0f - std::exp(-step / 0.25f);
		for (int w = 0; w < kPatchCount; w++)
			state.sprungLoadAvg[w] += (state.sprungLoad[w] - state.sprungLoadAvg[w])
				* average;
		state.sprungValid = true;
	}

	struct PartialContactLoadResult
	{
		float analytic = 0;
		float source = 0;
		float applied = 0;
		float ratio = 1.0f;
		float rollMoment = 0;
		float pitchMoment = 0;
		std::uint32_t mask = 0;
		bool valid = false;
		bool coupled = false;
	};

	inline PartialContactLoadResult CouplePartialContactLoad(ContactPatch* patches,
		const Parameters& p, const FrameInput& input)
	{
		PartialContactLoadResult result;
		float applied[kPatchCount] = {};
		for (int w = 0; w < kPatchCount; w++) {
			if (PatchActive(p, w) && patches[w].supported)
				result.analytic += patches[w].normalLoad;
		}
		if (!input.suspensionLoadMeasured) return result;
		result.valid = true;
		for (int w = 0; w < kPatchCount; w++) {
			if (!PatchActive(p, w) || !patches[w].supported || !input.supported[w])
				continue;
			float source = input.suspensionLoad[w];
			float sourceSupport = input.support[w];
			if (!Finite(source) || source < 0 || !Finite(sourceSupport)) {
				result.valid = false;
				result.source = result.applied = 0;
				result.rollMoment = result.pitchMoment = 0;
				result.mask = 0;
				return result;
			}
			sourceSupport = Clamp(sourceSupport, 0, 1.0f);
			if (sourceSupport <= 0.0001f) continue;
			float rise = Clamp(patches[w].support / sourceSupport, 0, 1.0f);
			applied[w] = source * rise;
			result.source += source;
			result.applied += applied[w];
			result.rollMoment += applied[w] * patches[w].y;
			result.pitchMoment -= applied[w] * patches[w].x;
			result.mask |= 1u << w;
		}
		if (!result.mask) return result;
		for (int w = 0; w < kPatchCount; w++) {
			if (!PatchActive(p, w)) continue;
			patches[w].normalLoad = applied[w];
		}
		result.ratio = result.analytic > 1.0f
			? result.applied / result.analytic : 0;
		result.coupled = true;
		return result;
	}

	//each supported tyre bears exactly the load its spring and travel stop applied
	//static weight split with longitudinal and lateral transfer, in the solver's own geometry
	inline void AxleLoads(const State& state, const Parameters& p, float weight, float (&loads)[kPatchCount])
	{
		float wheelbase = p.frontDistance + p.rearDistance;
		float track = p.halfTrack * 2.0f;
		float frontAxle = weight * p.rearDistance / wheelbase;
		float rearAxle = weight * p.frontDistance / wheelbase;
		float transferLong = p.mass * state.loadAccelLong * p.cgHeight / wheelbase;
		frontAxle -= transferLong;
		rearAxle += transferLong;
		for (int w = 0; w < kPatchCount; w++) loads[w] = 0;
		if (p.bicycle) {
			loads[0] = frontAxle;
			loads[2] = rearAxle;
			return;
		}
		loads[0] = loads[1] = frontAxle * 0.5f;
		loads[2] = loads[3] = rearAxle * 0.5f;
		float transferLat = p.mass * state.loadAccelLat * p.cgHeight / track;
		float frontShare = weight > 1.0f ? frontAxle / weight : 0.5f;
		if (frontShare < 0) frontShare = 0;
		else if (frontShare > 1.0f) frontShare = 1.0f;
		float frontLat = transferLat * frontShare;
		float rearLat = transferLat - frontLat;
		loads[0] -= frontLat;
		loads[1] += frontLat;
		loads[2] -= rearLat;
		loads[3] += rearLat;
	}

	//seconds over which the measured support total settles, short enough for a loop
	constexpr float kMeasuredLoadResponse = 0.05f;

	//the springs and stops measure how hard the surface presses the car, the solver's
	//own weight split and load transfer share that total between its patches
	inline void ApplyMeasuredLoads(State& state, const Parameters& p, const FrameInput& input, float step)
	{
		//a single-track tyre stands on both of its axle's springs
		float measured = 0;
		for (int w = 0; w < kPatchCount; w++) {
			float load = input.suspensionLoad[w];
			int tyre = p.bicycle ? (w & 2) : w;
			if (state.patch[tyre].supported && Finite(load) && load > 0)
				measured += load;
		}
		if (measured <= 0 || !Finite(state.measuredLoad) || state.measuredLoad <= 0)
			state.measuredLoad = measured;
		else if (step > 0)
			state.measuredLoad += (measured - state.measuredLoad)
				* (1.0f - std::exp(-step / kMeasuredLoadResponse));
		float loads[kPatchCount];
		AxleLoads(state, p, state.measuredLoad, loads);
		float share[kPatchCount] = {}, shareTotal = 0;
		for (int w = 0; w < kPatchCount; w++) {
			const ContactPatch& patch = state.patch[w];
			if (!PatchActive(p, w) || !patch.supported) continue;
			share[w] = (Finite(loads[w]) && loads[w] > 0 ? loads[w] : 0) * patch.support;
			shareTotal += share[w];
		}
		state.sumLoad = 0;
		for (int w = 0; w < kPatchCount; w++) {
			state.patch[w].normalLoad = shareTotal > 0 ? state.measuredLoad * share[w] / shareTotal : 0;
			state.sumLoad += state.patch[w].normalLoad;
		}
		state.partialLoadRaw = state.partialLoadSource = state.partialLoadTarget = 0;
		state.partialLoadScale = 1.0f;
		state.partialLoadForceResidual = 0;
		state.partialLoadRollResidual = state.partialLoadPitchResidual = 0;
		state.partialLoadMask = 0;
		state.partialLoadMeasured = true;
		state.partialLoadCoupled = false;
	}

	inline void ComputeLoads(State& state, const Parameters& p, const FrameInput& input, float step)
	{
		if (input.suspensionLoadAuthority) {
			ApplyMeasuredLoads(state, p, input, step);
			float response = 1.0f - std::exp(-step / p.transferResponse);
			state.loadAccelLong += (input.loadTargetLong - state.loadAccelLong) * response;
			state.loadAccelLat += (input.loadTargetLat - state.loadAccelLat) * response;
			return;
		}
		const float gravity = 9.81f;
		float normalAcceleration = Finite(input.normalAcceleration)
			? Clamp(input.normalAcceleration, 0, gravity * 2.0f) : gravity;
		float weight = p.mass * normalAcceleration;
		float loads[kPatchCount];
		AxleLoads(state, p, weight, loads);

		bool fullSupport = true;
		for (int w = 0; w < kPatchCount; w++) {
			ContactPatch& patch = state.patch[w];
			if (!PatchActive(p, w)) {
				patch.normalLoad = 0;
				continue;
			}
			if (!patch.supported) {
				patch.normalLoad = 0;
				fullSupport = false;
				continue;
			}
			if (patch.support < 0.9999f) fullSupport = false;
			if (!Finite(loads[w]) || loads[w] < 0) {
				loads[w] = 0;
				state.negativeLoadCount++;
			}
			patch.normalLoad = loads[w] * patch.support;
		}
		if (fullSupport) {
			float supportedTotal = 0;
			for (int w = 0; w < kPatchCount; w++)
				supportedTotal += state.patch[w].normalLoad;
			if (supportedTotal > 1.0f) {
				float scale = weight / supportedTotal;
				for (int w = 0; w < kPatchCount; w++)
					state.patch[w].normalLoad *= scale;
			}
		}
		state.partialLoadRaw = 0;
		state.partialLoadSource = 0;
		state.partialLoadTarget = 0;
		state.partialLoadScale = 1.0f;
		state.partialLoadForceResidual = 0;
		state.partialLoadRollResidual = 0;
		state.partialLoadPitchResidual = 0;
		state.partialLoadMask = 0;
		state.partialLoadMeasured = false;
		state.partialLoadCoupled = false;
		if (!fullSupport && p.conservePartialTireLoad) {
			PartialContactLoadResult result = CouplePartialContactLoad(
				state.patch, p, input);
			state.partialLoadRaw = result.analytic;
			state.partialLoadSource = result.source;
			state.partialLoadTarget = result.applied;
			state.partialLoadScale = result.ratio;
			state.partialLoadMask = result.mask;
			state.partialLoadMeasured = result.valid;
			state.partialLoadCoupled = result.coupled;
			if (result.coupled) {
				float force = 0, roll = 0, pitch = 0;
				for (int w = 0; w < kPatchCount; w++) {
					force += state.patch[w].normalLoad;
					roll += state.patch[w].normalLoad * state.patch[w].y;
					pitch -= state.patch[w].normalLoad * state.patch[w].x;
				}
				state.partialLoadForceResidual = force - result.applied;
				state.partialLoadRollResidual = roll - result.rollMoment;
				state.partialLoadPitchResidual = pitch - result.pitchMoment;
			}
		}
		if (fullSupport && state.sprungValid && p.sprungLoadAuthority > 0) {
			//distribution authority only: the sprung average shapes the split while the
			//instantaneous total stays with the analytic model, so conservation is exact
			float authority = Clamp(p.sprungLoadAuthority, 0, 1);
			float analyticTotal = 0, sprungTotal = 0;
			for (int w = 0; w < kPatchCount; w++) {
				analyticTotal += state.patch[w].normalLoad;
				sprungTotal += state.sprungLoadAvg[w];
			}
			if (sprungTotal > 1.0f && analyticTotal > 1.0f) {
				float scale = analyticTotal / sprungTotal;
				for (int w = 0; w < kPatchCount; w++) {
					if (!PatchActive(p, w) || !state.patch[w].supported) continue;
					float target = state.sprungLoadAvg[w] * scale;
					state.patch[w].normalLoad
						+= (target - state.patch[w].normalLoad) * authority;
					if (state.patch[w].normalLoad < 0) state.patch[w].normalLoad = 0;
				}
			}
		}
		else if (fullSupport && p.suspensionLoadBlend > 0 && !p.bicycle) {
			float blend = Clamp(p.suspensionLoadBlend, 0, 1);
			for (int axle = 0; axle < kPatchCount; axle += 2) {
				float measuredLeft = Finite(input.suspensionLoad[axle])
					&& input.suspensionLoad[axle] > 0 ? input.suspensionLoad[axle] : 0;
				float measuredRight = Finite(input.suspensionLoad[axle + 1])
					&& input.suspensionLoad[axle + 1] > 0 ? input.suspensionLoad[axle + 1] : 0;
				float measuredAxle = measuredLeft + measuredRight;
				float axleLoad = state.patch[axle].normalLoad
					+ state.patch[axle + 1].normalLoad;
				if (measuredAxle <= 1.0f || axleLoad <= 0) continue;
				float targetLeft = axleLoad * measuredLeft / measuredAxle;
				float blendedLeft = state.patch[axle].normalLoad
					+ (targetLeft - state.patch[axle].normalLoad) * blend;
				state.patch[axle].normalLoad = blendedLeft;
				state.patch[axle + 1].normalLoad = axleLoad - blendedLeft;
			}
		}
		state.sumLoad = 0;
		for (int w = 0; w < kPatchCount; w++) state.sumLoad += state.patch[w].normalLoad;

		float response = 1.0f - std::exp(-step / p.transferResponse);
		state.loadAccelLong += (input.loadTargetLong - state.loadAccelLong) * response;
		state.loadAccelLat += (input.loadTargetLat - state.loadAccelLat) * response;
	}

	inline void ComputePatchForce(State& state, ContactPatch& patch, const Parameters& p,
		float radius, float referenceLoad, float treadSpeed, float longitudinalRequest,
		float surfaceFriction, bool prescribedLongitudinal, bool longitudinalEnabled,
		bool drivetrain, float step)
	{
		if (!patch.supported || patch.normalLoad <= 0) {
			patch.forceLong = patch.forceLat = patch.utilization = patch.capacity = 0;
			patch.relaxedLong = patch.relaxedLat = 0;
			patch.slipRatio = patch.slipAngle = patch.slipPower = 0;
			patch.longitudinalGain = patch.slipGain = 0;
			return;
		}
		if (!drivetrain) patch.wheelOmega = treadSpeed / radius;
		float denom = std::fabs(patch.velocityLong);
		if (std::fabs(treadSpeed) > denom) denom = std::fabs(treadSpeed);
		if (denom < p.lowSpeedReference) denom = p.lowSpeedReference;
		patch.slipRatio = (treadSpeed - patch.velocityLong) / denom;
		//frictional watts against last-substep forces, audio reads this, nothing feeds back
		patch.slipPower = std::fabs(patch.forceLong * (treadSpeed - patch.velocityLong))
			+ std::fabs(patch.forceLat * patch.velocityLat);
		patch.slipAngle = std::atan2(patch.velocityLat,
			std::fabs(patch.velocityLong) > p.lowSpeedReference
				? std::fabs(patch.velocityLong) : p.lowSpeedReference);

		float loadRatio = referenceLoad > 1.0f ? patch.normalLoad / referenceLoad : 1.0f;
		if (loadRatio < 0.001f) loadRatio = 0.001f;
		float stiffnessScale = std::pow(loadRatio, p.stiffnessLoadExponent);
		float normalLat = -(patch.x > 0 ? p.cornerStiffnessF : p.cornerStiffnessR)
			* stiffnessScale * std::tan(patch.slipAngle);
		float lowLat = -patch.velocityLat * p.lowSpeedStiffness * stiffnessScale;
		float surfaceSpeed = std::fabs(patch.velocityLong);
		if (std::fabs(treadSpeed) > surfaceSpeed) surfaceSpeed = std::fabs(treadSpeed);
		float blend = Smooth((surfaceSpeed - 1.0f) * 0.5f);
		float rawLat = lowLat + (normalLat - lowLat) * blend;
		patch.slipGain = stiffnessScale
			* (p.lowSpeedStiffness + (p.longitudinalStiffness / denom - p.lowSpeedStiffness) * blend);
		float rawLong;
		if (!longitudinalEnabled) rawLong = 0;
		else if (prescribedLongitudinal) rawLong = longitudinalRequest;
		else {
			float normalLong = p.longitudinalStiffness * stiffnessScale * patch.slipRatio;
			float lowLong = (treadSpeed - patch.velocityLong) * p.lowSpeedStiffness * stiffnessScale;
			rawLong = lowLong + (normalLong - lowLong) * blend;
		}
		float exponent = p.loadSensitivity;
		if (exponent < 0.5f) exponent = 0.5f;
		else if (exponent > 1.0f) exponent = 1.0f;
		patch.mu = Finite(surfaceFriction) && surfaceFriction > 0
			? Clamp(surfaceFriction, 0.05f, ContactGrip::kMaximum) : p.friction;
		patch.capacity = patch.mu * referenceLoad * std::pow(loadRatio, exponent);
		if (patch.capacity < 0.001f) patch.capacity = 0.001f;
		float lateralCapacity = patch.capacity * Clamp(p.lateralGripScale, 0.5f, 1.5f);
		float qLong = rawLong / patch.capacity;
		float qLat = rawLat / lateralCapacity;
		float q = std::sqrt(qLong * qLong + qLat * qLat);
		float tanhQ = std::tanh(q);
		float scale = q > 0.0001f ? tanhQ / q : 1.0f;
		//slope of the saturated longitudinal force along its own axis, nothing once the patch spins
		float slope = q > 0.0001f
			? scale + (q * (1.0f - tanhQ * tanhQ) - tanhQ) / (q * q) * (qLong * qLong / q) : 1.0f;
		if (slope < 0) slope = 0;
		float targetLong = rawLong * scale;
		float targetLat = rawLat * scale;
		float targetUtilLong = targetLong / patch.capacity;
		float targetUtilLat = targetLat / lateralCapacity;
		if (targetUtilLong * patch.relaxedLong < 0) patch.relaxedLong = 0;
		if (targetUtilLat * patch.relaxedLat < 0) patch.relaxedLat = 0;
		float responseSpeed = surfaceSpeed > 0.75f ? surfaceSpeed : 0.75f;
		float relaxedLatMag = std::fabs(patch.relaxedLat);
		if (relaxedLatMag > 0.0001f) {
			float release = (relaxedLatMag - std::fabs(targetUtilLat)) / relaxedLatMag;
			float releaseFloor = 0.75f + 2.25f * Smooth(release);
			if (releaseFloor > responseSpeed) responseSpeed = releaseFloor;
		}
		float response = 1.0f - std::exp(-responseSpeed * step / p.relaxationLength);
		patch.longitudinalGain = longitudinalEnabled && !prescribedLongitudinal
			? stiffnessScale * (p.lowSpeedStiffness
				+ (p.longitudinalStiffness / denom - p.lowSpeedStiffness) * blend) * slope * response
			: 0;
		if (longitudinalEnabled)
			patch.relaxedLong += (targetUtilLong - patch.relaxedLong) * response;
		else
			patch.relaxedLong = 0;
		patch.relaxedLat += (targetUtilLat - patch.relaxedLat) * response;
		float relaxed = std::sqrt(patch.relaxedLong * patch.relaxedLong
			+ patch.relaxedLat * patch.relaxedLat);
		if (relaxed > 1.0001f) {
			float correction = 1.0f / relaxed;
			patch.relaxedLong *= correction;
			patch.relaxedLat *= correction;
			relaxed = 1.0f;
			state.capacityCount++;
		}
		patch.forceLong = patch.relaxedLong * patch.capacity;
		patch.forceLat = patch.relaxedLat * lateralCapacity;
		patch.utilization = relaxed;
		if (prescribedLongitudinal && std::fabs(longitudinalRequest) <= 0.001f
			&& std::fabs(patch.slipRatio) < 0.00001f)
			patch.slipRatio = 0;
	}

	#include "AllWheelDrive.inl"

	//filtered between shifts, the held value keeps the worst of the last moments for the upshift forecast
	inline void ObserveHiddenLoad(State& state, float observed, float time)
	{
		state.hiddenSample = Finite(observed) ? Clamp(observed, -9.81f, 9.81f) : 0;
		if (state.shiftTimer > 0) return;
		state.hiddenAccel += (state.hiddenSample - state.hiddenAccel) * (1.0f - std::exp(-time / kHiddenLoadTime));
		if (state.hiddenAccel < state.hiddenAccelHeld) state.hiddenAccelHeld = state.hiddenAccel;
		else state.hiddenAccelHeld += (state.hiddenAccel - state.hiddenAccelHeld)
			* (1.0f - std::exp(-time / kHiddenLoadRelease));
	}

	//a taken gear handed back slower than it was taken, with the pedal held, is refused until the load or pedal changes
	inline void RememberFailedGear(State& state)
	{
		if (state.gear != state.takenGear || std::fabs(state.forward) >= state.takenSpeed
			|| state.pedal <= kGearMemoryPedal || state.easedPedal < state.takenPedal - kGearMemoryEased)
			return;
		state.refusedGear = state.gear;
		state.refusedLoad = state.cruiseLoad;
		state.refusedPedal = state.pedal;
	}

	inline void PrepareDrivetrain(State& state, const Parameters& p, const FrameInput& input,
		float step)
	{
		std::uint32_t count = GearCount(p);
		state.shiftSlipBlocked = false;
		state.selectedShiftRPM = 0;
		state.nextGearRPM = 0;
		state.shiftForceMargin = 0;
		state.shiftTargetRPM = 0;
		state.shiftSyncTorque = 0;
		state.shiftTorqueScale = 1.0f;
		state.reverseGovernor = 0;
		float currentThrottle = Clamp(input.throttle, 0, 1);
		if (currentThrottle < 0.25f) state.kickdownArmed = true;
		bool stomp = state.kickdownArmed && currentThrottle > 0.65f;
		if (stomp) state.kickdownArmed = false;
		bool boostEngaged = input.boost && !state.previousBoost;
		if (stomp || boostEngaged)
			state.kickdownIntent = 0.35f;
		else if (state.kickdownIntent > 0) {
			state.kickdownIntent -= step;
			if (state.kickdownIntent < 0) state.kickdownIntent = 0;
		}
		state.previousThrottle = currentThrottle;
		state.previousBoost = input.boost;
		if (state.pedal < state.easedPedal) state.easedPedal = state.pedal;
		if (state.gear < 1) state.gear = 1;
		else if (state.gear > count) state.gear = count;
		bool directionBrake = false;
		if (!input.parkHold) state.parkingBrake = false;
		else if (std::fabs(state.forward) < 0.75f && std::fabs(state.left) < 0.50f
			&& std::fabs(state.yawRate) < 0.25f)
			state.parkingBrake = true;
		if (input.driveDirection != 0 && !input.neutral) {
			std::int32_t requested = input.driveDirection < 0 ? -1 : 1;
			if (requested != state.direction && std::fabs(state.forward) < 1.25f) {
				state.direction = requested;
				state.gear = state.pendingGear = 1;
				state.refusedGear = 0;
				state.shiftFromGear = 1;
				state.shiftTimer = p.shiftDownTime;
				state.shiftDuration = p.shiftDownTime;
				state.shiftCooldown = p.shiftDownTime + p.shiftCooldown;
				state.shiftReason = kShiftReversal;
				state.shiftChanged = true;
				state.shiftEngaging = false;
				state.clutch = 0;
			}
			else if (requested != state.direction) directionBrake = true;
		}
		UpdateShift(state, step, 0.50f);
		float rearRadius = p.wheelRadiusR > 0.05f ? p.wheelRadiusR : 0.05f;
		if (!p.directDrive && state.direction > 0 && state.gear > 1
			&& state.shiftTimer <= 0) {
			float firstRatio = TransmissionRatioForGear(p, 1);
			float firstSpeed = CrawlSpeedFloor(p, rearRadius);
			float speed = std::fabs(state.forward);
			if (state.landing) {
				if (state.gear != state.takenGear || speed > (std::max)(firstSpeed, state.takenSpeed))
					state.landing = false;
				else if (state.landedSpeed <= 0) state.landedSpeed = speed;
				else if (speed < state.landedSpeed * kLandingKeep) state.landing = false;
			}
			if (state.landing) firstSpeed = (std::min)(firstSpeed, LandingSpeedFloor(p, rearRadius));
			if (speed < firstSpeed) {
				RememberFailedGear(state);
				state.shiftFromGear = state.gear;
				state.gear = state.pendingGear = 1;
				state.shiftCooldown = p.shiftCooldown;
				state.shiftReason = kShiftCrawl;
				state.shiftChanged = true;
				state.shiftEngaging = false;
				state.revMatching = false;
				state.clutch = 0;
				float crawlRPM = RoadCoupledRPM(state.forward, rearRadius, firstRatio);
				if (!p.bicycle && input.engineOn && crawlRPM < p.engineIdleRPM)
					crawlRPM = p.engineIdleRPM;
				if (OmegaToRPM(state.engineOmega) > crawlRPM)
					state.engineOmega = RPMToOmega(crawlRPM);
			}
		}
		bool synchronizingCar = !p.directDrive && (!p.bicycle || p.motorcycle) && state.direction > 0;
		if (synchronizingCar && (state.shiftTimer > 0 || state.revMatching)) {
			float targetRatio = TransmissionRatioForGear(p, state.pendingGear);
			state.shiftTargetRPM = RoadCoupledRPM(state.forward, rearRadius, targetRatio);
			if (input.engineOn && state.shiftTargetRPM < p.engineIdleRPM)
				state.shiftTargetRPM = p.engineIdleRPM;
			if (state.shiftTargetRPM > p.engineMaxRPM * 0.94f)
				state.shiftTargetRPM = p.engineMaxRPM * 0.94f;
		}
		bool revsLow = state.revMatching && synchronizingCar && input.engineOn
			&& state.pendingGear < state.shiftFromGear
			&& OmegaToRPM(state.engineOmega) < state.shiftTargetRPM - p.revMatchToleranceRPM;
		if (state.revMatching && state.shiftTimer <= 0) {
			state.revMatchTime += step;
			if (!revsLow || state.revMatchTime > p.revMatchMaxTime) state.revMatching = revsLow = false;
		}
		float shiftProgress = state.shiftDuration > 0
			? 1.0f - state.shiftTimer / state.shiftDuration : 1.0f;
		shiftProgress = Clamp(shiftProgress, 0, 1);
		float shiftHandover = p.bicycle && !p.motorcycle && state.shiftTimer > 0
			? 0
			: Smooth((shiftProgress - kShiftHandoverStart) / kShiftHandoverSpan);
		float clutchTarget = directionBrake ? 0 : 1.0f;
		if (state.shiftTimer > 0 || state.revMatching)
			clutchTarget = state.shiftChanged && !revsLow ? shiftHandover : 0;
		else if (p.directDrive) clutchTarget = 1.0f;
		else if (!directionBrake && std::fabs(state.forward) < kLaunchClutchSpeed) {
			if (input.throttle > 0.05f) {
				if (p.bicycle)
					clutchTarget = 1.0f;
				else {
					float launch = (OmegaToRPM(state.engineOmega) - p.engineIdleRPM) / 2200.0f;
					clutchTarget = 0.12f + 0.88f * Smooth(launch);
				}
			}
			else clutchTarget = 0;
		}
		if (input.neutral) clutchTarget = 0;
		bool synchronizingShift = (state.shiftTimer > 0 || state.revMatching) && synchronizingCar;
		//a synchronising shift lets go of the old gear completely within its release share of the shift
		bool releasingGear = synchronizingShift && !state.shiftChanged;
		if (releasingGear)
			state.clutch = ApproachLinear(state.clutch, clutchTarget,
				1.0f / (p.shiftClutchRelease * (std::max)(state.shiftDuration, 0.02f)), step);
		else {
			float clutchRate = clutchTarget < state.clutch ? 12.0f : p.clutchEngage;
			state.clutch = Approach(state.clutch, clutchTarget, clutchRate, step);
		}
		float ratio = TransmissionRatio(state, p);
		float rearOmega = p.bicycle ? state.patch[2].wheelOmega
			: (state.patch[2].wheelOmega + state.patch[3].wheelOmega) * 0.5f;
		if (synchronizingShift) state.shiftTorqueScale = 0.08f + 0.92f * shiftHandover;

		AllWheelDrive::Coupling allWheel;
		if (AllWheelDrive::Enabled(p)) allWheel = AllWheelDrive::Prepare(state, p, step);
		float engineRPM = OmegaToRPM(state.engineOmega);
		float rpmFraction = p.engineMaxRPM > 1.0f
			? engineRPM / p.engineMaxRPM : 0;
		rpmFraction = Clamp(rpmFraction, 0, 1.2f);
		float friction = EngineFrictionTorque(p, engineRPM);
		float combustion = 0;
		state.limiterActive = rpmFraction >= 0.965f;
		if (!directionBrake && input.engineOn && input.throttle > 0) {
			combustion = p.engineTorque * TorqueCurve(p, state.engineOmega)
				* Clamp(input.throttle, 0, 1);
			if (input.boost) combustion *= p.boostTorque;
			combustion *= state.shiftTorqueScale;
			float limiter = Smooth((rpmFraction - 0.965f) / 0.035f);
			combustion *= 1.0f - limiter;
			if (state.direction < 0 && p.reverseMaxSpeed > 0) {
				float reverseSpeed = state.forward < 0 ? -state.forward : 0;
				float gain = p.reverseGovernorGain > 1.0f ? p.reverseGovernorGain : 1.0f;
				float fadeWidth = p.reverseMaxSpeed / gain;
				float fadeStart = p.reverseMaxSpeed - fadeWidth;
				state.reverseGovernor = Smooth((reverseSpeed - fadeStart) / fadeWidth);
				combustion *= 1.0f - state.reverseGovernor;
			}
		}
		if (AllWheelDrive::Enabled(p) && combustion > 0 && !input.neutral) {
			float limited = AllWheelDrive::LimitCombustion(state, p, allWheel, ratio, friction, combustion);
			state.carTractionScale = limited / combustion;
			combustion = limited;
		}
		float idle = 0;
		float idleOmega = RPMToOmega(p.engineIdleRPM);
		if (input.engineOn && state.engineOmega < idleOmega * 1.05f) {
			idle = friction + (idleOmega - state.engineOmega) * p.engineIdleGain;
			idle = Clamp(idle, 0, p.engineIdleTorque);
		}
		float engineInertia = p.engineInertia > 0.01f ? p.engineInertia : 0.01f;
		state.engineOutputTorque = combustion + idle - friction;
		state.combustionPower = (combustion + idle) * state.engineOmega;
		//the revs move toward the next gear only once the old gear no longer holds them
		if (synchronizingShift && (!releasingGear || state.clutch <= 0)) {
			float targetOmega = RPMToOmega(state.shiftTargetRPM);
			float duration = state.shiftDuration > 0.02f ? state.shiftDuration : 0.02f;
			float syncTorque = (targetOmega - state.engineOmega)
				* engineInertia * (1.5f / duration);
			//revs rising to a lower gear also carry the engine's own drag
			if (revsLow && state.engineOutputTorque < 0) syncTorque -= state.engineOutputTorque;
			syncTorque = Clamp(syncTorque, -p.engineTorque * 1.25f, p.engineTorque * 0.60f);
			state.shiftSyncTorque = syncTorque;
			state.engineOutputTorque += syncTorque;
			if (syncTorque > 0)
				state.combustionPower += syncTorque * state.engineOmega;
		}
		float rearInertia = p.wheelInertiaR > 0.05f ? p.wheelInertiaR : 0.05f;
		float rearExternal = -state.patch[2].forceLong * rearRadius
			- state.patch[2].wheelOmega * p.wheelDamping;
		if (!p.bicycle)
			rearExternal = (rearExternal - state.patch[3].forceLong * rearRadius
				- state.patch[3].wheelOmega * p.wheelDamping) * 0.5f;
		float freeEngine = state.engineOmega
			+ state.engineOutputTorque * step / engineInertia;
		float freeRear = rearOmega + rearExternal * step / rearInertia;
		float drivenInertia = p.bicycle ? rearInertia : 2.0f * rearInertia;
		float inverseInertia = 1.0f / engineInertia
			+ ratio * ratio * p.drivelineEfficiency / drivenInertia;
		if (AllWheelDrive::Enabled(p)) {
			freeRear = allWheel.freeOmega;
			inverseInertia = 1.0f / engineInertia
				+ ratio * ratio * p.drivelineEfficiency * allWheel.inverseInertia;
		}
		float clutchDemand = inverseInertia > 0
			? (freeEngine - freeRear * ratio) / (step * inverseInertia) : 0;
		float clutchLimit = p.clutchCapacity * state.clutch;
		if (state.shiftEngaging) {
			//an upshift's clutch passes the engine's drive plus a capped share of its excess revs
			float drive = combustion + idle - friction;
			float engaging = (drive > 0 ? drive : 0) + p.engineTorque * p.shiftClutchTorque;
			if (clutchLimit > engaging) clutchLimit = engaging;
		}
		float clutchTorque = Clamp(clutchDemand, -clutchLimit, clutchLimit);
		if (AllWheelDrive::Enabled(p) && p.tractionControl && clutchTorque > 0) {
			float torqueRatio = std::fabs(ratio * p.drivelineEfficiency);
			float limit = torqueRatio > .001f ? allWheel.torqueLimit / torqueRatio : 0;
			if (clutchTorque > limit) {
				if (limit / clutchTorque < state.carTractionScale)
					state.carTractionScale = limit / clutchTorque;
				clutchTorque = limit;
			}
		}
		float chatterFloor = clutchLimit * 0.80f;
		if (state.clutch > 0.90f && chatterFloor > 1.0f
			&& state.clutchTorque * clutchTorque < 0
			&& std::fabs(state.clutchTorque) > chatterFloor
			&& std::fabs(clutchTorque) > chatterFloor)
			state.clutchChatterCount++;
		state.clutchTorque = clutchTorque;
		if (state.shiftTimer <= 0 && std::fabs(clutchDemand) <= clutchLimit)
			state.shiftEngaging = false;
		state.engineOmega = freeEngine
			- state.clutchTorque * step / engineInertia;
		if (state.engineOmega < 0) state.engineOmega = 0;
		float engineLimit = RPMToOmega(p.engineMaxRPM) * 1.08f;
		if (state.engineOmega > engineLimit) state.engineOmega = engineLimit;
		float remainingSlip = freeEngine - freeRear * ratio
			- state.clutchTorque * step * inverseInertia;
		state.clutchLoss = std::fabs(remainingSlip * state.clutchTorque);

		state.axleTorque = state.clutchTorque * ratio * p.drivelineEfficiency;
		for (int w = 0; w < kPatchCount; w++) state.driveTorque[w] = 0;
		if (AllWheelDrive::Enabled(p)) {
			for (int w = 0; w < kPatchCount; ++w)
				state.driveTorque[w] = state.axleTorque * allWheel.share[w];
		}
		else if (p.bicycle)
			state.driveTorque[2] = state.axleTorque;
		else {
			float lockLimit = std::fabs(state.axleTorque) * 0.5f
				* Clamp(p.differentialLock, 0, 1);
			float lockTorque = -(state.patch[2].wheelOmega - state.patch[3].wheelOmega)
				* p.differentialStiffness;
			lockTorque = Clamp(lockTorque, -lockLimit, lockLimit);
			state.driveTorque[2] = state.axleTorque * 0.5f + lockTorque;
			state.driveTorque[3] = state.axleTorque * 0.5f - lockTorque;
			float sense = input.driveDirection < 0 ? -1.0f : 1.0f;
			for (int w = 2; w < kPatchCount; w++) {
				if (state.tractionHold[w] < 0) continue;
				//the brake takes whatever would carry this tyre past its hold in the implicit wheel step
				const ContactPatch& patch = state.patch[w];
				float targetOmega = (sense * patch.velocityLong + state.tractionHold[w]) / rearRadius;
				float held = sense * (patch.forceLong * rearRadius + patch.wheelOmega * p.wheelDamping)
					+ (targetOmega - sense * patch.wheelOmega)
						* (rearInertia / step + patch.longitudinalGain * rearRadius * rearRadius);
				if (held < 0) held = 0;
				if (sense * state.driveTorque[w] > held) state.driveTorque[w] = sense * held;
			}
		}

		float reverseBrake = 0;
		if (state.direction < 0 && p.reverseMaxSpeed > 0 && state.forward < -p.reverseMaxSpeed) {
			float gain = p.reverseGovernorGain > 0 ? p.reverseGovernorGain : 1.0f;
			reverseBrake = Clamp((-state.forward - p.reverseMaxSpeed)
				* gain / p.reverseMaxSpeed, 0, 1);
		}
		float brake = Clamp(input.brake + (directionBrake ? 1.0f : 0) + reverseBrake, 0, 1)
			* p.brakeTorque;
		float handbrakeInput = Clamp(input.handbrake, 0, 1);
		if (state.parkingBrake && handbrakeInput < 1.0f) handbrakeInput = 1.0f;
		float handbrake = handbrakeInput * p.handbrakeTorque;
		if (p.bicycle) {
			state.brakeTorque[0] = brake * p.brakeBias;
			state.brakeTorque[1] = state.brakeTorque[3] = 0;
			state.brakeTorque[2] = brake * (1.0f - p.brakeBias) + handbrake;
		}
		else {
			state.brakeTorque[0] = state.brakeTorque[1] = brake * p.brakeBias * 0.5f;
			state.brakeTorque[2] = state.brakeTorque[3]
				= brake * (1.0f - p.brakeBias) * 0.5f + handbrake * 0.5f;
		}
		if (!p.bicycle && input.stabilityBrakePatch < kPatchCount
			&& input.stabilityBrake > 0) {
			std::uint32_t patch = input.stabilityBrakePatch;
			if (!state.patch[patch].supported) {
				std::uint32_t fallback = patch < 2 ? patch + 2 : patch - 2;
				if (state.patch[fallback].supported) patch = fallback;
			}
			if (state.patch[patch].supported) {
				float stabilityBrake = p.brakeTorque
					* Clamp(input.stabilityBrake, 0, 0.40f);
				state.brakeTorque[patch] += stabilityBrake;
				if (state.brakeTorque[patch] > p.brakeTorque)
					state.brakeTorque[patch] = p.brakeTorque;
			}
		}

		if (!directionBrake && !p.directDrive && state.direction > 0) {
			float rpm = OmegaToRPM(state.engineOmega);
			float throttle = currentThrottle;
			float clutchLoad = p.clutchCapacity > 1.0f
				? std::fabs(state.clutchTorque) / p.clutchCapacity : 0;
			float requestedLoad = ShiftLoad(throttle, clutchLoad);
			float upshiftRPM = UpshiftRPM(p, requestedLoad);
			state.selectedShiftRPM = upshiftRPM;
			if (throttle > 0.10f && state.forward > 1.0f
				&& rpm >= p.engineMaxRPM * 0.965f)
				state.limiterDwell += step;
			else {
				state.limiterDwell -= step * 2.0f;
				if (state.limiterDwell < 0) state.limiterDwell = 0;
			}

			float roadRPM = RoadCoupledRPM(state.forward, rearRadius, ratio);
			float rearSlip = p.bicycle ? std::fabs(state.patch[2].slipRatio)
				: (std::fabs(state.patch[2].slipRatio)
					+ std::fabs(state.patch[3].slipRatio)) * 0.5f;
			float opposingForce = -(input.gradeAcceleration + state.hiddenAccel) * p.mass
				+ p.rollingResistance * state.sumLoad
				+ p.aeroDrag * state.forward * std::fabs(state.forward);
			float kickdownRPM = KickdownRPM(p);
			state.cruiseLoad = opposingForce / p.mass;
			//the memory answers to the load and the pedal whatever the clutch is doing
			if (state.refusedGear && (state.cruiseLoad < state.refusedLoad * (1.0f - kGearMemoryLoadDrop) || state.pedal < kGearMemoryPedal || state.pedal > state.refusedPedal + kGearMemoryPedalRise))
				state.refusedGear = 0;

			if (state.shiftTimer <= 0 && state.shiftCooldown <= 0
				&& state.clutch > kShiftClutchClosed) {
				if (state.gear < count) {
					float nextRatio = p.gearRatio[state.gear] * p.finalDrive;
					//the drive is out for part of the shift and the load slows the hull through it,
					//so the next gear is judged at the speed left when the drive comes
					//back, and a shift that would land under first's own floor is refused
					float upOpposing = opposingForce + (state.hiddenAccel - state.hiddenAccelHeld) * p.mass;
					float speed = std::fabs(state.forward);
					float shiftLoss = upOpposing > 0 ? upOpposing / p.mass * p.shiftUpTime * kShiftDriveGap : 0;
					float afterSpeed = speed - shiftLoss;
					if (afterSpeed < 0) afterSpeed = 0;
					float nextRPM = RoadCoupledRPM(afterSpeed, rearRadius, nextRatio);
					float nextForce = TractiveForceAtRPM(p, nextRPM, nextRatio,
						throttle, input.boost);
					state.nextGearRPM = nextRPM;
					state.shiftForceMargin = nextForce - upOpposing;
					//the forecast is good to the share of speed the shift costs, a miss inside it is tried and remembered
					if (upOpposing > 0 && speed > 0.1f)
						state.shiftForceMargin += upOpposing * Clamp(shiftLoss / speed, 0, 1);
					bool holdsSpeed = p.directDrive || afterSpeed > LandingSpeedFloor(p, rearRadius);
					bool nextSafe = nextRPM > UpshiftFloorRPM(p)
						&& nextRPM < p.engineMaxRPM * 0.98f;
					//a landing in the launch zone meets a slipping clutch, no rev floor applies to it
					bool limiterNextSafe = (afterSpeed < kLaunchClutchSpeed || nextRPM > p.shiftDownRPM)
						&& nextRPM < p.engineMaxRPM * 0.98f;
					bool slipBlocked = rearSlip >= 0.35f;
					bool normalShift = throttle > 0.10f && state.forward > 1.0f
						&& rpm > upshiftRPM && nextSafe && holdsSpeed
						&& state.shiftForceMargin > 0;
					bool limiterEscape = throttle > 0.10f && limiterNextSafe && holdsSpeed
						&& state.shiftForceMargin > 0
						&& state.limiterDwell >= p.limiterShiftDwell;
					state.shiftSlipBlocked = normalShift && slipBlocked && !limiterEscape;
					bool refused = state.refusedGear && state.gear + 1 >= state.refusedGear;
					if (!refused && ((normalShift && !slipBlocked) || limiterEscape)) {
						state.takenGear = state.gear + 1;
						state.takenSpeed = speed;
						state.takenPedal = state.easedPedal = state.pedal;
						state.landing = true;
						state.landedSpeed = 0;
						std::uint32_t reason = limiterEscape ? kShiftLimiterEscape
							: (requestedLoad < 0.50f ? kShiftLightLoad : kShiftFullLoad);
						BeginShift(state, state.gear + 1, p.shiftUpTime,
							reason, p.shiftCooldown);
						state.limiterDwell = 0;
					}
				}

				if (state.shiftTimer <= 0 && state.gear > 1) {
					if (p.bicycle && !p.motorcycle) {
						if (roadRPM < p.shiftDownRPM) {
							RememberFailedGear(state);
							BeginShift(state, state.gear - 1, p.shiftDownTime,
								kShiftLowRPM, p.shiftCooldown);
						}
					}
					else {
					float currentForce = TractiveForceAtRPM(p, roadRPM, ratio,
						throttle, input.boost);
					bool lowRPM = roadRPM < p.shiftDownRPM;
					bool transientDemand = state.kickdownIntent > 0;
					bool demand = transientDemand
						|| (throttle > 0.25f && roadRPM < kickdownRPM);
					float demandInput = transientDemand ? 1.0f : throttle;
					float demandBlend = Smooth((demandInput - 0.20f) / 0.80f);
					float lowLoadLimit = p.shiftUpLightRPM * 0.96f;
					float fullLoadLimit = p.shiftUpFullRPM * 0.92f;
					float targetLimit = lowLoadLimit
						+ (fullLoadLimit - lowLoadLimit) * demandBlend;
					targetLimit = Clamp(targetLimit, p.shiftDownRPM * 1.10f,
						p.engineMaxRPM * 0.92f);
					std::uint32_t targetGear = state.gear;
					float targetRPM = 0;
					float targetForce = 0;
					bool demandTarget = false;
					std::uint32_t coastGear = state.gear;
					float coastRPM = 0;
					float coastForce = 0;
					float coastError = 1.0e30f;
					float bestGain = 0;
					for (std::uint32_t candidate = state.gear - 1; candidate >= 1; candidate--) {
						float candidateRatio = TransmissionRatioForGear(p, candidate);
						float candidateRPM = RoadCoupledRPM(
							state.forward, rearRadius, candidateRatio);
						if (candidateRPM <= targetLimit) {
							float candidateForce = TractiveForceAtRPM(p, candidateRPM,
								candidateRatio, throttle, input.boost);
							float gain = demand && candidateForce > currentForce * 1.08f
									&& (candidateForce > opposingForce || currentForce < opposingForce)
								? KickdownGain(state, p, rearRadius, candidate, throttle, input.boost, opposingForce)
								: 0;
							if (gain > 0 && gain >= bestGain) {
								bestGain = gain;
								targetGear = candidate;
								targetRPM = candidateRPM;
								targetForce = candidateForce;
								demandTarget = true;
							}
							if (lowRPM) {
								float error = std::fabs(candidateRPM - p.shiftDownRPM * 1.15f);
								if (error < coastError) {
									coastError = error;
									coastGear = candidate;
									coastRPM = candidateRPM;
									coastForce = candidateForce;
								}
							}
						}
						if (candidate == 1) break;
					}
					if (targetGear == state.gear && coastGear < state.gear) {
						targetGear = coastGear;
						targetRPM = coastRPM;
						targetForce = coastForce;
						demandTarget = false;
					}
					bool downshift = targetGear < state.gear;
					if (downshift && rearSlip < 0.35f) {
						if (!transientDemand) RememberFailedGear(state);
						state.nextGearRPM = targetRPM;
						state.shiftForceMargin = targetForce - opposingForce;
						if (demandTarget) state.kickdownIntent = 0;
						BeginShift(state, targetGear, p.shiftDownTime,
							demandTarget ? kShiftKickdown : kShiftLowRPM, p.shiftCooldown);
					}
					else if (downshift)
						state.shiftSlipBlocked = true;
					}
				}
			}
		}
		else state.limiterDwell = 0;
	}

	inline float PatchLongLimit(const ContactPatch& patch, float lateralGripScale)
	{
		if (!patch.supported || patch.capacity <= 0) return 0;
		float lateralCapacity = patch.capacity * Clamp(lateralGripScale, 0.5f, 1.5f);
		float lateralUtilization = patch.forceLat / lateralCapacity;
		float square = 1.0f - lateralUtilization * lateralUtilization;
		return square > 0 ? patch.capacity * std::sqrt(square) : 0;
	}

#include "MotorcycleBrakes.inl"

	inline float PatchLongRoom(const ContactPatch& patch, float lateralGripScale, bool positive)
	{
		if (!patch.supported || patch.capacity <= 0) return 0;
		float limit = PatchLongLimit(patch, lateralGripScale);
		float room = positive ? limit - patch.forceLong : limit + patch.forceLong;
		return room > 0 ? room : 0;
	}

	inline void AdvanceMotorcycleDonut(State& state, const Parameters& p, const FrameInput& input)
	{
		auto& donut = state.donut;
		if (!p.motorcycle || !p.bicycle) { donut = {}; return; }
		bool released = input.throttle < .15f || input.handbrake < .15f;
		if (released) donut.blocked = false;
		float speed = SteeringReferenceSpeed(state.forward, state.left);
		bool safe = input.motorcycleDonutAllowed && input.drivetrain && input.engineOn
			&& (input.driveDirection > 0 || (input.driveDirection == 0 && donut.blend > 0))
			&& input.brake < .05f && Finite(input.dt)
			&& input.supported[0] && input.supported[2]
			&& input.support[0] >= .5f && input.support[2] >= .5f
			&& Finite(speed) && speed < 4.0f && std::fabs(state.yawRate) < 2.5f
			&& Finite(input.throttle) && Finite(input.handbrake)
			&& Finite(input.steering) && Finite(input.motorcycleRiderCommand);
		bool held = input.throttle >= (donut.active ? .35f : .6f)
			&& input.handbrake >= .5f;
		if (!safe) {
			donut = {0, 0, false, donut.blocked || held};
			return;
		}
		float dt = Clamp(input.dt, 0, .0666667f);
		if (!held) { donut.held = 0; donut.active = false; }
		else if (!donut.active && !donut.blocked) {
			if (speed > 1.0f) donut.blocked = true;
			else {
				donut.held += dt;
				if (donut.held >= .35f) donut.active = true;
			}
		}
		donut.blend = ApproachLinear(donut.blend, donut.active ? 1.0f : 0, 5.0f, dt);
	}

	inline float MotorcycleThrottleScale(const State& state, const Parameters& p,
		const FrameInput& input)
	{
		float control = Clamp(input.motorcycleTractionControl, 0, 1);
		const ContactPatch& rear = state.patch[2];
		if (!p.motorcycle || control <= 0 || input.throttle <= 0
			|| !rear.supported || rear.capacity <= 1.0f)
			return 1.0f;
		float balanceBlend = MotorcycleBalanceBlend(
			SteeringReferenceSpeed(state.forward, state.left), p);
		float effectiveControl = control * balanceBlend;
		if (effectiveControl <= 0) return 1.0f;
		float lateralCapacity = rear.capacity * Clamp(p.lateralGripScale, 0.5f, 1.5f);
		float actualUse = std::fabs(rear.forceLat) / lateralCapacity;
		float lateralUse = actualUse;
		if (lateralUse < 0.05f) return 1.0f;
		lateralUse = Clamp(lateralUse, 0, 0.98f);
		float accelerationReserve = 1.0f - effectiveControl
			* Clamp(lateralUse * 1.10f, 0, 0.70f);
		float forceLimit = rear.capacity * std::sqrt(1.0f - lateralUse * lateralUse);
		float ratio = std::fabs(TransmissionRatio(state, p));
		float radius = p.wheelRadiusR > 0.05f ? p.wheelRadiusR : 0.05f;
		float engineTorque = p.engineTorque * TorqueCurve(p, state.engineOmega) * Clamp(input.throttle, 0, 1);
		if (input.boost) engineTorque *= p.boostTorque;
		float friction = EngineFrictionTorque(p, OmegaToRPM(state.engineOmega));
		//below this share of the pedal the engine brakes the rear tyre
		float neutral = engineTorque > 1.0f ? Clamp(friction / engineTorque, 0, 1) : 1.0f;
		float drive = ratio * p.drivelineEfficiency / radius;
		float requestedForce = (engineTorque - friction) * drive;
		float scale = accelerationReserve;
		if (requestedForce > forceLimit && requestedForce > 1.0f) {
			float limited = Clamp((forceLimit / drive + friction) / engineTorque, neutral, 1.0f);
			limited = 1.0f + (limited - 1.0f) * effectiveControl;
			if (limited < scale) scale = limited;
		}
		return scale > neutral ? scale : neutral;
	}

#include "ParkingConstraint.inl"

	inline void IntegrateWheels(State& state, const Parameters& p, float step)
	{
		state.brakePower = 0;
		for (int w = 0; w < kPatchCount; w++) {
			ContactPatch& patch = state.patch[w];
			if (!PatchActive(p, w)) {
				patch.wheelOmega = 0;
				state.brakeTorque[w] = 0;
				continue;
			}
			float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
			if (radius < 0.05f) radius = 0.05f;
			float inertia = w < 2 ? p.wheelInertiaF : p.wheelInertiaR;
			if (inertia < 0.05f) inertia = 0.05f;
			float omega = patch.wheelOmega;
			//a face the tyre climbs reacts the drive torque up to its grip
			float climb = Clamp(state.driveTorque[w] / radius,
				-state.climbCapacity[w], state.climbCapacity[w]);
			state.climbForce[w] = climb;
			float otherTorque = state.driveTorque[w] - (patch.forceLong + climb) * radius
				- omega * p.wheelDamping;
			//the tyre spring enters as torque per rad/s on the new speed, stable at any stiffness
			float gain = patch.longitudinalGain * radius * radius;
			if (gain > 0) {
				//the spring acts on slip, so the road's own speed change is credited back
				float forwardRate = state.accelerationLong + state.yawRate * state.left
					- state.yawAcceleration * patch.y;
				float leftRate = state.accelerationLat - state.yawRate * state.forward
					+ state.yawAcceleration * patch.x;
				float roadRate = forwardRate * std::cos(patch.steer) + leftRate * std::sin(patch.steer);
				if (Finite(roadRate)) otherTorque += patch.longitudinalGain * radius * roadRate * step;
			}
			float brakeCapacity = state.brakeTorque[w];
			float appliedBrake = 0;
			if (brakeCapacity > 0) {
				float required = otherTorque + omega * (inertia / step + gain);
				appliedBrake = Clamp(required, -brakeCapacity, brakeCapacity);
			}
			float next = omega + (otherTorque - appliedBrake) * step / (inertia + gain * step);
			if (brakeCapacity > 0 && omega * next < 0) next = 0;
			state.brakePower -= std::fabs(appliedBrake * omega);
			patch.wheelOmega = next;
			state.brakeTorque[w] = appliedBrake;
		}
	}

	inline bool StepFrame(State& state, const Parameters& p, const FrameInput& input)
	{
		state.externalForward = state.externalLeft = 0;
		if (input.dt <= 0 || p.mass <= 0) return true;
		float simTime = input.dt;
		if (simTime > 0.0666667f) simTime = 0.0666667f;
		state.pedal = Clamp(input.throttle, 0, 1);
		ObserveHiddenLoad(state, input.observedAccelerationLong, simTime);
		std::uint32_t substeps = (std::uint32_t)std::ceil(simTime * 120.0f - 0.000001f);
		if (substeps < 1) substeps = 1;
		else if (substeps > 8) substeps = 8;
		float step = simTime / substeps;
		state.lastSubsteps = substeps;
		if (substeps > state.maxSubsteps) state.maxSubsteps = substeps;
		state.headingDelta = 0;
		state.motorcycleThrottleScale = 1.0f;
		for (int w = 0; w < kPatchCount; w++) {
			float capacity = input.climbCapacity[w];
			state.climbCapacity[w] = std::isfinite(capacity) && capacity > 0 ? capacity : 0;
			state.climbForce[w] = 0;
		}
		AdvanceMotorcycleDonut(state, p, input);
		float steerLeft, steerRight;
		MotorcycleControlPreset motorcyclePreset = ResolveMotorcycleControlPreset(
			input.motorcycleHandlingPreset, p.motorcycle);
		bool motorcycleSupported = input.supported[0] && input.supported[2];
		MotorcycleRiderOutput riderOutput;
		float steering = input.steering;
		if (!p.deckCarve && BalanceSteeringEnabled(p)) {
			riderOutput = MotorcycleRiderControl(state, p, input.steering,
				input.motorcycleRiderCommand, input.motorcycleLateralG,
				motorcycleSupported, motorcyclePreset, input.motorcycleFootDown);
			if (state.donut.blend > 0)
				riderOutput.steering += (input.steering-riderOutput.steering)*state.donut.blend;
			ApplyMotorcycleRiderOutput(state, input.motorcycleRiderCommand, riderOutput);
			steering = riderOutput.steering;
		}
		if (!p.differentialSteering) {
			Ackermann(p, steering, &steerLeft, &steerRight);
			state.patch[0].steer = steerLeft;
			state.patch[1].steer = steerRight;
		} else if (p.tracked) state.patch[0].steer = state.patch[1].steer = 0;
		if (!DifferentialRearCasters(p)) state.patch[2].steer = state.patch[3].steer = 0;
		for (int w = 0; w < kPatchCount; w++) {
			bool active = PatchActive(p, w);
			state.patch[w].hit = active && input.hit[w];
			float support = Finite(input.support[w]) ? Clamp(input.support[w], 0, 1) : 0;
			state.patch[w].contactTarget = active && input.supported[w] ? support : 0;
			state.patch[w].mu = Finite(input.surfaceFriction[w])
				&& input.surfaceFriction[w] > 0
				? Clamp(input.surfaceFriction[w], 0.05f, ContactGrip::kMaximum) : p.friction;
		}
		float inertia = YawInertia(p);
		float patchShare = p.bicycle ? 1.0f : 0.5f;
		float frontReference = p.mass * 9.81f * p.rearDistance
			/ (p.frontDistance + p.rearDistance) * patchShare;
		float rearReference = p.mass * 9.81f * p.frontDistance
			/ (p.frontDistance + p.rearDistance) * patchShare;

		DeckCarve::Trucks trucks;
		if (p.deckCarve) {
			float pressure = Finite(input.motorcycleRiderCommand) ? Clamp(input.motorcycleRiderCommand, -1, 1) : 0;
			float front = std::fmax(state.patch[0].contactTarget, state.patch[1].contactTarget);
			float rear = std::fmax(state.patch[2].contactTarget, state.patch[3].contactTarget);
			trucks = DeckCarve::Prepare(pressure, (front + rear) * 0.5f, Clamp(p.motorcycleMaxLean, 0.20f, 0.90f),
				Clamp(p.motorcycleSteerLimit, 0, 0.75f), p.frontDistance + p.rearDistance,
				Clamp(input.motorcycleLateralG, 0, 2.0f), state.forward * state.forward + state.left * state.left);
			state.motorcycleRiderCommand = pressure;
		}
		for (std::uint32_t sub = 0; sub < substeps; sub++) {
			if (p.deckCarve) {
				if (input.integrate) AdvanceRiderLean(state, p, trucks.targetLean, trucks.leanLimit, trucks.response, step);
				float speedSquared = state.forward * state.forward + state.left * state.left;
				float truck = trucks.Angle(state.leanAngle, speedSquared);
				state.patch[0].steer = state.patch[1].steer = truck;
				state.patch[2].steer = state.patch[3].steer = -truck;
				state.motorcycleSteerOutput = truck;
			} else if (BalanceSteeringEnabled(p)) {
				riderOutput = MotorcycleRiderControl(state, p, input.steering,
					input.motorcycleRiderCommand, input.motorcycleLateralG,
					motorcycleSupported, motorcyclePreset);
				if (state.donut.blend > 0)
					riderOutput.steering += (input.steering-riderOutput.steering)*state.donut.blend;
				ApplyMotorcycleRiderOutput(state, input.motorcycleRiderCommand, riderOutput);
				Ackermann(p, riderOutput.steering, &steerLeft, &steerRight);
				state.patch[0].steer = steerLeft;
				state.patch[1].steer = steerRight;
			} else if (p.differentialSteering && !p.tracked)
				AdvanceDifferentialCasters(state, p, step);
			for (int w = 0; w < kPatchCount; w++)
				AdvanceContact(state.patch[w], p.contactRiseRate, step);
			AdvanceSprungBody(state, p, input, step);
			ComputeLoads(state, p, input, step);
			state.sumForward = state.sumLeft = state.yawMoment = state.power = 0;
			state.parkingForce = state.parkingLateralForce = 0;
			for (int w = 0; w < kPatchCount; w++) {
				ContactPatch& patch = state.patch[w];
				if (!PatchActive(p, w)) {
					patch.forceLong = patch.forceLat = patch.utilization = patch.capacity = 0;
					patch.relaxedLong = patch.relaxedLat = 0;
					continue;
				}
				//a track takes its side load along its whole length, centred between its two contacts
				float lateralX = p.tracked ? (p.frontDistance - p.rearDistance) * 0.5f : patch.x;
				float patchForward = state.forward - state.yawRate * patch.y;
				float patchLeft = state.left + state.yawRate * lateralX;
				float cs = std::cos(patch.steer);
				float sn = std::sin(patch.steer);
				patch.velocityLong = patchForward * cs + patchLeft * sn;
				patch.velocityLat = -patchForward * sn + patchLeft * cs;
				float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
				if (radius < 0.05f) radius = 0.05f;
				float treadSpeed = input.drivetrain ? patch.wheelOmega * radius
					: (input.freeRolling[w] ? patch.velocityLong : input.treadSpeed[w]);
				float friction = input.surfaceFriction[w];
				if (w == 2 && state.donut.blend > 0) {
					if (!Finite(friction) || friction <= 0) friction = p.friction;
					friction *= 1-.70f*state.donut.blend;
				}
				ComputePatchForce(state, patch, p, radius,
					w < 2 ? frontReference : rearReference, treadSpeed,
					input.longitudinalRequest[w], friction,
					input.prescribedLongitudinal,
					input.drivetrain || input.longitudinalEnabled[w],
					input.drivetrain, step);
				float forceForward = patch.forceLong * cs - patch.forceLat * sn;
				float forceLeft = patch.forceLong * sn + patch.forceLat * cs;
				state.sumForward += forceForward;
				state.sumLeft += forceLeft;
				state.yawMoment += lateralX * forceLeft - patch.y * forceForward;
				state.power += patch.forceLong * patch.velocityLong
					+ patch.forceLat * patch.velocityLat;
				if (patch.supported && patch.forceLat * patch.velocityLat > 1.0f)
					state.lateralSignCount++;
			}
			ApplyDifferentialSteering(state, p, input.differentialSteering, inertia);
			state.donut.yawMoment = 0;
			if (state.donut.blend > 0 && state.patch[0].supported && state.patch[2].supported) {
				//the rear slide needs bounded yaw help against the locked front tyre
				float target = .9f*Clamp(input.motorcycleRiderCommand, -1, 1);
				float limit = .8f*(state.patch[0].capacity*p.frontDistance
					+ state.patch[2].capacity*p.rearDistance);
				float desired = inertia*Clamp((target-state.yawRate)*3.5f, -1.5f, 1.5f);
				state.donut.yawMoment = Clamp(desired-state.yawMoment, -limit, limit)*state.donut.blend;
				state.yawMoment += state.donut.yawMoment;
				state.power += state.donut.yawMoment*state.yawRate;
			}
			float contactForward = state.sumForward;
			float contactLeft = state.sumLeft;
			if (input.drivetrain) {
				FrameInput drivetrainInput = input;
				state.motorcycleThrottleScale = MotorcycleThrottleScale(state, p, input);
				if (state.donut.blend > 0)
					state.motorcycleThrottleScale += (1-state.motorcycleThrottleScale)*state.donut.blend;
				drivetrainInput.throttle *= state.motorcycleThrottleScale;
				//opt-in via bTractionControl for car and single-track profiles alike,
				//motorcycles ignore the flag and run the preset rider assist instead
				float governed = p.tractionControl ? 1.0f : Clamp(input.tractionAid, 0, 1);
				if (governed > 0 && !p.motorcycle && !AllWheelDrive::Enabled(p)
					&& input.throttle > 0.05f) {
					//slip-velocity governor: each driven tyre is held at the slip where its own
					//grip use is tractionSlipQ, thrust near capacity with sideways grip to spare
					float radius = p.wheelRadiusR > 0.05f ? p.wheelRadiusR : 0.05f;
					float launch = p.tractionLaunchSlip
						* Clamp(1 - std::fabs(state.forward) / (p.tractionLaunchFade > 0.1f ? p.tractionLaunchFade : 0.1f), 0, 1);
					float excess = 0;
					//a lent governor holds at its own figure, and draws a profile's own hold down to it, never up
					float lentHold = input.tractionAidSlipQ < p.tractionSlipQ ? input.tractionAidSlipQ : p.tractionSlipQ;
					float hold = p.tractionControl
						? p.tractionSlipQ + (lentHold - p.tractionSlipQ) * Clamp(input.tractionAid, 0, 1)
						: input.tractionAidSlipQ;
					for (int w = 2; w < kPatchCount; w++) {
						const ContactPatch& patch = state.patch[w];
						if (patch.slipGain <= 0 || patch.capacity <= 0) continue;
						float sv = (patch.wheelOmega * radius - patch.velocityLong)
							* (input.driveDirection < 0 ? -1.0f : 1.0f);
						float target = hold * patch.capacity / patch.slipGain;
						if (target < launch) target = launch;
						if (!(target > 0)) continue;
						if (sv > 0 && sv / target > excess) excess = sv / target;
					}
					if (p.tractionControl && !p.bicycle)
						HoldRearTyres(state, radius, input.driveDirection < 0 ? -1.0f : 1.0f, hold, launch, rearReference);
					else
						state.tractionHold[2] = state.tractionHold[3] = -1.0f;
					//proportional only: an integral term winds up on marginal grades where
					//no scale reaches the target and the recovery troughs lose the hill
					float want = excess > 1 ? 1 / excess : 1.0f;
					state.carTractionScale += (want - state.carTractionScale)
						* (1.0f - std::exp(-step * 15.0f));
					state.carTractionScale = Clamp(state.carTractionScale, 0.12f, 1.0f);
					drivetrainInput.throttle *= governed < 1 ? 1.0f + (state.carTractionScale - 1.0f) * governed
															 : state.carTractionScale;
				} else {
					state.carTractionScale = 1.0f;
					state.tractionHold[2] = state.tractionHold[3] = -1.0f;
				}
				if (state.donut.blend > 0) drivetrainInput.parkHold = false;
				PrepareDrivetrain(state, p, drivetrainInput, step);
				if (input.motorcycleAbs) BalanceMotorcycleBrakes(state, p, drivetrainInput);
				if (state.donut.blend > 0) {
					//move only the held handbrake torque; service braking remains authoritative
					float transfer = Clamp(input.handbrake, 0, 1)*p.handbrakeTorque*state.donut.blend;
					state.brakeTorque[2] -= transfer;
					state.brakeTorque[0] += transfer;
				}
				IntegrateWheels(state, p, step);
				float rearOmega = p.bicycle ? state.patch[2].wheelOmega
					: (state.patch[2].wheelOmega + state.patch[3].wheelOmega) * 0.5f;
				if (AllWheelDrive::Enabled(p)) rearOmega = AllWheelDrive::CoupledOmega(state);
				state.clutchSlipRPM = OmegaToRPM(state.engineOmega
					- rearOmega * TransmissionRatio(state, p));
				state.gradeForce = state.sumLoad > 0
					? input.gradeAcceleration * p.mass : 0;
				float rollingSign = std::tanh(state.forward * 2.0f);
				state.rollingForce = state.sumLoad > 0
					? -p.rollingResistance * state.sumLoad * rollingSign : 0;
				state.dragForce = -p.aeroDrag * state.forward * std::fabs(state.forward);
				state.paddleForce = state.direction < 0 && state.patch[2].supported
					? Drivables::PaddleReverse::Push(input.paddle, -state.forward, p.reverseMaxSpeed, p.paddleAccel) * p.mass
					: 0;
				state.sumForward += state.gradeForce + state.rollingForce + state.dragForce - state.paddleForce;
				state.power += (state.rollingForce + state.dragForce) * state.forward;
				PredictParkingGravity(state, p, input, step);
				ApplyParkingConstraint(state, p, step);
				contactForward += state.parkingForce;
				contactLeft += state.parkingLateralForce;
			}
			else {
				state.gradeForce = state.rollingForce = state.dragForce = 0;
			}
			state.contactAccelerationLong = contactForward / p.mass;
			state.contactAccelerationLat = contactLeft / p.mass;
			state.accelerationLong = state.sumForward / p.mass;
			state.accelerationLat = state.sumLeft / p.mass;
			state.yawAcceleration = state.yawMoment / inertia;
			if (input.integrate && !p.deckCarve)
				AdvanceMotorcycleLean(state, p,
					state.patch[0].supported && state.patch[2].supported,
					motorcyclePreset, step);
			if (!input.drivetrain && !input.positivePowerAllowed && state.power > 250.0f) {
				if (state.power > state.unexplainedPower) state.unexplainedPower = state.power;
				state.powerCount++;
			}
			if (!Finite(state.sumLoad) || !Finite(state.sumForward)
				|| !Finite(state.sumLeft) || !Finite(state.yawMoment)
				|| !Finite(state.accelerationLong) || !Finite(state.accelerationLat)
				|| !Finite(state.yawAcceleration) || !Finite(state.power)
				|| !Finite(state.leanAngle) || !Finite(state.leanRate)
				|| !Finite(state.motorcycleRiderCommand)
				|| !Finite(state.motorcycleBalanceBlend)
				|| !Finite(state.motorcycleCrawlSteer)
				|| !Finite(state.motorcycleTargetAcceleration)
				|| !Finite(state.motorcycleTargetYaw)
				|| !Finite(state.motorcycleSideslip)
				|| !Finite(state.motorcycleYawError)
				|| !Finite(state.motorcycleSteerFeedForward)
				|| !Finite(state.motorcycleSteerYawFeedback)
				|| !Finite(state.motorcycleSteerSideslipFeedback)
				|| !Finite(state.motorcycleSteerCorrection)
				|| !Finite(state.motorcycleSteerOutput)
				|| !Finite(state.motorcycleLeanTarget)
				|| !Finite(state.motorcycleThrottleScale)
				|| !Finite(state.differentialTargetYaw)
				|| !Finite(state.differentialYawMoment)
				|| !Finite(state.engineOmega) || !Finite(state.clutchTorque)
				|| !Finite(state.clutchSlipRPM) || !Finite(state.axleTorque)
				|| !Finite(state.shiftCooldown) || !Finite(state.limiterDwell)
				|| !Finite(state.selectedShiftRPM) || !Finite(state.nextGearRPM)
				|| !Finite(state.shiftForceMargin) || !Finite(state.shiftTargetRPM)
				|| !Finite(state.shiftSyncTorque) || !Finite(state.shiftTorqueScale)
				|| !Finite(state.previousThrottle) || !Finite(state.kickdownIntent)
				|| !Finite(state.reverseGovernor)
				|| !Finite(state.brakePower)) {
				state.nanCount++;
				return false;
			}
			if (!input.integrate) continue;

			float ch = std::cos(state.heading);
			float sh = std::sin(state.heading);
			float worldX = ch * state.forward - sh * state.left;
			float worldY = sh * state.forward + ch * state.left;
			float accelX = ch * state.accelerationLong - sh * state.accelerationLat;
			float accelY = sh * state.accelerationLong + ch * state.accelerationLat;
			worldX += accelX * step;
			worldY += accelY * step;
			state.yawRate += state.yawAcceleration * step;
			float headingStep = state.yawRate * step;
			state.heading += headingStep;
			state.headingDelta += headingStep;
			ch = std::cos(state.heading);
			sh = std::sin(state.heading);
			state.forward = ch * worldX + sh * worldY;
			state.left = -sh * worldX + ch * worldY;
			state.positionX += worldX * step;
			state.positionY += worldY * step;
			if (!Finite(state.forward) || !Finite(state.left) || !Finite(state.yawRate)
				|| !Finite(state.heading) || !Finite(state.positionX) || !Finite(state.positionY)) {
				state.nanCount++;
				return false;
			}
		}
		float externalForward = state.externalForward, externalLeft = state.externalLeft;
		float cs = std::cos(state.headingDelta), sn = std::sin(state.headingDelta);
		state.externalForward = cs * externalForward + sn * externalLeft;
		state.externalLeft = -sn * externalForward + cs * externalLeft;
		return true;
	}
}
