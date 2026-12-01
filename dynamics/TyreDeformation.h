#pragma once

#include <cmath>

namespace TyreDeformation
{
	constexpr int kSegments = 16;
	constexpr float kInflateRate = 12.5f;
	constexpr float kDeflateRate = 2.5f;
	constexpr float kLeakRate = 1.0f / 45.0f;
	//a fleet rim bead sits at about this share of the wheel radius, an unrigged wheel's stance reads from it
	constexpr float kBeadShare = 0.63f;
	//how a flat tyre sits and bulges, as shares of the sidewall height between bead and tread
	struct Shape
	{
		float collapse = 0.82f;	//rim drop over the contact patch
		float sag = 0.14f;		//shrink all round, unloaded
		float bulge = 0.34f;	//ring swell at the bottom of the patch
		float pinch = 0.25f;	//extra swell where the patch ends
		float flop = 0.12f;		//sideways wander of the lower ring as it rolls
		float droop = 0;		//the loose lower ring hangs off the rim, a thin tube reads flat only this way
	};
	inline Shape shape;
	constexpr float kDirections[kSegments][2] = {
		{ 1, 0 }, { 0.923879533f, 0.382683432f }, { 0.707106781f, 0.707106781f },
		{ 0.382683432f, 0.923879533f }, { 0, 1 }, { -0.382683432f, 0.923879533f },
		{ -0.707106781f, 0.707106781f }, { -0.923879533f, 0.382683432f },
		{ -1, 0 }, { -0.923879533f, -0.382683432f }, { -0.707106781f, -0.707106781f },
		{ -0.382683432f, -0.923879533f }, { 0, -1 }, { 0.382683432f, -0.923879533f },
		{ 0.707106781f, -0.707106781f }, { 0.923879533f, -0.382683432f }
	};

	inline float Unit(float value)
	{
		return !std::isfinite(value) || value <= 0 ? 0 : value >= 1 ? 1 : value;
	}

	inline bool Valid(float radius, float bead)
	{
		return std::isfinite(radius) && std::isfinite(bead)
			&& radius >= 5 && radius <= 150 && bead > radius * 0.25f && bead < radius * 0.97f;
	}

	inline float Drop(float radius, float bead, float flat)
	{
		return Valid(radius, bead) ? (radius - bead) * shape.collapse * Unit(flat) : 0;
	}

	//limit caps the fully flat drop, 0 leaves it uncapped
	inline float StanceDrop(float radius, float flat, float limit = 0)
	{
		if (!std::isfinite(radius) || radius <= 0) return 0;
		float drop = radius * (1 - kBeadShare) * shape.collapse;
		if (std::isfinite(limit) && limit > 0 && drop > limit) drop = limit;
		return drop * Unit(flat);
	}

	inline float Contact(float radius, float bead, float flat, float planeDistance)
	{
		if (!Valid(radius, bead) || !std::isfinite(planeDistance)) return 0;
		flat = Unit(flat);
		float sag = (radius - bead) * shape.sag * flat;
		float compression = Drop(radius, bead, flat) - sag;
		return compression > 0.001f ? Unit((radius - sag - planeDistance) / compression) : 0;
	}

	inline float SupportRadius(float radius, float bead, float flat, float contact)
	{
		if (!Valid(radius, bead)) return radius;
		float sag = (radius - bead) * shape.sag * Unit(flat);
		return radius - sag - (Drop(radius, bead, flat) - sag) * Unit(contact);
	}

	inline float RadialSupport(float radius, float bead, float flat, float contact,
		float upX, float upZ, float testX, float testZ)
	{
		if (!Valid(radius, bead)) return radius;
		float r = SupportRadius(radius, bead, flat, 0);
		float un = std::hypot(upX, upZ), tn = std::hypot(testX, testZ);
		contact = Unit(contact);
		if (!std::isfinite(un) || un < .1f || !std::isfinite(tn) || tn < .1f || contact == 0) return r;
		upX /= un; upZ /= un; testX /= tn; testZ /= tn;
		float floor = -(radius - Drop(radius, bead, flat));
		if (floor <= -r) return r;
		float dot = upX * testX + upZ * testZ;
		float cross = upX * testZ - upZ * testX;
		//the two contact-plane intersections bound both arcs of the relaxed circle
		float edge = std::sqrt((std::fmax)(0.f, r*r-floor*floor));
		float lowest = floor * dot - edge * std::fabs(cross);
		if (-r * dot >= floor) lowest = -r;
		float x = testX - contact * dot * upX, z = testZ - contact * dot * upZ;
		float n = std::hypot(x,z);
		if (n > .0001f && -r * (x*upX+z*upZ)/n <= floor) {
			float deformed = -r * n + contact * floor * dot;
			if (deformed < lowest) lowest = deformed;
		}
		return -lowest;
	}

	inline float BlendContact(float current, float target, float dt)
	{
		current = Unit(current);
		target = Unit(target);
		if (!std::isfinite(dt) || dt <= 0) return current;
		constexpr float kMaxStep = 0.1f, kContactResponse = 16.0f;
		if (dt > kMaxStep) dt = kMaxStep;
		float next = target + (current - target) * std::exp(-kContactResponse * dt);
		return std::fabs(next - target) < 0.001f ? target : next;
	}

	struct Pose
	{
		float x = 0, y = 0, z = 0, scale = 1;
	};

	//a rig may carry its own bulge, pinch and flop, a thin tube needs more than a car sidewall
	inline Pose Segment(int index, float radius, float bead, float flat,
		float contact, float upX, float upZ, const Shape& s = shape)
	{
		Pose out;
		if (index < 0 || index >= kSegments || !Valid(radius, bead)) return out;
		float x = kDirections[index][0], z = kDirections[index][1];
		out.x = radius * x;
		out.z = radius * z;
		flat = Unit(flat);
		if (flat == 0) return out;
		contact = Unit(contact);
		float normalLength = std::hypot(upX, upZ);
		if (!std::isfinite(normalLength) || normalLength < 0.1f) contact = 0;
		else { upX /= normalLength; upZ /= normalLength; }
		if (contact == 0) { upX = 0; upZ = 1; }
		float wall = radius - bead;
		float sag = wall * shape.sag * flat;
		out.x -= sag * x;
		out.z -= sag * z;
		float hangShare = Unit((-x * upX - z * upZ + 0.1f) / 1.1f);
		hangShare = hangShare * hangShare * (3 - 2 * hangShare);
		float hang = wall * s.droop * flat * hangShare;
		out.x += hang * x;
		out.z += hang * z;
		float floor = -(radius - Drop(radius, bead, flat));
		float height = out.x * upX + out.z * upZ - floor;
		if (height < 0) {
			out.x -= upX * height * contact;
			out.z -= upZ * height * contact;
		}
		//the lower half of the ring swells, most where it meets the ground
		float lower = Unit((-x * upX - z * upZ + 0.1f) / 1.1f);
		lower = lower * lower * (3 - 2 * lower);
		//rubber pushed out of the patch piles up where the patch ends
		float edge = height / (wall * 0.35f);
		float shoulder = std::exp(-edge * edge);
		out.scale = 1 + flat * (0.04f + contact * lower * (s.bulge + s.pinch * shoulder));
		//the slack lower ring wanders sideways as the wheel turns, a flap once round
		float spin = std::atan2(upX, upZ);
		out.y = wall * s.flop * flat * contact * lower * std::sin(2 * spin + index * 0.392699082f);
		return out;
	}
}
