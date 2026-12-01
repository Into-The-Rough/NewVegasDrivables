#pragma once

#include <cmath>

namespace CycleCadence {
	constexpr float kTurn = 6.283185307f;
	constexpr float kCrankAtTop = -2.2769282f;
	constexpr float kCoastSeconds = .24f;

	inline float CoastTravel(float rate, float elapsed)
	{
		if (!std::isfinite(elapsed) || elapsed <= 0) return 0;
		float u = elapsed / kCoastSeconds;
		if (u > 1) u = 1;
		return rate * kCoastSeconds * (u - u * u * u + .5f * u * u * u * u);
	}

	//a freewheeling rider's legs stop with the crank
	inline float Coast(float rpm, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || !std::isfinite(rpm)) return rpm;
		return rpm * std::exp(-dt * 3.0f / kCoastSeconds);
	}

	inline float Phase(float value)
	{
		if (!std::isfinite(value)) return 0;
		return value - std::floor(value);
	}

	inline float Advance(float rpm, float demand, bool sprint, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return rpm;
		if (!std::isfinite(demand)) demand = 60;
		float minimum = sprint ? 75.0f : 35.0f;
		float maximum = sprint ? 120.0f : 105.0f;
		if (demand < minimum) demand = minimum;
		else if (demand > maximum) demand = maximum;
		if (!std::isfinite(rpm) || rpm < 1) rpm = minimum;
		return rpm + (demand - rpm) * (1.0f - std::exp(-dt / 0.22f));
	}
}
