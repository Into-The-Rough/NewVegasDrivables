#pragma once
#include "../drivables/LivingMount.h"
#include <algorithm>
#include <cmath>

//a living mount's rein is a rate of turn, not a lock: it asks for the turn that brings the heading round and is shed by the
//time it has, the mount winds that turn on and off itself
namespace ReinLaw {
	//the share of the hardest turn the mount could still shed before its heading comes round, the seconds taken over a small error
	constexpr float kShare = .7f, kSettle = 1.0f;
	//a turn's radians a second and seconds of release are read no higher than these
	constexpr float kMostRate = 10, kMostRelease = 10;

	//radians a second at full rein and the seconds that rate is shed over, zero for a ride steered by its wheels
	struct Turn {
		float rate = 0, release = 0;
	};

	inline bool Reined(const Turn& turn) { return turn.rate > 0 && turn.release > 0; }

	inline bool Valid(const Turn& turn)
	{
		return std::isfinite(turn.rate) && turn.rate >= 0 && turn.rate <= kMostRate && std::isfinite(turn.release) && turn.release >= 0
			&& turn.release <= kMostRelease;
	}

	//a ride's turn from its profile, degrees a second at full rein and the seconds to shed it, none for a ride on wheels
	inline Turn Mount(bool living, float rateDegrees, float release)
	{
		if (!living) return {};
		return {std::fmin(rateDegrees * .0174532925f, kMostRate), std::fmin(release > 0 ? release : LivingMount::kDefaultTurnRelease, kMostRelease)};
	}

	//radians a second the arc from a body moving at that many units a second to an aim that far off and that far round asks
	inline float Arc(float speed, float error, float reach)
	{
		return reach > 1 ? std::fabs(speed) * 2 * std::fabs(std::sin(error)) / reach : 0;
	}

	//the rein for a heading error in radians, positive turning right, arc the rate of turn its way to its aim asks at its pace
	inline float Steer(const Turn& turn, float error, float arc = 0)
	{
		const float shed = std::sqrt(2 * turn.rate / turn.release * std::fabs(error)) * kShare;
		const float asked = (std::max)(std::fabs(error) / kSettle, arc);
		return (std::min)((std::min)(asked, shed) / turn.rate, 1.0f) * (error < 0 ? -1.0f : 1.0f);
	}
}
