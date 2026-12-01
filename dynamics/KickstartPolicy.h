#pragma once
#include <cmath>

//a kickstarted engine catches at the bottom of the stroke, the first start of the session only,
//and it dies when the clutch is held against the brake
namespace Drivables::KickstartPolicy {
	constexpr float kStroke = 0.9f; //s per kick, lift, drive and return
	constexpr float kTop = 0.30f; //stroke share spent lifting the foot to the lever top
	constexpr float kStamp = 0.5f; //stroke share at the bottom of the lever
	constexpr float kEngage = 0.34f; //stroke share where the lever picks up and the ratchet sounds
	constexpr float kCatchLead = 1.05f; //s between the catch sample and the running loops
	constexpr float kLift = 24.0f; //units the foot rises to the lever top
	constexpr float kBottom = 9.0f; //units the foot drives below the peg
	constexpr float kForward = 12.0f; //units forward of the peg at the top
	constexpr float kOut = 7.0f; //units outward through the stroke

	inline float Unit(float x) { return !(x > 0) ? 0 : x > 1 ? 1
															 : x; }

	inline float Smooth(float t)
	{
		t = Unit(t);
		return t * t * (3 - 2 * t);
	}

	inline float CatchTime(unsigned kicks) { return kicks ? (kicks - 1) * kStroke + kStamp * kStroke : 0; }

	inline float Sequence(unsigned kicks) { return kicks * kStroke; }

	//stroke index and its 0..1 phase at this point of the sequence, false once every kick is done
	inline bool Stroke(float elapsed, unsigned kicks, unsigned& index, float& t)
	{
		if (!kicks || !(elapsed >= 0) || elapsed >= Sequence(kicks)) return false;
		index = (unsigned)(elapsed / kStroke);
		if (index >= kicks) index = kicks - 1;
		t = Unit((elapsed - index * kStroke) / kStroke);
		return true;
	}

	//lift to the lever top, a sharp drive to the bottom, an easy return to the peg
	inline void FootPath(float t, float& up, float& forward, float& outward)
	{
		if (t < kTop) {
			float s = Smooth(t / kTop);
			up = kLift * s;
			forward = kForward * s;
			outward = kOut * s;
		} else if (t < kStamp) {
			float s = (t - kTop) / (kStamp - kTop);
			s = s * s;
			up = kLift - (kLift + kBottom) * s;
			forward = kForward - kForward * 0.4f * s;
			outward = kOut;
		} else {
			float s = Smooth((t - kStamp) / (1 - kStamp));
			up = -kBottom * (1 - s);
			forward = kForward * 0.6f * (1 - s);
			outward = kOut * (1 - s);
		}
	}

	struct Stall { float hold = 0; };

	//throttle against the brake at a standstill with the clutch in stalls the engine after holdTime
	inline bool StallStep(Stall& s, bool running, float throttle, float brake, float speed, float clutch,
		float holdTime, float dt)
	{
		bool lugging = running && holdTime > 0 && throttle >= 0.3f && brake >= 0.5f
			&& std::fabs(speed) < 0.4f && clutch > 0.5f;
		if (!lugging || !(dt > 0)) {
			s.hold = 0;
			return false;
		}
		s.hold += dt;
		if (s.hold < holdTime) return false;
		s.hold = 0;
		return true;
	}
}
