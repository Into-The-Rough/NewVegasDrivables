#pragma once

#include <cmath>

namespace RotorDynamics
{
	constexpr float kIdleSpeed = 0.55f;
	constexpr float kReadySpeed = 0.95f;
	constexpr float kStartSeconds = 4.0f;
	constexpr float kStopSeconds = 6.0f;
	constexpr float kFullAngularSpeed = 36.0f;
	constexpr float kTau = 6.2831853f;

	enum Phase { kStopped, kStarting, kIdle, kFlight, kStopping };
	struct State
	{
		float speed = 0;
		float angle = 0;
		bool flight = false;
		Phase phase = kStopped;
	};
	struct Input
	{
		bool motor = false;
		bool climb = false;
		bool airborne = false;
		bool settled = false;
	};
	struct Output
	{
		float speed = 0;
		float angle = 0;
		float blur = 0;
		float gain = 0;
		float pitch = 0.35f;
		float vibration = 0;
		bool flight = false;
	};

	inline float Clamp(float x, float lo, float hi)
	{
		return x < lo ? lo : x > hi ? hi : x;
	}

	inline Output Present(const State& st)
	{
		Output out;
		out.speed = st.speed;
		out.angle = st.angle;
		out.flight = st.flight;
		float t = Clamp((st.speed - 0.55f) / 0.25f, 0, 1);
		out.blur = t * t * (3.0f - 2.0f * t);
		float audible = Clamp(st.speed / kIdleSpeed, 0, 1);
		out.gain = audible * audible;
		out.pitch = 0.35f + 0.65f * st.speed;
		out.vibration = 0.0007f * st.speed + 0.0012f * st.speed * (1.0f - st.speed);
		return out;
	}

	inline void Update(State& st, const Input& in, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.5f) return;
		if (in.airborne) st.flight = true;
		else if (in.settled && !in.climb) st.flight = false;
		float target = in.motor ? (st.flight || in.climb ? 1.0f : kIdleSpeed) : 0;
		float before = st.speed;
		float delta = dt / (target > before ? kStartSeconds : kStopSeconds);
		st.speed = target > before ? Clamp(before + delta, before, target)
			: Clamp(before - delta, target, before);
		if (in.motor && in.climb && st.speed >= kReadySpeed) st.flight = true;
		//trapezoidal integration keeps blade phase consistent across frame rates
		st.angle = std::fmod(st.angle + (before + st.speed) * 0.5f
			* kFullAngularSpeed * dt, kTau);
		st.phase = !in.motor ? (st.speed > 0 ? kStopping : kStopped)
			: st.speed < target ? kStarting : st.flight ? kFlight : kIdle;
	}
}
