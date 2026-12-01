#pragma once

#include <cmath>

//a board in the air stays under its rider's feet: its tilt is drawn level and its nose to the line it travels
namespace DeckAirCore
{
	//rad/s of righting for a unit of tilt sine
	constexpr float kLevelGain = 6.0f;
	//rad/s of turn for a radian between the nose and the travel line
	constexpr float kHeadingGain = 5.0f;
	//1/s, how fast the spin is drawn to its target
	constexpr float kHold = 12.0f;
	constexpr float kMaxRate = 6.0f;

	struct Vec
	{
		float x = 0, y = 0, z = 0;
	};

	inline bool Finite(const Vec& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

	inline float Capped(float rate) { return rate > kMaxRate ? kMaxRate : (rate < -kMaxRate ? -kMaxRate : rate); }

	//nose and up are the body's axes in the world with z up, spin its angular velocity in rad/s, travel its planar
	//velocity in the same world and travelling whether that is fast enough to give a line. returns the spin to set
	inline Vec Step(const Vec& nose, const Vec& up, const Vec& spin, float travelX, float travelY, bool travelling, float dt)
	{
		if (!Finite(nose) || !Finite(up) || !Finite(spin) || !std::isfinite(travelX) || !std::isfinite(travelY)
			|| !(dt > 0) || dt > 0.1f) return spin;
		//the axis that turns the body's up onto the world's, its length the tilt's sine
		float levelX = up.y, levelY = -up.x;
		float sine = std::sqrt(levelX * levelX + levelY * levelY);
		if (up.z < 0) {
			//past a quarter turn the sine falls again, an upturned board rights at the full rate
			if (sine > 0.001f) {
				levelX /= sine;
				levelY /= sine;
			} else {
				levelX = nose.x;
				levelY = nose.y;
			}
		}
		Vec target;
		target.x = Capped(levelX * kLevelGain);
		target.y = Capped(levelY * kLevelGain);
		float noseLength = std::sqrt(nose.x * nose.x + nose.y * nose.y);
		if (travelling && noseLength > 0.2f) {
			float forward = nose.x * travelX + nose.y * travelY;
			float side = nose.x * travelY - nose.y * travelX;
			//a board rolling tail first keeps its tail to the line
			if (forward < 0) {
				forward = -forward;
				side = -side;
			}
			target.z = Capped(std::atan2(side, forward) * kHeadingGain);
		}
		float blend = 1.0f - std::exp(-kHold * dt);
		Vec out;
		out.x = spin.x + (target.x - spin.x) * blend;
		out.y = spin.y + (target.y - spin.y) * blend;
		out.z = spin.z + (target.z - spin.z) * blend;
		return out;
	}
}
