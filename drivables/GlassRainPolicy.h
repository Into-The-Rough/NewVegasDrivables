#pragma once
#include <cmath>

//how wet the glass in front of a driver is and which way the drops on it run.
//header only so a host harness can drive it
namespace Drivables::GlassRainPolicy {
	struct Tuning {
		bool enabled = true;
		//share of the full drop cover that steady rain builds
		float strength = 1.0f;
		float wetSeconds = 4.0f, drySeconds = 12.0f;
		//metres a second where moving air starts to hold the drops and where it drives them up the glass
		float holdSpeed = 10.0f, blowSpeed = 28.0f;
		//rows of drops a second: down a standing screen, up a blown one
		float runDown = 0.12f, runUp = 0.6f;
	};

	constexpr float kClockWrap = 4096.0f;

	inline float Unit(float value) { return value < 0 ? 0 : value > 1 ? 1
																	  : value; }

	inline float Wet(float wet, bool raining, float dt, const Tuning& tuning)
	{
		float seconds = raining ? tuning.wetSeconds : tuning.drySeconds;
		float step = seconds > 0 ? dt / seconds : 1.0f;
		return Unit(wet + (raining ? step : -step));
	}

	//0 in still air to 1 where the drops are blown up the glass
	inline float Air(float speed, const Tuning& tuning)
	{
		float span = tuning.blowSpeed - tuning.holdSpeed;
		float t = span > 0 ? Unit((std::fabs(speed) - tuning.holdSpeed) / span) : std::fabs(speed) >= tuning.blowSpeed ? 1.0f
																													   : 0.0f;
		return t * t * (3.0f - 2.0f * t);
	}

	//rows a second, down the glass positive
	inline float Rate(float air, const Tuning& tuning) { return tuning.runDown - (tuning.runDown + tuning.runUp) * air; }

	//the side of a running drop its track lies on and how long, against the fastest the drops run
	inline float Trail(float rate, const Tuning& tuning)
	{
		float top = tuning.runDown > tuning.runUp ? tuning.runDown : tuning.runUp;
		float trail = top > 0 ? rate / top : 0;
		return trail < -1 ? -1 : trail > 1 ? 1
										   : trail;
	}

	inline float Shown(float wet, bool behindGlass, const Tuning& tuning)
	{
		return tuning.enabled && behindGlass ? Unit(wet * tuning.strength) : 0;
	}

	inline float Wrap(float clock) { return std::fmod(clock, kClockWrap); }
}
