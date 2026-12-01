#pragma once

#include <cmath>

//a hand on the board in the air. the key held off the ground reaches a hand down to the deck's edge, the grab counts
//while the hand is on it and ends as the key lets go, the board comes down or a flip begins
namespace DeckGrab {
	//seconds the hand takes to reach the board and to let go of it
	constexpr float kReachSeconds = 0.18f, kReleaseSeconds = 0.14f;
	//the share of the reach from where the hand is on the board
	constexpr float kHeld = 0.8f;
	//seconds off the ground before the key reaches, a hop over a bump with the key held is not a grab
	constexpr float kArmSeconds = 0.1f;
	//units the hips stand over the deck's top at full reach and the most the body sinks to get there, the knees take it
	constexpr float kSquat = 17.0f, kMaxTuck = 26.0f;
	//radians the torso bends at most to bring the hand down
	constexpr float kMaxLean = 1.1f;
	//units from the deck's centre line to the edge the hand takes, and the wrist's height over the deck's top there
	constexpr float kEdge = 6.5f, kWrist = 6.0f;

	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	struct State {
		float reach = 0, aloftTime = 0;
	};

	struct Input {
		bool key = false, aloft = false, flipping = false;
		float dt = 0;
	};

	struct Output {
		//0 the clip's own arms, 1 the hand on the board
		float reach = 0;
		bool held = false;
	};

	inline Output Advance(State& s, const Input& in)
	{
		Output out;
		if (std::isfinite(in.dt) && in.dt > 0 && in.dt <= 0.2f) {
			s.aloftTime = in.aloft ? s.aloftTime + in.dt : 0;
			bool reaching = in.key && in.aloft && !in.flipping && s.aloftTime >= kArmSeconds;
			float step = in.dt / (reaching ? kReachSeconds : kReleaseSeconds);
			s.reach = reaching ? std::fmin(1.0f, s.reach + step) : std::fmax(0.0f, s.reach - step);
		}
		out.reach = s.reach;
		out.held = s.reach >= kHeld;
		return out;
	}

	//the reach eased at both ends
	inline float Ease(float reach)
	{
		if (!(reach > 0)) return 0;
		if (reach >= 1.0f) return 1.0f;
		return reach * reach * (3.0f - 2.0f * reach);
	}

	//units the body sinks from where its clip holds the hips over the deck's top
	inline float Tuck(float hipsOverDeck)
	{
		if (!std::isfinite(hipsOverDeck) || hipsOverDeck <= kSquat) return 0;
		return std::fmin(hipsOverDeck - kSquat, kMaxTuck);
	}

	inline Vec Sub(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

	inline Vec Add(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

	inline Vec Scale(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }

	inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline Vec Cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

	inline float Length(Vec a) { return std::sqrt(Dot(a, a)); }

	inline bool Finite(Vec a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

	//v turned about a unit axis by the right hand
	inline Vec Turn(Vec v, Vec axis, float radians)
	{
		float c = std::cos(radians), s = std::sin(radians);
		return Add(Add(Scale(v, c), Scale(Cross(axis, v), s)), Scale(axis, Dot(axis, v) * (1.0f - c)));
	}

	//the axis that tips the body's up toward a point from the hinge, false when the point stands over the hinge
	inline bool BendAxis(Vec hinge, Vec up, Vec point, Vec& axis)
	{
		Vec to = Sub(point, hinge);
		Vec flat = Sub(to, Scale(up, Dot(to, up)));
		float length = Length(flat);
		if (!Finite(flat) || !(length > 0.01f)) return false;
		axis = Cross(up, Scale(flat, 1.0f / length));
		float size = Length(axis);
		if (!(size > 0.01f)) return false;
		axis = Scale(axis, 1.0f / size);
		return true;
	}

	//radians the torso turns about the axis through its hinge so the shoulder comes within the arm's length of the
	//point: none when it already is, the most allowed when no bend brings it there
	inline float Lean(Vec hinge, Vec shoulder, Vec point, Vec axis, float arm)
	{
		if (!Finite(hinge) || !Finite(shoulder) || !Finite(point) || !Finite(axis) || !(arm > 0)) return 0;
		Vec span = Sub(shoulder, hinge);
		auto gap = [&](float radians) {
			return Length(Sub(Add(hinge, Turn(span, axis, radians)), point)) - arm;
		};
		if (gap(0) <= 0) return 0;
		if (gap(kMaxLean) > 0) return kMaxLean;
		float low = 0, high = kMaxLean;
		for (int i = 0; i < 14; i++) {
			float mid = (low + high) * 0.5f;
			if (gap(mid) > 0) low = mid;
			else high = mid;
		}
		return high;
	}
}
