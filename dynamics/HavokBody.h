#pragma once

//Pure math for the havok-driven vehicle body: frame extraction from the proxy's world matrix
//and the conversions that turn solver outputs into impulses. No engine types, so the harness
//can compile it standalone.
//
//Conventions: proxy body local x forward, y left, z up. World matrix is row-major with
//world = M * local, so local axes map to columns. Game heading h faces (sin h, cos h).
//Havok velocity = game-units/s * 0.0699219, proven in game.

#include <cmath>

namespace HavokBody
{
	inline float WheelChassisLift(float current, float clearance, float cap, float dt, bool supported)
	{
		if (!std::isfinite(current) || current < 0) current = 0;
		if (!std::isfinite(cap) || cap <= 0) return 0;
		if (cap > 12) cap = 12;
		float target = supported && std::isfinite(clearance) ? current - clearance : 0;
		if (target < 0) target = 0; else if (target > cap) target = cap;
		if (target >= current) return target;
		if (!std::isfinite(dt) || dt <= 0) return current;
		if (dt > 0.1f) dt = 0.1f;
		float next = current - 8 * dt;
		return next > target ? next : target;
	}
	constexpr float kVelScale = 0.0699219f;
	constexpr float kMetresToGame = 70.0f;

	struct Frame
	{
		float fwdX = 0, fwdY = 1;		//horizontal nose direction, unit
		float leftX = -1, leftY = 0;
		float heading = 0;				//game convention
		float upDot = 1.0f;				//world z of the body up axis, <0 means inverted
	};

	struct Rotation
	{
		float x = 0, y = 0, z = 0, w = 1;
	};

	enum SnagKind
	{
		kSnagNone,
		kSnagBelly,
		kSnagStep,
		kSnagSeam
	};

	enum SnagSupportMode
	{
		kSnagSupportNone,
		kSnagSupportFull,
		kSnagSupportHighCentre,
		kSnagSupportBeached
	};

	struct SnagGeometry
	{
		bool centerHit = false;
		bool leadHit = false;
		bool exitHit = false;
		bool centerObject = false;
		bool leadObject = false;
		bool exitObject = false;
		float centerRise = 0;
		float leadRise = 0;
		float exitRise = 0;
	};

	struct GroundKickInput
	{
		float previousVz = 0;
		float currentVz = 0;
		float roadRiseSpeed = 0;
		float maximumDelta = 0;
		float maximumUpSpeed = 0;
		float upDot = 1;
		float minimumSupport = 0;
		float contactAge = 1000;
		float contactNormalZ = 0;
		bool previousValid = false;
		bool flight = false;
		bool rollover = false;
		bool jump = false;
		bool landingResponse = false;
		bool boundLandingResponse = false;
		bool ramp = false;
	};

	struct GroundKickResult
	{
		float velocity = 0;
		float limit = 0;
		bool clamped = false;
	};

	struct BumpStopInput
	{
		float compression = 0;
		float visualCompression = 0;
		float physicalCompression = 0;
		float compressionRate = 0;
		float cornerMass = 0;
		float angularFrequency = 0;
		float dampingRatio = 0;
		float support = 0;
	};

	struct BumpStopResult
	{
		bool valid = false;
		bool active = false;
		bool rangeLimited = false;
		float depth = 0;
		float effectiveDepth = 0;
		float normalizedDepth = 0;
		float springForce = 0;
		float dampingForce = 0;
		float force = 0;
	};

	struct CoupledBodyTargetInput
	{
		float rawCompression[4] = {};
		float targetCompression[4] = {};
		float droop[4] = {};
		float bodyTravelGain[4] = {};
		float planeX[4] = {};
		float planeY[4] = {};
	};

	struct CoupledBodyTargetResult
	{
		bool valid = false;
		bool active = false;
		bool feasible = false;
		float heave = 0;
		float pitch = 0;
		float roll = 0;
		float corner[4] = {};
		float maximumOverflow = 0;
		float cost = 0;
	};

	struct CoupledBumpRiseInput
	{
		float requestedForce = 0;
		float positiveCornerTravel = 0;
		float bodyMass = 0;
		float currentVerticalSpeed = 0;
		float angularFrequency = 0;
		float deltaTime = 0;
		float maximumRiseSpeed = 0;
		float maximumAcceleration = 0;
	};

	struct CoupledBumpRiseResult
	{
		bool valid = false;
		bool limited = false;
		float scale = 0;
		float targetSpeed = 0;
		float requestedDelta = 0;
		float allowedDelta = 0;
	};

	struct SuspensionCornerForceInput
	{
		float compressionM = 0;
		float compressionRate = 0;
		float cornerMass = 0;
		float angularFrequency = 0;
		float dampingRatio = 0;
		float support = 0;
		float bumpForce = 0;
	};

	struct SuspensionCornerForceResult
	{
		bool valid = false;
		float preloadForce = 0;
		float springForce = 0;
		float dampingForce = 0;
		float force = 0;
	};

	struct SuspensionForceInput
	{
		float force[4] = {};
		float cornerMass[4] = {};
		float leverX[4] = {};
		float leverY[4] = {};
		float bodyMass = 0;
		float capG = 0;
		bool limitAngularResponse = false;
		float inverseInertia[9] = {};
		float angularVelocity[3] = {};
		float forward[3] = {};
		float left[3] = {};
		float angularImpulseScale = 0;
		float leverScale = 1;
		float deltaTime = 0;
		float maximumAngularAcceleration = 0;
		float maximumAngularSpeed = 0;
		bool preserveHeave = false;
		float support[4] = {};
	};

	struct SuspensionForceResult
	{
		bool valid = false;
		bool cornerLimited = false;
		bool bodyLimited = false;
		bool angularLimited = false;
		bool heavePreserved = false;
		float applied[4] = {};
		float totalForce = 0;
		float torqueX = 0;
		float torqueY = 0;
		float requestedTorqueX = 0;
		float requestedTorqueY = 0;
		float bodyLimit = 0;
		float bodyScale = 1.0f;
		float angularScale = 1.0f;
		float currentRollRate = 0;
		float currentPitchRate = 0;
		float requestedDeltaRoll = 0;
		float requestedDeltaPitch = 0;
		float appliedDeltaRoll = 0;
		float appliedDeltaPitch = 0;
		float predictedRollRate = 0;
		float predictedPitchRate = 0;
		float requestedAngularDelta = 0;
		float appliedAngularDelta = 0;
	};

	struct SuspensionBumpFrame
	{
		bool enabled = false;
		bool coupled = false;
		bool coupledValid = false;
		bool coupledFeasible = false;
		bool coupledHardTarget = false;
		bool coupledWithheld = false;
		bool riseLimited = false;
		bool cornerLimited = false;
		bool bodyLimited = false;
		bool wrenchEnabled = false;
		bool wrenchValid = false;
		bool angularLimited = false;
		bool heavePreserved = false;
		float compression[4] = {};
		float rawDepth[4] = {};
		float coupledCorner[4] = {};
		float bodyTravelGain[4] = {};
		float depth[4] = {};
		float rate[4] = {};
		float springForce[4] = {};
		float dampingForce[4] = {};
		float requestedBumpForce[4] = {};
		float appliedBumpForce[4] = {};
		float appliedForce[4] = {};
		float work[4] = {};
		float totalForce = 0;
		float forceLimit = 0;
		float bodyScale = 1.0f;
		float angularScale = 1.0f;
		float requestedTorqueX = 0;
		float requestedTorqueY = 0;
		float appliedTorqueX = 0;
		float appliedTorqueY = 0;
		float currentAngularSpeed = 0;
		float requestedAngularDelta = 0;
		float appliedAngularDelta = 0;
		float predictedAngularSpeed = 0;
		float angularAccelerationLimit = 0;
		float angularSpeedLimit = 0;
		float coupledHeave = 0;
		float coupledPitch = 0;
		float coupledRoll = 0;
		float coupledRiseScale = 1.0f;
		float coupledRiseTarget = 0;
		float coupledRiseDelta = 0;
	};

	constexpr float kRolloverEntryUp = 0.5f;
	enum PhysicalRolloverEvent
	{
		kPhysicalRolloverNone,
		kPhysicalRolloverBegan,
		kPhysicalRolloverEnded,
		kPhysicalRolloverReady
	};

	struct PhysicalRolloverState
	{
		float tippedTime = 0;
		float episodeTime = 0;
		float uprightTime = 0;
		float restTime = 0;
		bool active = false;
		bool blurSpent = false;
	};

	enum MountSettleEvent
	{
		kMountSettleNone,
		kMountSettleCapture,
		kMountSettleCancel
	};

	inline bool Finite(float v) { return v == v && v <= 3.4e38f && v >= -3.4e38f; }

	inline float WheelGroundTravelCorrection(float clearance, float appliedTravel,
		float travelCap, float localZWorldZ)
	{
		if (!Finite(clearance) || !Finite(appliedTravel) || !Finite(travelCap)
			|| !Finite(localZWorldZ) || clearance >= 0 || localZWorldZ <= 0.2f)
			return 0;
		float remainingTravel = travelCap - appliedTravel;
		if (remainingTravel <= 0) return 0;
		float correction = -clearance / localZWorldZ;
		if (!Finite(correction) || correction <= 0) return 0;
		return correction < remainingTravel ? correction : remainingTravel;
	}

	struct WheelSupportOffset
	{
		float x = 0, y = 0, z = 0;
		bool valid = false;
	};

	inline WheelSupportOffset WheelCylinderSupportOffset(float axisX, float axisY,
		float axisZ, float radius, float halfWidth, float scale, float side)
	{
		WheelSupportOffset result;
		if (!Finite(axisX) || !Finite(axisY) || !Finite(axisZ)
			|| !Finite(radius) || !Finite(halfWidth) || !Finite(scale)
			|| !Finite(side) || radius <= 0 || halfWidth < 0 || scale == 0)
			return result;
		float axisLength = sqrtf(axisX * axisX + axisY * axisY + axisZ * axisZ);
		if (axisLength < 0.001f) return result;
		axisX /= axisLength;
		axisY /= axisLength;
		axisZ /= axisLength;
		float radialLengthSquared = 1.0f - axisZ * axisZ;
		if (radialLengthSquared < 0.0001f) return result;
		float radialLength = sqrtf(radialLengthSquared);
		float radialX = axisX * axisZ / radialLength;
		float radialY = axisY * axisZ / radialLength;
		float radialZ = -radialLength;
		if (scale < 0) scale = -scale;
		result.x = (radialX * radius + axisX * halfWidth * side) * scale;
		result.y = (radialY * radius + axisY * halfWidth * side) * scale;
		result.z = (radialZ * radius + axisZ * halfWidth * side) * scale;
		result.valid = Finite(result.x) && Finite(result.y) && Finite(result.z);
		return result;
	}

	inline float WheelCylinderVerticalDepth(float axisZ, float radius,
		float halfWidth, float scale)
	{
		if (!Finite(axisZ) || !Finite(radius) || !Finite(halfWidth) || !Finite(scale)
			|| radius <= 0 || halfWidth < 0 || scale == 0)
			return 0;
		if (axisZ > 1.0f) axisZ = 1.0f;
		else if (axisZ < -1.0f) axisZ = -1.0f;
		if (scale < 0) scale = -scale;
		return (radius * sqrtf(1.0f - axisZ * axisZ)
			+ halfWidth * fabsf(axisZ)) * scale;
	}

	inline float WheelPresentationCorrection(float clearance, float localZWorldZ,
		float maximumWorldLift)
	{
		if (!Finite(clearance) || !Finite(localZWorldZ) || !Finite(maximumWorldLift)
			|| clearance >= 0 || localZWorldZ <= 0.2f || maximumWorldLift <= 0)
			return 0;
		float worldLift = -clearance;
		if (worldLift > maximumWorldLift) worldLift = maximumWorldLift;
		return worldLift / localZWorldZ;
	}

	inline float WheelPresentationWorldBudget(float appliedTravel, float groundTravel,
		float travelCap, float localZWorldZ, float configuredWorldCap)
	{
		if (!Finite(appliedTravel) || !Finite(groundTravel) || !Finite(travelCap)
			|| !Finite(localZWorldZ) || !Finite(configuredWorldCap)
			|| localZWorldZ <= 0.2f || configuredWorldCap <= 0)
			return 0;
		float localRemaining = travelCap - appliedTravel - groundTravel;
		if (localRemaining <= 0) return 0;
		float worldRemaining = localRemaining * localZWorldZ;
		if (!Finite(worldRemaining) || worldRemaining <= 0) return 0;
		return worldRemaining < configuredWorldCap
			? worldRemaining : configuredWorldCap;
	}

	constexpr int kWheelPresentationRechecks = 4;
	constexpr float kWheelGapReportClearance = 3.0f;
	constexpr float kWheelGapReportHold = 0.75f;
	constexpr float kWheelClipReportClearance = -1.0f;
	constexpr float kWheelClipReleaseClearance = -0.25f;
	constexpr float kWheelClipReportHold = 0.12f;
	constexpr float kWheelClipReportSupport = 0.85f;
	constexpr unsigned int kWheelClipReportFrames = 4;

	struct WheelGapTelemetry
	{
		float held = 0;
		bool reported = false;
	};

	inline bool AdvanceWheelGapTelemetry(WheelGapTelemetry& state, float clearance,
		float support, bool eligible, float step)
	{
		if (!eligible || !Finite(clearance) || !Finite(support) || !Finite(step)
			|| step <= 0 || clearance <= kWheelGapReportClearance || support < 0.9999f) {
			state = WheelGapTelemetry();
			return false;
		}
		state.held += step;
		if (!Finite(state.held)) {
			state = WheelGapTelemetry();
			return false;
		}
		if (state.reported || state.held < kWheelGapReportHold) return false;
		state.reported = true;
		return true;
	}

	enum WheelClipTelemetryEvent
	{
		kWheelClipTelemetryNone,
		kWheelClipTelemetrySustained,
		kWheelClipTelemetryEnded
	};

	struct WheelClipTelemetry
	{
		float held = 0;
		float worst = 0;
		float penetrationSeconds = 0;
		float minSupport = 1.0f;
		unsigned int frames = 0;
		unsigned int worstFrame = 0;
		unsigned int worstOwner = 0;
		unsigned int worstLayer = 0;
		int worstMaterial = -1;
		int worstSample = -1;
		bool active = false;
		bool reported = false;
	};

	inline float WheelClipAveragePenetration(const WheelClipTelemetry& state)
	{
		return state.held > 0 && Finite(state.held)
			&& Finite(state.penetrationSeconds)
			? state.penetrationSeconds / state.held : 0;
	}

	inline WheelClipTelemetryEvent AdvanceWheelClipTelemetry(
		WheelClipTelemetry& state, float clearance, float support, bool eligible,
		float step, unsigned int frame, unsigned int owner, unsigned int layer,
		int material, int sample, WheelClipTelemetry* completed = nullptr)
	{
		if (completed) *completed = WheelClipTelemetry();
		bool valid = eligible && Finite(clearance) && Finite(support) && Finite(step)
			&& step > 0 && support >= kWheelClipReportSupport;
		bool entering = valid && clearance <= kWheelClipReportClearance;
		bool continuing = state.active && valid
			&& clearance < kWheelClipReleaseClearance;
		if (!entering && !continuing) {
			bool ended = state.reported;
			if (ended && completed) *completed = state;
			state = WheelClipTelemetry();
			return ended ? kWheelClipTelemetryEnded : kWheelClipTelemetryNone;
		}
		if (!state.active) {
			state = WheelClipTelemetry();
			state.active = true;
			state.worst = clearance;
			state.minSupport = support;
		}
		state.held += step;
		state.frames++;
		if (!Finite(state.held)) {
			state = WheelClipTelemetry();
			return kWheelClipTelemetryNone;
		}
		float penetration = clearance < 0 ? -clearance : 0;
		state.penetrationSeconds += penetration * step;
		if (!Finite(state.penetrationSeconds)) {
			state = WheelClipTelemetry();
			return kWheelClipTelemetryNone;
		}
		if (support < state.minSupport) state.minSupport = support;
		if (clearance <= state.worst) {
			state.worst = clearance;
			state.worstFrame = frame;
			state.worstOwner = owner;
			state.worstLayer = layer;
			state.worstMaterial = material;
			state.worstSample = sample;
		}
		if (state.reported || state.held < kWheelClipReportHold
			|| state.frames < kWheelClipReportFrames)
			return kWheelClipTelemetryNone;
		state.reported = true;
		return kWheelClipTelemetrySustained;
	}

	inline float WheelCircleDepth(float radius, float offset)
	{
		if (!Finite(radius) || !Finite(offset) || radius <= 0) return 0;
		if (offset < 0) offset = -offset;
		if (offset >= radius) return 0;
		float depthSquared = radius * radius - offset * offset;
		return depthSquared > 0 ? sqrtf(depthSquared) : 0;
	}

	inline float WheelContactHalfWidth(float radius, float centerDepth)
	{
		if (!Finite(radius) || !Finite(centerDepth) || radius <= 0) return 0;
		if (centerDepth >= radius) return 0;
		if (centerDepth <= 0) return radius;
		float widthSquared = radius * radius - centerDepth * centerDepth;
		return widthSquared > 0 ? sqrtf(widthSquared) : 0;
	}

	inline float WheelFootprintClearance(float centerZ, float groundZ,
		float radius, float offset, float safety = 0)
	{
		if (!Finite(centerZ) || !Finite(groundZ) || !Finite(radius)
			|| !Finite(offset) || !Finite(safety) || radius <= 0)
			return 3.4e38f;
		return centerZ - groundZ - WheelCircleDepth(radius, offset) - safety;
	}

	inline float CaptureMountRigDrop(float captured, float measured, bool valid)
	{
		if (Finite(captured) && captured >= 0) return captured;
		if (!valid || !Finite(measured) || measured < 0) return -1.0f;
		return measured < 200.0f ? measured : 200.0f;
	}

	inline float BumpStopPresentationLift(float worstClearance, bool grounded,
		bool flight, bool rollover)
	{
		if (!Finite(worstClearance) || worstClearance >= 0 || !grounded
			|| flight || rollover)
			return 0;
		float lift = -worstClearance;
		return lift < 45.0f ? lift : 45.0f;
	}

	inline bool HasPlanarVelocityDelta(float forward, float left)
	{
		return Finite(forward) && Finite(left) && (forward != 0 || left != 0);
	}

	inline bool HasAngularVelocityDelta(float yaw)
	{
		return Finite(yaw) && yaw != 0;
	}

	inline bool ResolveAuthoritativeYaw(float solverYawRate,
		float& bodyAngularRate, float& headingRate)
	{
		bodyAngularRate = headingRate = 0;
		if (!Finite(solverYawRate)) return false;
		bodyAngularRate = solverYawRate;
		headingRate = -solverYawRate;
		return true;
	}

	inline bool MotionSpeeds(float rawX, float rawY, float rawZ,
		float angularX, float angularY, float angularZ, float publishScale,
		float& linearSpeed, float& angularSpeed)
	{
		linearSpeed = angularSpeed = 0;
		if (!Finite(rawX) || !Finite(rawY) || !Finite(rawZ)
			|| !Finite(angularX) || !Finite(angularY) || !Finite(angularZ)
			|| !Finite(publishScale) || publishScale <= 0)
			return false;
		float x = rawX / publishScale;
		float y = rawY / publishScale;
		float z = rawZ / publishScale;
		float linearSq = x * x + y * y + z * z;
		float angularSq = angularX * angularX + angularY * angularY + angularZ * angularZ;
		if (!Finite(linearSq) || !Finite(angularSq)) return false;
		linearSpeed = std::sqrt(linearSq);
		angularSpeed = std::sqrt(angularSq);
		return Finite(linearSpeed) && Finite(angularSpeed);
	}

	constexpr float kGroundKickContactAge = 0.35f;

	//vertical speed of the touched surface under a horizontal velocity, from its normal
	inline bool ContactRiseSpeed(float nx, float ny, float nz, float vx, float vy, float& rise)
	{
		if (!Finite(nx) || !Finite(ny) || !Finite(nz) || !Finite(vx) || !Finite(vy)
			|| std::fabs(nz) < 0.1f) return false;
		if (nz < 0) { nx = -nx; ny = -ny; nz = -nz; }
		rise = -(nx * vx + ny * vy) / nz;
		return Finite(rise);
	}

	inline GroundKickResult LimitGroundKick(const GroundKickInput& input)
	{
		GroundKickResult result;
		result.velocity = input.currentVz;
		if (!Finite(input.previousVz) || !Finite(input.currentVz)
			|| !Finite(input.roadRiseSpeed) || !Finite(input.maximumDelta)
			|| !Finite(input.maximumUpSpeed) || !Finite(input.upDot)
			|| !Finite(input.minimumSupport) || !Finite(input.contactAge)
			|| !Finite(input.contactNormalZ))
			return result;
		if (input.maximumDelta <= 0 || input.maximumUpSpeed <= 0
			|| !input.previousValid || input.flight || input.rollover || input.jump
			|| (input.landingResponse && !input.boundLandingResponse)
			|| input.ramp || input.upDot < 0.85f
			|| input.minimumSupport < 0.85f || input.contactAge > kGroundKickContactAge
			|| std::fabs(input.contactNormalZ) < 0.55f)
			return result;
		float roadAllowance = input.roadRiseSpeed > 0 ? input.roadRiseSpeed : 0;
		float deltaLimit = input.previousVz + input.maximumDelta + roadAllowance;
		float speedLimit = input.maximumUpSpeed + roadAllowance;
		result.limit = deltaLimit < speedLimit ? deltaLimit : speedLimit;
		if (input.currentVz > result.limit) {
			result.velocity = result.limit;
			result.clamped = true;
		}
		return result;
	}

	//native hkpVehicle needs a plugin-owned ABI/lifecycle; this closes the existing proxy envelope only
	inline bool SolveCoupledBodyEquality(const float rows[3][3],
		const float values[3], int count, float output[3])
	{
		float augmented[3][4] = {};
		for (int r = 0; r < count; r++) {
			for (int c = 0; c < count; c++)
				for (int axis = 0; axis < 3; axis++)
					augmented[r][c] += rows[r][axis] * rows[c][axis];
			augmented[r][count] = values[r];
		}
		for (int column = 0; column < count; column++) {
			int pivot = column;
			for (int row = column + 1; row < count; row++)
				if (std::fabs(augmented[row][column])
					> std::fabs(augmented[pivot][column])) pivot = row;
			if (std::fabs(augmented[pivot][column]) < 1.0e-6f) return false;
			if (pivot != column)
				for (int c = column; c <= count; c++) {
					float swap = augmented[column][c];
					augmented[column][c] = augmented[pivot][c];
					augmented[pivot][c] = swap;
				}
			float inverse = 1.0f / augmented[column][column];
			for (int c = column; c <= count; c++) augmented[column][c] *= inverse;
			for (int row = 0; row < count; row++) {
				if (row == column) continue;
				float factor = augmented[row][column];
				for (int c = column; c <= count; c++)
					augmented[row][c] -= factor * augmented[column][c];
			}
		}
		output[0] = output[1] = output[2] = 0;
		for (int row = 0; row < count; row++)
			for (int axis = 0; axis < 3; axis++)
				output[axis] += rows[row][axis] * augmented[row][count];
		return Finite(output[0]) && Finite(output[1]) && Finite(output[2]);
	}

	inline CoupledBodyTargetResult SolveCoupledBodyTarget(
		const CoupledBodyTargetInput& input)
	{
		CoupledBodyTargetResult result;
		float constraint[8][3] = {};
		float bound[8] = {};
		for (int wheel = 0; wheel < 4; wheel++) {
			if (!Finite(input.rawCompression[wheel])
				|| !Finite(input.targetCompression[wheel])
				|| !Finite(input.droop[wheel])
				|| !Finite(input.bodyTravelGain[wheel])
				|| !Finite(input.planeX[wheel])
				|| !Finite(input.planeY[wheel])
				|| input.targetCompression[wheel] < 0 || input.droop[wheel] < 0
				|| input.bodyTravelGain[wheel] < 0.1f
				|| input.bodyTravelGain[wheel] > 10.0f
				|| std::fabs(input.planeX[wheel]) > 4.0f
				|| std::fabs(input.planeY[wheel]) > 4.0f)
				return result;
			float overflow = input.rawCompression[wheel]
				- input.targetCompression[wheel];
			if (overflow > result.maximumOverflow) result.maximumOverflow = overflow;
			constraint[wheel][0] = input.bodyTravelGain[wheel];
			constraint[wheel][1] = input.bodyTravelGain[wheel]
				* input.planeX[wheel];
			constraint[wheel][2] = input.bodyTravelGain[wheel]
				* input.planeY[wheel];
			bound[wheel] = overflow;
			constraint[wheel + 4][0] = -input.bodyTravelGain[wheel];
			constraint[wheel + 4][1] = -input.bodyTravelGain[wheel]
				* input.planeX[wheel];
			constraint[wheel + 4][2] = -input.bodyTravelGain[wheel]
				* input.planeY[wheel];
			bound[wheel + 4] = -(input.rawCompression[wheel] + input.droop[wheel]);
		}
		result.valid = true;
		if (result.maximumOverflow <= 0) {
			result.feasible = true;
			return result;
		}
		result.active = true;
		float best[3] = {};
		float bestCost = 3.4e38f;
		for (unsigned mask = 1; mask < 256; mask++) {
			int count = 0;
			for (int bit = 0; bit < 8; bit++) if (mask & (1u << bit)) count++;
			if (count > 3) continue;
			float rows[3][3] = {};
			float values[3] = {};
			int row = 0;
			for (int bit = 0; bit < 8; bit++) {
				if (!(mask & (1u << bit))) continue;
				for (int axis = 0; axis < 3; axis++)
					rows[row][axis] = constraint[bit][axis];
				values[row++] = bound[bit];
			}
			float candidate[3];
			if (!SolveCoupledBodyEquality(rows, values, count, candidate)) continue;
			bool feasible = true;
			for (int test = 0; test < 8; test++) {
				float value = constraint[test][0] * candidate[0]
					+ constraint[test][1] * candidate[1]
					+ constraint[test][2] * candidate[2];
				if (value < bound[test] - 0.0005f) {
					feasible = false;
					break;
				}
			}
			if (!feasible) continue;
			float cost = candidate[0] * candidate[0]
				+ candidate[1] * candidate[1] + candidate[2] * candidate[2];
			if (!Finite(cost) || cost >= bestCost) continue;
			bestCost = cost;
			best[0] = candidate[0];
			best[1] = candidate[1];
			best[2] = candidate[2];
		}
		if (bestCost == 3.4e38f) return result;
		result.feasible = true;
		result.heave = best[0];
		result.pitch = best[1];
		result.roll = best[2];
		result.cost = bestCost;
		for (int wheel = 0; wheel < 4; wheel++)
			result.corner[wheel] = result.heave
				+ result.pitch * input.planeX[wheel]
				+ result.roll * input.planeY[wheel];
		return result;
	}

	inline CoupledBumpRiseResult LimitCoupledBumpRise(
		const CoupledBumpRiseInput& input)
	{
		CoupledBumpRiseResult result;
		if (!Finite(input.requestedForce) || !Finite(input.positiveCornerTravel)
			|| !Finite(input.bodyMass) || !Finite(input.currentVerticalSpeed)
			|| !Finite(input.angularFrequency) || !Finite(input.deltaTime)
			|| !Finite(input.maximumRiseSpeed) || !Finite(input.maximumAcceleration)
			|| input.requestedForce < 0 || input.positiveCornerTravel < 0
			|| input.bodyMass <= 0 || input.angularFrequency <= 0
			|| input.deltaTime <= 0 || input.deltaTime > 0.1f
			|| input.maximumRiseSpeed <= 0 || input.maximumAcceleration <= 0)
			return result;
		result.valid = true;
		result.scale = 1.0f;
		if (input.requestedForce <= 0) return result;
		result.targetSpeed = input.angularFrequency * input.positiveCornerTravel
			/ kMetresToGame;
		if (result.targetSpeed > input.maximumRiseSpeed)
			result.targetSpeed = input.maximumRiseSpeed;
		float speedAllowance = result.targetSpeed - input.currentVerticalSpeed;
		float accelerationAllowance = input.maximumAcceleration * input.deltaTime;
		result.allowedDelta = speedAllowance < accelerationAllowance
			? speedAllowance : accelerationAllowance;
		if (result.allowedDelta < 0) result.allowedDelta = 0;
		result.requestedDelta = input.requestedForce / input.bodyMass * input.deltaTime;
		if (result.requestedDelta > result.allowedDelta) {
			result.scale = result.requestedDelta > 0
				? result.allowedDelta / result.requestedDelta : 0;
			result.limited = true;
		}
		return result;
	}

	inline bool CoupledBodyForceEligible(const CoupledBodyTargetResult& target,
		const float support[4], float minimumSupport = 0.85f)
	{
		if (!support || !target.valid || !target.active || !target.feasible
			|| !Finite(minimumSupport) || minimumSupport < 0
			|| minimumSupport > 1)
			return false;
		for (int wheel = 0; wheel < 4; wheel++)
			if (!Finite(support[wheel]) || support[wheel] < minimumSupport
				|| support[wheel] > 1)
				return false;
		return true;
	}

	inline BumpStopResult SolveBumpStop(const BumpStopInput& input)
	{
		BumpStopResult result;
		if (!Finite(input.compression) || !Finite(input.visualCompression)
			|| !Finite(input.physicalCompression) || !Finite(input.compressionRate)
			|| !Finite(input.cornerMass) || !Finite(input.angularFrequency)
			|| !Finite(input.dampingRatio) || !Finite(input.support)
			|| input.visualCompression < 0
			|| input.physicalCompression <= input.visualCompression
			|| input.cornerMass <= 0 || input.angularFrequency <= 0
			|| input.dampingRatio < 0 || input.support < 0 || input.support > 1)
			return result;
		result.valid = true;
		result.depth = input.compression - input.visualCompression;
		if (result.depth <= 0 || input.support <= 0) {
			result.depth = 0;
			return result;
		}
		float range = input.physicalCompression - input.visualCompression;
		result.effectiveDepth = result.depth;
		if (result.effectiveDepth > range) {
			result.effectiveDepth = range;
			result.rangeLimited = true;
		}
		result.normalizedDepth = result.effectiveDepth / range;
		float depthM = result.effectiveDepth / kMetresToGame;
		float k = input.cornerMass * input.angularFrequency * input.angularFrequency;
		float c = 2.0f * input.dampingRatio
			* input.cornerMass * input.angularFrequency;
		result.springForce = k * depthM * result.normalizedDepth;
		result.dampingForce = c * input.compressionRate * result.normalizedDepth;
		result.force = (result.springForce + result.dampingForce) * input.support;
		if (result.force < 0) result.force = 0;
		result.active = result.force > 0;
		if (!Finite(result.springForce) || !Finite(result.dampingForce)
			|| !Finite(result.force))
			result = BumpStopResult();
		return result;
	}

	inline SuspensionCornerForceResult SolveSuspensionCornerForce(
		const SuspensionCornerForceInput& input)
	{
		SuspensionCornerForceResult result;
		if (!Finite(input.compressionM) || !Finite(input.compressionRate)
			|| !Finite(input.cornerMass) || !Finite(input.angularFrequency)
			|| !Finite(input.dampingRatio) || !Finite(input.support)
			|| !Finite(input.bumpForce) || input.cornerMass <= 0
			|| input.angularFrequency <= 0 || input.dampingRatio < 0
			|| input.support < 0 || input.support > 1 || input.bumpForce < 0)
			return result;
		float k = input.cornerMass * input.angularFrequency * input.angularFrequency;
		float c = 2.0f * input.dampingRatio
			* input.cornerMass * input.angularFrequency;
		result.preloadForce = input.cornerMass * 9.81f;
		result.springForce = k * input.compressionM;
		result.dampingForce = c * input.compressionRate;
		result.force = (result.preloadForce + result.springForce
			+ result.dampingForce) * input.support + input.bumpForce;
		if (result.force < 0) result.force = 0;
		result.valid = Finite(result.preloadForce) && Finite(result.springForce)
			&& Finite(result.dampingForce) && Finite(result.force);
		if (!result.valid) result = SuspensionCornerForceResult();
		return result;
	}

	inline float SuspensionAngularSpeedScale(float currentRoll, float currentPitch,
		float deltaRoll, float deltaPitch, float maximumSpeed)
	{
		if (!Finite(currentRoll) || !Finite(currentPitch) || !Finite(deltaRoll)
			|| !Finite(deltaPitch) || !Finite(maximumSpeed) || maximumSpeed <= 0)
			return -1;
		float currentSq = currentRoll * currentRoll + currentPitch * currentPitch;
		float predictedRoll = currentRoll + deltaRoll;
		float predictedPitch = currentPitch + deltaPitch;
		float predictedSq = predictedRoll * predictedRoll + predictedPitch * predictedPitch;
		float limitSq = maximumSpeed * maximumSpeed;
		float allowedSq = currentSq > limitSq ? currentSq : limitSq;
		if (predictedSq <= allowedSq + 1.0e-7f) return 1;
		float a = deltaRoll * deltaRoll + deltaPitch * deltaPitch;
		if (a <= 1.0e-12f) return 0;
		float b = 2.0f * (currentRoll * deltaRoll + currentPitch * deltaPitch);
		float c = currentSq - allowedSq;
		float discriminant = b * b - 4.0f * a * c;
		if (!Finite(discriminant) || discriminant < 0) return 0;
		float scale = (-b + std::sqrt(discriminant)) / (2.0f * a);
		if (!Finite(scale) || scale <= 0) return 0;
		return scale < 1 ? scale : 1;
	}

	inline bool NormalizeSuspensionAxis(const float input[3], float output[3])
	{
		if (!Finite(input[0]) || !Finite(input[1]) || !Finite(input[2])) return false;
		float lengthSq = input[0] * input[0] + input[1] * input[1]
			+ input[2] * input[2];
		if (!Finite(lengthSq) || lengthSq < 0.25f || lengthSq > 2.25f) return false;
		float inverseLength = 1.0f / std::sqrt(lengthSq);
		output[0] = input[0] * inverseLength;
		output[1] = input[1] * inverseLength;
		output[2] = input[2] * inverseLength;
		return true;
	}

	inline bool ValidSuspensionInverseInertia(const float matrix[9])
	{
		float maximum = 0;
		for (int i = 0; i < 9; i++) {
			if (!Finite(matrix[i])) return false;
			float magnitude = std::fabs(matrix[i]);
			if (magnitude > maximum) maximum = magnitude;
		}
		if (maximum <= 1.0e-12f) return false;
		float symmetryTolerance = maximum * 0.01f + 1.0e-12f;
		if (std::fabs(matrix[1] - matrix[3]) > symmetryTolerance
			|| std::fabs(matrix[2] - matrix[6]) > symmetryTolerance
			|| std::fabs(matrix[5] - matrix[7]) > symmetryTolerance)
			return false;
		float a = matrix[0];
		float b = (matrix[1] + matrix[3]) * 0.5f;
		float c = (matrix[2] + matrix[6]) * 0.5f;
		float d = matrix[4];
		float e = (matrix[5] + matrix[7]) * 0.5f;
		float f = matrix[8];
		if (a <= 0) return false;
		float l00 = std::sqrt(a);
		float l10 = b / l00;
		float l20 = c / l00;
		float l11Squared = d - l10 * l10;
		if (!Finite(l11Squared) || l11Squared <= 0) return false;
		float l11 = std::sqrt(l11Squared);
		float l21 = (e - l20 * l10) / l11;
		float l22Squared = f - l20 * l20 - l21 * l21;
		return Finite(l22Squared) && l22Squared > 0;
	}

	inline SuspensionForceResult BoundSuspensionForces(
		const SuspensionForceInput& input)
	{
		SuspensionForceResult result;
		if (!Finite(input.bodyMass) || !Finite(input.capG)
			|| input.bodyMass <= 0 || input.capG <= 0)
			return result;
		for (int w = 0; w < 4; w++) {
			if (!Finite(input.force[w]) || !Finite(input.cornerMass[w])
				|| !Finite(input.leverX[w]) || !Finite(input.leverY[w])
				|| input.cornerMass[w] <= 0)
				return result;
			if (input.preserveHeave
				&& (!Finite(input.support[w]) || input.support[w] < 0
					|| input.support[w] > 1))
				return result;
			float force = input.force[w] > 0 ? input.force[w] : 0;
			float cornerLimit = input.cornerMass[w] * input.capG * 9.81f;
			if (force > cornerLimit) {
				force = cornerLimit;
				result.cornerLimited = true;
			}
			result.applied[w] = force;
			result.totalForce += force;
		}
		result.bodyLimit = input.bodyMass * input.capG * 9.81f;
		if (result.totalForce > result.bodyLimit) {
			result.bodyScale = result.bodyLimit / result.totalForce;
			result.totalForce = 0;
			result.bodyLimited = true;
			for (int w = 0; w < 4; w++) {
				result.applied[w] *= result.bodyScale;
				result.totalForce += result.applied[w];
			}
		}
		for (int w = 0; w < 4; w++) {
			result.torqueX += input.leverY[w] * result.applied[w];
			result.torqueY -= input.leverX[w] * result.applied[w];
		}
		result.requestedTorqueX = result.torqueX;
		result.requestedTorqueY = result.torqueY;
		if (input.limitAngularResponse) {
			if (!Finite(input.angularImpulseScale) || !Finite(input.leverScale)
				|| !Finite(input.deltaTime) || !Finite(input.maximumAngularAcceleration)
				|| !Finite(input.maximumAngularSpeed) || input.angularImpulseScale <= 0
				|| input.leverScale < 0 || input.deltaTime <= 0 || input.deltaTime > 0.1f
				|| input.maximumAngularAcceleration <= 0 || input.maximumAngularSpeed <= 0)
				return SuspensionForceResult();
			if (!ValidSuspensionInverseInertia(input.inverseInertia))
				return SuspensionForceResult();
			for (int i = 0; i < 3; i++)
				if (!Finite(input.angularVelocity[i])) return SuspensionForceResult();
			float forward[3], left[3];
			if (!NormalizeSuspensionAxis(input.forward, forward)
				|| !NormalizeSuspensionAxis(input.left, left))
				return SuspensionForceResult();
			float axisDot = forward[0] * left[0] + forward[1] * left[1]
				+ forward[2] * left[2];
			left[0] -= forward[0] * axisDot;
			left[1] -= forward[1] * axisDot;
			left[2] -= forward[2] * axisDot;
			float orthogonalLeft[3];
			if (!NormalizeSuspensionAxis(left, orthogonalLeft))
				return SuspensionForceResult();
			float angularImpulse[3] = {
				result.torqueX * input.angularImpulseScale * input.leverScale,
				result.torqueY * input.angularImpulseScale * input.leverScale, 0 };
			float delta[3] = {
				input.inverseInertia[0] * angularImpulse[0]
					+ input.inverseInertia[1] * angularImpulse[1]
					+ input.inverseInertia[2] * angularImpulse[2],
				input.inverseInertia[3] * angularImpulse[0]
					+ input.inverseInertia[4] * angularImpulse[1]
					+ input.inverseInertia[5] * angularImpulse[2],
				input.inverseInertia[6] * angularImpulse[0]
					+ input.inverseInertia[7] * angularImpulse[1]
					+ input.inverseInertia[8] * angularImpulse[2]
			};
			for (int i = 0; i < 3; i++)
				if (!Finite(delta[i])) return SuspensionForceResult();
			result.currentRollRate = input.angularVelocity[0] * forward[0]
				+ input.angularVelocity[1] * forward[1]
				+ input.angularVelocity[2] * forward[2];
			result.currentPitchRate = input.angularVelocity[0] * orthogonalLeft[0]
				+ input.angularVelocity[1] * orthogonalLeft[1]
				+ input.angularVelocity[2] * orthogonalLeft[2];
			result.requestedDeltaRoll = delta[0] * forward[0]
				+ delta[1] * forward[1] + delta[2] * forward[2];
			result.requestedDeltaPitch = delta[0] * orthogonalLeft[0]
				+ delta[1] * orthogonalLeft[1] + delta[2] * orthogonalLeft[2];
			float deltaSq = delta[0] * delta[0] + delta[1] * delta[1]
				+ delta[2] * delta[2];
			if (!Finite(deltaSq) || deltaSq < 0) return SuspensionForceResult();
			result.requestedAngularDelta = std::sqrt(deltaSq);
			float maximumDelta = input.maximumAngularAcceleration * input.deltaTime;
			float accelerationScale = result.requestedAngularDelta > maximumDelta
				? maximumDelta / result.requestedAngularDelta : 1;
			float speedScale = SuspensionAngularSpeedScale(result.currentRollRate,
				result.currentPitchRate, result.requestedDeltaRoll,
				result.requestedDeltaPitch, input.maximumAngularSpeed);
			if (!Finite(accelerationScale) || accelerationScale < 0 || speedScale < 0)
				return SuspensionForceResult();
			result.angularScale = accelerationScale < speedScale
				? accelerationScale : speedScale;
			if (result.angularScale < 0) result.angularScale = 0;
			else if (result.angularScale > 1) result.angularScale = 1;
			if (result.angularScale < 0.99999f) {
				result.angularLimited = true;
				bool preserve = input.preserveHeave;
				float massSum = 0;
				for (int w = 0; w < 4; w++) {
					if (input.support[w] < 0.85f) preserve = false;
					massSum += input.cornerMass[w];
				}
				if (preserve && massSum > 0) {
					float neutralTorqueX = 0, neutralTorqueY = 0;
					for (int w = 0; w < 4; w++) {
						float neutral = result.totalForce
							* input.cornerMass[w] / massSum;
						neutralTorqueX += input.leverY[w] * neutral;
						neutralTorqueY -= input.leverX[w] * neutral;
					}
					float torqueScale = std::fabs(result.requestedTorqueX)
						+ std::fabs(result.requestedTorqueY) + 1.0f;
					if (std::fabs(neutralTorqueX) + std::fabs(neutralTorqueY)
						> torqueScale * 0.001f) preserve = false;
				}
				if (preserve && massSum > 0) {
					for (int w = 0; w < 4; w++) {
						float neutral = result.totalForce
							* input.cornerMass[w] / massSum;
						result.applied[w] = neutral + result.angularScale
							* (result.applied[w] - neutral);
					}
					result.heavePreserved = true;
					result.torqueX = result.torqueY = 0;
					for (int w = 0; w < 4; w++) {
						result.torqueX += input.leverY[w] * result.applied[w];
						result.torqueY -= input.leverX[w] * result.applied[w];
					}
				}
				else {
					result.totalForce = 0;
					for (int w = 0; w < 4; w++) {
						result.applied[w] *= result.angularScale;
						result.totalForce += result.applied[w];
					}
					result.torqueX *= result.angularScale;
					result.torqueY *= result.angularScale;
				}
			}
			float appliedImpulse[3] = {
				result.torqueX * input.angularImpulseScale * input.leverScale,
				result.torqueY * input.angularImpulseScale * input.leverScale, 0 };
			float appliedDelta[3] = {
				input.inverseInertia[0] * appliedImpulse[0]
					+ input.inverseInertia[1] * appliedImpulse[1]
					+ input.inverseInertia[2] * appliedImpulse[2],
				input.inverseInertia[3] * appliedImpulse[0]
					+ input.inverseInertia[4] * appliedImpulse[1]
					+ input.inverseInertia[5] * appliedImpulse[2],
				input.inverseInertia[6] * appliedImpulse[0]
					+ input.inverseInertia[7] * appliedImpulse[1]
					+ input.inverseInertia[8] * appliedImpulse[2]
			};
			result.appliedDeltaRoll = appliedDelta[0] * forward[0]
				+ appliedDelta[1] * forward[1] + appliedDelta[2] * forward[2];
			result.appliedDeltaPitch = appliedDelta[0] * orthogonalLeft[0]
				+ appliedDelta[1] * orthogonalLeft[1]
				+ appliedDelta[2] * orthogonalLeft[2];
			float appliedSq = appliedDelta[0] * appliedDelta[0]
				+ appliedDelta[1] * appliedDelta[1]
				+ appliedDelta[2] * appliedDelta[2];
			if (!Finite(appliedSq) || appliedSq < 0) return SuspensionForceResult();
			result.appliedAngularDelta = std::sqrt(appliedSq);
			result.predictedRollRate = result.currentRollRate + result.appliedDeltaRoll;
			result.predictedPitchRate = result.currentPitchRate + result.appliedDeltaPitch;
		}
		result.valid = Finite(result.totalForce) && Finite(result.torqueX)
			&& Finite(result.torqueY) && Finite(result.bodyLimit)
			&& Finite(result.bodyScale) && Finite(result.angularScale)
			&& Finite(result.requestedAngularDelta)
			&& Finite(result.appliedAngularDelta)
			&& Finite(result.predictedRollRate)
			&& Finite(result.predictedPitchRate);
		if (!result.valid) result = SuspensionForceResult();
		return result;
	}

	inline Frame FrameFromMatrix(const float* m)
	{
		Frame f;
		for (int i = 0; i < 9; i++)
			if (!Finite(m[i])) return f;
		float fx = m[0], fy = m[3];
		float len = std::sqrt(fx * fx + fy * fy);
		if (len > 0.05f) { f.fwdX = fx / len; f.fwdY = fy / len; }
		float lx = m[1], ly = m[4];
		float llen = std::sqrt(lx * lx + ly * ly);
		//a heavily rolled body has a vertical left axis, fall back to the nose perpendicular
		if (llen > 0.05f && (lx * -f.fwdY + ly * f.fwdX) > 0) { f.leftX = lx / llen; f.leftY = ly / llen; }
		else { f.leftX = -f.fwdY; f.leftY = f.fwdX; }
		f.heading = std::atan2(f.fwdX, f.fwdY);
		if (f.heading < 0) f.heading += 6.2831853f;
		f.upDot = m[8];
		return f;
	}

	inline float MountHeadingFromMatrix(const float* m, float fallback)
	{
		for (int i = 0; i < 9; i++)
			if (!Finite(m[i])) return fallback;
		float fx = m[0], fy = m[3];
		float len = std::sqrt(fx * fx + fy * fy);
		if (len <= 0.05f) {
			float lx = m[1], ly = m[4];
			len = std::sqrt(lx * lx + ly * ly);
			if (len <= 0.05f) return fallback;
			fx = ly;
			fy = -lx;
		}
		float heading = std::atan2(fx, fy);
		if (heading < 0) heading += 6.2831853f;
		return heading;
	}

	inline bool MountRightingNeeded(float upDot)
	{
		return Finite(upDot) && upDot < 0.9f;
	}

	//righted against the ground the surface fit stood it on, a slope past the flat
	//threshold is a stance and not a fall
	inline bool MountRighted(float upDot, float standUp)
	{
		if (!Finite(upDot)) return false;
		float needed = Finite(standUp) && standUp - 0.03f < 0.9f ? standUp - 0.03f : 0.9f;
		return upDot >= needed;
	}

	inline bool ReleaseMotorcycleBalance(const float* m, const float* angular,
		float lean, float* result)
	{
		for (int i = 0; i < 9; ++i) if (!Finite(m[i])) return false;
		for (int i = 0; i < 3; ++i) if (!Finite(angular[i])) return false;
		if (!Finite(lean) || m[8] < 0.9f || std::fabs(m[6]) > 0.3f) return false;
		float length = std::sqrt(m[0] * m[0] + m[3] * m[3]);
		if (length < 0.5f) return false;
		float x = m[0] / length, y = m[3] / length;
		float rate = angular[0] * x + angular[1] * y;
		constexpr float departureRate = 0.35f;
		if (std::fabs(rate) >= departureRate) return false;
		//break the perfectly upright equilibrium when the rider leaves; retain crash spin
		float side = std::fabs(rate) > 0.05f ? rate
			: (std::fabs(m[7]) > 0.02f ? m[7] : lean);
		float delta = (side < 0 ? -departureRate : departureRate) - rate;
		result[0] = angular[0] + x * delta;
		result[1] = angular[1] + y * delta;
		result[2] = angular[2];
		return true;
	}

	//the tyre solver supplies visual lean; this rider assistance steadies the collision hull
	//upright against the surface's up, world up on level ground
	inline bool MotorcycleBalance(const float* m, const float* angular, float support,
		float dt, const float* surfaceUp, float* result, float strength = 1)
	{
		for (int i = 0; i < 9; ++i) if (!Finite(m[i])) return false;
		for (int i = 0; i < 3; ++i) if (!Finite(angular[i]) || !Finite(surfaceUp[i])) return false;
		float forwardUp = m[0] * surfaceUp[0] + m[3] * surfaceUp[1] + m[6] * surfaceUp[2];
		float leftUp = m[1] * surfaceUp[0] + m[4] * surfaceUp[1] + m[7] * surfaceUp[2];
		float upUp = m[2] * surfaceUp[0] + m[5] * surfaceUp[1] + m[8] * surfaceUp[2];
		if (!Finite(support) || support <= 0.10f || !Finite(dt) || dt <= 0
			|| upUp < 0.55f || std::fabs(forwardUp) > 0.65f) return false;
		float axis[3] = { m[0] - surfaceUp[0] * forwardUp, m[3] - surfaceUp[1] * forwardUp,
			m[6] - surfaceUp[2] * forwardUp };
		float length = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
		if (length < 0.5f) return false;
		for (float& v : axis) v /= length;
		float rate = angular[0] * axis[0] + angular[1] * axis[1] + angular[2] * axis[2];
		if (std::fabs(rate) > 4.0f) return false;
		if (dt > 0.05f) dt = 0.05f;
		if (support > 1) support = 1;
		float roll = std::atan2(leftUp, upUp);
		strength = Finite(strength) ? (strength < 1 ? 1 : (strength > 2.5f ? 2.5f : strength)) : 1.0f;
		float acceleration = -20.0f * strength * roll - 8.0f * std::sqrt(strength) * rate;
		float limit = 10.0f * strength;
		if (acceleration > limit) acceleration = limit;
		else if (acceleration < -limit) acceleration = -limit;
		float delta = acceleration * support * dt;
		//correct roll about the heading laid in the surface; leave pitch and yaw alone
		for (int i = 0; i < 3; ++i) result[i] = angular[i] + axis[i] * delta;
		return std::fabs(delta) > 0.000001f;
	}

	inline bool MotorcycleBalance(const float* m, const float* angular, float support,
		float dt, float* result)
	{
		const float worldUp[3] = { 0, 0, 1 };
		return MotorcycleBalance(m, angular, support, dt, worldUp, result);
	}

	inline Rotation RotationFromMatrix(const float* m)
	{
		Rotation q;
		for (int i = 0; i < 9; i++)
			if (!Finite(m[i])) return q;
		float trace = m[0] + m[4] + m[8];
		if (trace > 0) {
			float s = std::sqrt(trace + 1.0f) * 2.0f;
			if (s <= 0.00001f) return q;
			q.w = 0.25f * s;
			q.x = (m[7] - m[5]) / s;
			q.y = (m[2] - m[6]) / s;
			q.z = (m[3] - m[1]) / s;
		}
		else if (m[0] > m[4] && m[0] > m[8]) {
			float s = std::sqrt(1.0f + m[0] - m[4] - m[8]) * 2.0f;
			if (s <= 0.00001f) return q;
			q.w = (m[7] - m[5]) / s;
			q.x = 0.25f * s;
			q.y = (m[1] + m[3]) / s;
			q.z = (m[2] + m[6]) / s;
		}
		else if (m[4] > m[8]) {
			float s = std::sqrt(1.0f + m[4] - m[0] - m[8]) * 2.0f;
			if (s <= 0.00001f) return q;
			q.w = (m[2] - m[6]) / s;
			q.x = (m[1] + m[3]) / s;
			q.y = 0.25f * s;
			q.z = (m[5] + m[7]) / s;
		}
		else {
			float s = std::sqrt(1.0f + m[8] - m[0] - m[4]) * 2.0f;
			if (s <= 0.00001f) return q;
			q.w = (m[3] - m[1]) / s;
			q.x = (m[2] + m[6]) / s;
			q.y = (m[5] + m[7]) / s;
			q.z = 0.25f * s;
		}
		float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
		if (!Finite(n) || n < 0.5f || n > 1.5f) return Rotation();
		q.x /= n; q.y /= n; q.z /= n; q.w /= n;
		if (q.w < 0) { q.x = -q.x; q.y = -q.y; q.z = -q.z; q.w = -q.w; }
		return q;
	}

	inline void MatrixFromRotation(const Rotation& q, float* out)
	{
		float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
		float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
		float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
		out[0] = 1.0f - 2.0f * (yy + zz);
		out[1] = 2.0f * (xy - wz);
		out[2] = 2.0f * (xz + wy);
		out[3] = 2.0f * (xy + wz);
		out[4] = 1.0f - 2.0f * (xx + zz);
		out[5] = 2.0f * (yz - wx);
		out[6] = 2.0f * (xz - wy);
		out[7] = 2.0f * (yz + wx);
		out[8] = 1.0f - 2.0f * (xx + yy);
	}

	inline void BodyMatrixFromLean(const float* root, const float* lean, float* out)
	{
		float rl[9];
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				rl[r * 3 + c] = root[r * 3] * lean[c]
					+ root[r * 3 + 1] * lean[3 + c]
					+ root[r * 3 + 2] * lean[6 + c];
		for (int r = 0; r < 3; r++) {
			out[r * 3] = rl[r * 3 + 1];
			out[r * 3 + 1] = -rl[r * 3];
			out[r * 3 + 2] = rl[r * 3 + 2];
		}
	}

	inline bool RestingMotion(float linearSpeedSq, float angularSpeedSq)
	{
		return Finite(linearSpeedSq) && Finite(angularSpeedSq)
			&& linearSpeedSq >= 0 && angularSpeedSq >= 0
			&& linearSpeedSq < 1.0f && angularSpeedSq < 0.04f;
	}

	inline bool MotorcycleTyreContactDuringRollover(bool physicalRollover,
		bool syntheticRollover, bool airborne, float upDot, bool hit,
		float support, float suspensionLoad)
	{
		//the crash episode has a debounce; a loaded tyre must not wait for that timer
		return physicalRollover && !syntheticRollover && !airborne
			&& Finite(upDot) && upDot > 0.85f && hit
			&& Finite(support) && support > 0 && support <= 1
			&& Finite(suspensionLoad) && suspensionLoad > 0;
	}

	inline PhysicalRolloverEvent AdvancePhysicalRollover(PhysicalRolloverState& state,
		float upDot, float linearSpeed, float angularSpeed, bool nearGround, bool clearAir,
		float dt, float recoveryDelay)
	{
		if (!Finite(upDot) || !Finite(linearSpeed) || !Finite(angularSpeed)
			|| !Finite(dt) || !Finite(recoveryDelay) || dt <= 0 || dt > 0.1f)
			return kPhysicalRolloverNone;
		if (recoveryDelay < 0) recoveryDelay = 0;
		if (!state.active) {
			if (upDot < kRolloverEntryUp && !clearAir) state.tippedTime += dt;
			else {
				state.tippedTime = 0;
				if (upDot >= kRolloverEntryUp) state.blurSpent = false;
			}
			if (state.tippedTime < 0.55f) return kPhysicalRolloverNone;
			state.active = true;
			state.episodeTime = 0;
			state.uprightTime = 0;
			state.restTime = 0;
			return kPhysicalRolloverBegan;
		}
		state.episodeTime += dt;
		if (upDot > 0.85f) state.uprightTime += dt;
		else state.uprightTime = 0;
		if (state.uprightTime >= 0.9f) {
			state = PhysicalRolloverState();
			return kPhysicalRolloverEnded;
		}
		bool nonUpright = upDot < 0.6f;
		if (nonUpright && nearGround && std::fabs(linearSpeed) < 1.2f
			&& std::fabs(angularSpeed) < 0.2f)
			state.restTime += dt;
		else
			state.restTime = 0;
		if (state.restTime >= 0.6f + recoveryDelay
			|| (state.episodeTime >= 6.0f && nonUpright && nearGround))
			return kPhysicalRolloverReady;
		return kPhysicalRolloverNone;
	}

	inline bool PermitPhysicalRolloverBlur(PhysicalRolloverState& state)
	{
		if (!state.active && state.tippedTime <= 0) return true;
		if (state.blurSpent) return false;
		state.blurSpent = true;
		return true;
	}

	inline float MountCompression(float mass, float rideFrequencyHz)
	{
		if (!Finite(mass) || mass <= 1.0f) mass = 1200.0f;
		if (!Finite(rideFrequencyHz) || rideFrequencyHz <= 0.05f) rideFrequencyHz = 1.8f;
		float compression = std::sqrt(1200.0f / mass) * (1.8f / rideFrequencyHz);
		if (compression < 0.4f) compression = 0.4f;
		else if (compression > 1.25f) compression = 1.25f;
		return compression;
	}

	inline float MountVisualBlend(float elapsed, float duration)
	{
		if (!Finite(elapsed) || !Finite(duration) || duration <= 0) return 1.0f;
		float t = elapsed / duration;
		if (t <= 0) return 0;
		if (t >= 1.0f) return 1.0f;
		return t * t * (3.0f - 2.0f * t);
	}

	inline float MountTargetZ(float parkedZ, float compression, float elapsed, float duration)
	{
		if (!Finite(parkedZ) || !Finite(compression) || !Finite(elapsed)
			|| !Finite(duration) || duration <= 0)
			return parkedZ;
		float t = elapsed / duration;
		if (t < 0) t = 0; else if (t > 1) t = 1;
		t = t * t * (3.0f - 2.0f * t);
		return parkedZ - compression * t;
	}

	inline MountSettleEvent ResolveMountSettle(bool supported, bool still,
		float elapsed, float stableTime, float settleDuration, float timeout)
	{
		if (!Finite(elapsed) || !Finite(stableTime) || !Finite(settleDuration)
			|| !Finite(timeout) || settleDuration < 0 || timeout < settleDuration)
			return kMountSettleCancel;
		if (supported && still && elapsed >= settleDuration && stableTime >= 0.2f)
			return kMountSettleCapture;
		if (elapsed >= timeout) return kMountSettleCancel;
		return kMountSettleNone;
	}

	inline float MountWheelTarget(float parked, float settledLength,
		float currentLength, float gain, bool pending)
	{
		if (!Finite(parked)) return 0;
		if (pending) return parked;
		if (!Finite(settledLength) || !Finite(currentLength) || !Finite(gain))
			return parked;
		return parked + (settledLength - currentLength) * gain;
	}

	inline float ClampWheelPresentationFloor(float position, float floor)
	{
		return position < floor ? floor : position;
	}

	inline float MountWheelBaseline(float parked, float wheelUp)
	{
		if (!Finite(parked)) return 0;
		if (!Finite(wheelUp)) return parked;
		return parked < wheelUp ? wheelUp : parked;
	}

	inline float MountRigDrop(float measured, float fallback, bool parkedDatumValid)
	{
		if (!Finite(fallback)) fallback = 0;
		//a negative hover is a failed measurement, the render never sits above
		//the body, so a model the measurement cannot read keeps its config drop
		float drop = parkedDatumValid && Finite(measured) && measured >= 0
			? measured : fallback;
		if (drop < 0) drop = 0;
		else if (drop > 45.0f) drop = 45.0f;
		return drop;
	}

	//solver velocity delta (m/s body frame) to a world linear impulse
	inline void DeltaToImpulse(const Frame& f, float dForward, float dLeft, float mass,
		float* out3)
	{
		float scale = kMetresToGame * kVelScale * mass;
		out3[0] = (f.fwdX * dForward + f.leftX * dLeft) * scale;
		out3[1] = (f.fwdY * dForward + f.leftY * dLeft) * scale;
		out3[2] = 0;
	}

	//suspension force in newtons over dt to a vertical impulse, per-wheel and total capped so
	//an explicit spring step cannot blow up on a long frame
	inline float SuspensionImpulse(float forceN, float dt, float mass, float capG = 4.0f)
	{
		if (!Finite(forceN) || forceN <= 0 || dt <= 0 || mass <= 0) return 0;
		//newton-seconds are kg m/s, converted to havok momentum through game units
		float imp = forceN * dt * kMetresToGame * kVelScale;
		float cap = mass * capG * 9.81f * dt * kMetresToGame * kVelScale;
		return imp > cap ? cap : imp;
	}

	inline SnagKind ClassifySnag(const SnagGeometry& g, bool rampEvidence)
	{
		if (!g.centerHit || !g.leadHit || !g.exitHit
			|| g.centerObject || g.leadObject || g.exitObject)
			return kSnagNone;
		if (!Finite(g.centerRise) || !Finite(g.leadRise) || !Finite(g.exitRise))
			return kSnagNone;
		if (g.centerRise > 24.0f || g.leadRise > 18.0f || g.exitRise > 24.0f)
			return kSnagNone;
		if (g.centerRise >= 4.0f) return kSnagBelly;
		if (rampEvidence && g.leadRise >= 3.0f) return kSnagStep;
		if (g.centerRise >= -4.0f && g.centerRise <= 4.0f
			&& g.leadRise >= -4.0f && g.leadRise <= 4.0f
			&& g.exitRise >= -8.0f && g.exitRise <= 8.0f)
			return kSnagSeam;
		return kSnagNone;
	}

	inline float DrivenAxleSlip(float left, float right)
	{
		if (!Finite(left) || !Finite(right)) return 0;
		left = std::fabs(left);
		right = std::fabs(right);
		return left > right ? left : right;
	}

	inline bool SnagMotionEligible(float headingVelocity, float drivenSlip,
		float maximumSpeed, float minimumSlip)
	{
		return Finite(headingVelocity) && Finite(drivenSlip)
			&& Finite(maximumSpeed) && Finite(minimumSlip)
			&& maximumSpeed >= 0 && minimumSlip >= 0
			&& std::fabs(headingVelocity) <= maximumSpeed
			&& drivenSlip >= minimumSlip;
	}

	inline SnagSupportMode ResolveSnagSupportMode(const bool* grounded,
		const float* support, const float* reachExcess, bool partialRecovery,
		float stableSupport = 0.70f, float absentSupport = 0.05f,
		float minimumRearExcess = 0.50f)
	{
		if (!grounded || !support || !reachExcess || !Finite(stableSupport)
			|| !Finite(absentSupport) || !Finite(minimumRearExcess)
			|| stableSupport < 0 || stableSupport > 1.0f
			|| absentSupport < 0 || absentSupport >= stableSupport
			|| minimumRearExcess < 0)
			return kSnagSupportNone;
		bool full = true;
		for (int w = 0; w < 4; w++) {
			if (!Finite(support[w]) || !grounded[w] || support[w] < stableSupport)
				full = false;
		}
		if (full) return kSnagSupportFull;
		if (!partialRecovery || !Finite(support[0]) || !Finite(support[1])
			|| !grounded[0] || !grounded[1]
			|| support[0] < stableSupport || support[1] < stableSupport)
			return kSnagSupportNone;
		for (int w = 2; w < 4; w++) {
			if (!Finite(support[w]) || !Finite(reachExcess[w])
				|| support[w] > absentSupport || reachExcess[w] < minimumRearExcess)
				return kSnagSupportNone;
		}
		return kSnagSupportHighCentre;
	}

	inline bool HighCentreMotionEligible(float headingVelocity, float maximumSpeed)
	{
		return Finite(headingVelocity) && Finite(maximumSpeed) && maximumSpeed >= 0
			&& std::fabs(headingVelocity) <= maximumSpeed;
	}

	enum BeachedGate : unsigned
	{
		kBeachedGateVehicle = 1u << 0,
		kBeachedGateBody = 1u << 1,
		kBeachedGateInput = 1u << 2,
		kBeachedGateMotion = 1u << 3,
		kBeachedGateWheels = 1u << 4,
		kBeachedGateTouch = 1u << 5,
		kBeachedGateAttitude = 1u << 6,
		kBeachedGateLanding = 1u << 7,
		kBeachedGateSnag = 1u << 8,
		kBeachedGateBlocked = 1u << 9
	};

	//a wheel hangs when it carries nothing and its ground is out of reach or past its travel
	inline unsigned BeachedHangingWheels(const bool* grounded, const float* support,
		const float* reachExcess, float absentSupport, float minimumExcess,
		unsigned* maskOut = nullptr)
	{
		if (maskOut) *maskOut = 0;
		if (!grounded || !support || !reachExcess || !Finite(absentSupport)
			|| !Finite(minimumExcess) || absentSupport <= 0 || minimumExcess < 0)
			return 0;
		unsigned count = 0, mask = 0;
		for (int w = 0; w < 4; w++) {
			if (!Finite(support[w]) || support[w] >= absentSupport) continue;
			if (grounded[w] && !(Finite(reachExcess[w]) && reachExcess[w] >= minimumExcess))
				continue;
			count++;
			mask |= 1u << w;
		}
		if (maskOut) *maskOut = mask;
		return count;
	}

	inline SnagSupportMode ResolveBeachedSupport(const bool* grounded, const float* support,
		const float* reachExcess, float absentSupport, float minimumExcess,
		unsigned minimumWheels, unsigned* maskOut = nullptr)
	{
		unsigned hanging = BeachedHangingWheels(grounded, support, reachExcess,
			absentSupport, minimumExcess, maskOut);
		return minimumWheels >= 1 && minimumWheels <= 4 && hanging >= minimumWheels
			? kSnagSupportBeached : kSnagSupportNone;
	}

	//the stall clock runs on every gate but the touch, which has to be fresh when it fires
	inline bool BeachedReady(unsigned gateMask, float dt, float stallTime, float& stalled)
	{
		if (!Finite(dt) || dt <= 0 || dt > 0.1f || !Finite(stallTime) || stallTime < 0
			|| (gateMask & ~(unsigned)kBeachedGateTouch)) {
			stalled = 0;
			return false;
		}
		stalled = Finite(stalled) && stalled > 0 ? stalled + dt : dt;
		return stalled >= stallTime && !(gateMask & kBeachedGateTouch);
	}

	//the travel direction bent sideways away from the chassis contact, unit length
	inline bool BeachedSlideDirection(float fwdX, float fwdY, float leftX, float leftY,
		int direction, float awayX, float awayY, float lateralBias, float* outX, float* outY)
	{
		if (!outX || !outY || !direction || !Finite(fwdX) || !Finite(fwdY)
			|| !Finite(leftX) || !Finite(leftY) || !Finite(lateralBias) || lateralBias < 0)
			return false;
		float x = fwdX * (direction > 0 ? 1.0f : -1.0f);
		float y = fwdY * (direction > 0 ? 1.0f : -1.0f);
		float away = Finite(awayX) && Finite(awayY) ? std::sqrt(awayX * awayX + awayY * awayY) : 0;
		if (away > 1.0f) {
			float side = (awayX * leftX + awayY * leftY) / away;
			x += lateralBias * side * leftX;
			y += lateralBias * side * leftY;
		}
		float length = std::sqrt(x * x + y * y);
		if (!Finite(length) || length < 1e-3f) return false;
		*outX = x / length;
		*outY = y / length;
		return true;
	}

	inline float BeachedVelocityDelta(float target, float current, float acceleration, float dt)
	{
		if (!Finite(target) || !Finite(current) || !Finite(acceleration) || !Finite(dt)
			|| dt <= 0 || dt > 0.1f || acceleration <= 0)
			return 0;
		float delta = target - current;
		if (delta <= 0) return 0;
		float cap = acceleration * dt;
		return delta < cap ? delta : cap;
	}

	inline float SnagLiftDelta(SnagKind kind, float dt, float verticalSpeed)
	{
		if (kind == kSnagNone || !Finite(dt) || !Finite(verticalSpeed)
			|| dt <= 0 || dt > 0.1f)
			return 0;
		float target = kind == kSnagBelly ? 0.38f : kind == kSnagStep ? 0.30f : 0.18f;
		float delta = target - verticalSpeed;
		if (delta <= 0) return 0;
		float cap = 3.0f * dt;
		return delta < cap ? delta : cap;
	}

	inline float VerticalDeltaToImpulse(float delta, float mass)
	{
		if (!Finite(delta) || !Finite(mass) || delta <= 0 || mass <= 0) return 0;
		return delta * mass * kMetresToGame * kVelScale;
	}

	//lever arm body->world through the matrix, xy only, in shape units (game/7)
	inline void LeverWorld(const float* m, float ax, float ay, float* outX, float* outY)
	{
		*outX = (m[0] * ax + m[1] * ay) / 7.0f;
		*outY = (m[3] * ax + m[4] * ay) / 7.0f;
	}
}
