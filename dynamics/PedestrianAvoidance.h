#pragma once
#include <cmath>

namespace PedestrianAvoidancePolicy
{
	struct Vec { float x = 0, y = 0, z = 0; };
	struct Corridor
	{
		Vec center, forward, side;
		float speed = 0, halfLength = 0, halfWidth = 0, bottom = 0, top = 0;
	};
	struct EscapePlan { Vec destination; float timeToImpact = 0, distance = 0; };
	enum class Dodge { None, Forward, Back, Left, Right };
	struct Threat { float timeToImpact = 0, clearance = 0, across = 0; };
	constexpr float kActorRadius = 24;
	constexpr float kDefaultScareDistance = 1400;
	constexpr float kMaxScareDistance = 2800;
	constexpr float kInterval = 0.1f;
	constexpr unsigned kCapacity = 128;
	inline bool Finite(Vec v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
	inline float Distance(Vec a, Vec b)
	{
		float x = a.x - b.x, y = a.y - b.y;
		return std::sqrt(x * x + y * y);
	}
	inline bool AssessThreat(const Corridor& c, Vec actor, float variation, float maxDistance, Threat& out)
	{
		if (!Finite(c.center) || !Finite(c.forward) || !Finite(c.side) || !Finite(actor)
			|| !std::isfinite(c.speed) || c.speed < 210 || c.speed > 4000
			|| !std::isfinite(c.halfLength) || c.halfLength <= 0 || c.halfLength > 500
			|| !std::isfinite(c.halfWidth) || c.halfWidth <= 0 || c.halfWidth > 240
			|| !std::isfinite(c.bottom) || !std::isfinite(c.top) || c.top <= c.bottom
			|| !std::isfinite(variation) || variation < 0 || variation > 1
			|| !std::isfinite(maxDistance) || maxDistance <= 0 || maxDistance > kMaxScareDistance
			|| actor.z + 90 < c.bottom || actor.z > c.top + 10) return false;
		float x = actor.x - c.center.x, y = actor.y - c.center.y;
		float along = x * c.forward.x + y * c.forward.y;
		float across = x * c.side.x + y * c.side.y;
		float clearance = along - c.halfLength - kActorRadius;
		float time = clearance / c.speed;
		if (clearance <= 0 || clearance > maxDistance || time > 2.0f + variation * 0.4f
			|| std::fabs(across) > c.halfWidth + kActorRadius) return false;
		out = {time, clearance, across};
		return true;
	}
	inline bool Predict(const Corridor& c, Vec actor, float variation, bool opposite, EscapePlan& out,
		float maxDistance = kDefaultScareDistance)
	{
		Threat threat;
		if (!AssessThreat(c, actor, variation, maxDistance, threat) || threat.timeToImpact < 0.45f) return false;
		float across = threat.across;
		float sign = std::fabs(across) < 12 ? (variation < 0.5f ? -1.0f : 1.0f)
			: (across < 0 ? -1.0f : 1.0f);
		if (opposite) sign = -sign;
		float offset = sign * (c.halfWidth + kActorRadius + 60 + variation * 30) - across;
		if (std::fabs(offset) > 320) return false;
		out = { {actor.x + c.side.x * offset, actor.y + c.side.y * offset, actor.z}, threat.timeToImpact, std::fabs(offset) };
		return true;
	}
	inline Dodge AlignDodge(Vec actor, float heading, EscapePlan& escape)
	{
		if (!Finite(actor) || !Finite(escape.destination) || !std::isfinite(heading)
			|| !std::isfinite(escape.distance) || escape.distance <= 0) return Dodge::None;
		Vec forward{std::sin(heading), std::cos(heading), 0};
		Vec right{forward.y, -forward.x, 0};
		float x = escape.destination.x - actor.x, y = escape.destination.y - actor.y;
		float f = x * forward.x + y * forward.y, r = x * right.x + y * right.y;
		bool along = std::fabs(f) >= std::fabs(r);
		float projection = along ? f : r;
		if (std::fabs(projection) < 0.001f) return Dodge::None;
		Vec axis = along ? forward : right;
		float sign = projection < 0 ? -1.0f : 1.0f;
		//check the actual animation axis, including 200 units of landing room
		float distance = escape.distance * escape.distance / std::fabs(projection);
		if (distance < 200) distance = 200;
		if (!std::isfinite(distance) || distance > 320) return Dodge::None;
		escape.destination = {actor.x + axis.x * sign * distance, actor.y + axis.y * sign * distance, actor.z};
		escape.distance = distance;
		return along ? (sign > 0 ? Dodge::Forward : Dodge::Back) : (sign > 0 ? Dodge::Right : Dodge::Left);
	}
}
