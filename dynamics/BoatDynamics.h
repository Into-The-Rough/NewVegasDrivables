#pragma once
#include <cmath>

namespace BoatDynamics
{
	constexpr float kWaterline = 68.0f;
	constexpr float kFloatHeight = 28.0f;
	constexpr float kDraft = kWaterline - kFloatHeight;
	constexpr float kFloatForward = 175.0f;
	constexpr float kFloatSide = 85.0f;
	constexpr float kPropForward = -235.0f;
	constexpr float kPropHeight = 34.0f;
	constexpr float kPropIdle = 0.2f;
	//fan speed gained and lost per second, in full-throttle units
	constexpr float kPropSpinUp = 0.8f, kPropSpinDown = 0.3f;
	//righting moment per degree of heel from the four floats at draft
	constexpr float kHeelStiffness = 4.0f * kFloatSide * kFloatSide / 7.0f * (0.25f * 9.81f / kDraft) * 0.017453293f;

	struct Vec { float x = 0, y = 0, z = 0; };
	inline Vec Add(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	inline Vec Scale(Vec a, float b) { return { a.x * b, a.y * b, a.z * b }; }
	inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline Vec Cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	inline float Clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
	inline bool Finite(Vec a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

	struct Sample {
		Vec lever; //havok length, measured from the live centre of mass
		Vec velocity; //published metres per second at the sample
		float depth = 0; //game units below the local water surface
		bool water = false;
	};
	struct Wrench {
		Vec acceleration;
		Vec moment;
		int wet = 0;
		void At(Vec force, Vec lever) {
			acceleration = Add(acceleration, force);
			moment = Add(moment, Cross(lever, force));
		}
	};
	struct State {
		float throttle = 0;
		float steer = 0;
		float propAngle = 0;
		float logTime = 0;
		float wakeTime = 0;
		float wakeDistance = 0;
		float helmAngle = 0;
		float propSpeed = 0;
	};
	struct Hull {
		float sideGrip = 1;
		float slipRoll = 0; //degrees of heel toward the slide per m/s of sideways slip
		float cushion = 0; //share of the weight the running engine's air cushion carries out of the water
		float cushionHeight = 60; //height above the water where the cushion is spent
		bool airFan = false; //thrust and rudder work in air, the fan needs no water
	};
	inline float SpinFan(State& state, float target, float dt)
	{
		float rate = std::fabs(target) > std::fabs(state.propSpeed) && target * state.propSpeed >= 0 ? kPropSpinUp : kPropSpinDown;
		state.propSpeed = state.propSpeed + Clamp(target - state.propSpeed, -rate * dt, rate * dt);
		return state.propSpeed;
	}
	//the cushion fades out in the water by the draft, so the float line and the righting moment stay the water's
	inline float CushionShare(float meanDepth, float height)
	{
		if (!std::isfinite(meanDepth) || !(height > 0)) return 0;
		return meanDepth < 0 ? Clamp(1 + meanDepth / height, 0, 1) : Clamp(1 - meanDepth / kDraft, 0, 1);
	}
	inline float WakeSize(State& state, float speed, float dt, bool wet) {
		if (!wet || !std::isfinite(speed) || !std::isfinite(dt) || speed < 0.3f || dt <= 0 || dt > 0.1f) {
			state.wakeTime = state.wakeDistance = 0;
			return 0;
		}
		state.wakeTime = Clamp(state.wakeTime + dt, 0, 0.1f);
		state.wakeDistance += Clamp(speed, 0, 20) * dt;
		if (state.wakeTime < 0.1f || state.wakeDistance < 0.4f) return 0;
		state.wakeTime = state.wakeDistance = 0;
		//native displacement size is a fraction of the 1024 gu water texture
		return 0.055f + 0.060f * Clamp(speed / 9.0f, 0, 1);
	}
	struct WakeStamp { float x, y, size; };
	inline int WakePattern(WakeStamp (&points)[6], float size, float forwardSpeed,
		float throttle, float steer, bool propWet) {
		if (!std::isfinite(size) || size <= 0 || !std::isfinite(forwardSpeed)
			|| !std::isfinite(throttle) || !std::isfinite(steer)) return 0;
		size = Clamp(size, 0, 0.115f);
		float speed = Clamp(std::fabs(forwardSpeed) / 9.0f, 0, 1);
		float direction = forwardSpeed < 0 ? -1.0f : 1.0f;
		float spread = 145.0f + 25.0f * speed;
		points[0] = { direction * 175, 120, size * 0.7f };
		points[1] = { direction * 175, -120, size * 0.7f };
		points[2] = { direction * -310, spread, size };
		points[3] = { direction * -310, -spread, size };
		//native ripples decay in world space, leaving the curved trail behind the hull
		if (!propWet || forwardSpeed < 0.3f || throttle <= 0.05f) return 4;
		float wash = size * (0.55f + 0.5f * Clamp(throttle, 0, 1));
		float rudder = Clamp(steer, -1, 1) * 35;
		points[4] = { -340 - 35 * speed, 16 + rudder, wash };
		points[5] = { -395 - 75 * speed, -16 + rudder * 2, wash * 0.85f };
		return 6;
	}
	inline float Approach(float value, float target, float rate, float dt) {
		return value + Clamp(target - value, -rate * dt, rate * dt);
	}
	inline float Lift(float depth, float velocity) {
		if (!std::isfinite(depth) || !std::isfinite(velocity) || depth <= 0) return 0;
		float wet = Clamp(depth / kDraft, 0, 1);
		return Clamp(9.81f * depth / kDraft - 8.5f * velocity * wet, 0, 29.43f) * 0.25f;
	}
	inline float Drag(float speed, float linear, float quadratic) {
		return -speed * (linear + quadratic * std::fabs(speed));
	}
	inline Wrench Forces(const Sample (&samples)[4], const Sample& prop,
		Vec forward, Vec left, float upDot, float throttle, float steer,
		float topSpeed, float reverseSpeed, Hull hull = Hull())
	{
		Wrench out;
		if (!Finite(forward) || !Finite(left) || !std::isfinite(upDot)
			|| !std::isfinite(throttle) || !std::isfinite(steer)
			|| !std::isfinite(topSpeed) || !std::isfinite(reverseSpeed)) return out;
		float sideGrip = std::isfinite(hull.sideGrip) ? Clamp(hull.sideGrip, 0.05f, 4.0f) : 1.0f;
		float slipRoll = std::isfinite(hull.slipRoll) ? Clamp(hull.slipRoll, 0, 5) : 0;
		float cushion = std::isfinite(hull.cushion) ? Clamp(hull.cushion, 0, 0.95f) : 0;
		float depthSum = 0, slip = 0;
		int probed = 0;
		for (const Sample& s : samples) {
			if (!s.water || !std::isfinite(s.depth) || s.depth <= 0
				|| !Finite(s.lever) || !Finite(s.velocity)) continue;
			++out.wet;
			slip += Dot(s.velocity, left) * 0.25f;
			float wet = Clamp(s.depth / kDraft, 0, 1) * 0.25f;
			Vec drag = Add(Scale(forward, Drag(Dot(s.velocity, forward), 0.04f, 0.017f)),
				Scale(left, Drag(Dot(s.velocity, left), 1.6f * sideGrip, 0.22f * sideGrip)));
			Vec force = Scale(drag, wet);
			force.z += Lift(s.depth, s.velocity.z);
			out.At(force, s.lever);
		}
		for (const Sample& s : samples)
			if (s.water && std::isfinite(s.depth)) {
				depthSum += s.depth;
				++probed;
			}
		//an even lift through the centre of mass, the skirt carries the hull without tipping it
		if (cushion > 0 && probed == 4 && upDot >= 0.45f)
			out.acceleration.z += 9.81f * cushion * CushionShare(depthSum / 4, hull.cushionHeight);
		//a sliding hull heels toward the slide, held by the floats that are in the water
		if (slipRoll > 0) out.moment = Add(out.moment, Scale(forward, -kHeelStiffness * slipRoll * slip));
		bool fanWorks = hull.airFan ? Finite(prop.lever) && Finite(prop.velocity)
									: prop.water && prop.depth > 0 && std::isfinite(prop.depth) && Finite(prop.lever) && Finite(prop.velocity);
		if (!fanWorks || upDot < 0.45f) return out;
		float wet = hull.airFan ? 1.0f : Clamp(prop.depth / 12.0f, 0, 1);
		float speed = Dot(prop.velocity, forward);
		float target = throttle >= 0 ? Clamp(topSpeed, 0.5f, 20.0f) : Clamp(reverseSpeed, 0.5f, 5.0f);
		float fade = Clamp(1.0f - std::fabs(speed) / target, 0, 1);
		//an air fan's thrust falls away with airspeed, only the wet share has water drag to hold it at top speed
		float carried = hull.airFan ? out.wet * 0.25f : 1.0f;
		float thrust = Clamp(throttle, -1, 1) * ((0.04f * target + 0.017f * target * target) * (carried + (1 - carried) * fade) + 0.7f * fade);
		//a stern force to port turns the bow to starboard; flow reverses in reverse
		float rudder = Clamp(steer, -1, 1) * Clamp(0.07f * speed * std::fabs(speed) + 0.7f * thrust, -1.5f, 1.5f);
		out.At(Scale(Add(Scale(forward, thrust), Scale(left, rudder)), wet), prop.lever);
		return out;
	}
}
