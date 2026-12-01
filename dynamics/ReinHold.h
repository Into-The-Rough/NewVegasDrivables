#pragma once

#include <cmath>

//where a mounted rein's hand end bone must stand for its strap to run through the rider's curled fingers,
//no engine types. rotations are row major with the bone's local axis i in column i
namespace ReinHold {
	struct Vec3 { float x = 0, y = 0, z = 0; };

	struct Hand { Vec3 indexKnuckle, indexTip, littleKnuckle, littleTip; };

	struct Pose {
		float rotate[3][3] = {};
		Vec3 translate;
	};

	//the strap's stiff end in the hand end bone's own space: a fixed point on it and its frame, along it then towards the guide
	struct End {
		Vec3 anchor;
		float frame[3][3];
	};

	constexpr End kEnds[2] = {
		{{-0.166305f, -0.815353f, 0.471876f}, {{-0.497026f, -0.801874f, 0.331608f}, {-0.440509f, -0.096083f, -0.892592f}, {0.747607f, -0.589718f, -0.305477f}}},
		{{-0.166305f, -0.815371f, -0.472154f}, {{-0.497029f, -0.801871f, -0.331610f}, {-0.440518f, -0.096076f, 0.892588f}, {-0.747600f, 0.589722f, -0.305486f}}}};
	//how far the fixed point sits from the crook of the index finger towards the little finger
	constexpr float kAnchorInset = 3.9242f;
	//how far the strap sits off that point toward the guide and across, per hand, centred among the curled finger joints
	constexpr float kSeat[2][2] = {{-0.3f, 0.4f}, {-0.3f, -0.4f}};
	//a held rein's guide stands this share of the way from the hand to the bit, at least this far off the neck's line
	//at unit scale, the neck being about 11 across from that line where the strap passes
	constexpr float kGuideShare = 0.5f;
	constexpr float kNeckClearance = 14.0f;

	inline Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

	inline Vec3 AddScaled(const Vec3& a, const Vec3& b, float scale) { return {a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale}; }

	inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

	inline bool Normalize(Vec3& v)
	{
		float length = std::sqrt(Dot(v, v));
		if (!std::isfinite(length) || length < 0.0001f) return false;
		v = {v.x / length, v.y / length, v.z / length};
		return true;
	}

	//the point the strap's fixed point stands on in the curled fingers, and the strap's run from the index side to the little finger
	inline bool Grip(const Hand& hand, Vec3& target, Vec3& along)
	{
		Vec3 index = AddScaled(hand.indexKnuckle, Sub(hand.indexTip, hand.indexKnuckle), 0.5f);
		Vec3 little = AddScaled(hand.littleKnuckle, Sub(hand.littleTip, hand.littleKnuckle), 0.5f);
		Vec3 inward = Sub(index, little);
		if (!Normalize(inward)) return false;
		target = AddScaled(index, inward, -kAnchorInset);
		along = {-inward.x, -inward.y, -inward.z};
		return true;
	}

	//where a held rein's guide bone stands: part of the way from the hand to the bit, pushed square off the neck's line
	//out to the clearance when the straight strap would pass closer. false leaves the animated guide
	inline bool PlaceGuide(const Vec3& hand, const Vec3& bit, const Vec3& neck, const Vec3& head, float share, float clearance,
		Vec3& out)
	{
		Vec3 axis = Sub(head, neck);
		if (!Normalize(axis)) return false;
		out = AddScaled(hand, Sub(bit, hand), share);
		Vec3 onAxis = AddScaled(neck, axis, Dot(Sub(out, neck), axis));
		Vec3 off = Sub(out, onAxis);
		float distance = std::sqrt(Dot(off, off));
		if (!std::isfinite(distance)) return false;
		if (distance < clearance) {
			if (distance < 0.0001f) return false;
			out = AddScaled(onAxis, off, clearance / distance);
		}
		return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
	}

	//the hand end bone's world pose from the rider's finger joints and the rein's guide bone, all in world space
	inline bool Solve(bool right, const Hand& hand, const Vec3& guide, Pose& out)
	{
		const End& end = kEnds[right ? 1 : 0];
		Vec3 target, along;
		if (!Grip(hand, target, along)) return false;
		Vec3 across = Sub(guide, target);
		across = AddScaled(across, along, -Dot(across, along));
		if (!Normalize(across)) return false;
		Vec3 third = Cross(along, across);
		const float now[3][3] = {{along.x, across.x, third.x}, {along.y, across.y, third.y}, {along.z, across.z, third.z}};
		for (unsigned r = 0; r < 3; r++)
			for (unsigned c = 0; c < 3; c++) {
				out.rotate[r][c] = now[r][0] * end.frame[c][0] + now[r][1] * end.frame[c][1] + now[r][2] * end.frame[c][2];
				if (!std::isfinite(out.rotate[r][c])) return false;
			}
		const float* seat = kSeat[right ? 1 : 0];
		target = AddScaled(AddScaled(target, across, seat[0]), third, seat[1]);
		const float* m = &out.rotate[0][0];
		out.translate = {target.x - (m[0] * end.anchor.x + m[1] * end.anchor.y + m[2] * end.anchor.z),
			target.y - (m[3] * end.anchor.x + m[4] * end.anchor.y + m[5] * end.anchor.z),
			target.z - (m[6] * end.anchor.x + m[7] * end.anchor.y + m[8] * end.anchor.z)};
		return std::isfinite(out.translate.x) && std::isfinite(out.translate.y) && std::isfinite(out.translate.z);
	}
}
