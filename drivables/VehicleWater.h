#pragma once

#include <cmath>
#include <cfloat>

namespace VehicleWater
{
	inline bool ValidWaterHeight(float height)
	{
		return std::isfinite(height) && height > -FLT_MAX * 0.5f
			&& height < FLT_MAX * 0.5f;
	}

	constexpr float kFloodFraction = 0.60f;
	constexpr float kRecoverFraction = 0.45f;
	constexpr float kDestroyFraction = 0.92f;
	constexpr float kFloodDelay = 0.50f;
	constexpr float kDestroyDelay = 1.50f;

	struct State
	{
		float floodTime = 0;
		float destroyTime = 0;
		bool flooded = false;
	};

	struct Result
	{
		bool floodStarted = false;
		bool recovered = false;
		bool destroy = false;
	};

	inline float SubmersionFraction(float waterZ, float worldMinZ,
		float worldMaxZ)
	{
		if (!std::isfinite(waterZ) || !std::isfinite(worldMinZ)
			|| !std::isfinite(worldMaxZ) || worldMaxZ - worldMinZ < 1.0f)
			return -1.0f;
		float fraction = (waterZ - worldMinZ) / (worldMaxZ - worldMinZ);
		if (fraction < 0) return 0;
		return fraction > 1.0f ? 1.0f : fraction;
	}

	inline bool WorldVerticalBounds(const short bounds[6], const float rotation[9],
		float translateZ, float scale, float& worldMinZ, float& worldMaxZ)
	{
		if (!bounds || !rotation || !std::isfinite(translateZ)
			|| !std::isfinite(scale) || scale <= 0.0001f)
			return false;
		float localMin[3] = { (float)bounds[0], (float)bounds[1], (float)bounds[2] };
		float localMax[3] = { (float)bounds[3], (float)bounds[4], (float)bounds[5] };
		for (int axis = 0; axis < 3; axis++)
			if (localMax[axis] <= localMin[axis]) return false;
		worldMinZ = INFINITY;
		worldMaxZ = -INFINITY;
		for (int corner = 0; corner < 8; corner++) {
			float x = (corner & 1) ? localMax[0] : localMin[0];
			float y = (corner & 2) ? localMax[1] : localMin[1];
			float z = (corner & 4) ? localMax[2] : localMin[2];
			float worldZ = translateZ + scale
				* (rotation[6] * x + rotation[7] * y + rotation[8] * z);
			if (!std::isfinite(worldZ)) return false;
			if (worldZ < worldMinZ) worldMinZ = worldZ;
			if (worldZ > worldMaxZ) worldMaxZ = worldZ;
		}
		return worldMaxZ - worldMinZ >= 1.0f;
	}

	inline void MarkFlooded(State& state)
	{
		state.flooded = true;
		state.floodTime = kFloodDelay;
	}

	inline Result Update(State& state, float fraction, float dt)
	{
		Result result;
		if (!std::isfinite(fraction) || fraction < 0 || fraction > 1.0f) {
			state.floodTime = 0;
			state.destroyTime = 0;
			return result;
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;

		if (state.flooded && fraction < kRecoverFraction) {
			state = State();
			result.recovered = true;
			return result;
		}
		if (!state.flooded) {
			if (fraction >= kFloodFraction) {
				state.floodTime += dt;
				if (state.floodTime >= kFloodDelay) {
					state.flooded = true;
					result.floodStarted = true;
				}
			}
			else state.floodTime = 0;
		}
		if (state.flooded && fraction >= kDestroyFraction) {
			state.destroyTime += dt;
			if (state.destroyTime >= kDestroyDelay) result.destroy = true;
		}
		else state.destroyTime = 0;
		return result;
	}
}
