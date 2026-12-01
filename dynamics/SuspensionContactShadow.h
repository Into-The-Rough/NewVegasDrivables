#pragma once

#include <cmath>
#include <cstdint>
#include "DynamicsCore.h"

namespace SuspensionContactShadow
{
	constexpr int kSampleCount = 5;
	constexpr float kTieTolerance = 0.25f;

	enum Sample
	{
		kCentre,
		kFront,
		kRear,
		kLeft,
		kRight
	};

	enum SurfaceClass
	{
		kSurfaceNone,
		kLandscapeSupport,
		kStaticSupport,
		kDynamicObstacle,
		kSteepObstacle,
		kRejectedSelf,
		kRejectedOccupant,
		kInvalid
	};

	enum SelectionReason
	{
		kSelectNone,
		kSelectMinimum,
		kSelectRetained,
		kSelectCentreTie,
		kSelectLongitudinalTie,
		kSelectLateralTie
	};

	struct Vec3
	{
		float x = 0, y = 0, z = 0;
	};

	struct Identity
	{
		std::uint32_t ownerRefID = 0;
		std::uint32_t ownerBaseID = 0;
		std::uint32_t layer = 0;
		int material = -1;
		SurfaceClass surface = kSurfaceNone;
	};

	struct Candidate
	{
		bool valid = false;
		Sample sample = kCentre;
		float requiredLength = 0;
		float normalTravelPerUnit = 0;
		Vec3 rayPoint;
		Vec3 hitPoint;
		Vec3 contactPoint;
		Vec3 normal;
		Identity identity;
		std::uint8_t collisionType = 0xFF;
		std::uint8_t motionType = 0xFF;
	};

	struct Previous
	{
		bool valid = false;
		Sample sample = kCentre;
		Identity identity;
	};

	struct Selection
	{
		int index = -1;
		float minimumLength = 0;
		SelectionReason reason = kSelectNone;
	};

	struct TravelSolution
	{
		bool valid = false;
		float minimumLength = 0;
		float maximumLength = 0;
		float clampedLength = 0;
		float renderTravel = 0;
		float unresolvedLength = 0;
		float unreachableGapLength = 0;
	};

	struct RenderTravelSolution
	{
		bool valid = false;
		float requested = 0;
		float applied = 0;
		float penetration = 0;
		float droopConflict = 0;
	};

	struct ContactReachSolution
	{
		bool valid = false;
		float requiredLength = 0;
		float fullLength = 0;
		float maximumLength = 0;
		float support = 0;
		float excess = 0;
	};

	struct CompressionLimitSolution
	{
		bool valid = false;
		float requestedTravel = 0;
		float excessLength = 0;
		float penetration = 0;
	};

	struct RenderTravelInvariant
	{
		bool valid = false;
		bool withinBounds = false;
		bool poseMatches = false;
		float normalizedTravel = 0;
		float poseError = 0;
		float lowerViolation = 0;
		float upperViolation = 0;
	};

	inline bool Finite(float value)
	{
		return std::isfinite(value);
	}

	inline bool Finite(const Vec3& value)
	{
		return Finite(value.x) && Finite(value.y) && Finite(value.z);
	}

	inline float AxleHalfTrack(int wheel, float fallback,
		float front, float rear)
	{
		float authored = wheel < 2 ? front : rear;
		return Finite(authored) && authored > 0 ? authored : fallback;
	}

	inline float Dot(const Vec3& a, const Vec3& b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	inline Vec3 Add(const Vec3& a, const Vec3& b)
	{
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	inline Vec3 Scale(const Vec3& value, float scale)
	{
		return { value.x * scale, value.y * scale, value.z * scale };
	}

	inline bool SameIdentity(const Identity& a, const Identity& b)
	{
		return a.ownerRefID == b.ownerRefID && a.layer == b.layer
			&& a.material == b.material && a.surface == b.surface;
	}

	inline SurfaceClass ClassifySupport(float normalZ, bool rigidBody,
		bool fixedBody, bool landscape)
	{
		if (!Finite(normalZ)) return kInvalid;
		if (normalZ < 0.5f) return kSteepObstacle;
		if (!rigidBody) return kInvalid;
		if (!fixedBody) return kDynamicObstacle;
		return landscape ? kLandscapeSupport : kStaticSupport;
	}

	inline float CircleDepth(float radius, float offset)
	{
		if (!Finite(radius) || !Finite(offset) || radius <= 0) return 0;
		if (offset < 0) offset = -offset;
		if (offset >= radius) return 0;
		float square = radius * radius - offset * offset;
		return square > 0 ? std::sqrt(square) : 0;
	}

	inline bool BuildLocalSamples(float radius, float halfWidth,
		float longitudinalOffset, float steer, Vec3 out[kSampleCount])
	{
		if (!out || !Finite(radius) || !Finite(halfWidth)
			|| !Finite(longitudinalOffset) || !Finite(steer)
			|| radius <= 0 || halfWidth < 0 || halfWidth > radius)
			return false;
		if (longitudinalOffset < 0) longitudinalOffset = -longitudinalOffset;
		if (longitudinalOffset >= radius) longitudinalOffset = radius * 0.999f;
		float c = std::cos(steer), s = std::sin(steer);
		float depth = CircleDepth(radius, longitudinalOffset);
		out[kCentre] = { 0, 0, -radius };
		out[kFront] = { c * longitudinalOffset, s * longitudinalOffset, -depth };
		out[kRear] = { -c * longitudinalOffset, -s * longitudinalOffset, -depth };
		out[kLeft] = { -s * halfWidth, c * halfWidth, -radius };
		out[kRight] = { s * halfWidth, -c * halfWidth, -radius };
		return true;
	}

	inline Vec3 TransformPoint(const Vec3& origin, const float* matrix,
		float scale, const Vec3& local)
	{
		if (!matrix || !Finite(origin) || !Finite(scale) || !Finite(local)) return Vec3();
		return {
			origin.x + scale * (matrix[0] * local.x + matrix[1] * local.y + matrix[2] * local.z),
			origin.y + scale * (matrix[3] * local.x + matrix[4] * local.y + matrix[5] * local.z),
			origin.z + scale * (matrix[6] * local.x + matrix[7] * local.y + matrix[8] * local.z)
		};
	}

	inline Vec3 DroopPerUnit(const float* matrix, float scale)
	{
		if (!matrix || !Finite(scale)) return Vec3();
		return { -matrix[2] * scale, -matrix[5] * scale, -matrix[8] * scale };
	}

	inline bool SolveRequiredLength(const Vec3& pointAtZero, const Vec3& droopPerUnit,
		const Vec3& hitPoint, const Vec3& hitNormal, float& length,
		Vec3& contactPoint, Vec3& unitNormal, float& normalTravelPerUnit)
	{
		length = normalTravelPerUnit = 0;
		contactPoint = unitNormal = Vec3();
		if (!Finite(pointAtZero) || !Finite(droopPerUnit)
			|| !Finite(hitPoint) || !Finite(hitNormal))
			return false;
		float normalLength = std::sqrt(Dot(hitNormal, hitNormal));
		if (!Finite(normalLength) || normalLength < 0.001f) return false;
		unitNormal = Scale(hitNormal, 1.0f / normalLength);
		float denominator = Dot(unitNormal, droopPerUnit);
		if (!Finite(denominator) || denominator >= -0.001f) return false;
		Vec3 delta = { hitPoint.x - pointAtZero.x,
			hitPoint.y - pointAtZero.y, hitPoint.z - pointAtZero.z };
		length = Dot(unitNormal, delta) / denominator;
		if (!Finite(length)) return false;
		contactPoint = Add(pointAtZero, Scale(droopPerUnit, length));
		normalTravelPerUnit = -denominator;
		return Finite(contactPoint) && Finite(normalTravelPerUnit)
			&& normalTravelPerUnit > 0;
	}

	inline int SamplePriority(Sample sample)
	{
		if (sample == kCentre) return 0;
		if (sample == kFront || sample == kRear) return 1;
		return 2;
	}

	inline Selection Select(const Candidate* candidates, int count,
		const Previous& previous, float tieTolerance = kTieTolerance)
	{
		Selection result;
		if (!candidates || count <= 0 || !Finite(tieTolerance) || tieTolerance < 0)
			return result;
		for (int i = 0; i < count; i++) {
			if (!candidates[i].valid || !Finite(candidates[i].requiredLength)) continue;
			if (result.index < 0 || candidates[i].requiredLength < result.minimumLength) {
				result.index = i;
				result.minimumLength = candidates[i].requiredLength;
			}
		}
		if (result.index < 0) return result;
		int tied = 0;
		for (int i = 0; i < count; i++) {
			const Candidate& candidate = candidates[i];
			if (!candidate.valid || !Finite(candidate.requiredLength)
				|| candidate.requiredLength > result.minimumLength + tieTolerance)
				continue;
			tied++;
			if (previous.valid && candidate.sample == previous.sample
				&& SameIdentity(candidate.identity, previous.identity)) {
				result.index = i;
				result.reason = kSelectRetained;
				return result;
			}
		}
		if (tied <= 1) {
			result.reason = kSelectMinimum;
			return result;
		}
		int best = -1;
		for (int i = 0; i < count; i++) {
			const Candidate& candidate = candidates[i];
			if (!candidate.valid || !Finite(candidate.requiredLength)
				|| candidate.requiredLength > result.minimumLength + tieTolerance)
				continue;
			if (best < 0 || SamplePriority(candidate.sample) < SamplePriority(candidates[best].sample)
				|| (SamplePriority(candidate.sample) == SamplePriority(candidates[best].sample)
					&& candidate.requiredLength < candidates[best].requiredLength))
				best = i;
		}
		result.index = best;
		int priority = SamplePriority(candidates[best].sample);
		result.reason = priority == 0 ? kSelectCentreTie
			: priority == 1 ? kSelectLongitudinalTie : kSelectLateralTie;
		return result;
	}

	inline TravelSolution SolveTravel(float requiredLength, float restLength,
		float physicalTravel, float wheelWellTravel)
	{
		TravelSolution result;
		if (!Finite(requiredLength) || !Finite(restLength) || !Finite(physicalTravel)
			|| !Finite(wheelWellTravel) || physicalTravel < 0 || wheelWellTravel < 0)
			return result;
		result.minimumLength = restLength - physicalTravel;
		float wellMinimum = restLength - wheelWellTravel;
		if (wellMinimum > result.minimumLength) result.minimumLength = wellMinimum;
		result.maximumLength = restLength + physicalTravel;
		result.clampedLength = requiredLength;
		if (result.clampedLength < result.minimumLength) {
			result.unresolvedLength = result.minimumLength - result.clampedLength;
			result.clampedLength = result.minimumLength;
		}
		else if (result.clampedLength > result.maximumLength) {
			result.unreachableGapLength = result.clampedLength - result.maximumLength;
			result.clampedLength = result.maximumLength;
		}
		result.renderTravel = restLength - result.clampedLength;
		result.valid = Finite(result.renderTravel);
		return result;
	}

	inline TravelSolution SolvePhysicalTravel(float requiredLength, float restLength,
		float maximumCompression, float maximumDroop)
	{
		TravelSolution result;
		if (!Finite(requiredLength) || !Finite(restLength)
			|| !Finite(maximumCompression) || !Finite(maximumDroop)
			|| maximumCompression < 0 || maximumDroop < 0)
			return result;
		result.minimumLength = restLength - maximumCompression;
		result.maximumLength = restLength + maximumDroop;
		result.clampedLength = requiredLength;
		if (result.clampedLength < result.minimumLength) {
			result.unresolvedLength = result.minimumLength - result.clampedLength;
			result.clampedLength = result.minimumLength;
		}
		else if (result.clampedLength > result.maximumLength) {
			result.unreachableGapLength = result.clampedLength - result.maximumLength;
			result.clampedLength = result.maximumLength;
		}
		result.renderTravel = restLength - result.clampedLength;
		result.valid = Finite(result.renderTravel);
		return result;
	}

	inline RenderTravelSolution ClampRenderTravel(float requested,
		float maximumCompression, float maximumDroop)
	{
		RenderTravelSolution result;
		if (!Finite(requested) || !Finite(maximumCompression) || !Finite(maximumDroop)
			|| maximumCompression < 0 || maximumDroop < 0)
			return result;
		result.requested = result.applied = requested;
		if (result.applied > maximumCompression) {
			result.penetration = result.applied - maximumCompression;
			result.applied = maximumCompression;
		}
		else if (result.applied < -maximumDroop) {
			result.droopConflict = -maximumDroop - result.applied;
			result.applied = -maximumDroop;
		}
		result.valid = Finite(result.applied);
		return result;
	}

	inline ContactReachSolution ResolveContactReach(float requiredLength,
		float restLength, float maximumVisualDroop)
	{
		constexpr float kFadeBand = 0.75f;
		ContactReachSolution result;
		if (!Finite(requiredLength) || !Finite(restLength)
			|| !Finite(maximumVisualDroop) || restLength <= 0
			|| maximumVisualDroop < 0)
			return result;
		result.requiredLength = requiredLength;
		result.maximumLength = restLength + maximumVisualDroop;
		float fadeBand = maximumVisualDroop < kFadeBand
			? maximumVisualDroop : kFadeBand;
		result.fullLength = result.maximumLength - fadeBand;
		result.support = DrivingDynamics::ContactSupport(requiredLength,
			result.fullLength, result.maximumLength);
		if (requiredLength > result.maximumLength)
			result.excess = requiredLength - result.maximumLength;
		result.valid = Finite(result.maximumLength) && Finite(result.support)
			&& Finite(result.excess);
		return result;
	}

	inline float ContactSupportForVisualReach(float physicalSupport,
		float visualReachSupport, bool contactAuthority)
	{
		if (!Finite(physicalSupport) || physicalSupport < 0 || physicalSupport > 1)
			return 0;
		if (!contactAuthority) return physicalSupport;
		if (!Finite(visualReachSupport) || visualReachSupport < 0
			|| visualReachSupport > 1)
			return 0;
		return physicalSupport * visualReachSupport;
	}

	inline CompressionLimitSolution ResolveCompressionTravelLimit(float requestedTravel,
		float maximumVisualCompression, float normalTravelPerUnit)
	{
		CompressionLimitSolution result;
		if (!Finite(requestedTravel) || !Finite(maximumVisualCompression)
			|| !Finite(normalTravelPerUnit) || maximumVisualCompression < 0
			|| normalTravelPerUnit <= 0)
			return result;
		result.requestedTravel = requestedTravel;
		if (result.requestedTravel > maximumVisualCompression) {
			result.excessLength = result.requestedTravel - maximumVisualCompression;
			result.penetration = result.excessLength * normalTravelPerUnit;
		}
		result.valid = Finite(result.requestedTravel)
			&& Finite(result.excessLength) && Finite(result.penetration);
		return result;
	}

	inline CompressionLimitSolution ResolveCompressionLimit(float requiredLength,
		float restLength, float maximumVisualCompression, float normalTravelPerUnit)
	{
		if (!Finite(requiredLength) || !Finite(restLength) || restLength <= 0)
			return CompressionLimitSolution();
		return ResolveCompressionTravelLimit(restLength - requiredLength,
			maximumVisualCompression, normalTravelPerUnit);
	}

	inline RenderTravelInvariant VerifyRenderTravel(float nodeLocalZ,
		float restLocalZ, float flatOffset, float commandedTravel,
		float maximumCompression, float maximumDroop, float tolerance = 0.01f)
	{
		RenderTravelInvariant result;
		if (!Finite(nodeLocalZ) || !Finite(restLocalZ) || !Finite(flatOffset)
			|| !Finite(commandedTravel) || !Finite(maximumCompression)
			|| !Finite(maximumDroop) || !Finite(tolerance) || flatOffset < 0
			|| maximumCompression < 0 || maximumDroop < 0 || tolerance < 0)
			return result;
		result.normalizedTravel = nodeLocalZ - restLocalZ + flatOffset;
		result.poseError = result.normalizedTravel - commandedTravel;
		if (result.normalizedTravel < -maximumDroop)
			result.lowerViolation = -maximumDroop - result.normalizedTravel;
		else if (result.normalizedTravel > maximumCompression)
			result.upperViolation = result.normalizedTravel - maximumCompression;
		result.withinBounds = result.lowerViolation <= tolerance
			&& result.upperViolation <= tolerance;
		result.poseMatches = std::fabs(result.poseError) <= tolerance;
		result.valid = Finite(result.normalizedTravel) && Finite(result.poseError);
		return result;
	}

	inline float AdvanceRenderTravel(float current, float target,
		float downwardRate, float dt)
	{
		if (!Finite(current) || !Finite(target) || !Finite(downwardRate)
			|| !Finite(dt) || downwardRate < 0 || dt < 0)
			return target;
		if (target >= current) return target;
		float step = downwardRate * dt;
		return current - target <= step ? target : current - step;
	}

	inline bool ParkedRootDelta(float restLength, float requiredLength,
		float normalTravelPerUnit, float normalZ, float& delta)
	{
		delta = 0;
		if (!Finite(restLength) || !Finite(requiredLength)
			|| !Finite(normalTravelPerUnit) || !Finite(normalZ)
			|| normalTravelPerUnit <= 0 || normalZ < 0.5f)
			return false;
		delta = (restLength - requiredLength) * normalTravelPerUnit / normalZ;
		return Finite(delta);
	}
}
