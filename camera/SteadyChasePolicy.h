#pragma once

#include <cmath>
#include <cstdint>

//world-space third-person chase smoothing for steady mode and ground-floor lift smoothing for all modes
namespace SteadyChasePolicy {
	//rad/s, planar uses a zero-velocity-lag tracker, vertical uses a critically damped spring with partial slope feed-forward
	constexpr float kPlanarFrequency = 10.0f;
	constexpr float kVerticalFrequency = 4.5f;
	constexpr float kAirVerticalFrequency = 9.0f;
	constexpr float kSettle = 0.06f;
	//share of steady climb lag cancelled by low-passed slope feed-forward, keeps peak gain near unity and crest overshoot small
	constexpr float kVerticalSlopeShare = 0.45f;
	constexpr float kPlanarReach = 40.0f;
	constexpr float kVerticalReach = 90.0f;
	constexpr float kSnapDistance = 300.0f;
	constexpr float kLongFrame = 0.25f;
	constexpr float kSubStep = 1.0f / 240.0f;
	//1/s, floor clearance rises fast to avoid terrain clipping and eases back down gently
	constexpr float kFloorRiseRate = 18.0f;
	constexpr float kFloorDropRate = 4.0f;
	constexpr float kFloorSteadyDropRate = 2.2f;
	constexpr float kFloorMinClearance = 6.0f;

	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	struct Track {
		float value = 0, rate = 0, settled = 0;
	};

	struct PivotState {
		uint32_t owner = 0, frame = 0;
		bool primed = false;
		Vec target, output;
		Track x, y, z;
		float zSlopeRef = 0;
	};

	struct FloorState {
		uint32_t owner = 0, frame = 0;
		bool primed = false;
		float lift = 0;
	};

	inline bool Finite(float v) { return std::isfinite(v); }

	inline bool Finite(const Vec& v) { return Finite(v.x) && Finite(v.y) && Finite(v.z); }

	inline void Reset(Track& t, float value) { t = {value, 0, value}; }

	inline void Advance(Track& t, float target, float frequency, float settle, float h)
	{
		float e = target - t.value;
		t.rate += frequency * frequency * e * h;
		t.value += (t.rate + 2.0f * frequency * e) * h;
		float carried = t.settled + t.rate * h;
		t.settled = carried + (t.value - carried) * settle;
	}

	inline void AdvanceVertical(Track& t, float& slopeRef, float target, float frequency, float slopeAlpha, float h)
	{
		float slope = frequency * (target - slopeRef);
		slopeRef += (target - slopeRef) * slopeAlpha;
		float aim = target + kVerticalSlopeShare * (2.0f / frequency) * slope;
		float e = aim - t.value;
		t.rate += (frequency * frequency * e - 2.0f * frequency * t.rate) * h;
		t.value += t.rate * h;
		t.settled = t.value;
	}

	inline void Hold(Track& t, float target, float reach)
	{
		float off = t.value - target;
		if (off > reach) {
			t.value = target + reach;
			if (t.rate > 0) t.rate = 0;
		} else if (off < -reach) {
			t.value = target - reach;
			if (t.rate < 0) t.rate = 0;
		}
		off = t.settled - target;
		if (off > reach) t.settled = target + reach;
		else if (off < -reach) t.settled = target - reach;
	}

	enum class Axes {
		All,
		Height
	};

	inline Vec StepPivot(PivotState& s, uint32_t owner, uint32_t frame, const Vec& target, float dt, bool airborne,
		Axes axes = Axes::All)
	{
		if (!Finite(target)) return s.primed && Finite(s.output) ? s.output : target;
		if (s.primed && s.owner == owner && s.frame == frame) return s.output;
		float dx = target.x - s.target.x, dy = target.y - s.target.y, dz = target.z - s.target.z;
		float moved = std::sqrt(dx * dx + dy * dy + dz * dz);
		bool snap = !s.primed || !owner || s.owner != owner || frame - s.frame > 2
			|| !Finite(dt) || !(dt > 0) || dt > kLongFrame || !Finite(moved) || moved > kSnapDistance;
		if (snap) {
			s.primed = true;
			s.owner = owner;
			s.frame = frame;
			s.target = target;
			Reset(s.x, target.x);
			Reset(s.y, target.y);
			Reset(s.z, target.z);
			s.zSlopeRef = target.z;
			s.output = target;
			return target;
		}
		int steps = (int)std::ceil(dt / kSubStep);
		float h = dt / steps;
		float zFreq = airborne ? kAirVerticalFrequency : kVerticalFrequency;
		float settle = axes == Axes::All ? 1.0f - std::exp(-h / kSettle) : 0;
		float zSlopeAlpha = 1.0f - std::exp(-zFreq * h);
		for (int i = 1; i <= steps; i++) {
			float f1 = (float)i / steps;
			if (axes == Axes::All) {
				float f0 = (float)(i - 1) / steps;
				Advance(s.x, s.target.x + dx * f0, kPlanarFrequency, settle, h);
				Hold(s.x, s.target.x + dx * f1, kPlanarReach);
				Advance(s.y, s.target.y + dy * f0, kPlanarFrequency, settle, h);
				Hold(s.y, s.target.y + dy * f1, kPlanarReach);
			}
			AdvanceVertical(s.z, s.zSlopeRef, s.target.z + dz * f1, zFreq, zSlopeAlpha, h);
			Hold(s.z, s.target.z + dz * f1, kVerticalReach);
		}
		s.owner = owner;
		s.frame = frame;
		s.target = target;
		s.output = axes == Axes::All ? Vec{s.x.settled, s.y.settled, s.z.settled} : Vec{target.x, target.y, s.z.settled};
		return s.output;
	}

	inline float StepFloor(FloorState& s, uint32_t owner, uint32_t frame, float rawZ, float groundZ,
		bool hasGround, float floorMargin, float dt, bool steady)
	{
		if (!Finite(rawZ) || !Finite(floorMargin) || !(floorMargin > 0)) {
			s = {};
			return 0;
		}
		if (s.primed && s.owner == owner && s.frame == frame) return s.lift;
		float target = 0, minLift = 0;
		if (hasGround && Finite(groundZ)) {
			float need = groundZ + floorMargin - rawZ;
			if (need > 0) target = need;
			float clearance = floorMargin < kFloorMinClearance ? floorMargin : kFloorMinClearance;
			float hard = groundZ + clearance - rawZ;
			if (hard > 0) minLift = hard;
		}
		bool snap = !s.primed || !owner || s.owner != owner || frame - s.frame > 2
			|| !Finite(dt) || !(dt > 0) || dt > kLongFrame || !Finite(s.lift);
		if (snap) {
			s.primed = true;
			s.owner = owner;
			s.frame = frame;
			s.lift = target;
			return s.lift;
		}
		float rate = target > s.lift ? kFloorRiseRate : (steady ? kFloorSteadyDropRate : kFloorDropRate);
		s.lift += (target - s.lift) * (1.0f - std::exp(-rate * dt));
		if (s.lift < minLift) s.lift = minLift;
		if (s.lift < 0.001f && target == 0) s.lift = 0;
		s.owner = owner;
		s.frame = frame;
		return s.lift;
	}
}
