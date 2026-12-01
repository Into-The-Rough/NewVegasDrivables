#pragma once

#include <cmath>

//where the chase view looks: at the ride, or while the rider is sighting along the mouse's line turned by the ride's lead,
//which carries it over the ride's top. no engine types, points are world triples
namespace ChaseAim {
	struct Vec3 { float x = 0, y = 0, z = 0; };
	struct State {
		//share of the view given to the ride, the rest follows the mouse
		float weight = 0;
	};

	constexpr float kDegrees = 0.01745329f;
	//steepest the sighting view looks up or down
	constexpr float kPitchLimit = 85.0f;

	inline void Angles(const Vec3& from, const Vec3& to, float& pitch, float& yaw)
	{
		float x = to.x - from.x, y = to.y - from.y, z = to.z - from.z;
		pitch = std::atan2(z, std::sqrt(x * x + y * y)) / kDegrees;
		yaw = std::atan2(x, y) / kDegrees;
	}

	inline Vec3 Mix(const Vec3& a, const Vec3& b, float t)
	{
		return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
	}

	//the point turned about the camera by a pitch and a yaw in degrees
	inline Vec3 Turned(const Vec3& camera, const Vec3& point, float pitch, float yaw)
	{
		if (pitch == 0 && yaw == 0) return point;
		float x = point.x - camera.x, y = point.y - camera.y, z = point.z - camera.z;
		float reach = std::sqrt(x * x + y * y + z * z);
		float nowPitch, nowYaw;
		Angles(camera, point, nowPitch, nowYaw);
		float p = std::fmax(-kPitchLimit, std::fmin(kPitchLimit, nowPitch + pitch)) * kDegrees, w = (nowYaw + yaw) * kDegrees;
		Vec3 turned = {camera.x + reach * std::sin(w) * std::cos(p), camera.y + reach * std::cos(w) * std::cos(p),
			camera.z + reach * std::sin(p)};
		return std::isfinite(turned.x) && std::isfinite(turned.y) && std::isfinite(turned.z) ? turned : point;
	}

	//degrees the sighting view looks off the mouse's line: what puts it on the clear point from the place on the orbit nearest
	//that point's height. placed gives the camera's height over the clear point and its distance across from it at an orbit
	//elevation, degrees over the pivot, low and high bound the orbit
	template<typename Placed> float Lead(float low, float high, Placed placed)
	{
		constexpr int kSteps = 48;
		float nearest = low, nearestOver = 0, nearestAcross = 1, last = low, lastOver = 0;
		for (int i = 0; i <= kSteps; i++) {
			float elevation = low + (high - low) * i / kSteps, over = 0, across = 0;
			placed(elevation, over, across);
			if (!std::isfinite(over) || !std::isfinite(across)) return 0;
			if (i && (over > 0) != (lastOver > 0)) return last + (elevation - last) * lastOver / (lastOver - over);
			if (!i || std::fabs(over) < std::fabs(nearestOver)) {
				nearest = elevation;
				nearestOver = over;
				nearestAcross = across;
			}
			last = elevation;
			lastOver = over;
		}
		return nearest + std::atan2(-nearestOver, std::fmax(nearestAcross, 1.0f)) / kDegrees;
	}

	//one camera pass: the look point for this frame. advance is true once a frame, blend is the share of the way the weight moves
	inline Vec3 Step(State& state, const Vec3& camera, const Vec3& mouse, const Vec3& ride, float lead, bool haveRide, bool sighting,
		bool advance, float blend)
	{
		if (advance) state.weight = haveRide ? state.weight + ((sighting ? 0.0f : 1.0f) - state.weight) * blend : 0;
		if (!haveRide) return mouse;
		return Mix(Turned(camera, mouse, std::isfinite(lead) ? lead : 0, 0), ride, state.weight);
	}
}
