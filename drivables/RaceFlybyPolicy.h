#pragma once

#include <cmath>

namespace Drivables::RaceFlyby
{
	struct Vec { float x = 0, y = 0, z = 0; };

	struct Shot
	{
		Vec position, target;
		float weight = 0;
		bool done = true;
	};

	//game units and seconds
	constexpr float kSeconds = 5.5f;
	constexpr float kSweepShare = 0.62f;
	constexpr float kHandoffSeconds = 1.1f;
	constexpr float kLeadIn = 520.0f, kTail = 320.0f;
	constexpr float kSideClearance = 360.0f;
	constexpr float kSweepHeight = 95.0f, kLookHeight = 55.0f, kLookAhead = 160.0f;
	constexpr float kChaseBack = 470.0f, kChaseHeight = 190.0f, kChaseLook = 650.0f;

	inline float Smooth(float u)
	{
		u = u < 0 ? 0 : u > 1 ? 1 : u;
		return u * u * (3 - 2 * u);
	}

	inline Vec Mix(const Vec& a, const Vec& b, float u)
	{
		return { a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u };
	}

	//a side-on dolly from the front of the grid to the back, then a swing onto the player's
	//chase position that hands over to the live chase camera by weight
	inline Shot Evaluate(const Vec* grid, unsigned count, unsigned player, Vec forward, float sideSign, float t)
	{
		Shot shot;
		if (!grid || !count || player >= count || !(t >= 0) || t >= kSeconds) return shot;
		float flat = std::sqrt(forward.x * forward.x + forward.y * forward.y);
		if (!std::isfinite(flat) || flat < 1e-4f) return shot;
		Vec f = { forward.x / flat, forward.y / flat, 0 };
		float sign = sideSign < 0 ? -1.0f : 1.0f;
		Vec side = { f.y * sign, -f.x * sign, 0 };
		const Vec& anchor = grid[player];
		float front = 0, back = 0, outer = 0, floorZ = anchor.z;
		for (unsigned i = 0; i < count; i++) {
			float dx = grid[i].x - anchor.x, dy = grid[i].y - anchor.y;
			float along = dx * f.x + dy * f.y, across = dx * side.x + dy * side.y;
			if (!std::isfinite(along) || !std::isfinite(across)) return shot;
			if (along > front) front = along;
			if (along < back) back = along;
			if (across > outer) outer = across;
			if (grid[i].z < floorZ) floorZ = grid[i].z;
		}
		auto at = [&](float along, float across, float z) {
			return Vec{ anchor.x + f.x * along + side.x * across, anchor.y + f.y * along + side.y * across, z };
		};
		float sweepEnd = kSeconds * kSweepShare;
		float lane = outer + kSideClearance;
		Vec chase = at(-kChaseBack, 0, anchor.z + kChaseHeight);
		Vec chaseLook = at(kChaseLook, 0, anchor.z + kLookHeight);
		if (t < sweepEnd) {
			float along = front + kLeadIn + (back - kTail - front - kLeadIn) * Smooth(t / sweepEnd);
			shot.position = at(along, lane, floorZ + kSweepHeight);
			shot.target = at(along + kLookAhead, outer * 0.5f, floorZ + kLookHeight);
		}
		else {
			float u = Smooth((t - sweepEnd) / (kSeconds - sweepEnd));
			Vec sweepPosition = at(back - kTail, lane, floorZ + kSweepHeight);
			Vec sweepTarget = at(back - kTail + kLookAhead, outer * 0.5f, floorZ + kLookHeight);
			shot.position = Mix(sweepPosition, chase, u);
			shot.target = Mix(sweepTarget, chaseLook, u);
		}
		float left = kSeconds - t;
		shot.weight = left < kHandoffSeconds ? Smooth(left / kHandoffSeconds) : 1.0f;
		shot.done = false;
		return shot;
	}
}
