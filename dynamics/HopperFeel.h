#pragma once

#include <cmath>

//the hopper's visible life: the ball squashes and stretches, tips along its flight,
//and the rider lags the ball on every launch and landing
namespace HopperFeel {
	struct Spring {
		float position = 0, velocity = 0;
	};

	struct State {
		Spring squash; //ball height scale minus one
		Spring seat; //rider sink in game units, negative is down
		Spring lean; //rider pitch in radians, positive leans back
		float tilt = 0; //ball pitch in flight, radians, positive tips the top along the travel
	};

	constexpr float kTau = 6.2831853f;
	constexpr float kSquashFrequency = 7.0f;
	constexpr float kSquashDamping = 0.22f;
	constexpr float kSquashPerSpeed = 0.045f;
	constexpr float kSquashMax = 0.30f;
	constexpr float kStretchPerSpeed = 0.04f;
	constexpr float kStretchMax = 0.18f;
	constexpr float kScaleFloor = 0.6f;
	constexpr float kScaleCeiling = 1.3f;
	constexpr float kSeatFrequency = 2.4f;
	constexpr float kSeatDamping = 0.28f;
	constexpr float kSeatSinkPerSpeed = 1.6f;
	constexpr float kSeatLaunchSink = 0.9f;
	constexpr float kSeatMax = 9.0f;
	constexpr float kLeanFrequency = 1.6f;
	constexpr float kLeanDamping = 0.3f;
	constexpr float kLeanPerDeltaV = 0.03f;
	constexpr float kLeanMax = 0.16f;
	constexpr float kTiltPerSpeed = 0.035f;
	constexpr float kTiltMax = 0.22f;
	constexpr float kTiltRate = 5.0f;

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	inline float Approach(float value, float target, float step)
	{
		if (value < target) return value + step < target ? value + step : target;
		return value - step > target ? value - step : target;
	}

	inline void Step(Spring& spring, float dt, float frequency, float zeta)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		float omega = frequency * kTau;
		float decay = omega * zeta, ringing = omega * std::sqrt(1 - zeta * zeta);
		float sine = std::sin(ringing * dt), cosine = std::cos(ringing * dt);
		float envelope = std::exp(-decay * dt);
		float p = spring.position, v = spring.velocity;
		spring.position = envelope * (p * cosine + (v + decay * p) * sine / ringing);
		spring.velocity = envelope * (v * cosine - (decay * v + omega * omega * p) * sine / ringing);
		if (!std::isfinite(spring.position) || !std::isfinite(spring.velocity))
			spring = Spring();
	}

	//a velocity kick that rings to about the amplitude on a lightly damped spring
	inline void Kick(Spring& spring, float amplitude, float frequency)
	{
		if (!std::isfinite(amplitude)) return;
		spring.velocity += amplitude * frequency * kTau;
	}

	inline void Touchdown(State& state, float speed)
	{
		speed = std::isfinite(speed) ? std::fabs(speed) : 0;
		Kick(state.squash, -Clamp(speed * kSquashPerSpeed, 0, kSquashMax), kSquashFrequency);
		Kick(state.seat, -Clamp(speed * kSeatSinkPerSpeed, 0, kSeatMax), kSeatFrequency);
	}

	inline void Launch(State& state, float speed)
	{
		speed = std::isfinite(speed) ? std::fabs(speed) : 0;
		Kick(state.squash, Clamp(speed * kStretchPerSpeed, 0, kStretchMax), kSquashFrequency);
		Kick(state.seat, -Clamp(speed * kSeatLaunchSink, 0, kSeatMax), kSeatFrequency);
	}

	//a forward kick throws the rider back, a reverse kick forward
	inline void Thrown(State& state, float deltaV)
	{
		if (!std::isfinite(deltaV)) return;
		Kick(state.lean, Clamp(deltaV * kLeanPerDeltaV, -kLeanMax, kLeanMax), kLeanFrequency);
	}

	inline void Update(State& state, float dt, bool airborne, float planarSpeed)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		dt = Clamp(dt, 0, 0.1f);
		Step(state.squash, dt, kSquashFrequency, kSquashDamping);
		Step(state.seat, dt, kSeatFrequency, kSeatDamping);
		Step(state.lean, dt, kLeanFrequency, kLeanDamping);
		state.squash.position = Clamp(state.squash.position, kScaleFloor - 1.0f, kScaleCeiling - 1.0f);
		state.seat.position = Clamp(state.seat.position, -kSeatMax, kSeatMax);
		state.lean.position = Clamp(state.lean.position, -kLeanMax, kLeanMax);
		float target = airborne && std::isfinite(planarSpeed)
			? Clamp(std::fabs(planarSpeed) * kTiltPerSpeed, 0, kTiltMax)
			: 0;
		state.tilt = Approach(state.tilt, target, kTiltRate * dt);
	}

	inline float HeightScale(const State& state)
	{
		return Clamp(1.0f + state.squash.position, kScaleFloor, kScaleCeiling);
	}

	inline float WidthScale(float heightScale)
	{
		return heightScale > 0 ? 1.0f / std::sqrt(heightScale) : 1.0f;
	}

	//row major 3x3 helpers, out = a * b and out = transpose(a) * b
	inline void Multiply(const float a[9], const float b[9], float out[9])
	{
		float r[9];
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++)
				r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[j + 3] + a[i * 3 + 2] * b[j + 6];
		for (int i = 0; i < 9; i++) out[i] = r[i];
	}

	inline void MultiplyTransposed(const float a[9], const float b[9], float out[9])
	{
		float r[9];
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++)
				r[i * 3 + j] = a[i] * b[j] + a[i + 3] * b[j + 3] + a[i + 6] * b[j + 6];
		for (int i = 0; i < 9; i++) out[i] = r[i];
	}

	//rotation that tips the top of an upright body along the planar direction
	inline bool TiltMatrix(float tilt, float dirX, float dirY, float out[9])
	{
		float length = std::sqrt(dirX * dirX + dirY * dirY);
		if (!std::isfinite(tilt) || !std::isfinite(length) || length < 1e-4f || tilt == 0) {
			for (int i = 0; i < 9; i++) out[i] = (i % 4 == 0) ? 1.0f : 0;
			return false;
		}
		float ax = -dirY / length, ay = dirX / length;
		float c = std::cos(tilt), s = std::sin(tilt), k = 1 - c;
		out[0] = c + ax * ax * k;
		out[1] = ax * ay * k;
		out[2] = ay * s;
		out[3] = ax * ay * k;
		out[4] = c + ay * ay * k;
		out[5] = -ax * s;
		out[6] = -ay * s;
		out[7] = ax * s;
		out[8] = c;
		return true;
	}

	//lean becomes rootRotate^T * tilt * rootRotate * lean, the tilt is applied in the world
	inline void TiltLean(const float rootRotate[9], float tilt, float dirX, float dirY, float lean[9])
	{
		float world[9], bridged[9], local[9];
		if (!TiltMatrix(tilt, dirX, dirY, world)) return;
		Multiply(world, rootRotate, bridged);
		MultiplyTransposed(rootRotate, bridged, local);
		Multiply(local, lean, lean);
	}

	//the ball squashes along its own height and widens to keep its volume
	inline void SquashMatrix(float heightScale, const float rest[9], float out[9])
	{
		float width = WidthScale(heightScale);
		for (int j = 0; j < 3; j++) {
			out[j] = rest[j] * width;
			out[3 + j] = rest[3 + j] * width;
			out[6 + j] = rest[6 + j] * heightScale;
		}
	}
}
