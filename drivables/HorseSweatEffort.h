#pragma once
#include <algorithm>
#include <cmath>

namespace HorseSweatEffort
{
	inline float FromSpeed(float speed, float trot, float canter, float top)
	{
		if (!std::isfinite(speed) || !std::isfinite(trot) || !std::isfinite(canter)
			|| !std::isfinite(top) || trot <= 0 || top <= trot || speed <= trot) return 0;
		if (canter <= trot || canter >= top) canter = trot + (top - trot) * .5f;
		if (speed <= canter) return .35f * (speed - trot) / (canter - trot);
		return (std::min)(1.0f, .35f + .65f * (speed - canter) / (top - canter));
	}
}
