#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/TravelStop.h"
#include "drivables/SupportRide.h"
#include "drivables/Log.h"
#include "drivables/BicycleStability.h"
#include "drivables/EasyBikes.h"
#include "dynamics/BicyclePitch.h"

namespace Drivables::BicycleStability
{
	void Update(float dt, bool trace)
	{
		if (!s_cfg.bicycle || s_cfg.motorcycle || s_cfg.rigidDeck || s_cfg.deckPropulsion
			|| EasyBikes::Preset(s_cfg) == DrivingDynamics::kHandlingSim
			|| !HkActive() || !s_hkBody || !s_hkRef || s_cur->passiveMotion
			|| s_mountPhase || s_airborne || s_jumpGrace > 0 || s_rollover || s_hkRollover.active
			|| s_cur->cyclePresentation.wheelieTime > 0
			|| DrivingDynamics::InClearAir(s_landingGate) || SupportRide::Enabled()) return;
		auto& motion = ((hkpRigidBody*)s_hkBody)->motion;
		if (motion.type != hkpMotion::kMotionType_Sphere
			&& motion.type != hkpMotion::kMotionType_Box) return;
		float front = s_cfg.dynamicsFrontDistance, rear = s_cfg.dynamicsRearDistance;
		if (front <= 0.5f || rear <= 0.5f) return;
		float half = s_cfg.dynamicsHalfTrack > 0.5f
			? s_cfg.dynamicsHalfTrack : s_cfg.probeHalfWidth;
		float groundUp[3];
		if (!TravelStop::GroundNormal(front, rear, half, groundUp)) return;
		float rotation[9];
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				rotation[r * 3 + c] = motion.motionState.transform.rotation.cr[c][r];
		float support = 0;
		bool nearTyre = false;
		for (int w = 0; w < 4; ++w) {
			float ax = w < 2 ? front : -rear;
			float ay = (w & 1) ? -half : half;
			float gap = s_hkRef->position.z + rotation[6] * ax + rotation[7] * ay
				- s_cur->springs.fGndZ[w];
			float travel = w < 2 ? s_cfg.travelF : s_cfg.travelR;
			if (std::isfinite(gap) && std::fabs(gap) <= travel * 2.0f) nearTyre = true;
			support += s_cur->springs.fWheelSupport[w] * 0.25f;
		}
		if (!nearTyre) return;
		float angular[3] = { motion.angVelocity.x, motion.angVelocity.y, motion.angVelocity.z };
		float damped[3];
		bool changed = BicyclePitch::Damp(rotation, angular, groundUp, support, dt, damped);
		if (!changed)
			for (int i = 0; i < 3; ++i) damped[i] = angular[i];
		float forward[3] = {rotation[0], rotation[3], rotation[6]}, left[3] = {rotation[1], rotation[4], rotation[7]};
		float up[3] = {rotation[2], rotation[5], rotation[8]}, held[3], level = SupportFrameCore::LevelBlend(groundUp[2]);
		if (EasyBikes::Active() && EasyRoads::Upright(groundUp, forward, left, up, damped, level, held)) {
			for (int i = 0; i < 3; ++i) damped[i] = held[i];
			changed = true;
		}
		if (EasyBikes::Hold() && EasyRoads::Lean(groundUp, up, damped, level, held)) {
			for (int i = 0; i < 3; ++i) damped[i] = held[i];
			changed = true;
		}
		if (!changed) return;
		hkVector4 velocity(damped[0], damped[1], damped[2], 0);
		//sphere and box slot 0x44 copy the aligned vector into motion +0xe0 (0xc864d0)
		motion.SetAngularVelocity(&velocity);
		if (trace)
			Log("bicycle pitch: ref %08X angular %.3f/%.3f/%.3f -> %.3f/%.3f/%.3f support %.2f",
				s_hkRef->refID, angular[0], angular[1], angular[2], damped[0], damped[1], damped[2], support);
	}
}
