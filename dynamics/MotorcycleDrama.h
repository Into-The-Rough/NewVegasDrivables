#pragma once
#include <cmath>

namespace MotorcycleDrama
{
	struct State {
		float work = 0, loaded = 0, releaseWindow = 0, cooldown = 0;
		float burst = 0, flash = 0, flashStrength = 0, burnoutTime = 0;
		unsigned pops = 0, shots = 0;
		bool wasBurnout = false;
	};
	struct Input {
		float dt = 0, throttle = 0, brake = 0, handbrake = 0;
		float rpm = 0, speed = 0;
		bool active = false, burnout = false;
	};
	struct Output { float shot = 0, flame = 0; bool release = false; };
	inline float Unit(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
	inline float Down(float value, float dt) { return value > dt ? value - dt : 0; }
	inline Output Step(State& s, const Input& in)
	{
		Output out;
		if (!in.active || !std::isfinite(in.dt) || !std::isfinite(in.throttle)
			|| !std::isfinite(in.rpm) || !std::isfinite(in.speed)) { s = {}; return out; }
		float dt = in.dt > .1f ? .1f : in.dt;
		if (dt <= 0) return out;
		float throttle = Unit(in.throttle), rpm = Unit(in.rpm);
		bool loaded = throttle > .65f && ((rpm > .35f && in.speed > 3) || in.burnout);
		s.work = Unit(s.work + dt * (loaded ? .22f : in.brake > .6f && in.speed > 8 ? .12f : -.12f));
		s.loaded = loaded ? s.loaded + dt : Down(s.loaded, dt * .3f);
		if (s.loaded > 2) s.loaded = 2;
		s.releaseWindow = loaded ? .4f : Down(s.releaseWindow, dt);
		s.cooldown = Down(s.cooldown, dt);
		s.flash = Down(s.flash, dt);
		bool release = s.wasBurnout && !in.burnout && in.handbrake < .2f
			&& throttle > .5f && s.burnoutTime > .6f;
		s.burnoutTime = in.burnout ? s.burnoutTime + dt : 0;
		s.wasBurnout = in.burnout;
		bool lift = throttle < .25f && s.releaseWindow > 0 && s.loaded > .65f && rpm > .2f;
		if ((release || lift) && s.cooldown == 0) {
			out.shot = release ? .95f : .55f + .45f * s.work;
			out.release = release;
			s.loaded = s.releaseWindow = 0;
			s.cooldown = .8f;
			s.pops = !release && s.work > .65f ? 1 + (s.shots % 2) : 0;
			s.burst = .16f;
		}
		else if (s.pops) {
			s.burst = Down(s.burst, dt);
			if (throttle > .35f || rpm < .15f) s.pops = 0;
			else if (s.burst == 0) {
				out.shot = .4f + .2f * s.work;
				--s.pops;
				s.burst = .2f;
			}
		}
		if (out.shot > 0) {
			++s.shots;
			s.flash = .045f + .055f * out.shot;
			s.flashStrength = out.shot;
		}
		out.flame = s.flash > 0 ? s.flashStrength : 0;
		return out;
	}

	inline float Scrape(float gap, float normalZ, float speed, bool hard, bool supported)
	{
		if (!supported || !hard || !std::isfinite(gap) || !std::isfinite(speed)
			|| !std::isfinite(normalZ) || normalZ < .6f || gap < -3 || gap > 1 || speed < 3) return 0;
		return Unit((speed - 2) / 16) * Unit((2 - gap) / 2);
	}
}
