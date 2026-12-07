#pragma once
#include "HavokBody.h"
#include "RollingWheelContact.h"
#include <cmath>

namespace BicycleGroundFit {
	constexpr float kMaxLift = 12.0f;
	constexpr float kMaxPitch = 0.104719755f;
	constexpr float kSkin = 0.08f;
	constexpr float kPitchGap = 4.0f;
	constexpr float kPitchDepth = 6.0f;
	//per-second rates the drawn fit closes on each solve at, a buried tyre is lifted clear at once whatever they are
	constexpr float kLiftRise = 40.0f;
	constexpr float kLiftFall = 12.0f;
	constexpr float kPitchRate = 15.0f;
	constexpr float kPitchSettled = 0.01f;

	struct Vector {
		float x, y, z;
	};

	inline Vector Add(Vector a, Vector b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

	inline Vector Sub(Vector a, Vector b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

	inline Vector Scale(Vector v, float s) { return {v.x * s, v.y * s, v.z * s}; }

	inline float Dot(Vector a, Vector b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline bool Finite(Vector v) { return HavokBody::Finite(v.x) && HavokBody::Finite(v.y) && HavokBody::Finite(v.z); }

	struct Wheel {
		Vector centre, axis;
		float radius, halfWidth, scale;
	};

	struct Fit {
		enum class Status {
			Sample,
			Depth,
			Gap,
			Geometry,
			Pitch,
			Resample,
			Lift,
			Clear,
			Applied,
			Protected,
			Limited,
			Count
		};
		Vector pivot = {}, axis = {};
		float pitch = 0, lift = 0;
		float before[2] = {}, after[2] = {};
		Status status = Status::Sample;
		uint32_t attempted = 0, measured = 0, predicted = 0;
		bool valid = false;
	};

	inline bool Hinge(Vector front, Vector rear, Fit& fit)
	{
		Vector delta = Sub(front, rear);
		float horizontal = std::sqrt(delta.x * delta.x + delta.y * delta.y);
		if (!HavokBody::Finite(horizontal) || horizontal < 20.0f) return false;
		fit.pivot = Scale(Add(front, rear), 0.5f);
		fit.axis = {delta.y / horizontal, -delta.x / horizontal, 0};
		return true;
	}

	//prospective geometry must be sampled without mutating the live scene
	inline Vector Rotate(Vector v, const Fit& fit)
	{
		float c = std::cos(fit.pitch), s = std::sin(fit.pitch);
		Vector cross = {fit.axis.y * v.z - fit.axis.z * v.y,
			fit.axis.z * v.x - fit.axis.x * v.z, fit.axis.x * v.y - fit.axis.y * v.x};
		return Add(Add(Scale(v, c), Scale(cross, s)), Scale(fit.axis, Dot(fit.axis, v) * (1 - c)));
	}

	inline Vector Point(Vector v, const Fit& fit)
	{
		Vector result = Add(fit.pivot, Rotate(Sub(v, fit.pivot), fit));
		result.z += fit.lift;
		return result;
	}

	template<typename Probe>
	bool Clearance(const Wheel& wheel, Probe probe, float& clearance, bool fullWidth = false)
	{
		if (!Finite(wheel.centre) || !Finite(wheel.axis)
			|| !HavokBody::Finite(wheel.radius) || wheel.radius <= 0
			|| !HavokBody::Finite(wheel.halfWidth) || wheel.halfWidth < 0
			|| !HavokBody::Finite(wheel.scale) || wheel.scale <= 0) return false;
		float horizontal = std::sqrt(wheel.axis.x * wheel.axis.x + wheel.axis.y * wheel.axis.y);
		if (horizontal < 0.5f) return false;
		Vector tangent = {wheel.axis.y / horizontal, -wheel.axis.x / horizontal, 0};
		auto sample = [&](float offset, float side, RollingWheelContact::Sample& result) {
			float radial = std::sqrt(wheel.radius * wheel.radius - offset * offset);
			auto bottom = HavokBody::WheelCylinderSupportOffset(wheel.axis.x,
				wheel.axis.y, wheel.axis.z, radial, wheel.halfWidth, wheel.scale,
				side);
			if (!bottom.valid) return false;
			Vector point = Add(wheel.centre, Add({bottom.x, bottom.y, bottom.z}, Scale(tangent, offset * wheel.scale)));
			float ground;
			if (!probe(point.x, point.y, wheel.centre.z, ground) || !HavokBody::Finite(ground)) return false;
			result.offset = offset;
			result.compression = ground - point.z;
			return true;
		};
		RollingWheelContact::Sample best;
		float side = fullWidth ? 0 : wheel.axis.z > 0 ? -1.0f
													  : 1.0f;
		if (!sample(0, side, best)) return false;
		const float lanes[3] = {side, -1, 1};
		uint32_t count = fullWidth && wheel.halfWidth > 0 ? 3 : 1;
		for (uint32_t lane = 0; lane < count; ++lane)
			for (uint32_t i = lane ? 0 : 1; i < RollingWheelContact::kSamples; ++i) {
				RollingWheelContact::Sample next;
				if (sample(RollingWheelContact::Offset(i, wheel.radius), lanes[lane], next)
					&& next.compression > best.compression) {
					best = next;
					side = lanes[lane];
				}
			}
		RollingWheelContact::Refine(wheel.radius, best,
			[&](float offset, RollingWheelContact::Sample& result) { return sample(offset, side, result); });
		clearance = -best.compression;
		return HavokBody::Finite(clearance);
	}

	//1 at from, 0 at to
	inline float Fade(float value, float from, float to)
	{
		float share = (to - value) / (to - from);
		return share < 0 ? 0 : share > 1 ? 1
										 : share;
	}

	struct AskedPitch {
		float operator()(float pitch, float) const { return pitch; }
	};

	//a buried wheel rises clear and a floating one is never lowered: pitch carries the difference while both tyres are near the road, lift the rest
	template<typename Probe, typename Shape = AskedPitch>
	Fit Solve(const Wheel (&wheels)[2], Probe probe, Shape shape = Shape())
	{
		Fit fit;
		float rise[2] = {}, gap = 0, depth = 0;
		for (int i = 0; i < 2; ++i) {
			fit.attempted |= 1u << i;
			if (!Clearance(wheels[i], probe, fit.before[i], true)) return fit;
			fit.measured |= 1u << i;
			if (fit.before[i] < 0) rise[i] = kSkin - fit.before[i];
			if (fit.before[i] > gap) gap = fit.before[i];
			if (-fit.before[i] > depth) depth = -fit.before[i];
		}
		fit.after[0] = fit.before[0];
		fit.after[1] = fit.before[1];
		Vector delta = Sub(wheels[0].centre, wheels[1].centre);
		float horizontal = std::sqrt(delta.x * delta.x + delta.y * delta.y);
		float wanted = 0, target = 0;
		bool clear = rise[0] == 0 && rise[1] == 0;
		if (!clear) {
			float authority = Fade(gap, 0, kPitchGap) * Fade(depth, kPitchDepth, kMaxLift);
			float most = rise[0] > rise[1] ? rise[0] : rise[1];
			if (authority <= 0) rise[0] = rise[1] = most;
			else
				for (float& wheel : rise) wheel += (1 - authority) * (most - wheel);
			wanted = (rise[0] + rise[1]) * 0.5f;
			if (rise[0] != rise[1]) {
				float length = std::sqrt(Dot(delta, delta));
				fit.status = Fit::Status::Geometry;
				if (!HavokBody::Finite(length) || !Hinge(wheels[0].centre, wheels[1].centre, fit)) return fit;
				float sine = (delta.z + rise[0] - rise[1]) / length;
				fit.status = Fit::Status::Pitch;
				if (std::fabs(sine) >= 1) return fit;
				target = std::asin(sine) - std::atan2(delta.z, horizontal);
				if (target > kMaxPitch) target = kMaxPitch;
				else if (target < -kMaxPitch) target = -kMaxPitch;
			}
		}
		float pitch = shape(target, 0.5f * horizontal);
		if (clear && pitch == 0) {
			fit.status = Fit::Status::Clear;
			fit.valid = true;
			return fit;
		}
		float extra = 0;
		if (pitch != 0 || rise[0] != rise[1]) {
			fit.status = Fit::Status::Geometry;
			if (!Hinge(wheels[0].centre, wheels[1].centre, fit)) return fit;
			fit.pitch = pitch;
			fit.lift = wanted;
			fit.status = Fit::Status::Resample;
			for (int i = 0; i < 2; ++i) {
				Wheel moved = wheels[i];
				moved.centre = Point(moved.centre, fit);
				moved.axis = Rotate(moved.axis, fit);
				if (!Clearance(moved, probe, fit.after[i], true)) return fit;
				fit.predicted |= 1u << i;
				float needed = kSkin - fit.after[i];
				if (needed > extra) extra = needed;
			}
			wanted += extra;
		} else {
			fit.predicted = fit.measured;
			extra = wanted;
		}
		fit.status = Fit::Status::Lift;
		if (!HavokBody::Finite(wanted)) return fit;
		fit.lift = HavokBody::BumpStopPresentationLift(-wanted, true, false, false);
		for (float& after : fit.after) after += fit.lift - (wanted - extra);
		fit.valid = true;
		fit.status = fit.lift < wanted ? Fit::Status::Limited : fit.pitch != 0 ? Fit::Status::Applied
																			   : Fit::Status::Protected;
		return fit;
	}

	//a road seam or a clear to applied switch moves the asked pitch in one frame, the drawn pitch eases after it
	inline float Eased(float shown, float target, float halfBase, float dt)
	{
		if (!HavokBody::Finite(shown) || !HavokBody::Finite(dt) || dt <= 0) return target;
		float next = shown + (target - shown) * (1 - std::exp(-kPitchRate * dt));
		return std::fabs(next - target) * halfBase < kPitchSettled ? target : next;
	}

	//the drawn lift never leaves a tyre buried and above that only settles back gently
	inline void Settle(Fit& fit, float& lift, bool fresh, float dt)
	{
		if (!fit.valid) return;
		uint32_t known = fit.predicted ? fit.predicted : fit.measured;
		float floor = 0, ground[2] = {};
		for (int i = 0; i < 2; ++i)
			if (known & (1u << i)) {
				ground[i] = fit.after[i] - fit.lift;
				if (ground[i] < 0 && kSkin - ground[i] > floor) floor = kSkin - ground[i];
			}
		float next = fit.lift;
		if (!fresh && HavokBody::Finite(lift) && HavokBody::Finite(dt) && dt > 0) {
			next = lift + (fit.lift - lift) * (1 - std::exp(-(fit.lift > lift ? kLiftRise : kLiftFall) * dt));
			if (next < floor) next = floor;
			next = HavokBody::BumpStopPresentationLift(-next, true, false, false);
		}
		for (int i = 0; i < 2; ++i)
			if (known & (1u << i)) fit.after[i] = ground[i] + next;
		fit.lift = lift = next;
	}

	template<typename Probe, typename Shape = AskedPitch>
	Fit Resolve(const Wheel (&wheels)[2], uint32_t supported, Probe probe, Shape shape = Shape())
	{
		Fit fit;
		if (supported == 3) {
			fit = Solve(wheels, probe, shape);
			if (fit.valid) return fit;
		}
		for (int i = 0; i < 2; ++i) {
			uint32_t bit = 1u << i;
			if (!(supported & bit) || (fit.attempted & bit)) continue;
			fit.attempted |= bit;
			if (Clearance(wheels[i], probe, fit.before[i], true)) fit.measured |= bit;
		}
		if (!fit.measured) return fit;
		float worst = 0;
		for (int i = 0; i < 2; ++i)
			if ((fit.measured & (1u << i)) && fit.before[i] < worst) worst = fit.before[i];
		//partial contact needs clearance without pulling the raised axle onto the road
		fit.pivot = fit.axis = {};
		fit.pitch = 0;
		float needed = worst < 0 ? kSkin - worst : 0;
		fit.lift = HavokBody::BumpStopPresentationLift(-needed, true, false, false);
		fit.predicted = fit.measured;
		for (int i = 0; i < 2; ++i)
			if (fit.measured & (1u << i)) fit.after[i] = fit.before[i] + fit.lift;
		fit.valid = true;
		fit.status = needed == 0 ? Fit::Status::Clear
			: fit.lift < needed  ? Fit::Status::Limited
								 : Fit::Status::Protected;
		return fit;
	}
}
