#pragma once
#include <cmath>
#include "RecoveryPlacement.h"

namespace MotorcycleStance
{
	constexpr unsigned kProfile = 0x000AE9;
	constexpr float kLean = .174532925f;
	constexpr float kMaximumSlope = .20943951f;
	constexpr float kStopSpeed = .18f;
	//radians a second under which a body is not turning over
	constexpr float kStopTurn = .15f;
	constexpr float kContacts[3][3] = {{70,0,4.2f}, {-50,0,4.2f}, {-15,31,9.666136f}};
	constexpr unsigned kShurikenProfile = 0x000DB0;
	constexpr unsigned kScramblerProfile = 0x000DB4;
	constexpr float kShurikenContacts[3][3] = {{53.55f, 0, 0}, {-53.55f, 0, 0}, {-20, 22, 3.8791936f}};
	constexpr float kScramblerContacts[3][3] = {{50.75f, 0, 0}, {-50.75f, 0, 0}, {-20, 22, 3.8791936f}};
	//units a resting body may sit from its tyre stance, and the slack over its hull's clearance when it rests on that hull
	constexpr float kRestReach = 12.0f, kHullRestSlack = 4.0f;
	//rise is the stance above the body. a body on its hull sits the hull's clearance under its stance
	inline bool WithinRest(float rise, float hullClearance)
	{
		float up = hullClearance + kHullRestSlack > kRestReach ? hullClearance + kHullRestSlack : kRestReach;
		return rise >= -kRestReach && rise <= up;
	}
	//units a tyre may sit off the ground under it and still stand on it
	constexpr float kStandGap = 5.0f;
	inline bool OnGround(float gap)
	{
		return std::fabs(gap) <= kStandGap;
	}
	inline bool SupportsProfile(unsigned profile)
	{
		return profile == kProfile || profile == kShurikenProfile || profile == kScramblerProfile;
	}
	inline const float (&Contacts(unsigned profile))[3][3]
	{
		return profile == kShurikenProfile ? kShurikenContacts
			: profile == kScramblerProfile ? kScramblerContacts
										   : kContacts;
	}
	inline bool Rotation(float heading, float pitch, float roll, bool parked, float (&out)[3][4],
		float limit = kMaximumSlope)
	{
		if (std::fabs(pitch) > limit || std::fabs(roll) > limit
			|| !RecoveryPlacement::GroundRotation(heading, pitch, roll, out)) return false;
		if (parked) for (unsigned a = 0; a < 3; ++a) {
			float left = out[1][a], up = out[2][a];
			out[1][a] = std::cos(kLean)*left - std::sin(kLean)*up;
			out[2][a] = std::sin(kLean)*left + std::cos(kLean)*up;
		}
		return true;
	}
	//three non-collinear tyre/stand samples define the support plane, not a four-wheel car stance
	inline bool Fit(const float (&x)[3], const float (&y)[3], const float (&z)[3],
		float& pitch, float& roll, float limit = kMaximumSlope)
	{
		for (unsigned i = 0; i < 3; ++i)
			if (!std::isfinite(x[i]) || !std::isfinite(y[i]) || !std::isfinite(z[i])) return false;
		float dx1=x[1]-x[0], dy1=y[1]-y[0], dz1=z[1]-z[0];
		float dx2=x[2]-x[0], dy2=y[2]-y[0], dz2=z[2]-z[0];
		float det=dx1*dy2-dx2*dy1;
		if (std::fabs(det) < 100) return false;
		pitch=std::atan((dz1*dy2-dz2*dy1)/det);
		roll=std::atan((dx1*dz2-dx2*dz1)/det);
		return std::fabs(pitch) <= limit && std::fabs(roll) <= limit;
	}
}
