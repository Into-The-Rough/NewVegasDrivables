#pragma once

#include <cmath>

namespace VertibirdHardpoints
{
	enum Gun : unsigned { kGatling, kPlasma };
	enum Payload : unsigned { kGuided, kRockets, kNuke };
	constexpr unsigned kPlasmaWeapon = 0x000BB0;
	constexpr unsigned kRocketWeapon = 0x000BB2;
	constexpr unsigned kNukeWeapon = 0x000BB4;
	constexpr unsigned kNukeAmmo = 0x00020799;

	inline Gun Nose(unsigned value) { return value == kPlasma ? kPlasma : kGatling; }
	inline Payload Stores(unsigned value) { return value <= kNuke ? Payload(value) : kGuided; }
	inline unsigned Rounds(Payload payload) { return payload == kRockets ? 6 : payload == kNuke ? 1 : 2; }
	inline float Interval(Payload payload) { return payload == kRockets ? 0.12f : 0.15f; }
	inline float Cooldown(Payload payload) { return payload == kNuke ? 12.0f : payload == kRockets ? 4.0f : 3.0f; }
	inline const char* Label(Payload payload) { return payload == kNuke ? "NUKE" : payload == kRockets ? "RKT" : "MSL"; }
	inline unsigned AmmoForm(Payload payload) { return payload == kNuke ? kNukeAmmo : 0; }
	//an unmeasured height (negative) never blocks, the probes lose the ground high up
	inline bool ReleaseTooLow(Payload payload, float height, float minimum)
	{
		return payload == kNuke && height >= 0 && height < minimum;
	}

	inline void Spread(const float* aim, Payload payload, unsigned round, float* out)
	{
		//repeatable alternating bearings keep the burst centred on the original aim
		const float offsets[] = { 0, 0.012f, -0.012f, 0.024f, -0.024f, 0 };
		float angle = payload == kRockets ? offsets[round % 6] : round ? 0.021f : 0;
		float c = std::cos(angle), s = std::sin(angle);
		out[0] = aim[0] * c + aim[1] * s;
		out[1] = aim[1] * c - aim[0] * s;
		out[2] = aim[2];
	}
}
