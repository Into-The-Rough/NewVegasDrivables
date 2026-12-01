#pragma once
#include <cmath>

//a rider's holstered long gun rides in a scabbard's place at the saddle's right, not on the rider's back
namespace HorseSaddleGunPolicy {
	//the grip's place in the saddle node's own frame, whose axes run up, ahead and to the horse's left
	constexpr float kGrip[3] = {-31.4f, -18.0f, -22.5f};
	//radians the muzzle dips under level as it points back along the flank
	constexpr float kDip = 0.2618f;
	//seconds the gun takes between the back and the saddle
	constexpr float kSettle = 0.25f;
	//the longest frame the settling steps
	constexpr float kLongestStep = 0.1f;

	//rotate holds column vectors, a point's world place is translate + rotate * point * scale
	struct Frame {
		float rotate[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
		float translate[3] = {};
		float scale = 1;
	};

	inline bool Finite(const Frame& frame)
	{
		for (unsigned r = 0; r < 3; ++r) {
			if (!std::isfinite(frame.translate[r])) return false;
			for (unsigned c = 0; c < 3; ++c)
				if (!std::isfinite(frame.rotate[r][c])) return false;
		}
		return std::isfinite(frame.scale) && frame.scale > 0.001f;
	}

	//how far the gun has gone from the back, 0, to the saddle, 1
	inline float Ease(float weight, bool stowed, float dt)
	{
		if (!std::isfinite(weight)) weight = 0;
		if (!std::isfinite(dt) || dt <= 0) return weight < 0 ? 0 : weight > 1 ? 1
																			  : weight;
		if (dt > kLongestStep) dt = kLongestStep;
		weight += (stowed ? dt : -dt) / kSettle;
		return weight < 0 ? 0 : weight > 1 ? 1
										   : weight;
	}

	//the gun's own axes in the saddle's frame: its muzzle back and down, its top up, a flat side to the horse
	inline void Rest(float out[3][3])
	{
		float c = std::cos(kDip), s = std::sin(kDip);
		const float axes[3][3] = {{-s, -c, 0}, {c, -s, 0}, {0, 0, 1}};
		for (unsigned r = 0; r < 3; ++r)
			for (unsigned k = 0; k < 3; ++k) out[r][k] = axes[k][r];
	}

	//the weapon bone's transform under its parent that stands the gun in its place at the saddle
	inline Frame Seat(const Frame& saddle, const Frame& parent)
	{
		float rest[3][3], world[3][3], at[3];
		Rest(rest);
		for (unsigned r = 0; r < 3; ++r) {
			at[r] = saddle.translate[r] - parent.translate[r];
			for (unsigned c = 0; c < 3; ++c) {
				world[r][c] = saddle.rotate[r][0] * rest[0][c] + saddle.rotate[r][1] * rest[1][c] + saddle.rotate[r][2] * rest[2][c];
				at[r] += saddle.rotate[r][c] * kGrip[c] * saddle.scale;
			}
		}
		Frame seat;
		for (unsigned r = 0; r < 3; ++r) {
			seat.translate[r] = (parent.rotate[0][r] * at[0] + parent.rotate[1][r] * at[1] + parent.rotate[2][r] * at[2]) / parent.scale;
			for (unsigned c = 0; c < 3; ++c)
				seat.rotate[r][c] = parent.rotate[0][r] * world[0][c] + parent.rotate[1][r] * world[1][c] + parent.rotate[2][r] * world[2][c];
		}
		return seat;
	}

	struct Turn {
		float w = 1, x = 0, y = 0, z = 0;
	};

	inline Turn TurnOf(const float m[3][3])
	{
		Turn q;
		float trace = m[0][0] + m[1][1] + m[2][2];
		if (trace > 0) {
			float s = std::sqrt(trace + 1.0f) * 2;
			q = {0.25f * s, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s};
		} else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
			float s = std::sqrt(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2;
			q = {(m[2][1] - m[1][2]) / s, 0.25f * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s};
		} else if (m[1][1] > m[2][2]) {
			float s = std::sqrt(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2;
			q = {(m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, 0.25f * s, (m[1][2] + m[2][1]) / s};
		} else {
			float s = std::sqrt(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2;
			q = {(m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25f * s};
		}
		return q;
	}

	//the gun part of the way from one transform under its parent to another, the scale is from's
	inline Frame Blend(const Frame& from, const Frame& to, float weight)
	{
		if (!(weight > 0)) return from;
		Frame out = to;
		out.scale = from.scale;
		if (weight >= 1) return out;
		Turn a = TurnOf(from.rotate), b = TurnOf(to.rotate);
		float side = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z < 0 ? -1.0f : 1.0f;
		float w = a.w + (side * b.w - a.w) * weight, x = a.x + (side * b.x - a.x) * weight;
		float y = a.y + (side * b.y - a.y) * weight, z = a.z + (side * b.z - a.z) * weight;
		float length = std::sqrt(w * w + x * x + y * y + z * z);
		if (!std::isfinite(length) || length < 1e-6f) return out;
		w /= length, x /= length, y /= length, z /= length;
		const float turned[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
			{2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
			{2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
		for (unsigned r = 0; r < 3; ++r) {
			out.translate[r] = from.translate[r] + (to.translate[r] - from.translate[r]) * weight;
			for (unsigned c = 0; c < 3; ++c) out.rotate[r][c] = turned[r][c];
		}
		return out;
	}

	//whether a bone still holds exactly what was written to it, so nothing has keyed it since
	inline bool Held(const Frame& now, const Frame& written)
	{
		for (unsigned r = 0; r < 3; ++r) {
			if (now.translate[r] != written.translate[r]) return false;
			for (unsigned c = 0; c < 3; ++c)
				if (now.rotate[r][c] != written.rotate[r][c]) return false;
		}
		return true;
	}

	//the frame's step for one gun. now is the bone as it stands, base and written are kept between frames.
	//returns whether out is to be written to the bone
	struct Carry {
		Frame base, written;
		bool wrote = false;
		float weight = 0;
	};

	inline bool Step(Carry& carry, const Frame& now, const Frame* seat, bool stowed, float dt, Frame& out)
	{
		bool held = carry.wrote && Held(now, carry.written);
		if (!held) carry.base = now;
		carry.weight = Ease(carry.weight, stowed && seat, dt);
		if (!(carry.weight > 0) || !seat) {
			carry.weight = 0;
			bool restore = held;
			carry.wrote = false;
			out = carry.base;
			return restore;
		}
		out = Blend(carry.base, *seat, carry.weight);
		carry.written = out;
		carry.wrote = true;
		return true;
	}
}
