#pragma once

#include <algorithm>
#include <cmath>

namespace ParkedTyre
{
	constexpr float kDeceleration = 2.0f;
	constexpr float kStopSpeed = .1f;
	constexpr float kStopAngularSpeed = .08f;
	constexpr float kRestSeconds = .5f;

	inline float Impulse(float velocity, float inverseMass, float supportImpulse,
		float cornerMass, float dt, float units, float grip)
	{
		if (!std::isfinite(velocity) || !std::isfinite(inverseMass)
			|| !std::isfinite(supportImpulse) || !std::isfinite(cornerMass)
			|| !std::isfinite(dt) || !std::isfinite(units) || !std::isfinite(grip)
			|| velocity >= 0 || inverseMass <= 0 || supportImpulse <= 0
			|| cornerMass <= 0 || dt <= 0 || dt > .1f || units <= 0 || grip <= 0) return 0;
		//native point effective mass limits the impulse before it can reverse the contact velocity
		return (std::min)(-velocity / inverseMass, (std::min)(supportImpulse * grip,
			cornerMass * kDeceleration * dt * units));
	}

	inline float Rest(float previous, float dt, float speed, float angularSpeed, bool supported)
	{
		if (!supported || !std::isfinite(previous) || !std::isfinite(dt)
			|| !std::isfinite(speed) || !std::isfinite(angularSpeed)
			|| previous < 0 || dt <= 0 || dt > .1f || speed < 0 || angularSpeed < 0
			|| speed >= kStopSpeed || angularSpeed >= kStopAngularSpeed) return 0;
		return (std::min)(previous + dt, kRestSeconds);
	}
}
