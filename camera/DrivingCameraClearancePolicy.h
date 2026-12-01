#pragma once
#include <cmath>

namespace Drivables::DrivingCameraClearancePolicy
{
	constexpr float kClearDwell = 0.15f;
	constexpr float kRecoverySpeed = 180.0f;
	constexpr float kSurfaceMargin = 1.0f;

	inline float NearPlaneRadius(float left, float right, float top, float bottom,
		float nearDistance, bool orthographic)
	{
		if (!std::isfinite(left) || !std::isfinite(right) || !std::isfinite(top)
			|| !std::isfinite(bottom) || !std::isfinite(nearDistance)
			|| nearDistance <= 0 || left >= right || bottom >= top) return -1;
		float x = std::fmax(std::fabs(left), std::fabs(right));
		float y = std::fmax(std::fabs(top), std::fabs(bottom));
		if (!orthographic) { x *= nearDistance; y *= nearDistance; }
		//the sphere encloses every near-plane corner and the eye, at any camera rotation
		return std::sqrt(x * x + y * y + nearDistance * nearDistance);
	}

	struct State
	{
		unsigned owner = 0, frame = 0;
		float distance = 0, clearTime = 0;
		bool valid = false, constrained = false;
	};

	inline float Advance(State& state, unsigned owner, unsigned frame, float dt,
		float desiredDistance, float safeDistance, bool complete, bool obstruction)
	{
		if (!owner || !std::isfinite(desiredDistance) || desiredDistance < 0
			|| !std::isfinite(safeDistance) || safeDistance < 0) {
			state = {};
			return desiredDistance;
		}
		if (state.owner != owner) state = {};
		bool newFrame = !state.valid || frame != state.frame;
		float elapsed = newFrame && std::isfinite(dt) && dt > 0 && dt <= 0.2f ? dt : 0;
		state.owner = owner;
		state.frame = frame;
		if (!complete) {
			state.clearTime = 0;
			return state.valid ? std::fmin(state.distance, desiredDistance) : desiredDistance;
		}
		safeDistance = std::fmin(safeDistance, desiredDistance);
		if (!state.valid) {
			state.distance = safeDistance;
			state.clearTime = 0;
			state.valid = true;
			state.constrained = obstruction;
		}
		else if (safeDistance < state.distance) {
			state.distance = safeDistance;
			state.clearTime = 0;
			state.constrained = true;
		}
		else if (!state.constrained && !obstruction) state.distance = safeDistance;
		else {
			state.constrained = true;
			state.clearTime = obstruction ? 0 : std::fmin(kClearDwell, state.clearTime + elapsed);
			if (state.clearTime >= kClearDwell)
				state.distance = std::fmin(safeDistance, state.distance + kRecoverySpeed * elapsed);
			if (!obstruction && state.distance >= desiredDistance) state.constrained = false;
		}
		return state.distance;
	}
}
