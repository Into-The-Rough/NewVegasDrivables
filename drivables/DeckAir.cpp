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
#include "drivables/DeckAir.h"
#include "drivables/Log.h"
#include "dynamics/DeckAirCore.h"
#include "dynamics/DeckGrind.h"
#include <cmath>

namespace Drivables::DeckAir {
	//m/s of planar speed that give the board a travel line
	constexpr float kTravelSpeed = 1.0f;
	static float s_flight = 0, s_tilt = 0, s_spin = 0;

	static void Finish()
	{
		if (s_flight > 0.2f)
			Log("deck air: %.2fs in the air, tilted %.0f deg at most, spin %.1f rad/s at take-off", s_flight,
				s_tilt * 57.2958f, s_spin);
		s_flight = s_tilt = s_spin = 0;
	}

	bool Aloft()
	{
		if (s_airborne || s_landingGate.flight) return true;
		if (!s_hkRef) return false;
		float ride = std::isfinite(s_cur->roadSupport.rideRest) ? s_cur->roadSupport.rideRest : 0;
		float ground = s_cur->springs.fGndZ[0];
		for (unsigned w = 1; w < 4; w++)
			if (s_cur->springs.fGndZ[w] > ground) ground = s_cur->springs.fGndZ[w];
		return DeckGrind::Clear(s_hkRef->position.z - ride, ground);
	}

	void Update(float dt)
	{
		if (!s_cfg.deckPropulsion || !HkActive() || !s_driving || s_cur->passiveMotion || s_mountPhase || !s_airborne
			|| s_cur->flightAuthority || s_rollover || s_hkRollover.active || s_impactBailoutPending
			|| s_balanceBailoutPending) {
			Finish();
			return;
		}
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		const auto& rotation = body->motion.motionState.transform.rotation;
		const hkVector4& angular = body->motion.angVelocity;
		//column 0 is the nose, column 2 the deck's up
		DeckAirCore::Vec nose{rotation.cr[0][0], rotation.cr[0][1], rotation.cr[0][2]};
		DeckAirCore::Vec up{rotation.cr[2][0], rotation.cr[2][1], rotation.cr[2][2]};
		DeckAirCore::Vec spin{angular.x, angular.y, angular.z};
		float travelX = s_cur->planarMotion.fvWX, travelY = s_cur->planarMotion.fvWY;
		bool travelling = travelX * travelX + travelY * travelY > kTravelSpeed * kTravelSpeed;
		if (s_flight == 0) s_spin = sqrtf(spin.x * spin.x + spin.y * spin.y + spin.z * spin.z);
		float tilt = acosf(up.z < -1.0f ? -1.0f : up.z > 1.0f ? 1.0f
															  : up.z);
		if (tilt > s_tilt) s_tilt = tilt;
		s_flight += dt;
		DeckAirCore::Vec next = DeckAirCore::Step(nose, up, spin, travelX, travelY, travelling, dt);
		hkVector4 held(next.x, next.y, next.z, 0);
		body->motion.SetAngularVelocity(&held);
	}
}
