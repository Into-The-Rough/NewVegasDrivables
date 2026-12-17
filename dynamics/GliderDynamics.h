#pragma once

#include <cmath>
#include <cstdlib>
#include <string>

//smooth weight-shift hang glider: Space launches cleanly into the air from the ground,
//W dives to build speed, S trades speed into zoom climb or settles into stable min-sink float
//without stall jitter, A/D carve smooth coordinated banked turns, and Ctrl deploys airbrakes
namespace GliderDynamics {
	constexpr float kGravity = 9.81f;
	constexpr float kUnitsPerMetre = 70.0f;

	struct Params {
		float trimSpeed = 14.0f; //m/s hands-off cruise speed (~50 km/h)
		float minSpeed = 9.0f; //m/s calm min-sink soaring speed (stable, never oscillates)
		float maxSpeed = 28.0f; //m/s max dive airspeed (~100 km/h)
		float minSink = 0.58f; //m/s calm-air minimum sink when soaring
		float bestGlide = 17.5f; //high-aspect soaring L/D near trim speed
		float diveDrag = 0.008f; //extra sink coeff per (m/s)^2 above trim
		float brakeSink = 4.2f; //m/s extra controlled descent under airbrake
		float maxBank = 0.66f; //rad (~38 deg) max coordinated bank angle
		float bankRate = 2.4f; //1/s smooth exponential roll response
		float pitchAuthority = 0.34f; //rad nose-down/flare pitch excursion
		float launchAccel = 9.0f; //m/s2 ground launch run acceleration
		float launchBoost = 5.8f; //m/s assisted launch climb speed on takeoff
		float launchSpeed = 10.5f; //m/s target takeoff airspeed
		float flareLift = 8.5f; //m/s2 zoom-climb lift converting dive speed into altitude
		float windDrift = 5.0f; //m/s max weather wind drift
		float windHeight = 2500.0f; //units AGL for full weather wind
		float ceiling = 32000.0f; //units AGL where thin air tapers lift
		float thermalGain = 1.0f; //scale on desert thermal updrafts
		float groundDrag = 2.4f; //1/s rolling stop rate on landing
		float groundSteerRate = 1.25f; //rad/s steering rate while rolling on wheels
	};

	struct State {
		float airspeed = 0; //m/s along heading
		float heading = 0; //rad, clockwise from world +Y
		float bank = 0; //rad, positive drops starboard wing and turns right
		float pitch = 0; //rad, positive = nose down, negative = nose up/flare
		float vx = 0, vy = 0, vz = 0; //m/s world velocity
		float yawRate = 0; //rad/s clockwise
		float vario = 0; //m/s smoothed vertical speed
		float thermalLift = 0; //m/s last thermal updraft
		float thermalCore = 0; //0..1
		float turbulence = 0; //0..1
		float gap = 0; //units AGL
		float launchBoostTime = 0; //s remaining assisted takeoff climb
		float airborneTime = 0; //s continuous flight time
		bool grounded = true;
		bool stalled = false;
		bool valid = false;
	};

	struct Input {
		float dt = 0;
		float pitchInput = 0; //-1 = pull up/flare (S), +1 = nose down/dive (W)
		float rollInput = 0; //-1 = left (A), +1 = right (D)
		bool launch = false; //jump held
		bool launchPressed = false; //Jump edge
		bool brake = false; //Crouch (Ctrl) held: airbrake / steep descent
		float integrity = 1.0f; //0..1 sail/frame integrity
		float gap = 0; //units AGL
		bool gapValid = false;
		bool grounded = false;
		float heading = 0; //live heading from shell, rad clockwise from +Y
		float measuredX = 0, measuredY = 0, measuredZ = 0; //m/s
		float windX = 0, windY = 0; //m/s at full height
		float thermalLift = 0; //m/s from ThermalField
		float thermalCore = 0; //0..1
		float turbulence = 0; //0..1
	};

	inline float Clamp(float x, float lo, float hi)
	{
		return x < lo ? lo : x > hi ? hi
									: x;
	}

	inline float Approach(float x, float target, float step)
	{
		return x < target ? (x + step > target ? target : x + step) : (x - step < target ? target : x - step);
	}

	inline float AirShare(const Params& p, float gap)
	{
		return p.ceiling > 0.0f ? Clamp(1.0f - gap / p.ceiling, 0.15f, 1.0f) : 1.0f;
	}

	inline float WindShare(const Params& p, float gap)
	{
		float s = p.windHeight > 0.0f ? Clamp(gap / p.windHeight, 0.0f, 1.0f) : 1.0f;
		return s * s * (3.0f - 2.0f * s);
	}

	//calm-air polar sink rate (positive m/s downward) for a given airspeed and sail health
	inline float PolarSink(const Params& p, float airspeed, float integrity)
	{
		float trimSink = p.bestGlide > 1.0f ? p.trimSpeed / p.bestGlide : p.minSink;
		float sink = p.minSink;
		if (airspeed >= p.minSpeed) {
			float dv = airspeed - p.minSpeed;
			float span = p.trimSpeed - p.minSpeed;
			float trimExtra = trimSink > p.minSink ? trimSink - p.minSink : 0.15f;
			float kMid = span > 0.5f ? trimExtra / (span * span) : 0.015f;
			sink = p.minSink + kMid * dv * dv;
			if (airspeed > p.trimSpeed) {
				float over = airspeed - p.trimSpeed;
				sink += p.diveDrag * over * over;
			}
		} else {
			float under = p.minSpeed - airspeed;
			sink = p.minSink + 0.10f * under * under;
		}
		float damagePenalty = 1.0f + (1.0f - Clamp(integrity, 0.2f, 1.0f)) * 1.2f;
		return sink * damagePenalty;
	}

	inline void Begin(State& s, float heading, bool airborne, float startSpeed = 0.0f)
	{
		s = State();
		s.heading = std::isfinite(heading) ? heading : 0.0f;
		s.grounded = !airborne;
		if (!std::isfinite(startSpeed) || startSpeed < 0) startSpeed = 0;
		s.airspeed = airborne ? (startSpeed > 10.0f ? startSpeed : 13.5f) : startSpeed;
		s.vx = std::sin(s.heading) * s.airspeed;
		s.vy = std::cos(s.heading) * s.airspeed;
		s.vz = airborne ? -0.4f : 0.0f;
		s.valid = true;
	}

	inline void Step(State& s, const Params& p, const Input& in)
	{
		float dt = in.dt;
		if (!std::isfinite(dt) || dt <= 0.0f) return;
		if (dt > 0.1f) dt = 0.1f;

		float integrity = Clamp(std::isfinite(in.integrity) ? in.integrity : 1.0f, 0.2f, 1.0f);
		float pitchIn = Clamp(std::isfinite(in.pitchInput) ? in.pitchInput : 0.0f, -1.0f, 1.0f);
		float rollIn = Clamp(std::isfinite(in.rollInput) ? in.rollInput : 0.0f, -1.0f, 1.0f);

		if (in.gapValid && std::isfinite(in.gap)) s.gap = in.gap > 0.0f ? in.gap : 0.0f;
		else s.gap = Clamp(s.gap + s.vz * dt * kUnitsPerMetre, 0.0f, 1e6f);

		if (std::isfinite(in.heading)) s.heading = in.heading;
		s.thermalLift = std::isfinite(in.thermalLift) ? in.thermalLift * p.thermalGain : 0.0f;
		s.thermalCore = Clamp(std::isfinite(in.thermalCore) ? in.thermalCore : 0.0f, 0.0f, 1.0f);
		s.turbulence = Clamp(std::isfinite(in.turbulence) ? in.turbulence : 0.0f, 0.0f, 1.0f);

		//clean grounded / airborne hysteresis so small terrain bumps never stutter liftoff
		bool cliffDrop = in.gapValid && s.gap > 85.0f;
		if (s.grounded) {
			if (cliffDrop) {
				s.grounded = false;
				s.launchBoostTime = 0.5f;
				if (s.airspeed < p.launchSpeed) s.airspeed = p.launchSpeed + 1.5f;
				s.vz = 0.5f;
			}
		} else if (in.grounded && s.launchBoostTime <= 0.0f && !in.launch && s.vz <= 0.4f) {
			s.grounded = true;
			s.airborneTime = 0.0f;
			s.stalled = false;
		}

		if (s.grounded) {
			if ((in.launchPressed || in.launch) && !in.brake) {
				s.grounded = false;
				s.launchBoostTime = 2.4f;
				s.airspeed = s.airspeed < p.launchSpeed ? p.launchSpeed + 1.5f : s.airspeed;
				s.vz = p.launchBoost * 0.65f;
			} else {
				if (pitchIn > 0.05f && !in.brake) {
					s.airspeed += p.launchAccel * pitchIn * dt;
					if (s.airspeed >= p.launchSpeed) {
						s.grounded = false;
						s.launchBoostTime = 1.6f;
						s.vz = p.launchBoost * 0.55f;
					}
				} else {
					float brakeMult = (in.brake || pitchIn < -0.1f) ? 3.2f : 1.0f;
					s.airspeed = Approach(s.airspeed, 0.0f, (p.groundDrag * brakeMult * (1.0f + s.airspeed * 0.25f)) * dt);
				}
				if (s.grounded) {
					s.airspeed = Clamp(s.airspeed, 0.0f, p.launchSpeed + 1.0f);
					s.bank += (0.0f - s.bank) * (1.0f - std::exp(-dt * 6.0f));
					s.pitch += (0.0f - s.pitch) * (1.0f - std::exp(-dt * 6.0f));
					float steerScale = 0.45f + 0.55f * Clamp(s.airspeed / 4.0f, 0.0f, 1.0f);
					s.yawRate = rollIn * p.groundSteerRate * steerScale;
					s.heading += s.yawRate * dt;
					s.vx = std::sin(s.heading) * s.airspeed;
					s.vy = std::cos(s.heading) * s.airspeed;
					s.vz = 0.0f;
					s.vario += (0.0f - s.vario) * (1.0f - std::exp(-dt * 6.0f));
					return;
				}
			}
		}

		//airborne smooth weight-shift soaring
		s.airborneTime += dt;
		if (s.launchBoostTime > 0.0f) {
			s.launchBoostTime = s.launchBoostTime > dt ? s.launchBoostTime - dt : 0.0f;
			if (s.gap > 1150.0f) s.launchBoostTime = 0.0f;
		}
		float air = AirShare(p, s.gap);

		float targetBank = rollIn * p.maxBank;
		s.bank += (targetBank - s.bank) * (1.0f - std::exp(-dt * p.bankRate * 2.2f));
		float turnSpeed = s.airspeed > 10.5f ? s.airspeed : 10.5f;
		float targetYaw = Clamp((kGravity * std::tan(s.bank)) / turnSpeed, -1.05f, 1.05f);
		s.yawRate += (targetYaw - s.yawRate) * (1.0f - std::exp(-dt * 7.5f));
		s.heading += s.yawRate * dt;

		float targetSpeed = p.trimSpeed;
		if (pitchIn > 0.0f) targetSpeed = p.trimSpeed + pitchIn * (p.maxSpeed - p.trimSpeed);
		else if (pitchIn < 0.0f) targetSpeed = p.trimSpeed + pitchIn * (p.trimSpeed - p.minSpeed);
		if (in.launch && targetSpeed < p.trimSpeed) targetSpeed = p.trimSpeed;
		if (in.brake) targetSpeed = Clamp(targetSpeed * 0.80f, p.minSpeed, p.trimSpeed);

		float speedRate = pitchIn > 0.0f ? 1.65f : 1.15f;
		s.airspeed += (targetSpeed - s.airspeed) * (1.0f - std::exp(-dt * speedRate));
		s.airspeed = Clamp(s.airspeed, p.minSpeed, p.maxSpeed);
		s.stalled = false;

		float sink = PolarSink(p, s.airspeed, integrity);
		float cosBank = std::cos(s.bank);
		sink /= (cosBank > 0.65f ? cosBank : 0.65f);
		if (in.brake) sink += p.brakeSink;

		//pulling back on S while carrying dive speed smoothly converts kinetic energy into climb
		float zoom = 0.0f;
		if (pitchIn < -0.05f && s.airspeed > p.minSpeed + 1.5f && !in.brake) {
			float excess = Clamp((s.airspeed - p.minSpeed) / (p.maxSpeed - p.minSpeed), 0.0f, 1.0f);
			zoom = -pitchIn * excess * excess * p.flareLift;
		}

		float updraftAssist = 0.0f;
		if (!in.brake) {
			float launchClimb = (s.launchBoostTime > 0.0f && (in.launch || s.airborneTime < 0.8f))
				? p.launchBoost * Clamp(s.launchBoostTime, 0.25f, 1.0f)
				: 0.0f;
			float gustClimb = in.launch ? (2.4f + 1.8f * s.thermalCore) * air : 0.0f;
			updraftAssist = launchClimb > gustClimb ? launchClimb : gustClimb;
		}

		float divePush = pitchIn > 0.05f ? pitchIn * 3.0f * Clamp((s.airspeed - p.minSpeed) / 14.0f, 0.25f, 1.0f) : 0.0f;
		float targetVz = -sink + s.thermalLift * air * (0.4f + 0.6f * integrity) + zoom + updraftAssist - divePush;
		targetVz = Clamp(targetVz, -11.0f, 8.5f);

		float vzRate = (zoom > 0.3f || updraftAssist > 0.5f) ? 4.8f : 3.4f;
		s.vz += (targetVz - s.vz) * (1.0f - std::exp(-dt * vzRate));
		if (std::isfinite(in.measuredZ)) s.vz = Clamp(s.vz, in.measuredZ - 5.0f, in.measuredZ + 5.0f);
		if (in.grounded && s.vz < 0.0f && !in.launch && s.launchBoostTime <= 0.0f) s.vz = 0.0f;

		float targetPitch = pitchIn * p.pitchAuthority;
		targetPitch += Clamp((-s.vz - 0.6f) * 0.025f, -0.18f, 0.18f);
		if (updraftAssist > 1.0f && pitchIn <= 0.0f) targetPitch -= 0.10f;
		targetPitch = Clamp(targetPitch, -0.34f, 0.38f);
		s.pitch += (targetPitch - s.pitch) * (1.0f - std::exp(-dt * 5.2f));

		float wShare = WindShare(p, s.gap);
		float wx = std::isfinite(in.windX) ? in.windX * wShare : 0.0f;
		float wy = std::isfinite(in.windY) ? in.windY * wShare : 0.0f;
		float tx = std::sin(s.heading) * s.airspeed + wx;
		float ty = std::cos(s.heading) * s.airspeed + wy;
		float xyK = 1.0f - std::exp(-dt * 5.5f);
		s.vx += (tx - s.vx) * xyK;
		s.vy += (ty - s.vy) * xyK;
		if (std::isfinite(in.measuredX)) s.vx = Clamp(s.vx, in.measuredX - 5.5f, in.measuredX + 5.5f);
		if (std::isfinite(in.measuredY)) s.vy = Clamp(s.vy, in.measuredY - 5.5f, in.measuredY + 5.5f);

		s.vario += (s.vz - s.vario) * (1.0f - std::exp(-dt * 4.5f));
	}

	inline bool ApplyKey(Params& p, const std::string& key, const std::string& val)
	{
		struct Entry {
			const char* key;
			float Params::* member;
		};

		static const Entry entries[] = {
			{"fGliderTrimSpeed", &Params::trimSpeed},
			{"fGliderMinSpeed", &Params::minSpeed},
			{"fGliderMaxSpeed", &Params::maxSpeed},
			{"fGliderMinSink", &Params::minSink},
			{"fGliderBestGlide", &Params::bestGlide},
			{"fGliderDiveDrag", &Params::diveDrag},
			{"fGliderBrakeSink", &Params::brakeSink},
			{"fGliderMaxBank", &Params::maxBank},
			{"fGliderBankRate", &Params::bankRate},
			{"fGliderPitchAuthority", &Params::pitchAuthority},
			{"fGliderLaunchAccel", &Params::launchAccel},
			{"fGliderLaunchBoost", &Params::launchBoost},
			{"fGliderLaunchSpeed", &Params::launchSpeed},
			{"fGliderFlareLift", &Params::flareLift},
			{"fGliderWindDrift", &Params::windDrift},
			{"fGliderWindHeight", &Params::windHeight},
			{"fGliderCeiling", &Params::ceiling},
			{"fGliderThermalGain", &Params::thermalGain},
			{"fGliderGroundDrag", &Params::groundDrag},
			{"fGliderGroundSteerRate", &Params::groundSteerRate},
		};
		for (const Entry& e : entries) {
			if (key == e.key) {
				p.*(e.member) = (float)std::atof(val.c_str());
				return true;
			}
		}
		return false;
	}

	inline bool Valid(const Params& p)
	{
		return p.minSpeed > 2.0f && p.trimSpeed > p.minSpeed && p.maxSpeed > p.trimSpeed
			&& p.minSink > 0.1f && p.minSink < 6.0f && p.bestGlide > 2.0f && p.bestGlide <= 30.0f
			&& p.diveDrag >= 0.0f && p.brakeSink >= 0.0f && p.maxBank > 0.1f && p.maxBank <= 1.2f
			&& p.bankRate > 0.1f && p.launchAccel > 0.0f && p.launchSpeed > 1.0f
			&& p.windDrift >= 0.0f && p.windHeight >= 0.0f && p.ceiling >= 0.0f
			&& p.thermalGain >= 0.0f && p.groundDrag > 0.0f && p.groundSteerRate > 0.0f;
	}
}
