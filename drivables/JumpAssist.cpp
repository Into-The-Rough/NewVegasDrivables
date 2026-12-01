#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/JumpAssist.h"
#include "drivables/Log.h"
#include "dynamics/JumpAssistCore.h"
#include <cmath>

namespace Drivables::JumpAssist
{
	static float s_flight = 0, s_corrected = 0, s_peakPitch = 0;

	const char* LevelName(unsigned level)
	{
		if (level == JumpAssistCore::kFun) return "fun";
		if (level == JumpAssistCore::kBalanced) return "balanced";
		return "realistic";
	}

	static bool Eligible()
	{
		if (!HkActive() || s_cur != &s_playerSession || !s_driving || s_cur->passiveMotion
			|| s_aiDriving || s_mountPhase || !s_airborne || s_cur->flightAuthority
			|| s_rollover || s_hkRollover.active || s_impactBailoutPending)
			return false;
		if (s_cfg.fixedWing || s_cfg.hopper || s_cfg.hoverBike || s_cfg.boat
			|| s_cfg.motorcycle || s_cfg.bicycle || s_cfg.livingMount)
			return false;
		for (int w = 0; w < 4; ++w)
			if (s_cur->springs.fWheelGnd[w] || !std::isfinite(s_cur->springs.fWheelSupport[w])
				|| s_cur->springs.fWheelSupport[w] > 0.01f) return false;
		return true;
	}

	static void Finish()
	{
		if (s_flight > 0.5f && s_corrected != 0)
			Log("jump assist: %s, %.2fs in the air, pitch rate corrected %+.0f deg/s, steepest %+.0f deg",
				LevelName(s_cfgGlobal.jumpAssist), s_flight, s_corrected * 57.2958f, s_peakPitch * 57.2958f);
		s_flight = s_corrected = s_peakPitch = 0;
	}

	void Update(float dt)
	{
		JumpAssistCore::Tuning tuning = JumpAssistCore::Resolve(s_cfgGlobal.jumpAssist);
		if (tuning.maxAccel <= 0 || !Eligible()) {
			Finish();
			return;
		}
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		const auto& rotation = body->motion.motionState.transform.rotation;
		const hkVector4& angular = body->motion.angVelocity;
		//column 0 is the nose, column 1 the left side, spin about +left drops the nose
		float noseZ = rotation.cr[0][2];
		float pitch = asinf(noseZ < -1.0f ? -1.0f : noseZ > 1.0f ? 1.0f : noseZ);
		float rate = -(angular.x * rotation.cr[1][0] + angular.y * rotation.cr[1][1]
			+ angular.z * rotation.cr[1][2]);
		float rollSine = rotation.cr[1][2];
		float delta = JumpAssistCore::Step(tuning, pitch, rate, rollSine, s_flight, dt);
		s_flight += dt;
		if (std::fabs(pitch) > std::fabs(s_peakPitch)) s_peakPitch = pitch;
		if (delta == 0) return;
		hkVector4 shifted(angular.x - rotation.cr[1][0] * delta,
			angular.y - rotation.cr[1][1] * delta,
			angular.z - rotation.cr[1][2] * delta, 0);
		body->motion.SetAngularVelocity(&shifted);
		s_corrected += delta;
	}
}
