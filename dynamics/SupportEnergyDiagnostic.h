#pragma once
#include <cmath>

namespace SupportEnergyDiagnostic
{
	struct Sample
	{
		double mass = 0, linear = 0, rotational = 0;
		float position[3] = {}, velocity[3] = {}, angular[3] = {}, gravity[3] = {};
		float origin[3] = {}, axes[3][3] = {};
	};

	inline void Kinetic(Sample& sample, const float inertia[3][4])
	{
		sample.linear = sample.rotational = 0;
		for (int i = 0; i < 3; i++) {
			sample.linear += 0.5 * sample.mass * sample.velocity[i] * sample.velocity[i];
			for (int j = 0; j < 3; j++)
				sample.rotational += 0.5 * sample.angular[i] * inertia[j][i] * sample.angular[j];
		}
	}

	inline bool Valid(const Sample& sample)
	{
		if (!std::isfinite(sample.mass) || sample.mass <= 0 || !std::isfinite(sample.linear)
			|| !std::isfinite(sample.rotational) || sample.rotational < 0) return false;
		for (int i = 0; i < 3; i++)
			if (!std::isfinite(sample.position[i]) || !std::isfinite(sample.velocity[i])
				|| !std::isfinite(sample.angular[i]) || !std::isfinite(sample.gravity[i])) return false;
		return true;
	}

	inline bool Comparable(const Sample& a, const Sample& b)
	{
		if (a.mass != b.mass) return false;
		for (int i = 0; i < 3; i++) if (a.gravity[i] != b.gravity[i]) return false;
		return true;
	}

	struct Change
	{
		double kinetic = 0, gravity = 0, remainder = 0;
	};

	inline Change Difference(const Sample& before, const Sample& after)
	{
		Change result;
		result.kinetic = after.linear - before.linear + after.rotational - before.rotational;
		for (int i = 0; i < 3; i++)
			result.gravity += before.mass * before.gravity[i]
				* (double(after.position[i]) - before.position[i]);
		result.remainder = result.kinetic - result.gravity;
		return result;
	}
}
