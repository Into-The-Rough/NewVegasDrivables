#pragma once
#include <cmath>

//an exhaust header soaks heat from engine load, sheds it to still air and airflow, glows dull
//red through its shell above a threshold and ticks as it contracts once the engine is off
namespace Drivables::HotPipePolicy {
	constexpr float kHeatCap = 1.0f;
	constexpr float kGlowStart = 0.30f;
	constexpr float kIdleDemand = 0.05f; //share of full load an idling engine puts into the header
	constexpr float kReferenceSpeed = 20.0f; //m/s, airflow cooling is measured here
	constexpr float kCoolStill = 1.0f / 50.0f; //share of heat lost per second parked
	constexpr float kCoolAirflow = 1.0f / 12.0f; //extra share per second at the reference speed
	constexpr float kTickStart = 0.10f; //heat below which the ticking stops
	constexpr float kTickFastest = 0.22f; //s between ticks at full heat
	constexpr float kTickSlowest = 1.8f; //s between ticks as the heat runs out
	constexpr float kShimmerRate = 17.0f;
	constexpr float kShimmer = 0.04f;

	inline float Unit(float x) { return !(x > 0) ? 0 : x > 1 ? 1
															 : x; }

	inline float RPM01(float rpm, float idle, float redline)
	{
		return redline > idle ? Unit((rpm - idle) / (redline - idle)) : 0;
	}

	//load in 0..1, full throttle at the redline is 1, idle keeps a trickle
	inline float Demand(bool running, float rpm01, float throttle)
	{
		if (!running) return 0;
		float load = Unit(throttle) * (0.35f + 0.65f * Unit(rpm01));
		return kIdleDemand + (1.0f - kIdleDemand) * load;
	}

	inline float Step(float heat, float demand, float heatTime, float speed, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return heat;
		if (!std::isfinite(heat) || heat < 0) heat = 0;
		float pace = std::isfinite(speed) ? std::fabs(speed) / kReferenceSpeed : 0;
		if (heatTime > 0.1f) heat += Unit(demand) / heatTime * dt;
		heat -= heat * (kCoolStill + kCoolAirflow * pace) * dt;
		return heat > kHeatCap ? kHeatCap : heat < 0 ? 0
													 : heat;
	}

	//dull red first, a touch of orange at the top, dimmer than a brake disc
	inline void Colour(float heat, float shimmer, float rgb[3])
	{
		float t = (heat - kGlowStart) / (1.0f - kGlowStart);
		if (!(t > 0)) {
			rgb[0] = rgb[1] = rgb[2] = 0;
			return;
		}
		if (t > 1) t = 1;
		float gain = 1.0f + shimmer * t;
		rgb[0] = (0.18f + t * 0.62f) * gain;
		rgb[1] = (0.01f + t * t * 0.14f) * gain;
		rgb[2] = 0;
	}

	inline bool Ticking(float heat, bool running) { return !running && heat > kTickStart; }

	//hot metal ticks quickly, the gaps open as it cools, roll adds a random spread
	inline float TickInterval(float heat, float roll01)
	{
		float t = Unit((heat - kTickStart) / (kHeatCap - kTickStart));
		float base = kTickSlowest + (kTickFastest - kTickSlowest) * std::sqrt(t);
		return base * (0.6f + 0.8f * Unit(roll01));
	}

	inline float TickVolume(float heat) { return 0.18f + 0.30f * Unit(heat); }
}
