#pragma once

#include "BumperDamage.h"
#include "BootProfiles.h"

namespace Drivables::BootDamage
{
	constexpr float kLatchHealth = 60;
	constexpr float kHingeHealth = 60;
	constexpr float kLatchGrace = .75f;
	constexpr float kWindSpeed = 12;
	constexpr float kWindDuration = 3.5f;
	constexpr float kOpenAngle = 1.04719755f;
	//metres a second: a lid lifted by hand drops shut on braking or a jolt this hard above this speed, or held in this wind
	constexpr float kSlamSpeed = 3;
	constexpr float kSlamBrake = 5;
	constexpr float kSlamJolt = 25;
	constexpr float kSlamWind = 1.5f;

	inline bool Contact(const BootProfiles::Profile* profile, const BumperProfiles::Profile* bumpers,
		const float* point, const float* outward,
		const BumperContact::Overlap* overlap = nullptr)
	{
		if (!profile || !point || !outward) return false;
		return bumpers && bumpers->count > 1
			&& BumperDamage::CrashContact(bumpers->parts[1],point,outward,1,overlap);
	}

	inline float CrashDamage(const BootProfiles::Profile* profile, const BumperProfiles::Profile* bumpers,
		const float* point, const float* outward, float speed,
		const BumperContact::Overlap* overlap = nullptr)
	{
		float damage = BumperDamage::CrashDamage(speed);
		if (damage <= 0 || !Contact(profile,bumpers,point,outward,overlap)) return 0;
		float distance = std::fabs(point[1]);
		float halfWidth = profile->fullDamageHalfWidth;
		if (distance <= halfWidth) return damage;
		const auto& rear = bumpers->parts[1];
		float edge = (point[1] < 0 ? -rear.minimum[1] : rear.maximum[1]) + BumperDamage::kLateralContactPadding;
		//a convex rear contact can sit outside the lid itself; corner hits transfer less latch damage
		if (edge <= halfWidth || distance >= edge) return 0;
		return damage * (edge-distance) / (edge-halfWidth);
	}

	inline bool Contact(unsigned profile, const float* point, const float* outward,
		const BumperContact::Overlap* overlap = nullptr)
	{
		return Contact(BootProfiles::Find(profile), BumperProfiles::Find(profile), point, outward, overlap);
	}

	inline float CrashDamage(unsigned profile, const float* point, const float* outward, float speed,
		const BumperContact::Overlap* overlap = nullptr)
	{
		return CrashDamage(BootProfiles::Find(profile), BumperProfiles::Find(profile), point, outward, speed, overlap);
	}

	inline float Advance(float angle, float damage, float dt, float speed = 0, float phase = 0)
	{
		if (damage < kLatchHealth) return 0;
		if (!std::isfinite(dt) || dt <= 0) return angle;
		if (dt > .1f) dt = .1f;
		float target = kOpenAngle;
		if (std::isfinite(speed) && std::isfinite(phase) && speed > 2)
			target -= std::fmin(speed*.012f,.30f)*(.5f+.5f*std::sin(phase));
		angle += (target-angle)*(1-std::exp(-dt/.16f));
		return std::fabs(target-angle) < .001f ? target : angle;
	}

	inline bool Slams(float before, float speed, float liftBefore, float lift, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || !std::isfinite(before) || !std::isfinite(speed)
			|| !std::isfinite(liftBefore) || !std::isfinite(lift) || before < kSlamSpeed) return false;
		return (before - speed) / dt >= kSlamBrake || std::fabs(lift - liftBefore) / dt >= kSlamJolt;
	}

	inline float Shut(float angle, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return angle;
		angle -= angle * (1 - std::exp(-std::fmin(dt, .1f) / .07f));
		return angle < .01f ? 0 : angle;
	}

	inline float Wind(float timer, float speed, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return timer;
		if (!std::isfinite(speed) || speed <= kWindSpeed) return 0;
		return std::fmin(timer + std::fmin(dt,.1f),kWindDuration);
	}
}
