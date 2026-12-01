#pragma once
#include <cmath>

//a bike with no reverse gear backs up on the rider's feet: both plant, the push fades out at
//walking pace, and each planted foot drifts forward under the hip as the bike moves back until
//it lifts and plants behind again, the two feet half a stride apart
namespace Drivables::PaddleReverse {
	constexpr float kStride = 34.0f; //units a planted foot travels under the hip before it lifts
	constexpr float kSwingTime = 0.25f; //s in the air between plants at a slow walk
	constexpr float kSwingShare = 0.7f; //share of the other foot's planted time a swing may take at speed
	constexpr float kHover = 7.0f; //units the swinging foot clears the ground
	constexpr float kFootOut = 11.0f; //units the feet land out from the hips
	constexpr float kWeightRate = 5.0f; //1/s, feet leave and regain the pegs
	constexpr float kPushFadeStart = 0.6f; //share of the paddle speed where the push begins to fade

	inline float Unit(float x) { return !(x > 0) ? 0 : x > 1 ? 1
															 : x; }

	inline float Smooth(float t)
	{
		t = Unit(t);
		return t * t * (3 - 2 * t);
	}

	//backward acceleration from the feet, m/s^2, nothing once walking pace is reached
	inline float Push(float paddle, float backward, float paddleSpeed, float accel)
	{
		if (!(paddle > 0) || !(accel > 0) || !(paddleSpeed > 0)) return 0;
		float fade = Smooth((backward - kPushFadeStart * paddleSpeed) / ((1 - kPushFadeStart) * paddleSpeed));
		return accel * Unit(paddle) * (1 - fade);
	}

	inline float Weight(float weight, bool want, float dt)
	{
		if (!(dt > 0)) return weight;
		weight += (want ? kWeightRate : -kWeightRate) * dt;
		return weight < 0 ? 0 : weight > 1 ? 1
										   : weight;
	}

	struct Foot {
		float rel = 0; //station along the bike's forward axis relative to the hip, units
		float swing = 0; //s left in the air
		float swingTime = 0;
		float from = 0, to = 0;
	};

	//the feet start planted half a stride apart so they take turns
	inline void Begin(Foot& left, Foot& right)
	{
		left = Foot();
		right = Foot();
		left.rel = -kStride * 0.25f;
		right.rel = kStride * 0.25f;
	}

	//advances one foot, backward is the bike's reverse speed in units/s, rel and lift come
	//back for the leg target
	inline void Step(Foot& f, float backward, float dt, float& rel, float& lift)
	{
		if (!(dt > 0)) dt = 0;
		if (!(backward > 0)) backward = 0;
		if (f.swing > 0) {
			f.swing -= dt;
			float s = f.swingTime > 0 ? 1 - f.swing / f.swingTime : 1;
			if (f.swing <= 0) {
				f.swing = 0;
				f.rel = f.to;
				s = 1;
			} else f.rel = f.from + (f.to - f.from) * Smooth(s);
			rel = f.rel;
			lift = kHover * std::sin(3.14159265f * Unit(s));
			return;
		}
		f.rel += backward * dt;
		if (f.rel > kStride * 0.5f) {
			f.from = f.rel;
			f.to = -kStride * 0.5f;
			float planted = backward > 1 ? kStride * 0.5f / backward : kSwingTime / kSwingShare;
			f.swingTime = kSwingTime < planted * kSwingShare ? kSwingTime : planted * kSwingShare;
			f.swing = f.swingTime;
		}
		rel = f.rel;
		lift = 0;
	}

	inline bool Planted(const Foot& f) { return f.swing <= 0; }
}
