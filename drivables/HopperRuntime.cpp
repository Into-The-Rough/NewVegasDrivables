#include "nvse/GameAPI.h"
#include "Hints.h"
#include "RideControls.h"
#include "nvse/GameObjects.h"
#include "HopperRuntime.h"
#include "ControllerSupport.h"
#include "Config.h"
#include "SessionLimits.h"
#include "HavokBodyApi.h"
#include "HopperContactSound.h"
#include "SuspensionAudioApi.h"
#include "PlayerDriveInput.h"
#include "Log.h"
#include <cmath>

namespace Drivables::HopperRuntime
{
	static float s_hopTelem = 0;
	static float s_aiHopHang[kMaxAiSessions] = {};

	bool SettledForGate(const State& state, const ControllerSupport::State& jump,
		float forward, float sideways, float vertical, bool airborne, bool rollover)
	{
		return state.contact && !airborne && !rollover && !state.bounce.flightActive
			&& !state.bounce.commanded && state.bounce.groundedTime >= HopperDynamics::kGroundSettleTime
			&& state.charge == 0 && jump.launchMS <= 0 && jump.jumpGrace <= 0
			&& HopperDynamics::Still(forward, sideways, vertical);
	}

	void Advance(State& state, ControllerSupport::State& jump, const Config& c, const Frame& frame)
	{
		TESObjectREFR* veh = frame.vehicle;
		float dt = frame.dt, throttle = frame.throttle;
		float hopperIntent = c.hopper
			? HopperDynamics::CommandIntent(throttle) : 0;
		if (c.hopper) state.bounce.commanded = hopperIntent >= 0.08f;
		//a restitution ball dribbles in micro-bounces that flicker the contact flags
		//and starve the settle timer, near-ground counts as grounded for the hop
		//the ball is grounded when it touches: its centre within a radius and a
		//little of the highest probed ground, or of the lowest on a dribble. the
		//suspension contact flags reach a whole overtravel further and a hop that
		//trusted them relaunched from seventy units up and never came down
		//ground above the base even at the lowest probe is a ceiling or wall the ball is under
		constexpr float kContactPenetration = 2.0f;
		bool hopperNear = false;
		if (c.hopper && veh) {
			float minGnd = frame.ground[0], maxGnd = frame.ground[0];
			for (int w = 1; w < 4; w++) {
				if (frame.ground[w] < minGnd) minGnd = frame.ground[w];
				if (frame.ground[w] > maxGnd) maxGnd = frame.ground[w];
			}
			float highGap = veh->position.z - maxGnd, lowGap = veh->position.z - minGnd;
			hopperNear = lowGap >= -kContactPenetration && (lowGap < 30.0f
				|| (highGap >= -kContactPenetration && highGap < c.wheelRadF + 8.0f));
		}
		state.contact = hopperNear;
		bool hopperGrounded = !frame.rollover && !frame.physicalRollover && hopperNear;
		//an ai hopper that hangs airborne with no vertical speed is held by something
		//the probes cannot see. name the state and put it back on the ground
		if (c.hopper && frame.aiSlot >= 0) {
			UInt32 bankIndex = (UInt32)frame.aiSlot;
			float& hang = s_aiHopHang[bankIndex < kMaxAiSessions ? bankIndex : 0];
			bool hanging = frame.airborne && !hopperGrounded && fabsf(frame.verticalSpeed) < 0.8f;
			hang = hanging ? hang + dt : 0;
			if (hang > 2.5f) {
				float minGnd = frame.ground[0];
				for (int w = 1; w < 4; w++) if (frame.ground[w] < minGnd) minGnd = frame.ground[w];
				Log("hopper: ai hang %.1fs gap %.0f vz %.2f airDur %.1f grace %.2f flight %u launched %u flightAct %u cmd %u near %u, forcing a landing",
					hang, veh ? veh->position.z - minGnd : -1.0f, frame.verticalSpeed, frame.airDuration,
					jump.jumpGrace, frame.flight ? 1u : 0u,
					state.bounce.launched ? 1u : 0u, state.bounce.flightActive ? 1u : 0u,
					state.bounce.commanded ? 1u : 0u, hopperNear ? 1u : 0u);
				HopperDynamics::Land(state.bounce);
				jump.launchMS = 0;
				HkSetVerticalVelocity(-3.0f);
				hang = 0;
			}
		}
		//hop gate trace
		if (c.hopper) {
			s_hopTelem -= dt;
			if (s_hopTelem <= 0) {
				s_hopTelem = 0.25f;
				float minGnd = frame.ground[0];
				for (int w = 1; w < 4; w++) if (frame.ground[w] < minGnd) minGnd = frame.ground[w];
				Log("hop: gap %.1f near %d air %d flight %d fgnd %d%d grounded %d "
					"launched %d flightAct %d cool %.2f settle %.2f cmd %d thr %.2f roll %d touch %d/%d",
					veh ? veh->position.z - minGnd : -1.0f, hopperNear ? 1 : 0,
					frame.airborne ? 1 : 0, frame.flight ? 1 : 0,
					frame.frontGround ? 1 : 0, frame.rearGround ? 1 : 0, hopperGrounded ? 1 : 0,
					state.bounce.launched ? 1 : 0, state.bounce.flightActive ? 1 : 0,
					state.bounce.cooldown, state.bounce.groundedTime,
					state.bounce.commanded ? 1 : 0, throttle,
					(frame.rollover || frame.physicalRollover) ? 1 : 0,
					state.touch.count, state.touch.framesSinceContact);
			}
		}
		if (c.hopper && HopperDynamics::ReleaseStalledFlight(state.bounce, hopperGrounded,
			HopperDynamics::Still(frame.forwardSpeed, frame.lateralSpeed, frame.verticalSpeed), dt)) {
			jump.launchMS = 0;
			Log("hopper: flight never lifted, landed after %.1fs still", HopperDynamics::kFlightStallTime);
		}
		//the solver's own contact is the touchdown: the probes report support well above the ground
		int contacts = 0;
		float contactSpeed = 0;
		if (c.hopper && HkActive() && veh && frame.worldObject
			&& HopperContactSound::Contacts(frame.worldObject, contacts, contactSpeed)) {
			float minGnd = frame.ground[0];
			for (int w = 1; w < 4; w++)
				if (frame.ground[w] < minGnd) minGnd = frame.ground[w];
			if (HopperDynamics::ObserveContact(state.touch, contacts, veh->position.z - minGnd)
				&& !frame.rollover && !frame.physicalRollover) {
				PlaySuspensionThud(HopperDynamics::TouchdownVolume(contactSpeed), kSuspension_Landing);
				HopperFeel::Touchdown(state.feel, contactSpeed);
				if (HopperDynamics::PumpOnTouchdown(state.bounce, c.hopCooldown)) {
					HopperFeel::Launch(state.feel, c.hopVelocity);
					if (jump.launchMS < c.hopVelocity)
						jump.launchMS = c.hopVelocity;
					float hopGrace = HopperDynamics::RiseGrace(c.hopVelocity, c.hopGravityScale);
					if (jump.jumpGrace < hopGrace) jump.jumpGrace = hopGrace;
				} else jump.launchMS = 0;
				if (c.dynamicsTrace)
					Log("hopper: touchdown %.1fm/s pump %d cool %.2f", contactSpeed,
						state.bounce.flightActive ? 1 : 0, state.bounce.cooldown);
			}
		}
		if (HopperDynamics::Advance(state.bounce, c.hopper != 0,
			hopperGrounded, hopperIntent, dt, c.hopCooldown)) {
			HopperDynamics::Launch(state.bounce);
			HopperFeel::Launch(state.feel, c.hopVelocity);
			if (jump.launchMS < c.hopVelocity)
				jump.launchMS = c.hopVelocity;
			float hopGrace = HopperDynamics::RiseGrace(c.hopVelocity, c.hopGravityScale);
			if (jump.jumpGrace < hopGrace) jump.jumpGrace = hopGrace;
			if (c.dynamicsTrace)
				Log("hopper: launch queued %.2fm/s intent %.2f",
					c.hopVelocity, hopperIntent);
		}
		if (c.hopper) {
			//the probes call the whole low hop near, only the solver's contacts are the ground
			state.bounce.contact = state.touch.framesSinceContact < 3
				&& !HopperDynamics::LaunchPending(state.bounce);
			if (state.bounce.kickDeltaV != 0) {
				HopperFeel::Thrown(state.feel, state.bounce.kickDeltaV);
				state.bounce.kickDeltaV = 0;
			}
			HopperFeel::Update(state.feel, dt, frame.airborne,
				sqrtf(frame.forwardSpeed * frame.forwardSpeed + frame.lateralSpeed * frame.lateralSpeed));
		}
	}

	void Charge(State& state, ControllerSupport::State& jump, const Config& c,
		bool aiDriving, bool mountPhase, bool airborne, float dt)
	{
		if (!aiDriving && !mountPhase && c.hopper && c.actionJump) {
			bool chargeKey = RideControls::Held(RideControls::Action::Jump);
			if (chargeKey && !airborne) {
				state.charge += dt / 0.9f;
				if (state.charge > 1.0f) state.charge = 1.0f;
			}
			else if (state.charge > 0.05f && !airborne) {
				float launch = HopperDynamics::ChargedLaunch(c.hopVelocity, state.charge);
				HopperFeel::Launch(state.feel, launch);
				if (jump.launchMS < launch) jump.launchMS = launch;
				float hopGrace = HopperDynamics::RiseGrace(launch, c.hopGravityScale);
				if (jump.jumpGrace < hopGrace) jump.jumpGrace = hopGrace;
				Log("hopper: charged launch %.2fm/s charge %.2f",
					launch, state.charge);
				Hints::Used("hop.charge");
				state.charge = 0;
			}
			else if (!chargeKey) state.charge = 0;
		}
	}
}
