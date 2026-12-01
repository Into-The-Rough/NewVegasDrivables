#pragma once
#include "RecoveryPolicy.h"
#include <algorithm>
#include <cmath>

//only solid overlap, traffic and a missing floor rule a place out, everything else is a cost
namespace StuckRecovery {
	using RecoveryPolicy::Pose;

	enum class Kind : unsigned char {
		Seat,
		Trail,
		Ring
	};

	//costs are game units of extra distance
	constexpr float kTiltCost = 300.0f;
	constexpr float kRoughnessCost = 6.0f;
	constexpr float kOffNavmeshCost = 150.0f;
	constexpr float kDrivenCredit = 150.0f;
	//a spot this little cheaper does not displace an earlier, straighter one
	constexpr float kCostTie = 1.0f;
	constexpr float kHeadingSpread = 0.5236f;
	constexpr float kRadii[] = {70, 140, 210, 280, 420, 560, 760, 1000, 1300, 1650, 2000};
	constexpr unsigned kDirections = 12;
	constexpr unsigned kMaximumCandidates = 1 + 8 + sizeof(kRadii) / sizeof(kRadii[0]) * kDirections * 2;

	//a reseat helps only a car whose attitude or height is off the ground under it, never one on a hump
	constexpr float kSeatAttitude = 0.0872665f;
	constexpr float kSeatHeight = 6.0f;
	constexpr float kSeatCentreRise = 10.0f;

	//water deeper than a kerb over the floor is no place to leave a car
	constexpr float kMaximumWaterDepth = 18.0f;

	//how far a wheel can drop to find the ground, the spring droop where the profile has one
	template<class Profile>
	inline float WheelReach(const Profile& c)
	{
		float front = c.springDroopF >= 0 ? c.springDroopF : c.travelF;
		float rear = c.springDroopR >= 0 ? c.springDroopR : c.travelR;
		return (std::min)(front, rear);
	}

	inline bool SeatHelps(float upDot, float lift, float centreRise)
	{
		return std::isfinite(upDot) && std::isfinite(lift) && std::isfinite(centreRise)
			&& (upDot < std::cos(kSeatAttitude) || std::fabs(lift) > kSeatHeight)
			&& centreRise <= kSeatCentreRise;
	}

	struct Candidate {
		Pose at;
		Kind kind = Kind::Ring;
		unsigned index = 0;
		float prior = 0; //a lower bound on the cost
	};

	struct Fit {
		Pose target;
		float pitch = 0, roll = 0, roughness = 0;
		bool offNavmesh = false;
	};

	inline float HorizontalDistance(const Pose& a, const Pose& b)
	{
		return std::hypot(a.x - b.x, a.y - b.y);
	}

	inline float Cost(const Candidate& c, const Pose& source, const Fit& fit)
	{
		float cost = RecoveryPolicy::Distance(source, fit.target)
			+ kTiltCost * (std::max)(std::fabs(fit.pitch), std::fabs(fit.roll))
			+ kRoughnessCost * fit.roughness + (fit.offNavmesh ? kOffNavmeshCost : 0.0f);
		return c.kind == Kind::Trail ? cost - kDrivenCredit : cost;
	}

	inline float HeadingGap(float a, float b)
	{
		float d = std::fmod(std::fabs(a - b), 6.28318531f);
		return d > 3.14159265f ? 6.28318531f - d : d;
	}

	//queries: Floor(x, y, z&) the datum a ring spot is seated on, Avoided(pose) a recent recovery's spot
	template<class Queries>
	unsigned Gather(const Pose& source, float bottom, const RecoveryPolicy::State& state,
		Queries& query, Candidate* out)
	{
		if (!RecoveryPolicy::Finite(source) || !std::isfinite(bottom)) return 0;
		unsigned n = 0;
		if (!query.Avoided(source)) out[n++] = {source, Kind::Seat, 0, 0};
		for (unsigned i = 0; i < state.count && i < 8; ++i) {
			if (!RecoveryPolicy::UsableTrail(state, i)) continue;
			const Pose& at = state.trail[i].pose;
			float distance = HorizontalDistance(source, at);
			if (distance < RecoveryPolicy::kProgressDistance || query.Avoided(at)) continue;
			out[n++] = {at, Kind::Trail, i, distance - kDrivenCredit};
		}
		float fx = std::sin(source.yaw), fy = std::cos(source.yaw);
		for (float radius : kRadii)
			for (unsigned d = 0; d < kDirections; ++d) {
				//straight back first, the way a driver reverses off a snag
				float angle = 3.14159265f + d * (6.28318531f / kDirections);
				float s = std::sin(angle), c = std::cos(angle);
				float dx = fx * c + fy * s, dy = fy * c - fx * s;
				Pose at = {source.x + dx * radius, source.y + dy * radius, source.z, source.yaw};
				if (query.Avoided(at)) continue;
				float floor;
				if (query.Floor(at.x, at.y, floor) && std::isfinite(floor)) at.z = floor + 2 - bottom;
				out[n++] = {at, Kind::Ring, d, radius};
				float away = std::atan2(dx, dy);
				if (HeadingGap(away, source.yaw) > kHeadingSpread) {
					at.yaw = away;
					out[n++] = {at, Kind::Ring, d, radius};
				}
			}
		std::stable_sort(out, out + n, [](const Candidate& a, const Candidate& b) { return a.prior < b.prior; });
		return n;
	}

	struct Stats {
		unsigned candidates = 0, evaluated = 0, accepted = 0;
		float cost = 0;
	};

	//queries: Evaluate(candidate, fit&) the engine's seat and clearance proof
	template<class Queries>
	bool Choose(const Pose& source, const Candidate* candidates, unsigned count, Queries& query,
		Candidate& chosen, Fit& best, Stats& stats)
	{
		stats = {};
		stats.candidates = count;
		bool found = false;
		for (unsigned i = 0; i < count; ++i) {
			const Candidate& c = candidates[i];
			if (found && c.prior >= stats.cost - kCostTie) break;
			++stats.evaluated;
			Fit fit;
			if (!query.Evaluate(c, fit) || !RecoveryPolicy::Finite(fit.target)) continue;
			++stats.accepted;
			float cost = Cost(c, source, fit);
			if (!std::isfinite(cost) || (found && cost >= stats.cost - kCostTie)) continue;
			found = true;
			stats.cost = cost;
			chosen = c;
			best = fit;
		}
		return found;
	}
}
