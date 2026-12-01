#pragma once

#include <cmath>
#include <cstdint>

namespace CarAnimPolicy
{
	enum State : std::uint8_t
	{
		kSNone, kSIdle,
		kSSteerLStart, kSSteerLLoop, kSSteerLEnd,
		kSSteerRStart, kSSteerRLoop, kSSteerREnd,
		kSReverseStart, kSReverseLoop, kSReverseEnd,
		kSBrake, kSIgnition, kSGear, kSRadio, kSHorn
	};

	enum Group : std::uint8_t
	{
		kGIdle,
		kGSteerLStart, kGSteerLLoop, kGSteerLEnd,
		kGSteerRStart, kGSteerRLoop, kGSteerREnd,
		kGReverseStart, kGReverseLoop, kGReverseEnd,
		kGBrake, kGIgnition, kGGear, kGRadio, kGHorn,
		kGroupCount
	};

	enum Event : std::uint8_t
	{
		kEventIgnition = 1 << 0,
		kEventBrake = 1 << 1,
		kEventGear = 1 << 2,
		kEventHorn = 1 << 3,
		kEventRadio = 1 << 4
	};

	enum Mode : std::uint8_t
	{
		kMIdle, kMLeft, kMRight, kMReverse
	};

	struct Signals
	{
		float speedMS = 0;
		float steer = 0;
		float brake = 0;
		bool reverse = false;
		bool reverseGear = false;
		bool igniting = false;
	};

	struct Available
	{
		bool group[kGroupCount] = {};
	};

	struct Machine
	{
		std::uint8_t state = kSNone;
		std::uint8_t finished = kSNone;
		std::uint8_t pending = 0;
		float stateTime = 0;
		float steerSmooth = 0;
		bool brakeLatched = false;
		bool ignitionLatched = false;
	};

	struct Decision
	{
		bool request = false;
		bool interrupt = false;
		std::uint8_t state = kSNone;
		std::uint8_t group = kGIdle;
	};

	inline void Advance(Machine& m, float dt)
	{
		if (std::isfinite(dt) && dt >= 0) m.stateTime += dt;
	}

	inline Decision Request(Machine& m, std::uint8_t state, std::uint8_t group)
	{
		Decision d;
		d.request = true;
		d.state = state;
		d.group = group;
		m.state = state;
		m.finished = kSNone;
		m.stateTime = 0;
		return d;
	}

	inline void Finish(Machine& m)
	{
		m.finished = m.state;
		m.state = kSNone;
		m.stateTime = 0;
	}

	inline void NotifyGear(Machine& m) { m.pending |= kEventGear; }
	inline void NotifyRadio(Machine& m) { m.pending |= kEventRadio; }
	inline void NotifyHorn(Machine& m) { m.pending |= kEventHorn; }

	inline bool HandoffDue(float sample, float begin, float end)
	{
		if (!std::isfinite(sample) || !std::isfinite(begin) || !std::isfinite(end)
			|| end <= begin || sample < begin) return false;
		float lead = std::fmin(0.10f, (end - begin) * 0.15f);
		return sample >= end - lead;
	}

	inline bool IsOneShot(std::uint8_t state)
	{
		return state != kSNone && state != kSIdle
			&& state != kSSteerLLoop && state != kSSteerRLoop
			&& state != kSReverseLoop;
	}

	inline Mode StateMode(std::uint8_t state)
	{
		if (state == kSSteerLStart || state == kSSteerLLoop || state == kSSteerLEnd)
			return kMLeft;
		if (state == kSSteerRStart || state == kSSteerRLoop || state == kSSteerREnd)
			return kMRight;
		if (state == kSReverseStart || state == kSReverseLoop || state == kSReverseEnd)
			return kMReverse;
		return kMIdle;
	}

	inline bool ModeAvailable(Mode mode, const Available& have)
	{
		switch (mode) {
		case kMLeft: return have.group[kGSteerLStart] || have.group[kGSteerLLoop];
		case kMRight: return have.group[kGSteerRStart] || have.group[kGSteerRLoop];
		case kMReverse: return have.group[kGReverseStart] || have.group[kGReverseLoop];
		default: return have.group[kGIdle];
		}
	}

	inline Decision RequestMode(Machine& m, Mode mode, const Available& have)
	{
		switch (mode) {
		case kMLeft:
			if (have.group[kGSteerLStart])
				return Request(m, kSSteerLStart, kGSteerLStart);
			if (have.group[kGSteerLLoop])
				return Request(m, kSSteerLLoop, kGSteerLLoop);
			break;
		case kMRight:
			if (have.group[kGSteerRStart])
				return Request(m, kSSteerRStart, kGSteerRStart);
			if (have.group[kGSteerRLoop])
				return Request(m, kSSteerRLoop, kGSteerRLoop);
			break;
		case kMReverse:
			if (have.group[kGReverseLoop])
				return Request(m, kSReverseLoop, kGReverseLoop);
			if (have.group[kGReverseStart])
				return Request(m, kSReverseStart, kGReverseStart);
			break;
		default:
			if (have.group[kGIdle]) return Request(m, kSIdle, kGIdle);
			break;
		}
		return Decision();
	}

	inline Decision RequestEnd(Machine& m, Mode mode, const Available& have)
	{
		if (mode == kMLeft && have.group[kGSteerLEnd])
			return Request(m, kSSteerLEnd, kGSteerLEnd);
		if (mode == kMRight && have.group[kGSteerREnd])
			return Request(m, kSSteerREnd, kGSteerREnd);
		if (mode == kMReverse && have.group[kGReverseEnd])
			return Request(m, kSReverseEnd, kGReverseEnd);
		return Decision();
	}

	inline bool PeekEvent(Machine& m, const Available& have, std::uint8_t& bit,
		std::uint8_t& state, std::uint8_t& group)
	{
		const std::uint8_t bits[] = {
			kEventIgnition, kEventBrake, kEventGear, kEventHorn, kEventRadio
		};
		const std::uint8_t states[] = {
			kSIgnition, kSBrake, kSGear, kSHorn, kSRadio
		};
		const std::uint8_t groups[] = {
			kGIgnition, kGBrake, kGGear, kGHorn, kGRadio
		};
		for (unsigned i = 0; i < sizeof(bits) / sizeof(bits[0]); i++) {
			if (!(m.pending & bits[i])) continue;
			if (!have.group[groups[i]]) {
				m.pending &= ~bits[i];
				continue;
			}
			bit = bits[i];
			state = states[i];
			group = groups[i];
			return true;
		}
		return false;
	}

	inline Decision Step(Machine& m, const Signals& in, float dt,
		const Available& have)
	{
		Decision none;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		float steer = std::isfinite(in.steer) ? in.steer : 0;
		if (steer < -1.0f) steer = -1.0f;
		else if (steer > 1.0f) steer = 1.0f;
		float k = dt * 7.0f;
		if (k > 1.0f) k = 1.0f;
		m.steerSmooth += (steer - m.steerSmooth) * k;

		float speed = std::isfinite(in.speedMS) ? std::fabs(in.speedMS) : 0;
		float brake = std::isfinite(in.brake) ? in.brake : 0;
		bool hardBrake = brake > 0.72f && speed > 3.0f;
		if (hardBrake && !m.brakeLatched) m.pending |= kEventBrake;
		if (brake < 0.25f || speed < 1.0f) m.brakeLatched = false;
		else if (hardBrake) m.brakeLatched = true;
		if (in.igniting && !m.ignitionLatched) m.pending |= kEventIgnition;
		m.ignitionLatched = in.igniting;

		Mode desired = kMIdle;
		if (in.reverse && in.reverseGear)
			desired = kMReverse;
		else {
			float leftThreshold = m.state == kSSteerLLoop ? 0.16f : 0.32f;
			float rightThreshold = m.state == kSSteerRLoop ? 0.16f : 0.32f;
			if (m.steerSmooth < -leftThreshold) desired = kMLeft;
			else if (m.steerSmooth > rightThreshold) desired = kMRight;
		}
		if (!ModeAvailable(desired, have)) desired = kMIdle;
		if (desired == kMReverse) m.pending &= ~kEventGear;
		if (m.state == kSReverseLoop && desired != kMReverse) {
			m.pending &= ~kEventGear;
			Decision d = RequestMode(m, desired, have);
			d.interrupt = d.request;
			return d;
		}

		if (IsOneShot(m.state)) {
			if (m.state == kSGear && desired == kMReverse) {
				Decision d = RequestMode(m, desired, have);
				d.interrupt = d.request;
				return d;
			}
			return none;
		}

		std::uint8_t eventBit = 0, eventState = 0, eventGroup = 0;
		if (PeekEvent(m, have, eventBit, eventState, eventGroup)) {
			Mode parked = StateMode(m.state);
			if (parked == kMIdle && (m.finished == kSSteerLStart
				|| m.finished == kSSteerRStart || m.finished == kSReverseStart))
				parked = StateMode(m.finished);
			if (parked != kMIdle) {
				Decision end = RequestEnd(m, parked, have);
				if (end.request) return end;
			}
			m.pending &= ~eventBit;
			return Request(m, eventState, eventGroup);
		}

		std::uint8_t finished = m.finished;
		m.finished = kSNone;
		Mode finishedMode = StateMode(finished);
		bool finishedStart = finished == kSSteerLStart || finished == kSSteerRStart
			|| finished == kSReverseStart;
		if (finishedStart) {
			if (desired == finishedMode) {
				if (desired == kMLeft && have.group[kGSteerLLoop])
					return Request(m, kSSteerLLoop, kGSteerLLoop);
				if (desired == kMRight && have.group[kGSteerRLoop])
					return Request(m, kSSteerRLoop, kGSteerRLoop);
				if (desired == kMReverse && have.group[kGReverseLoop])
					return Request(m, kSReverseLoop, kGReverseLoop);
			}
			Decision end = RequestEnd(m, finishedMode, have);
			if (end.request) return end;
		}

		Mode current = StateMode(m.state);
		if (current != kMIdle && current != desired) {
			Decision end = RequestEnd(m, current, have);
			if (end.request) return end;
			m.state = kSNone;
		}
		if (m.state == kSIdle && desired == kMIdle) return none;
		if (current == desired && current != kMIdle) return none;
		return RequestMode(m, desired, have);
	}
}
