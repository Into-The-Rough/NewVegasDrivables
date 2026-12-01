#pragma once

#include "BalloonDynamics.h"
#include <cmath>

//the basket hangs from the envelope like a pendulum: it lags every change of drift and gusts
//rock it aloft. on touchdown it tips onto its leading edge and the floor gives under the sink.
//world frame throughout, the basket's displacement under the pivot in radians
namespace BalloonSwing {
	constexpr float kTipRate = 9.0f; //rad/s, the basket rocking back onto its floor
	constexpr float kTipDamping = 0.35f;
	constexpr float kTipMax = 0.12f;
	constexpr float kHeaveRate = 14.0f;
	constexpr float kHeaveDamping = 0.4f;
	constexpr float kGustTime = 2.5f; //s, how long one gust leans the same way
	constexpr float kGroundRate = 4.0f; //rad/s, a basket standing on its floor
	constexpr float kLiftRate = 3.0f; //rad/s, the basket bobbing on its cables
	constexpr float kLiftDamping = 0.22f;
	constexpr float kLiftLag = 0.4f; //s, smoothing of the climb's change
	constexpr float kBlastPush = 0.6f; //m/s2, the burner jet's reaction on its frame as a share of the load

	struct State {
		float sx = 0, sy = 0, wx = 0, wy = 0; //basket displacement and its rate
		float tx = 0, ty = 0, twx = 0, twy = 0; //tip of the basket's top toward travel
		float heave = 0, heaveRate = 0; //units, the floor giving under a touchdown
		float lift = 0, liftRate = 0, climbAccel = 0, prevZ = 0; //units the basket hangs below its rest on the cables
		float gx = 0, gy = 0; //m/s2 of gust
		float prevX = 0, prevY = 0;
		bool havePrev = false, grounded = true;
		unsigned noise = 0x2545F491u;
	};

	struct Input {
		float dt = 0;
		float vx = 0, vy = 0, vz = 0; //m/s of the basket
		float climb = 0; //m/s, the balloon model's own climb, smoother than the body's
		float burner = 0; //0..1
		bool grounded = true;
		float aloft = 0; //0 on the ground to 1 clear of it
		float wind = 0; //0..1, the weather wind's push at this height
	};

	struct Pose {
		float pitch = 0, roll = 0; //swing, about the pivot
		float tipPitch = 0, tipRoll = 0; //tip, about the leading floor edge
		float tipForward = 0, tipLeft = 0; //unit direction of that edge
		float heave = 0;
	};

	inline float Gauss(unsigned& seed)
	{
		float sum = 0;
		for (int i = 0; i < 4; ++i) {
			seed = seed * 1664525u + 1013904223u;
			sum += (float)(seed >> 8) / 16777216.0f;
		}
		return (sum - 2.0f) * 1.7320508f;
	}

	inline void Spring(float& x, float& v, float target, float rate, float damping, float dt)
	{
		v += (-(x - target) * rate * rate - 2.0f * damping * rate * v) * dt;
		x += v * dt;
	}

	inline void Step(State& s, const BalloonDynamics::Params& p, const Input& in)
	{
		float dt = in.dt;
		if (!std::isfinite(dt) || dt <= 0 || !std::isfinite(in.vx) || !std::isfinite(in.vy)) return;
		if (dt > 0.05f) dt = 0.05f;
		float ax = 0, ay = 0, az = 0;
		float climb = std::isfinite(in.climb) ? in.climb : 0;
		if (s.havePrev) {
			ax = (in.vx - s.prevX) / dt;
			ay = (in.vy - s.prevY) / dt;
			az = (climb - s.prevZ) / dt;
		}
		s.prevX = in.vx;
		s.prevY = in.vy;
		s.prevZ = climb;
		s.havePrev = true;
		float aloft = BalloonDynamics::Clamp(in.aloft, 0, 1);
		float wind = BalloonDynamics::Clamp(in.wind, 0, 1);
		float spread = p.swingGust * wind * aloft * std::sqrt(2.0f / kGustTime);
		float decay = std::exp(-dt / kGustTime);
		s.gx = s.gx * decay + spread * std::sqrt(dt) * Gauss(s.noise);
		s.gy = s.gy * decay + spread * std::sqrt(dt) * Gauss(s.noise);
		float length = p.swingPivot / 70.0f;
		float hanging = length > 0.5f ? std::sqrt(BalloonDynamics::kGravity / length) : kGroundRate;
		//on the ground the basket stands on its floor and the swing dies within a beat
		float rate = kGroundRate + (hanging - kGroundRate) * aloft;
		float damping = 1.0f + (p.swingDamping - 1.0f) * aloft;
		Spring(s.sx, s.wx, -(ax + s.gx) / BalloonDynamics::kGravity, rate, damping, dt);
		Spring(s.sy, s.wy, -(ay + s.gy) / BalloonDynamics::kGravity, rate, damping, dt);
		float reach = std::sqrt(s.sx * s.sx + s.sy * s.sy);
		if (reach > p.swingMax && reach > 0) {
			float k = p.swingMax / reach;
			s.sx *= k;
			s.sy *= k;
			s.wx *= k;
			s.wy *= k;
		}
		if (in.grounded && !s.grounded) {
			float drift = std::sqrt(in.vx * in.vx + in.vy * in.vy);
			float kick = p.tipGain * (drift < 6.0f ? drift : 6.0f);
			if (drift > 0.05f) {
				s.twx += in.vx / drift * kick;
				s.twy += in.vy / drift * kick;
			}
			float sink = in.vz < 0 ? -in.vz : 0;
			s.heaveRate -= p.touchdownDip * kHeaveRate * (sink < 8.0f ? sink : 8.0f);
		}
		s.grounded = in.grounded;
		Spring(s.tx, s.twx, 0, kTipRate, kTipDamping, dt);
		Spring(s.ty, s.twy, 0, kTipRate, kTipDamping, dt);
		float tip = std::sqrt(s.tx * s.tx + s.ty * s.ty);
		if (tip > kTipMax) {
			float k = kTipMax / tip;
			s.tx *= k;
			s.ty *= k;
		}
		Spring(s.heave, s.heaveRate, 0, kHeaveRate, kHeaveDamping, dt);
		s.heave = BalloonDynamics::Clamp(s.heave, -24.0f, 6.0f);
		//the envelope takes up a change of lift first and the burner's jet pushes its frame down
		s.climbAccel += (az - s.climbAccel) * (1.0f - std::exp(-dt / kLiftLag));
		float burner = BalloonDynamics::Clamp(in.burner, 0, 1);
		float sag = -p.liftHeave * aloft * (BalloonDynamics::Clamp(s.climbAccel, -2.0f, 2.0f) + kBlastPush * burner);
		Spring(s.lift, s.liftRate, sag, kLiftRate, kLiftDamping, dt);
		s.lift = BalloonDynamics::Clamp(s.lift, -24.0f, 12.0f);
	}

	//heading is the hull's, clockwise from world +y. model x forward, y left, and a positive
	//pitch leans the top forward, a positive roll leans it right
	inline Pose ModelPose(const State& s, float heading, float aloft)
	{
		Pose pose;
		float sh = std::sin(heading), ch = std::cos(heading);
		float scale = BalloonDynamics::Clamp(aloft, 0, 1);
		float forward = (s.sx * sh + s.sy * ch) * scale;
		float left = (-s.sx * ch + s.sy * sh) * scale;
		pose.pitch = -forward;
		pose.roll = left;
		float tf = s.tx * sh + s.ty * ch, tl = -s.tx * ch + s.ty * sh;
		pose.tipPitch = tf;
		pose.tipRoll = -tl;
		float tip = std::sqrt(tf * tf + tl * tl);
		if (tip > 1e-4f) {
			pose.tipForward = tf / tip;
			pose.tipLeft = tl / tip;
		}
		pose.heave = s.heave + s.lift;
		return pose;
	}
}
