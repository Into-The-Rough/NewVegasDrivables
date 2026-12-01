#pragma once

#include <cmath>

namespace VehicleBailout
{
	constexpr float kSafeSpeed = 6.0f;
	constexpr float kFatalSpeed = 30.0f;
	constexpr float kDamageScale = 0.40f;
	constexpr float kSideExtraGameUnits = 70.0f;
	constexpr float kOutwardSpeedFloor = 4.0f;
	constexpr float kOutwardSpeedScale = 0.35f;
	constexpr float kSlideVerticalScale = 0.15f;
	constexpr float kSlideVerticalLimit = 1.0f;
	constexpr float kPushForceMin = 6.0f;
	constexpr float kPushForceMax = 24.0f;
	constexpr float kCoastLinearRest = 0.25f;
	constexpr float kCoastAngularRest = 0.15f;
	constexpr float kCoastStableTime = 0.75f;
	//a departing rider's hold on the hull's collision group ends by now whether or not it is clear
	constexpr float kDepartingRiderHoldSeconds = 5.0f;
	constexpr float kStabilizedCoastRightingGain = 5.0f;
	constexpr float kStabilizedCoastRightingRate = 2.0f;
	constexpr float kStabilizedCoastYawRate = 2.5f;
	constexpr float kStabilizedCoastYawDamping = 1.8f;

	struct Vector3
	{
		float x = 0;
		float y = 0;
		float z = 0;
	};

	enum OutcomeKind
	{
		kSafe,
		kRagdoll,
		kFatal,
		kFreefall
	};

	struct Outcome
	{
		OutcomeKind kind = kSafe;
		float speed = 0;
		float damage = 0;
	};

	inline bool Finite(float value)
	{
		return std::isfinite(value);
	}

	inline Vector3 ExitPointVelocity(const Vector3& linear,
		const Vector3& angular, const Vector3& offset)
	{
		Vector3 result;
		result.x = linear.x + angular.y * offset.z - angular.z * offset.y;
		result.y = linear.y + angular.z * offset.x - angular.x * offset.z;
		result.z = linear.z + angular.x * offset.y - angular.y * offset.x;
		return result;
	}

	inline float Length(const Vector3& value)
	{
		if (!Finite(value.x) || !Finite(value.y) || !Finite(value.z)) return 0;
		return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
	}

	inline bool SeedStabilizedCoastAngular(const Vector3& angular, Vector3& result)
	{
		if (!Finite(angular.x) || !Finite(angular.y) || !Finite(angular.z)) return false;
		result = {};
		result.z = angular.z;
		if (result.z > kStabilizedCoastYawRate) result.z = kStabilizedCoastYawRate;
		else if (result.z < -kStabilizedCoastYawRate) result.z = -kStabilizedCoastYawRate;
		return true;
	}

	inline bool StabilizeCoastAngular(const Vector3& up, const Vector3& angular,
		float dt, Vector3& result)
	{
		if (!Finite(up.x) || !Finite(up.y) || !Finite(up.z)
			|| !Finite(angular.x) || !Finite(angular.y) || !Finite(angular.z)
			|| !Finite(dt) || dt <= 0)
			return false;
		float upLengthSq = up.x * up.x + up.y * up.y + up.z * up.z;
		if (!Finite(upLengthSq) || upLengthSq < 0.25f) return false;
		float inverseUpLength = 1.0f / std::sqrt(upLengthSq);
		float correctionX = up.y * inverseUpLength * kStabilizedCoastRightingGain;
		float correctionY = -up.x * inverseUpLength * kStabilizedCoastRightingGain;
		float correctionLength = std::sqrt(correctionX * correctionX
			+ correctionY * correctionY);
		if (correctionLength > kStabilizedCoastRightingRate) {
			float scale = kStabilizedCoastRightingRate / correctionLength;
			correctionX *= scale;
			correctionY *= scale;
		}
		Vector3 seeded;
		if (!SeedStabilizedCoastAngular(angular, seeded)) return false;
		float step = dt < 0.1f ? dt : 0.1f;
		result.x = correctionX;
		result.y = correctionY;
		result.z = seeded.z * std::exp(-kStabilizedCoastYawDamping * step);
		return Finite(result.x) && Finite(result.y) && Finite(result.z);
	}

	inline Vector3 SlideDirection(const Vector3& velocity, const Vector3& outward)
	{
		float outwardLength = std::sqrt(outward.x * outward.x + outward.y * outward.y);
		Vector3 side = outwardLength > 0.001f && Finite(outwardLength)
			? Vector3{ outward.x / outwardLength, outward.y / outwardLength, 0 }
			: Vector3{ 1, 0, 0 };
		float speed = Length(velocity);
		float outwardSpeed = speed * kOutwardSpeedScale;
		if (outwardSpeed < kOutwardSpeedFloor) outwardSpeed = kOutwardSpeedFloor;
		Vector3 result = {
			velocity.x + side.x * outwardSpeed,
			velocity.y + side.y * outwardSpeed,
			velocity.z * kSlideVerticalScale
		};
		if (result.z > kSlideVerticalLimit) result.z = kSlideVerticalLimit;
		else if (result.z < -kSlideVerticalLimit) result.z = -kSlideVerticalLimit;
		float length = Length(result);
		if (length < 0.001f) return side;
		result.x /= length;
		result.y /= length;
		result.z /= length;
		return result;
	}

	inline float PushForce(float speed)
	{
		if (!Finite(speed) || speed < kPushForceMin) return kPushForceMin;
		if (speed > kPushForceMax) return kPushForceMax;
		return speed;
	}

	struct ClearPush
	{
		Vector3 direction;
		float scale = 1;
		bool side = false;
	};

	//free distances are measured along each direction, the shove keeps its travel only where it fits
	inline ClearPush ChooseClearPush(const Vector3& slide, const Vector3& side,
		float slideFree, float sideFree, float travel)
	{
		ClearPush result;
		result.direction = slide;
		if (!Finite(travel) || travel <= 0 || !Finite(slideFree) || slideFree >= travel)
			return result;
		float best = slideFree;
		if (Finite(sideFree) && sideFree > slideFree) {
			result.direction = side;
			result.side = true;
			best = sideFree;
		}
		if (best >= travel) return result;
		result.scale = best > 0 ? best / travel : 0;
		return result;
	}

	inline Outcome Classify(float speed, bool unsettled, bool airborne = false)
	{
		Outcome result;
		if (!Finite(speed) || speed < 0) speed = 0;
		result.speed = speed;
		//an airborne exit is a freefall handoff, the doorway is not the impact,
		//the landing is, so violence and damage wait for the ground
		if (airborne) {
			result.kind = kFreefall;
			return result;
		}
		if (speed >= kFatalSpeed) {
			result.kind = kFatal;
			return result;
		}
		if (speed < kSafeSpeed && !unsettled) return result;
		result.kind = kRagdoll;
		float excess = speed - kSafeSpeed;
		if (excess > 0) result.damage = excess * excess * kDamageScale;
		return result;
	}

	struct BalanceLossState
	{
		float overloadTime = 0;

		bool Advance(float lateralAcceleration, float steeringDemand,
			float speed, bool grounded, float limitG, float holdTime,
			float minimumSpeed, float dt)
		{
			bool valid = Finite(lateralAcceleration) && Finite(steeringDemand)
				&& Finite(speed) && Finite(limitG) && Finite(holdTime)
				&& Finite(minimumSpeed) && Finite(dt) && limitG > 0
				&& limitG <= 2.0f && holdTime >= 0.05f && holdTime <= 2.0f
				&& minimumSpeed >= 0 && minimumSpeed <= 20.0f
				&& dt > 0 && dt <= 0.10f;
			if (!valid || !grounded || std::fabs(speed) < minimumSpeed
				|| std::fabs(steeringDemand) < 0.85f
				|| std::fabs(lateralAcceleration) < limitG * 9.81f) {
				overloadTime = 0;
				return false;
			}
			overloadTime += dt;
			if (overloadTime < holdTime) return false;
			overloadTime = 0;
			return true;
		}
	};

	struct CoastRestState
	{
		float stableTime = 0;

		bool Advance(float linearSpeed, float angularSpeed, float dt)
		{
			if (!Finite(linearSpeed) || !Finite(angularSpeed)
				|| !Finite(dt) || dt <= 0) {
				stableTime = 0;
				return false;
			}
			if (linearSpeed < kCoastLinearRest && angularSpeed < kCoastAngularRest)
				stableTime += dt;
			else
				stableTime = 0;
			return stableTime >= kCoastStableTime;
		}
	};

	//a hull settles where it stands at any speed, a legacy actor vehicle's capture freezes it so it must be slow first
	inline bool CoastTimedOut(float age, float maxSeconds, bool hull, float speed, float slowSpeed)
	{
		if (!Finite(age) || !Finite(maxSeconds) || maxSeconds <= 0 || age < maxSeconds) return false;
		return hull || (Finite(speed) && Finite(slowSpeed) && speed <= slowSpeed);
	}

	inline bool SupportPlaneDatum(float frontLeft, float frontRight,
		float rearLeft, float rearRight, float frontDistance, float rearDistance,
		float& datum)
	{
		if (!Finite(frontLeft) || !Finite(frontRight) || !Finite(rearLeft)
			|| !Finite(rearRight) || !Finite(frontDistance) || !Finite(rearDistance)
			|| frontDistance <= 0 || rearDistance <= 0)
			return false;
		float wheelbase = frontDistance + rearDistance;
		if (!Finite(wheelbase) || wheelbase <= 0) return false;
		float front = (frontLeft + frontRight) * 0.5f;
		float rear = (rearLeft + rearRight) * 0.5f;
		datum = (front * rearDistance + rear * frontDistance) / wheelbase;
		return Finite(datum);
	}

	inline bool CoastVisualLift(float rawDatum, float supportDatum,
		float datumCorrection, float maximumSupportLift, float& lift)
	{
		if (!Finite(rawDatum) || !Finite(supportDatum) || !Finite(datumCorrection)
			|| !Finite(maximumSupportLift) || maximumSupportLift <= 0)
			return false;
		float supportLift = supportDatum - rawDatum;
		if (supportLift < 0 || supportLift > maximumSupportLift) return false;
		lift = supportLift + datumCorrection;
		return Finite(lift) && lift >= 0 && lift <= maximumSupportLift;
	}
}
