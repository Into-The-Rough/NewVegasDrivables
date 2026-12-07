#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "DeckRideRuntime.h"
#include "ActorAnimationApi.h"
#include "CameraShakeApi.h"
#include "SuspensionAudioApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::DeckRideRuntime
{
	static float s_telemetry = 0;

	float Advance(State& state, DrivingDynamics::State& dynamics,
		const Config& c, Actor* actor, Command command, bool& balanceBailout)
	{
		DeckDynamics::Params dp;
		dp.mass = c.riddenMass;
		dp.kickForce = c.kickForce;
		dp.kickTopSpeed = c.kickTopSpeed;
		dp.kickDriveTime = c.kickDriveTime;
		dp.kickCadence = c.kickCadence;
		dp.sprintScale = c.kickSprintScale;
		dp.aeroDrag = c.deckDrag;
		dp.rollingHard = c.deckRollingHard;
		dp.rollingSoft = c.deckRollingSoft;
		dp.brakeForce = c.deckBrake;
		dp.reverseSpeed = c.kickReverseSpeed;
		float acceleration = 0;
		state.grinding = command.grinding;
		if (command.grinding || command.turning) {
			state.motion.groundedLastStep = false;
			state.motion.sketchyLanding = false;
			state.motion.velocity = command.grinding ? dynamics.forward : 0;
			state.motion.kickPhase = -1.0f;
			state.motion.kickActive = false;
		} else {
			float forward = command.airborne ? dynamics.forward
											 : DeckDynamics::RollingSpeed(state.motion, command.seedForward, dynamics.forward,
												   dynamics.left, command.dt);
			acceleration = DeckDynamics::Advance(state.motion, dp,
				command.throttle > 0.05f, command.throttle < -0.05f, command.boost, command.brake > 0.05f,
				!command.airborne, forward, command.surface == 0,
				command.gradeAcceleration, command.dt)
							   .accel;
		}
		dynamics.forward = state.motion.velocity;
		//low ollies can land without ever tripping the long wheel probes' airborne latch
		if (state.flipTime > 0) {
			state.flipTime -= command.dt;
			if (state.flipTime < 0) state.flipTime = 0;
		}
		if (command.handbrake > 0.05f && !command.airborne && !command.grinding
			&& fabsf(state.motion.velocity) > 2.0f) {
			state.manualTime += command.dt;
			if (state.manualTime > 2.5f) {
				state.manualTime = 0;
				balanceBailout = true;
				Log("bailout: manual overheld");
			}
		} else state.manualTime = 0;
		s_telemetry -= command.dt;
		if (s_telemetry <= 0) {
			s_telemetry = 1.0f;
			auto* cc = actor ? (bhkCharacterController*)GetCharCtrl(actor) : nullptr;
			//0x5c0880 reads chrcontext.hkstate through 0xca9600; thiscall, no stack args
			Log("deck: v %.2f accel %+.2f kick %d thr %.2f grounded %d air %d "
				"surf %u grade %+.2f ccState %u support %u",
				dynamics.forward, acceleration, state.motion.kickActive ? 1 : 0,
				command.throttle, command.airborne ? 0 : 1, command.airborne ? 1 : 0,
				command.surface, command.gradeAcceleration,
				cc ? ThisCall<UInt32>(0x5C0880, cc) : 99,
				cc ? cc->surfaceInfo.supportedState : 99);
		}
		//with no drivetrain integration the patches need ground speed for lateral-only slip
		for (int w = 0; w < DrivingDynamics::kPatchCount; w++) {
			float radius = w < 2 ? c.wheelRadF : c.wheelRadR;
			if (radius > 0.02f)
				dynamics.patch[w].wheelOmega = dynamics.patch[w].velocityLong / radius;
		}
		return acceleration;
	}

	Landing JudgeLanding(float upDot, float fall)
	{
		if (upDot < 0.75f || fall > 12.0f) return Landing::Bad;
		if (upDot < 0.92f || fall > 8.5f) return Landing::Sketchy;
		return Landing::Clean;
	}

	void GradeLanding(State& state, float upDot, float fall, bool& impactBailout)
	{
		Landing landing = JudgeLanding(upDot, fall);
		if (landing == Landing::Bad) {
			impactBailout = true;
			Log("deck: bad landing up %.2f fall %.1f, bailing", upDot, fall);
		} else if (landing == Landing::Sketchy) {
			state.motion.velocity *= DeckDynamics::kSketchySpeedScale;
			state.motion.sketchyLanding = true;
			//the full envelope initializer prevents a zero-duration shake from producing nan
			TriggerCameraShake(0.6f, 0.30f, -0.6f, 0);
			PlaySuspensionThud(0.85f, kSuspension_Landing);
			Log("deck: sketchy landing up %.2f fall %.1f", upDot, fall);
		}
	}
}
