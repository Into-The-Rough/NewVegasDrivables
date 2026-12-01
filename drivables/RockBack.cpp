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
#include "drivables/SceneApi.h"
#include "drivables/RockBack.h"
#include "drivables/ProfileConfig.h"
#include "drivables/Log.h"
#include "dynamics/RockBackCore.h"
#include <cmath>

namespace Drivables::RockBack
{
	static bool s_rocking = false;

	static float Strength(UInt32 preset)
	{
		if (preset == DrivingDynamics::kHandlingArcade) return RockBackCore::kArcadeStrength;
		if (preset == DrivingDynamics::kHandlingBalanced) return RockBackCore::kBalancedStrength;
		return 0;
	}

	static bool Eligible()
	{
		if (!HkActive() || s_cur != &s_playerSession || !s_driving || s_cur->passiveMotion
			|| s_aiDriving || s_mountPhase || !s_hkRollover.active || s_rolloverRecovering
			|| s_impactBailoutPending)
			return false;
		if (!UsesTyreContact(s_cfg) || HasExposedRider(s_cfg) || s_cfg.motorcycle || s_cfg.ascendHold)
			return false;
		float speed = sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX
			+ s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY + s_fVertVel * s_fVertVel);
		return speed < RockBackCore::kMaxSpeed;
	}

	void Update(float dt)
	{
		float strength = Strength(s_cfg.handlingPreset);
		if (strength <= 0 || !Eligible()) {
			s_rocking = false;
			return;
		}
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		float halfTrack = s_cfg.dynamicsHalfTrack > 0.5f ? s_cfg.dynamicsHalfTrack
			: (s_cfg.probeHalfWidth > 0.5f ? s_cfg.probeHalfWidth : 0);
		float massInv = body->motion.bodyMassInv;
		if (massInv <= 0 || halfTrack <= 0) return;
		//havok world units are a tenth of a metre, gravity 9.81 m/s^2, inverse inertia local x is roll
		float tip = RockBackCore::TipAcceleration(1.0f / massInv, 9.81f * 70.0f / kGameUnitsPerHavok,
			halfTrack / kGameUnitsPerHavok, body->motion.inertia.x);
		const auto& rotation = body->motion.motionState.transform.rotation;
		const hkVector4& angular = body->motion.angVelocity;
		float nose[3] = { rotation.cr[0][0], rotation.cr[0][1], rotation.cr[0][2] };
		float rollRate = angular.x * nose[0] + angular.y * nose[1] + angular.z * nose[2];
		float delta = RockBackCore::Step(s_actions.steer, rollRate, tip * strength, dt);
		if (delta == 0) return;
		if (!s_rocking)
			Log("rock back: %s, tip %.1f rad/s2 x %.1f, up %.2f", HandlingPresetName(s_cfg.handlingPreset),
				tip, strength, s_hkFrame.upDot);
		s_rocking = true;
		hkVector4 shifted(angular.x + nose[0] * delta, angular.y + nose[1] * delta,
			angular.z + nose[2] * delta, 0);
		body->motion.SetAngularVelocity(&shifted);
	}
}
