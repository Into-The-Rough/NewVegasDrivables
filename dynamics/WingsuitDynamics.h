#pragma once

#include <algorithm>
#include <cmath>

namespace Drivables::WingsuitDynamics {
	constexpr float kGravity = 9.81f;
	constexpr float kPi = 3.14159265f;
	constexpr float kTwoPi = 6.28318530f;
	constexpr float kDeployMinFallTime = 0.18f;
	constexpr float kDeployMinSinkSpeed = 1.0f;
	constexpr float kDeployMinHeightAGL = 1.5f;

	struct DeployInput {
		float buffered = 0.0f;
		bool waitForRelease = false;
		bool airborneHold = false;

		bool Requested(float dt, bool pressed, bool held)
		{
			if (!held) waitForRelease = false;
			if (waitForRelease) return false;
			buffered = pressed ? 0.4f : (std::max)(0.0f, buffered - dt);
			airborneHold = held && (pressed || airborneHold);
			return airborneHold || buffered > 0.0f;
		}
	};

	struct FlightProgress {
		float x = 0, y = 0, z = 0;
		float stopped = 0;
		float contactSpeed = 0, contactSink = 0;

		bool Blocked(float px, float py, float pz, float dt, float speed, float sink)
		{
			constexpr float kMinTravel = 4.0f;
			float dx = px - x, dy = py - y, dz = pz - z;
			if (dx * dx + dy * dy + dz * dz > kMinTravel * kMinTravel) {
				x = px;
				y = py;
				z = pz;
				stopped = 0;
			} else {
				//keep the incoming velocity while confirming a stall
				if (stopped == 0) {
					contactSpeed = speed;
					contactSink = sink;
				}
				stopped += (std::min)(dt, 0.05f);
			}
			return stopped >= 0.2f;
		}
	};

	struct Params {
		float trimSpeed = 30.0f; //m/s cruise airspeed (~67 mph)
		float minSpeed = 19.0f; //m/s smooth stall floor
		float maxSpeed = 54.0f; //m/s full dive speed (~120 mph)
		float trimSink = 4.8f; //m/s sink at cruise (~6.2:1 glide ratio)
		float minSink = 3.3f; //m/s best flared glide sink
		float diveSink = 15.0f; //m/s full dive descent rate
		float flareClimbMax = 8.5f; //m/s peak swoop climb from stored dive speed
		float maxBank = 0.84f; //rad (~48 deg)
		float bankRate = 3.8f; //rad/s
		float pitchRate = 3.2f; //rad/s
		float turnBoost = 1.45f; //coordinated canyon-carving agility
		float launchSpeed = 26.0f; //m/s instant forward pop off cliffs
		float openingBrake = 22.0f; //m/s squared while the suit opens
		float thermalShare = 0.72f; //fraction of Mojave thermal updraft captured
		float safeLandSink = 6.8f; //m/s max sink for clean flared touchdown
		float safeLandSpeed = 32.0f; //allow a level touchdown at trim speed
	};

	struct Input {
		float dt = 0.0f;
		float pitchIn = 0.0f; //+1 = S (pull up/flare), -1 = W (dive)
		float rollIn = 0.0f; //+1 = D (right/clockwise), -1 = A (left/counter-clockwise)
		float thermalLift = 0.0f; //m/s updraft from ThermalField
		float heightAGL = -1.0f; //m above ground (<0 if unknown)
	};

	struct State {
		FlightProgress progress;
		bool active = false;
		float opening = 0.0f;
		float heading = 0.0f; //rad clockwise from +Y North (matches FNV pc->rotation.z)
		float pitch = -0.14f; //rad (+nose up, -nose down)
		float bank = 0.0f; //rad (+right, -left)
		float airspeed = 26.0f; //m/s total airspeed
		float vx = 0.0f; //m/s world X (+East)
		float vy = 0.0f; //m/s world Y (+North)
		float vz = -5.5f; //m/s world Z (+Up)
		float flightTime = 0.0f;
		float thermalLift = 0.0f;
		float heightAGL = -1.0f;
		float proximity = 0.0f; //0..1 terrain-skimming adrenaline factor
	};

	inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi
																				  : v; }

	inline float WrapAngle(float a)
	{
		if (!std::isfinite(a)) return 0.0f;
		a = std::fmod(a + kPi, kTwoPi);
		if (a < 0.0f) a += kTwoPi;
		return a - kPi;
	}

	inline void Launch(State& s, const Params& p, float heading, float initVx, float initVy, float initVz)
	{
		s = State();
		s.active = true;
		s.heading = WrapAngle(heading);
		float sh = std::sin(s.heading), ch = std::cos(s.heading);
		float fwd = (std::isfinite(initVx) && std::isfinite(initVy)) ? (initVx * sh + initVy * ch) : 0.0f;
		float fallSpeed = (std::isfinite(initVz) && initVz < 0.0f) ? -initVz : 0.0f;
		//convert vertical drop momentum into exciting forward launch speed
		float bonus = fallSpeed > 6.0f ? (fallSpeed - 6.0f) * 0.48f : 0.0f;
		float speed = fwd > p.launchSpeed ? fwd : p.launchSpeed;
		s.airspeed = Clamp(speed + bonus, p.minSpeed, p.maxSpeed);
		s.pitch = -0.16f;
		s.bank = 0.0f;
		s.vz = std::isfinite(initVz) ? (std::min)(initVz, 2.0f) : -p.trimSink;
		s.opening = (std::max)(0.0f, -s.vz - p.safeLandSink) / p.openingBrake;
		float horiz = std::sqrt((std::max)(1.0f, s.airspeed * s.airspeed - s.vz * s.vz));
		s.vx = sh * horiz;
		s.vy = ch * horiz;
	}

	inline void Step(State& s, const Params& p, const Input& in)
	{
		if (!s.active || !std::isfinite(in.dt) || in.dt <= 0.0f) return;
		float dt = Clamp(in.dt, 0.001f, 0.05f);
		float pitchCmd = std::isfinite(in.pitchIn) ? Clamp(in.pitchIn, -1.0f, 1.0f) : 0.0f;
		float rollCmd = std::isfinite(in.rollIn) ? Clamp(in.rollIn, -1.0f, 1.0f) : 0.0f;
		float therm = std::isfinite(in.thermalLift) ? Clamp(in.thermalLift, -2.0f, 12.0f) : 0.0f;

		//smooth pitch and bank response (zero high-frequency oscillation)
		float targetPitch = pitchCmd >= 0.0f ? (-0.14f + pitchCmd * 0.50f) : (-0.14f + pitchCmd * 0.54f);
		float targetBank = rollCmd * p.maxBank;
		float alphaP = 1.0f - std::exp(-p.pitchRate * dt);
		float alphaB = 1.0f - std::exp(-p.bankRate * dt);
		s.pitch += (targetPitch - s.pitch) * alphaP;
		s.bank += (targetBank - s.bank) * alphaB;

		//coordinated banked carving: +bank (D / right) turns clockwise (+heading)
		float vTurn = s.airspeed > 16.0f ? s.airspeed : 16.0f;
		float yawRate = (kGravity * std::tan(s.bank) / vTurn) * p.turnBoost;
		s.heading = WrapAngle(s.heading + yawRate * dt);

		//energy-trading longitudinal airspeed model: diving builds kinetic energy, flaring spends it
		float targetSpeed = p.trimSpeed;
		if (pitchCmd < 0.0f) targetSpeed = p.trimSpeed + (-pitchCmd) * (p.maxSpeed - p.trimSpeed);
		else if (pitchCmd > 0.0f) targetSpeed = p.trimSpeed - pitchCmd * (p.trimSpeed - p.minSpeed);
		//faster acceleration in a dive, high energy retention in a flare so swoops carry real climb momentum
		float speedRate = targetSpeed > s.airspeed ? 1.55f : 0.62f;
		s.airspeed += (targetSpeed - s.airspeed) * (1.0f - std::exp(-speedRate * dt));
		s.airspeed = Clamp(s.airspeed, p.minSpeed, p.maxSpeed);

		//base glide polar sink + bank load penalty
		float bankCos = std::cos(s.bank);
		if (bankCos < 0.55f) bankCos = 0.55f;
		float bankSinkMult = 1.0f / (bankCos * bankCos);
		float baseSink = p.trimSink;
		if (pitchCmd < 0.0f)
			baseSink = p.trimSink + (-pitchCmd) * (p.diveSink - p.trimSink);
		else if (pitchCmd > 0.0f)
			baseSink = p.trimSink - pitchCmd * (p.trimSink - p.minSink);
		baseSink *= (0.70f + 0.30f * bankSinkMult);

		//energy-trade swoop: pulling back (S) while carrying excess dive airspeed generates brief climb!
		float excess = (s.airspeed - p.trimSpeed) / (p.maxSpeed - p.trimSpeed);
		float swoopLift = (pitchCmd > 0.0f && excess > 0.0f) ? (pitchCmd * excess * (p.flareClimbMax + p.minSink)) : 0.0f;

		float targetVz = -baseSink + swoopLift + therm * p.thermalShare;
		targetVz = Clamp(targetVz, -p.diveSink * 1.2f, p.flareClimbMax + 4.0f);
		float vzRate = targetVz > s.vz ? 6.5f : 3.4f;
		float change = (targetVz - s.vz) * (1.0f - std::exp(-vzRate * dt));
		if (s.opening > 0.0f) {
			change = (std::min)(change, p.openingBrake * dt);
			s.opening = (std::max)(0.0f, s.opening - dt);
		}
		s.vz += change;

		//project horizontal speed along heading
		float horizSq = s.airspeed * s.airspeed - s.vz * s.vz * 0.45f;
		float horiz = std::sqrt(horizSq > 64.0f ? horizSq : 64.0f);
		s.vx = std::sin(s.heading) * horiz;
		s.vy = std::cos(s.heading) * horiz;
		s.thermalLift = therm * p.thermalShare;
		s.flightTime += dt;

		s.heightAGL = in.heightAGL;
		//proximity rush factor (0..1) when skimming < 12m AGL at speed > 24 m/s
		if (std::isfinite(in.heightAGL) && in.heightAGL >= 0.0f && in.heightAGL < 12.0f && s.airspeed > 24.0f) {
			float altFactor = 1.0f - in.heightAGL / 12.0f;
			float spdFactor = Clamp((s.airspeed - 24.0f) / 18.0f, 0.0f, 1.0f);
			s.proximity = altFactor * spdFactor;
		} else s.proximity = 0.0f;
	}

	inline bool CanDeploy(float fallTime, float vzMS, float heightAGL)
	{
		if (!std::isfinite(fallTime) || !std::isfinite(vzMS)) return false;
		if (fallTime < kDeployMinFallTime || vzMS > -kDeployMinSinkSpeed) return false;
		if (!std::isfinite(heightAGL)) return false;
		//a missing ground probe needs a sustained fall to distinguish it from a jump
		if (heightAGL < 0.0f) return fallTime >= 0.72f && vzMS <= -5.5f;
		return heightAGL >= kDeployMinHeightAGL;
	}

	inline bool SuddenStop(float flightTime, float previous, float current)
	{
		return flightTime > 0.25f && previous > 20.0f && previous - current > 15.0f;
	}

	inline bool OpposingFace(float facing, float normalZ)
	{
		return facing < -0.55f && std::fabs(normalZ) < 0.65f;
	}

	inline bool CleanLanding(const Params& p, float horizSpeed, float sinkSpeed)
	{
		return std::isfinite(horizSpeed) && std::isfinite(sinkSpeed)
			&& sinkSpeed <= p.safeLandSink && horizSpeed <= p.safeLandSpeed;
	}

	inline float LandingDamage(const Params& p, float speed, float sink, bool wall)
	{
		float impact = wall ? speed : std::hypot(speed * 0.55f, sink);
		float damage = (std::max)(12.0f, (impact - 9.0f) * 3.4f);
		if (wall) return damage;
		float excess = (std::max)(speed - p.safeLandSpeed, sink - p.safeLandSink);
		float t = Clamp(excess / 2.0f, 0.0f, 1.0f);
		return damage * t * t * (3.0f - 2.0f * t);
	}

	inline const char* LandingCue(const Params& p, const State& s, float horizontal)
	{
		if (!(s.heightAGL >= 0 && s.heightAGL <= 30) || s.vz > 0.4f) return nullptr;
		if (CleanLanding(p, horizontal, -s.vz)) return "LANDING SPEED";
		return -s.vz > p.safeLandSink ? "PULL UP" : "TOO FAST";
	}
}
