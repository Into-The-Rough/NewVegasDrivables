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
#include "drivables/DeckGrindRuntime.h"
#include "drivables/DeckSlopeRuntime.h"
#include "drivables/RideControls.h"
#include "drivables/SupportRide.h"
#include "drivables/Log.h"
#include "drivables/Hints.h"
#include "dynamics/DeckSlope.h"
#include "dynamics/DeckOllie.h"
#include <cmath>

namespace Drivables::DeckSlopeRuntime {
	static DeckSlope::Turn s_turn;
	static UInt32 s_frame = 0;
	//the body's pitch rate is noisy on its springs, a pump reads it smoothed over this long
	constexpr float kPitchSmoothSeconds = 0.08f;
	static float s_pitchUp = 0, s_pump = 0, s_pumpGain = 0, s_pumpTime = 0;
	//seconds in which a cycle in the air loses the turning it left the ground with
	constexpr float kAirHoldSeconds = 0.08f;

	//the vertical part of the board's nose, column 0 of its root
	static float NoseZ() { return s_hkRoot->m_transformWorld.rotate.cr[2][0]; }

	static float NoseDegrees(float noseZ)
	{
		if (noseZ > 1.0f) noseZ = 1.0f;
		else if (noseZ < -1.0f) noseZ = -1.0f;
		return asinf(noseZ) * 57.2958f;
	}

	//a cycle with a tyre down has stalled on its surface's slope along the nose, a front wheel hanging in the air
	//is not one. clear of the surface it is the nose's own climb, the top of an air
	static float CycleClimb()
	{
		if (!SupportRide::Touching()) return NoseZ();
		NiVector3 up;
		SupportRide::QueryUp(up);
		const NiMatrix33& r = s_hkRoot->m_transformWorld.rotate;
		float nose[3] = {r.cr[0][0], r.cr[1][0], r.cr[2][0]}, surface[3] = {up.x, up.y, up.z};
		return DeckSlope::SurfaceClimb(nose, surface);
	}

	//a board, and a pedal cycle that rides ramps, turn round where they stall on a slope
	static bool TurnsRound() { return s_cfg.deckPropulsion || (s_cfg.supportRide && s_cfg.bicycle && !s_cfg.motorcycle); }

	float Grade()
	{
		if (!s_cfg.deckPropulsion || !HkActive() || !s_hkRoot || s_airborne || s_rollover || s_hkRollover.active) return 0;
		float pump = s_cur == &s_playerSession && DrivablesFrame() - s_frame <= 1 ? s_pump : 0;
		return DeckSlope::Acceleration(NoseZ()) + pump;
	}

	static void EndPump()
	{
		if (s_pumpTime > 0.15f) {
			Log("deck pump: %+.2f m/s over %.2fs", s_pumpGain, s_pumpTime);
			Hints::Used("deck.pump");
		}
		s_pump = s_pumpGain = s_pumpTime = 0;
	}

	//the up's vertical part under which a face is steep enough that a front tyre past its top has left for the air
	constexpr float kLipFaceUp = 0.5f;

	//the front tyre has gone past the top of a steep face the rear still stands on, nothing is in its reach
	static bool OverLip()
	{
		if (!SupportRide::Touching() || s_cur->springs.fWheelGnd[0] || !s_cur->springs.fWheelGnd[2]) return false;
		NiVector3 up;
		SupportRide::QueryUp(up);
		return up.z < kLipFaceUp;
	}

	bool AirHeld()
	{
		return s_cur == &s_playerSession && TurnsRound() && !s_cfg.deckPropulsion && (SupportRide::Clear() || OverLip());
	}

	bool Turning() { return s_turn.active && s_cur == &s_playerSession && DrivablesFrame() - s_frame <= 1; }

	void Update(float dt)
	{
		//other banks step through here between the player's frames
		if (s_cur != &s_playerSession) return;
		if (!TurnsRound() || !HkActive() || !s_hkRoot || !s_driving || s_aiDriving || s_cur->passiveMotion || s_mountPhase
			|| s_cur->flightAuthority || s_rollover || s_hkRollover.active || s_impactBailoutPending || s_balanceBailoutPending) {
			s_turn = DeckSlope::Turn();
			s_pitchUp = 0;
			EndPump();
			return;
		}
		s_frame = DrivablesFrame();
		DeckSlope::TurnInput in;
		in.noseZ = s_cfg.deckPropulsion ? NoseZ() : CycleClimb();
		if (!s_cfg.deckPropulsion) in.slope = DeckSlope::kCycleTurnSlope;
		in.steer = (RideControls::Held(RideControls::Action::MoveRight) ? 1.0f : 0.0f)
			- (RideControls::Held(RideControls::Action::MoveLeft) ? 1.0f : 0.0f);
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		const auto& rotation = body->motion.motionState.transform.rotation;
		const hkVector4& angular = body->motion.angVelocity;
		//a cycle's pace is along its nose in the world, m/s: it leaves a ramp's top still climbing
		float nosePace = s_cur->planarMotion.fvWX * rotation.cr[0][0] + s_cur->planarMotion.fvWY * rotation.cr[0][1]
			+ s_fVertVel * rotation.cr[0][2];
		in.speed = s_cfg.deckPropulsion ? s_cur->deckRide.motion.velocity : nosePace;
		//the deck's up is column 2, a pivot is about it
		in.spin = angular.x * rotation.cr[2][0] + angular.y * rotation.cr[2][1] + angular.z * rotation.cr[2][2];
		in.dt = dt;
		//a board pivots on the ground, a cycle also at the top of its air off a ramp
		in.grounded = !s_airborne || !s_cfg.deckPropulsion;
		in.blocked = DeckGrindRuntime::Active() || s_cur->deckRide.flipTime > 0 || s_cur->deckRide.manualTime > 0
			|| s_cur->cyclePresentation.wheelieTime > 0;
		//the left side is column 1, a turn about it by the right hand drops the nose
		float pitchUp = -(angular.x * rotation.cr[1][0] + angular.y * rotation.cr[1][1] + angular.z * rotation.cr[1][2]);
		s_pitchUp += (pitchUp - s_pitchUp) * (1.0f - expf(-dt / kPitchSmoothSeconds));
		//the jump key held on the ground is the crouch
		s_pump = s_cfg.deckPropulsion && in.grounded && !in.blocked && !s_turn.active
			? DeckSlope::Pump(in.speed, s_pitchUp, DeckOllie::Winding(s_cur->deckRide.ollie))
			: 0;
		if (s_pump != 0) {
			s_pumpGain += s_pump * dt;
			s_pumpTime += dt;
		} else EndPump();
		DeckSlope::TurnOutput out = DeckSlope::Advance(s_turn, in);
		if (out.started) {
			Log("%s slope: kickturn %s at %.1f m/s, nose %.0f deg up the slope", s_cfg.deckPropulsion ? "deck" : "cycle",
				out.yawRate < 0 ? "right" : "left", in.speed, NoseDegrees(in.noseZ));
			//the card is about choosing the way, a turn left to itself teaches nothing
			if (s_cfg.deckPropulsion && fabsf(in.steer) >= 0.5f) Hints::Used("deck.turnround");
		}
		if (out.finished || out.interrupted)
			Log("%s slope: kickturn %s, nose %.0f deg", s_cfg.deckPropulsion ? "deck" : "cycle", out.finished ? "done" : "interrupted",
				NoseDegrees(in.noseZ));
		if (out.yawRate == 0) {
			if (AirHeld()) {
				float keep = expf(-dt / kAirHoldSeconds);
				hkVector4 held(angular.x * keep, angular.y * keep, angular.z * keep, 0);
				body->motion.SetAngularVelocity(&held);
			}
			return;
		}
		hkVector4 spin(rotation.cr[2][0] * out.yawRate, rotation.cr[2][1] * out.yawRate, rotation.cr[2][2] * out.yawRate, 0);
		body->motion.SetAngularVelocity(&spin);
	}
}
