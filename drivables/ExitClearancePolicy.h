#pragma once

#include <cmath>
#include <cstdint>

namespace Drivables::ExitClearancePolicy {
	constexpr float kCapsuleRadius = 30.0f;
	//the heights over the ride's origin the path from it to a spot is checked at
	constexpr float kWaist = 60.0f;
	constexpr float kHead = 110.0f;
	//ground is looked for from waist height down to kColumnDrop under the ride's origin, then kHeadroom up from it must be free
	constexpr float kColumnDrop = 150.0f;
	constexpr float kRoofStart = 5.0f;
	constexpr float kHeadroom = 120.0f;
	constexpr float kStandLift = 20.0f;
	constexpr float kBehindMargin = 40.0f;
	constexpr float kAboveReach = 300.0f;
	//how long after an exit, how long pushing without going anywhere, and what counts as going nowhere
	constexpr float kWatchSeconds = 8.0f;
	constexpr float kStuckSeconds = 1.0f;
	constexpr float kStuckTravel = 6.0f;

	enum Spot : std::uint8_t {
		kPreferred,
		kOtherSide,
		kBehind,
		kAbove,
		kSpotCount
	};

	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	inline const char* SpotName(Spot spot)
	{
		return spot == kPreferred ? "preferred" : spot == kOtherSide ? "other side"
			: spot == kBehind                                        ? "behind"
																	 : "on top";
	}

	//the other side mirrors the preferred spot's sideways reach, behind clears the ride's own bound
	inline Vec SpotAt(Spot spot, const Vec& ride, const Vec& preferred, float heading, float boundRadius)
	{
		if (spot == kPreferred) return preferred;
		const float fx = std::sin(heading), fy = std::cos(heading);
		const float lx = std::sin(heading - 1.57079633f), ly = std::cos(heading - 1.57079633f);
		const float dx = preferred.x - ride.x, dy = preferred.y - ride.y;
		const float side = std::fabs(dx * lx + dy * ly);
		if (spot == kOtherSide) {
			const float sign = dx * lx + dy * ly >= 0 ? -1.0f : 1.0f;
			return {ride.x + lx * side * sign, ride.y + ly * side * sign, preferred.z};
		}
		if (spot == kBehind) {
			float back = boundRadius + kBehindMargin;
			if (!(back > side)) back = side;
			return {ride.x - fx * back, ride.y - fy * back, preferred.z};
		}
		return {ride.x, ride.y, ride.z};
	}

	//ground under the spot in reach and nothing over it within a standing body's height
	inline bool StandingRoom(bool ground, float groundZ, float bottom, bool roof, float& stand)
	{
		if (!ground || roof || !std::isfinite(groundZ) || groundZ < bottom) return false;
		stand = groundZ + kStandLift;
		return true;
	}

	//on top of the ride: its own top in reach under kAboveReach with a body's height free over it
	inline bool StandingOnTop(float top, float bottom, bool hit, float hitZ, float& stand)
	{
		if (!hit || !std::isfinite(hitZ) || hitZ < bottom || hitZ + kHeadroom > top) return false;
		stand = hitZ + kStandLift;
		return true;
	}

	struct Watch {
		bool active = false;
		float age = 0, still = 0;
		float x = 0, y = 0;
	};

	inline void Begin(Watch& w, float x, float y)
	{
		w = Watch();
		w.active = true;
		w.x = x;
		w.y = y;
	}

	//true once when the player has pushed to move for kStuckSeconds without going anywhere, a knockdown pauses it
	inline bool Step(Watch& w, float dt, float x, float y, bool intent, bool knocked)
	{
		if (!w.active || !std::isfinite(dt) || dt <= 0) return false;
		w.age += dt;
		if (w.age > kWatchSeconds) {
			w.active = false;
			return false;
		}
		const float dx = x - w.x, dy = y - w.y;
		if (knocked || !intent || !(dx * dx + dy * dy <= kStuckTravel * kStuckTravel)) {
			w.still = 0;
			w.x = x;
			w.y = y;
			return false;
		}
		w.still += dt;
		if (w.still < kStuckSeconds) return false;
		w.active = false;
		return true;
	}
}
