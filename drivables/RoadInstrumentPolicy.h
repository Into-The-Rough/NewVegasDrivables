#pragma once
#include "DashboardPolicy.h"

namespace Drivables::RoadInstrumentPolicy
{
	enum { kSpeed, kRpm, kFuel, kCount, kCondition = kCount, kThrottle, kMaxDials = 7 };
	struct Mark { float value, angle; };
	struct Dial {
		const char* node = nullptr;
		unsigned reading = kSpeed;
		float maximum = 120, start = -135, sweep = 270;
		unsigned units = DashboardPolicy::kMph;
		Mark marks[16] = {};
		unsigned markCount = 0;
		bool slide = false;
	};
	struct Rig {
		const char* label;
		Dial dials[kMaxDials];
	};
	inline constexpr Rig kRigs[] = {
		{"desoto", {{"DeSotoDialSpeed"}, {"DeSotoDialRpm", kRpm, 9000}, {"DeSotoDialFuel", kFuel, 1}}},
		{"corvega", {{"CorvegaDialSpeed"}, {"CorvegaDialRpm", kRpm, 9000}, {"CorvegaDialFuel", kFuel, 1}}},
		{"jeep_army", {{"Roadjeep_army_Speed"}, {"Roadjeep_army_Rpm", kRpm, 9000}, {"Roadjeep_army_Fuel", kFuel, 1}}},
#include "RoadInstrumentRigs.inl"
#include "HoverBikeInstrumentRig.inl"
#include "MotorcycleInstrumentRig.inl"
#include "LightBikeInstrumentRig.inl"
	};
	struct Needles {
		//a slide dial's angle is its parent-space x position
		float angle[kMaxDials] = {};
		bool visible[kMaxDials] = {};
	};
	inline float Angle(float fraction, float start = -135, float sweep = 270)
	{
		fraction = fraction < 0 ? 0 : (fraction > 1 ? 1 : fraction);
		return (start + sweep * fraction) * 0.01745329252f;
	}
	inline float CalibratedAngle(const Dial& dial, float value)
	{
		if (!dial.markCount) return Angle(value / dial.maximum, dial.start, dial.sweep);
		if (value <= dial.marks[0].value) return dial.marks[0].angle * .01745329252f;
		for (unsigned i = 1; i < dial.markCount; ++i) {
			const auto& low = dial.marks[i-1];
			const auto& high = dial.marks[i];
			if (value <= high.value) return Angle((value-low.value)/(high.value-low.value), low.angle, high.angle-low.angle);
		}
		return dial.marks[dial.markCount-1].angle * .01745329252f;
	}
	inline Needles Read(const Rig& rig, float speed, float rpm, float fuel, float condition, float throttle)
	{
		Needles result;
		const float readings[] = { speed, rpm, fuel, condition, throttle };
		for (unsigned i = 0; i < kMaxDials; ++i) {
			const auto& dial = rig.dials[i];
			if (!dial.node) continue;
			const float value = dial.reading == kSpeed ? DashboardPolicy::DisplaySpeed(speed, dial.units) : readings[dial.reading];
			result.visible[i] = std::isfinite(value);
			if (!result.visible[i]) continue;
			if (dial.slide) {
				const float fraction = value / dial.maximum;
				result.angle[i] = dial.start + dial.sweep * (fraction < 0 ? 0 : (fraction > 1 ? 1 : fraction));
			} else result.angle[i] = CalibratedAngle(dial, value);
		}
		return result;
	}
	inline Needles Read(float speed, float rpm, float fuel)
	{
		return Read(kRigs[0], speed, rpm, fuel, 1, 0);
	}
}
