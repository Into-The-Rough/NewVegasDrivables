#pragma once
#include <cmath>
#include <cstdint>

//stunts a double tap of a flying key asks a stunt plane for, flown on the rate law and handed back level
namespace PlaneStunts
{
	constexpr float kPi = 3.14159265358979323846f;
	enum class Kind : uint8_t { None, RollLeft, RollRight, Loop, Immelmann };
	//the second press must come this soon after the first, a held key never repeats
	constexpr float kDoubleTap = .3f;
	//left, right, forward, back
	constexpr unsigned kKeys = 4;
	struct Taps { float since[kKeys] = {9, 9, 9, 9}; bool held[kKeys] = {}; };
	inline Kind Tap(Taps& t,const bool held[kKeys],float dt)
	{
		constexpr Kind kinds[kKeys] = {Kind::RollLeft, Kind::RollRight, Kind::Loop, Kind::Immelmann};
		Kind asked = Kind::None;
		bool timed = std::isfinite(dt) && dt > 0 && dt <= .25f;
		for (unsigned i = 0; i < kKeys; ++i) {
			if (timed && t.since[i] < 9) t.since[i] += dt;
			if (held[i] && !t.held[i]) {
				if (t.since[i] <= kDoubleTap) { asked = kinds[i]; t.since[i] = 9; }
				else t.since[i] = 0;
			}
			t.held[i] = held[i];
		}
		return asked;
	}
	inline const char* Name(Kind kind)
	{
		switch (kind) {
		case Kind::RollLeft: return "barrel roll left";
		case Kind::RollRight: return "barrel roll right";
		case Kind::Loop: return "loop";
		case Kind::Immelmann: return "Immelmann";
		default: return "none";
		}
	}
	struct Move { Kind kind = Kind::None; unsigned phase = 0; float turned = 0, lastBank = 0, time = 0; };
	inline void Begin(Move& m,Kind kind,float bank) { m = {kind, 0, 0, bank, 0}; }
	//how hard a stunt closes on its end attitude, the least roll it keeps while it does, and how near
	//level counts as handed back
	constexpr float kSettle = 2.5f, kMinRoll = .25f, kLevel = .1f;
	//the pull stops this short of a full or half turn, the plane carries the rest while it eases
	constexpr float kLoopLead = .45f, kHalfLead = .2f;
	//seconds before a stunt that cannot finish hands the plane back
	constexpr float kRollSeconds = 3, kLoopSeconds = 12;
	inline float Clamp(float x,float lo,float hi) { return x < lo ? lo : x > hi ? hi : x; }
	//bank and nose in radians, pitchRate rad/s nose up. writes rate-law stick commands and returns
	//false once the plane is handed back
	inline bool Steer(Move& m,float bank,float nose,float pitchRate,float dt,float& pitch,float& roll)
	{
		pitch = roll = 0;
		if (m.kind == Kind::None || !std::isfinite(dt) || dt <= 0 || dt > .25f
			|| !std::isfinite(bank) || !std::isfinite(nose) || !std::isfinite(pitchRate)) { m = {}; return false; }
		m.time += dt;
		bool rolling = m.kind == Kind::RollLeft || m.kind == Kind::RollRight;
		if (m.time > (rolling ? kRollSeconds : kLoopSeconds)) { m = {}; return false; }
		if (rolling) {
			m.turned += std::remainder(bank - m.lastBank, 2 * kPi);
			m.lastBank = bank;
			float left = 2 * kPi - std::fabs(m.turned);
			if (left < .05f) { m = {}; return false; }
			roll = (m.kind == Kind::RollRight ? 1 : -1) * Clamp(left * kSettle, kMinRoll, 1);
			return true;
		}
		//a loop pulls round once, an Immelmann pulls half way and rolls upright
		if (m.phase == 0) {
			m.turned += pitchRate * dt;
			pitch = 1;
			if (m.turned >= (m.kind == Kind::Loop ? 2 * kPi - kLoopLead : kPi - kHalfLead)) m.phase = m.kind == Kind::Loop ? 2 : 1;
			return true;
		}
		if (m.phase == 1) {
			if (std::fabs(bank) < .15f) m.phase = 2;
			else {
				roll = (bank > 0 ? -1 : 1) * Clamp(std::fabs(bank) * kSettle, kMinRoll, 1);
				return true;
			}
		}
		roll = Clamp(-bank * kSettle, -1, 1);
		pitch = Clamp(-nose * kSettle, -1, 1) * Clamp(1 - std::fabs(bank), 0, 1);
		if (std::fabs(bank) < kLevel && std::fabs(nose) < kLevel) { m = {}; return false; }
		return true;
	}
}
