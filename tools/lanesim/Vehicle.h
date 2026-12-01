#pragma once
#include "Classes.h"
#include "LaneDrive.h"
#include <algorithm>
#include <cmath>

//the closed loop stand in for a physics ride: a kinematic bicycle, or a living mount turning straight at its target
namespace Sim {
	constexpr float kPi = 3.14159265358979f;
	constexpr float kGravity = 9.81f;
	constexpr float kSteerLag = .15f;
	//the engine's envelope: full lock at a crawl, wound in past the speed at which full lock would pull more than the
	//class's lateral g, never under the least lock
	constexpr float kSteerLeast = 1.5f * kPi / 180.0f;
	constexpr float kTraction = .8f; //mu
	constexpr float kRolling = .15f; //m/s² of rolling drag
	constexpr float kAero = .0004f; //per (m/s)² of drag
	constexpr float kReverseTop = 2.0f;
	constexpr float kMountTurnRate = 1.6f; //rad/s a living mount turns
	constexpr float kStandStill = .01f;

	struct Body {
		const VehicleClass* cls = nullptr;
		float accel = 2, brake = 5, climb = .5f;
		float x = 0, y = 0, z = 0, heading = 0;
		float v = 0; //m/s along its heading
		float actuator = 0;
		float curvature = 0; //per unit, last step
	};

	inline float SteerLock(const VehicleClass& cls) { return cls.steerMax * kPi / 180.0f; }

	inline float SteerLimit(float speed, const VehicleClass& cls)
	{
		const float lock = SteerLock(cls);
		const float fullLockSpeed = std::sqrt(cls.wheelbase / Lanes::kUnitsPerMetre * cls.lateralG * kGravity / std::tan(lock));
		speed = std::fabs(speed);
		if (speed <= fullLockSpeed) return lock;
		return std::max(kSteerLeast, lock * fullLockSpeed / speed);
	}

	inline float Sign(float v) { return v > 0 ? 1.0f : v < 0 ? -1.0f
															 : 0.0f; }

	//grade is rise per unit run along the heading
	inline void Advance(Body& b, const Lanes::Command& c, float grade, float dt)
	{
		const float unitsPerMetre = Lanes::kUnitsPerMetre;
		const float wheelbase = b.cls->wheelbase;
		const float grip = kTraction * kGravity;
		float curvature = 0;
		if (b.cls->livingMount) {
			float dx = c.target.x - b.x, dy = c.target.y - b.y;
			if (std::hypot(dx, dy) > 1) {
				float want = std::atan2(dx, dy);
				if (c.reverse > 0 || b.v < -.05f) want += kPi;
				float error = std::remainder(want - b.heading, 2 * kPi);
				float turn = std::clamp(error, -kMountTurnRate * dt, kMountTurnRate * dt);
				b.heading += turn;
			}
		} else {
			float target = std::clamp(c.steer, -1.0f, 1.0f);
			float lagged = (target - b.actuator) * std::min(1.0f, dt / kSteerLag);
			b.actuator += std::clamp(lagged, -Lanes::kSteerRate * dt, Lanes::kSteerRate * dt);
			float wheel = b.actuator * SteerLimit(b.v, *b.cls);
			curvature = std::tan(wheel) / wheelbase;
		}
		float vu = b.v * unitsPerMetre;
		float lateral = b.v * b.v * std::fabs(curvature) * unitsPerMetre;
		if (lateral > grip) {
			curvature = Sign(curvature) * grip / (b.v * b.v * unitsPerMetre);
			lateral = grip;
		}
		float cap = std::sqrt(std::max(0.0f, grip * grip - lateral * lateral));
		float reserve = kGravity * std::sin(std::atan(std::clamp(grade, 0.0f, b.climb)));
		float drive = c.throttle * (b.accel + reserve);
		if (c.reverse > 0 && b.v > -kReverseTop) drive -= c.reverse * b.accel;
		drive = std::clamp(drive, -cap, cap);
		float braking = std::min(cap, std::clamp(c.brake, 0.0f, 1.0f) * b.brake);
		float gravity = -kGravity * grade / std::sqrt(1 + grade * grade);
		float resist = kRolling + kAero * b.v * b.v;
		float free = drive + gravity;
		if (std::fabs(b.v) < kStandStill) {
			float hold = braking + kRolling;
			b.v = std::fabs(free) <= hold ? 0.0f : b.v + Sign(free) * (std::fabs(free) - hold) * dt;
		} else {
			float a = free - Sign(b.v) * (resist + braking);
			float next = b.v + a * dt;
			if (Sign(next) != Sign(b.v)) next = 0;
			b.v = next;
		}
		if (b.v < -kReverseTop && c.reverse > 0) b.v = -kReverseTop;
		vu = b.v * unitsPerMetre;
		b.curvature = curvature;
		if (!b.cls->livingMount) b.heading += vu * curvature * dt;
		b.heading = std::remainder(b.heading, 2 * kPi);
		b.x += std::sin(b.heading) * vu * dt;
		b.y += std::cos(b.heading) * vu * dt;
	}
}
