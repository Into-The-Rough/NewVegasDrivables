#pragma once
#include <cmath>

namespace LookRecentrePolicy {
	constexpr float kStartOffset = 0.02f;
	constexpr float kSettleOffset = 0.00175f;
	constexpr float kDegrees = 0.01745329f;

	struct Tuning {
		float delay = 2.0f; //s of idle look input before the return
		float rate = 1.5f; //spring angular frequency, 1/s
		float maxRate = 90.0f * kDegrees; //rad/s
		float speedMin = 35.0f; //units/s, the spring is stopped at or below it
		float speedFull = 350.0f; //units/s, full rate at or above it
	};

	struct Stick {
		float deadzone = 0.15f;
		float release = 0.10f;
	};

	struct State {
		float idle = 0; //s since the last look input
		float closing = 0; //rad/s toward forward, in spring time
		bool stick = false;
		bool holdOpen = false;
		bool returning = false;
	};

	//pointer keeps the hold as it is, stick opens it, aim closes it
	enum class Input {
		None,
		Pointer,
		Stick,
		Aim
	};

	enum class Event {
		None,
		Started,
		Settled,
		Cancelled
	};

	inline bool Finite(float v) { return std::isfinite(v); }

	inline Tuning Sanitise(Tuning t)
	{
		Tuning d;
		if (!Finite(t.delay) || t.delay < 0) t.delay = d.delay;
		if (!Finite(t.rate) || t.rate <= 0) t.rate = d.rate;
		if (!Finite(t.maxRate) || t.maxRate <= 0) t.maxRate = d.maxRate;
		if (!Finite(t.speedMin) || t.speedMin < 0) t.speedMin = d.speedMin;
		if (!Finite(t.speedFull) || t.speedFull < t.speedMin) t.speedFull = t.speedMin;
		return t;
	}

	inline Stick Sanitise(Stick s)
	{
		Stick d;
		if (!Finite(s.deadzone) || s.deadzone < 0 || s.deadzone >= 1.0f) s.deadzone = d.deadzone;
		if (!Finite(s.release) || s.release < 0 || s.release > s.deadzone) s.release = s.deadzone;
		return s;
	}

	inline float StickMagnitude(float x, float y)
	{
		float m = std::fabs(x) > std::fabs(y) ? std::fabs(x) : std::fabs(y);
		return Finite(m) ? m : 0;
	}

	inline bool StickActive(bool active, float magnitude, const Stick& stick)
	{
		return magnitude > (active ? stick.release : stick.deadzone);
	}

	inline float SpeedScale(float speed, const Tuning& t)
	{
		speed = std::fabs(speed);
		if (!Finite(speed) || speed <= t.speedMin) return 0;
		if (t.speedFull <= t.speedMin || speed >= t.speedFull) return 1.0f;
		return (speed - t.speedMin) / (t.speedFull - t.speedMin);
	}

	inline bool Holding(const State& s, const Tuning& t) { return s.holdOpen && s.idle < t.delay; }

	//critically damped spring on the remaining angle, exact for any step length
	inline void Free(float& offset, float& closing, float w, float t)
	{
		float e = std::exp(-w * t);
		float lead = w * offset - closing;
		float r = (offset + lead * t) * e;
		float c = (closing + w * lead * t) * e;
		if (r <= 0) {
			r = 0;
			c = 0;
		}
		offset = r;
		closing = c;
	}

	inline float FreeClosing(float offset, float closing, float w, float t)
	{
		return (closing + w * (w * offset - closing) * t) * std::exp(-w * t);
	}

	//the cap holds while the spring still accelerates, so the glide ends at 2 cap / w
	inline void Close(float& offset, float& closing, float w, float cap, float t)
	{
		float release = 2.0f * cap / w;
		for (int pass = 0; pass < 4 && t > 0 && offset > 0; ++pass) {
			if (closing >= cap && offset > release) {
				float glide = (offset - release) / cap;
				if (t < glide) {
					offset -= cap * t;
					closing = cap;
					return;
				}
				offset = release;
				closing = cap;
				t -= glide;
				continue;
			}
			float lead = w * offset - closing;
			float peak = lead > 0 ? 1.0f / w - closing / (w * lead) : 0;
			float probe = peak < 0 ? 0 : peak > t ? t
												  : peak;
			if (probe > 0 && FreeClosing(offset, closing, w, probe) > cap) {
				float lo = 0, hi = probe;
				for (int i = 0; i < 32; ++i) {
					float mid = 0.5f * (lo + hi);
					if (FreeClosing(offset, closing, w, mid) > cap) hi = mid;
					else lo = mid;
				}
				Free(offset, closing, w, hi);
				closing = cap;
				t -= hi;
				continue;
			}
			Free(offset, closing, w, t);
			if (closing > cap) closing = cap;
			return;
		}
	}

	inline Event Advance(State& s, const Tuning& raw, Input input, bool allowed,
		float speed, float dt, float& yaw, float& pitch)
	{
		if (!Finite(dt) || dt <= 0) return Event::None;
		Tuning t = Sanitise(raw);
		if (input != Input::None) {
			Event e = s.returning ? Event::Cancelled : Event::None;
			s.idle = 0;
			s.closing = 0;
			s.returning = false;
			if (input == Input::Stick) s.holdOpen = true;
			else if (input == Input::Aim) s.holdOpen = false;
			return e;
		}
		if (!Finite(yaw) || !Finite(pitch)) return Event::None;
		s.idle += dt;
		if (!allowed) {
			Event e = s.returning ? Event::Cancelled : Event::None;
			s.closing = 0;
			s.returning = false;
			return e;
		}
		float offset = std::sqrt(yaw * yaw + pitch * pitch);
		Event e = Event::None;
		if (!s.returning) {
			if (s.idle < t.delay || offset <= kStartOffset) return Event::None;
			s.returning = true;
			s.closing = 0;
			e = Event::Started;
		}
		float remaining = offset;
		Close(remaining, s.closing, t.rate, t.maxRate, dt * SpeedScale(speed, t));
		if (remaining <= kSettleOffset && e != Event::Started) {
			remaining = 0;
			s.closing = 0;
			s.returning = false;
			e = Event::Settled;
		}
		float share = offset > 0 ? remaining / offset : 0;
		yaw *= share;
		pitch *= share;
		return e;
	}
}
