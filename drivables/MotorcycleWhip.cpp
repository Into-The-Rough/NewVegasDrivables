#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/MotorcycleWhip.h"
#include "drivables/Config.h"
#include "internal/havok.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/Hints.h"
#include "drivables/Log.h"
#include "dynamics/MotorcycleWhipPolicy.h"
#include <cmath>

namespace Drivables::MotorcycleWhip {
	static MotorcycleWhipPolicy::State s_states[kMaxAiSessions + 1];
	static bool s_wasOut;

	static MotorcycleWhipPolicy::State& Current()
	{
		return s_states[IsAiBank(s_cur) ? 1 + (s_cur - s_aiSessions) : 0];
	}

	static bool Owns()
	{
		return s_cfg.whip && s_cfg.motorcycle && !s_cfg.hoverBike && s_cur == &s_playerSession
			&& !s_aiDriving && !s_cur->passiveMotion;
	}

	static bool WheelsClear()
	{
		if (!s_airborne || !s_landingGate.flight || s_mountPhase || s_rollover || s_hkRollover.active) return false;
		for (int w = 0; w < 4; ++w)
			if (s_cur->springs.fWheelGnd[w] || !std::isfinite(s_cur->springs.fWheelSupport[w])
				|| s_cur->springs.fWheelSupport[w] > 0.01f) return false;
		return true;
	}

	void Update(float dt)
	{
		auto& s = Current();
		if (!Owns()) {
			s = {};
			s_wasOut = false;
			return;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		MotorcycleWhipPolicy::Air(s, WheelsClear(), s_actions.steer, dt);
		bool out = std::fabs(s.angle) > 0.05f;
		if (out && !s_wasOut) Log("motorcycle whip: tail out, steer %.2f", s_actions.steer);
		s_wasOut = out;
	}

	void Land(float sideslip)
	{
		auto& s = Current();
		if (!Owns()) return;
		float angle = s.angle, peak = s.peak;
		bool trick = MotorcycleWhipPolicy::Land(s, sideslip);
		if (trick) {
			Log("evt: WHIP %.0f degrees, straightened before touchdown", peak * 57.2958f);
			Hints::Used("moto.whip");
		}
		if (s.slapper > 0)
			Log("motorcycle whip: crooked landing, whip %.0f degrees sideslip %.0f degrees, slapper %.2f",
				angle * 57.2958f, sideslip * 57.2958f, s.slapper);
	}

	float Yaw() { return Owns() ? MotorcycleWhipPolicy::Yaw(Current()) : 0; }

	float Roll() { return Owns() ? MotorcycleWhipPolicy::Roll(Current()) : 0; }

	float SteerWobble() { return Owns() ? MotorcycleWhipPolicy::Steer(Current()) : 0; }

	void Reset()
	{
		for (auto& s : s_states) s = {};
		s_wasOut = false;
	}
}
