#include "ChassisAttitude.h"
#include "Log.h"
#include <cmath>
namespace Drivables { float Approach(float cur, float target, float rate, float dt); }
namespace Drivables::ChassisAttitude
{
	Pose Advance(State& state, const Config& c, const DrivingDynamics::State& dynamics,
		const DrivingDynamics::Parameters& dp, const Support& support, Frame frame)
	{
		//conform from the measured plane, spring compression carries only bumps and
		//transients because the origins ride the plane
		float compF = (c.restLenF - (support.length[0] + support.length[1]) * 0.5f);
		float compR = (c.restLenR - (support.length[2] + support.length[3]) * 0.5f);
		float compL = ((c.restLenF - support.length[0]) + (c.restLenR - support.length[2])) * 0.5f;
		float compRt = ((c.restLenF - support.length[1]) + (c.restLenR - support.length[3])) * 0.5f;
		//absolute plane targets, ParkedConform-proven signs (ground higher in front = +pitch),
		//springs add only the transient rock - targets relative to the applied pose wind up
		//forever on a grade once the origins stop closing the loop.
		//roll is high-passed so sustained camber washes out; the body runs flat on
		//cambered roads and only transient rock remains. pitch stays full
		float trDeg = support.roll * 57.29578f;
		if (!state.rollWashInit) { state.rollWashInit = true; state.rollWash = trDeg; }
		state.rollWash = Approach(state.rollWash, trDeg, 1.0f, frame.dt);
		//partial contact pins one side's springs at max - that imbalance is fictitious and
		//would drive 25-30 deg roll targets. gate on both-sides-grounded
		//and clamp the transient authority
		float pitchTrans = 0, rollTrans = 0;
		if ((support.grounded[0] || support.grounded[1]) && (support.grounded[2] || support.grounded[3])) {
			pitchTrans = atanf((compF - compR) / frame.wheelbase) * 57.29578f;
			if (pitchTrans > 6.0f) pitchTrans = 6.0f; else if (pitchTrans < -6.0f) pitchTrans = -6.0f;
			pitchTrans *= 0.8f;
		}
		if (!c.bicycle && (support.grounded[0] || support.grounded[2])
			&& (support.grounded[1] || support.grounded[3])) {
			rollTrans = atanf((compRt - compL) / frame.track) * 57.29578f;
			if (rollTrans > 3.0f) rollTrans = 3.0f; else if (rollTrans < -3.0f) rollTrans = -3.0f;
		}
		float addPitch = (state.fAddPitchF + state.fAddPitchR) + state.fFired * cosf(state.fFiringAngle);
		float addRoll = (state.fAddRollR + state.fAddRollL) - state.fFired * sinf(state.fFiringAngle);
		state.fAddPitchF = state.fAddPitchR = state.fAddRollL = state.fAddRollR = 0;
		state.fFired = 0;
		if (frame.flight) {
			DrivingDynamics::AirborneAttitudeInput airInput;
			airInput.dt = frame.dt;
			airInput.horizontalSpeed = frame.speed;
			airInput.verticalSpeed = frame.verticalSpeed;
			airInput.mass = dp.mass;
			airInput.wheelbase = frame.wheelbase / 70.0f;
			airInput.track = frame.track / 70.0f;
			airInput.inertiaScale = dp.inertiaScale;
			airInput.selfRighting = frame.selfRighting;
			airInput.stabilized = frame.stabilized;
			if (!DrivingDynamics::AdvanceAirborneAttitude(state.airAttitude, airInput)) {
				DrivingDynamics::BeginAirborneAttitude(state.airAttitude,
					state.fPitchApply, state.fRollApply, 0, 0,
					frame.selfRighting, frame.stabilized);
				Log("sim: air attitude reset");
			}
			//a ridden board holds a rider-plausible attitude, it never somersaults
			//under a planted rider and its landing never reads as a roof landing
			if (UsesRiderAirEnvelope(c) && !frame.ai) {
				state.airAttitude.pitch = DrivingDynamics::Clamp(state.airAttitude.pitch, -60.0f, 60.0f);
				state.airAttitude.roll = DrivingDynamics::Clamp(state.airAttitude.roll, -45.0f, 45.0f);
				state.airAttitude.pitchRate = DrivingDynamics::Clamp(state.airAttitude.pitchRate, -140.0f, 140.0f);
				state.airAttitude.rollRate = DrivingDynamics::Clamp(state.airAttitude.rollRate, -140.0f, 140.0f);
				state.airAttitude.tumbling = false;
			}
		}
		else if (!frame.landed && dynamics.sprungValid) {
			//sprung body owns dynamic attitude, displayed unfiltered over the measured
			//plane; camber wash and transition trims keep gating the target only
			float pitchTgt = support.pitch * 57.29578f + pitchTrans;
			float rollTgt = (trDeg - state.rollWash) - rollTrans;
			state.fPitchApply = pitchTgt + dynamics.sprungPitch * 57.29578f;
			state.fPitchVel = dynamics.sprungPitchVel * 57.29578f * 0.125f;
			if (state.fPitchApply > 46.0f) state.fPitchApply = 46.0f;
			else if (state.fPitchApply < -46.0f) state.fPitchApply = -46.0f;
			state.fRollApply = rollTgt + dynamics.sprungRoll * 57.29578f;
			state.fRollVel = 0;
			float rollLimit = frame.captureTime > 0 ? 24.0f : 10.0f;
			if (state.fRollApply > rollLimit) state.fRollApply = rollLimit;
			else if (state.fRollApply < -rollLimit) state.fRollApply = -rollLimit;
		}
		else if (!frame.landed) {
			float pitchTgt = support.pitch * 57.29578f + pitchTrans;
			float rollTgt = (trDeg - state.rollWash) - rollTrans;
			float svF = 0, svR = 0, svL = 0, svRt = 0;
			if (frame.dt > 0.001f) {
				float dl[4];
				for (int w = 0; w < 4; w++) {
					dl[w] = support.previousLength[w] - support.length[w];
					if (dl[w] > 4.0f) dl[w] = 4.0f; else if (dl[w] < -4.0f) dl[w] = -4.0f;
				}
				svF = (dl[0] + dl[1]) * 0.5f / frame.dt;
				svR = (dl[2] + dl[3]) * 0.5f / frame.dt;
				svL = (dl[0] + dl[2]) * 0.5f / frame.dt;
				svRt = (dl[1] + dl[3]) * 0.5f / frame.dt;
			}
			DrivingDynamics::GroundedPitchState pitchState;
			pitchState.angle = state.fPitchApply;
			pitchState.rate = state.fPitchVel * 8.0f;
			DrivingDynamics::GroundedPitchInput pitchInput;
			pitchInput.dt = frame.dt;
			pitchInput.target = pitchTgt;
			pitchInput.frequency = c.chassisPitchFrequency;
			pitchInput.damping = c.chassisPitchDamping;
			pitchInput.rateImpulse = addPitch * 9.6f * c.chassisPitchBumpScale;
			pitchInput.angularAcceleration = (svF - svR) * 4.8f * c.chassisPitchBumpScale;
			if (DrivingDynamics::AdvanceGroundedPitch(pitchState, pitchInput)) {
				state.fPitchApply = pitchState.angle;
				state.fPitchVel = pitchState.rate * 0.125f;
			}
			else {
				state.fPitchApply = pitchTgt;
				state.fPitchVel = 0;
				Log("sim: grounded pitch reset");
			}
			state.fRollVel += (svL - svRt) * 0.008f * frame.dt * 62.5f;
			if (state.fPitchApply > 46.0f) state.fPitchApply = 46.0f; else if (state.fPitchApply < -46.0f) state.fPitchApply = -46.0f;
			state.fRollVel += (rollTgt - state.fRollApply) * 30.0f * frame.dt + addRoll * 1.5f;
			state.fRollVel *= powf(0.02f, frame.dt);
			state.fRollApply += state.fRollVel * frame.dt * 8.0f;
			float rollLimit = frame.captureTime > 0 ? 24.0f : 10.0f;
			if (state.fRollApply > rollLimit) state.fRollApply = rollLimit;
			else if (state.fRollApply < -rollLimit) state.fRollApply = -rollLimit;
		}
		if (!DrivingDynamics::AdvanceAirbornePresentation(state.airPresentation, frame.dt,
			frame.verticalSpeed, frame.flight)) {
			state.airPresentation = DrivingDynamics::AirbornePresentation();
			Log("sim: air presentation reset");
		}

		//fall damage feed from one continuous descent
		state.fVertTimer = DrivingDynamics::AdvanceContinuousFallTimer(
			state.fVertTimer, frame.verticalSpeed, frame.airborne, frame.dt);
		state.fVertVel = frame.verticalSpeed;
		//final pose in our conventions: positive pitch nose up, positive roll right down
		//dynamic part: braking dives the nose, cornering rolls outward
		float posePitch = frame.flight
			? state.airAttitude.pitch + state.airPresentation.pitchJiggle : state.fPitchApply;
		float poseRoll = frame.flight
			? state.airAttitude.roll + state.airPresentation.rollJiggle : state.fRollApply;
		return {compF, compR, compL, compRt, posePitch, poseRoll};
	}
	void BeginFlight(State& state, const Config& c, const ReleaseSupport& support, Launch launch)
	{
		float forceTotal = support.force[0] + support.force[1]
			+ support.force[2] + support.force[3];
		float supportAverage = (support.support[0] + support.support[1]
			+ support.support[2] + support.support[3]) * 0.25f;
		float expectedFront = launch.rearDistance / launch.wheelbase;
		float forcePitch = 0, forceRoll = 0;
		float wheelBias[4] = {};
		if (forceTotal > 100.0f) {
			float frontShare = (support.force[0] + support.force[1]) / forceTotal;
			float leftShare = (support.force[0] + support.force[2]) / forceTotal;
			forcePitch = (frontShare - expectedFront) * 2.0f;
			forceRoll = (leftShare - 0.5f) * 2.0f;
			for (int w = 0; w < 4; w++) {
				float expected = (w < 2 ? expectedFront : 1.0f - expectedFront) * 0.5f;
				wheelBias[w] = expected > 0.01f
					? (support.force[w] / forceTotal - expected) / expected : 0;
			}
		}
		float supportPitch = ((support.support[0] + support.support[1])
			- (support.support[2] + support.support[3])) * 0.5f;
		float supportRoll = ((support.support[0] + support.support[2])
			- (support.support[1] + support.support[3])) * 0.5f;
		float springPitch = ((support.velocity[0] + support.velocity[1])
			- (support.velocity[2] + support.velocity[3])) * 0.5f
			/ launch.wheelbase * 57.29578f * 0.20f;
		float springRoll = c.bicycle ? 0
			: ((support.velocity[0] + support.velocity[2])
				- (support.velocity[1] + support.velocity[3])) * 0.5f
				/ launch.track * 57.29578f * 0.20f;
		float pitchRelease = DrivingDynamics::Clamp(forcePitch * 8.0f
			+ supportPitch * 4.0f + springPitch, -6.0f, 6.0f);
		float rollRelease = DrivingDynamics::Clamp(forceRoll * 7.0f
			+ supportRoll * 4.0f + springRoll, -5.0f, 5.0f);
		for (int w = 0; w < 4; w++)
			wheelBias[w] = DrivingDynamics::Clamp(wheelBias[w]
				+ (support.support[w] - supportAverage) * 0.75f
				+ DrivingDynamics::Clamp(support.velocity[w] / 120.0f,
					-1.0f, 1.0f) * 0.25f, -1.0f, 1.0f);
		//a standing rider's legs damp the lip snap, the full car seed somersaulted
		//a board's presentation off a ramp and its landing read as a roof landing
		float seedPitchRate = state.fPitchVel * 6.4f + pitchRelease * 0.65f;
		float seedRollRate = state.fRollVel * 8.0f + rollRelease * 0.65f;
		//no launch bail here, a lip transient can spike the measured rates
		//(a kickflip launch once read -552 deg/s of roll), the envelope clamp
		//below already stops any impossible attitude from surviving the flight
		if (UsesRiderAirEnvelope(c) && !launch.ai) {
			seedPitchRate *= 0.25f;
			seedRollRate *= 0.25f;
		}
		DrivingDynamics::BeginAirborneAttitude(state.airAttitude,
			state.fPitchApply, state.fRollApply,
			seedPitchRate, seedRollRate,
			launch.selfRighting, launch.stabilized);
		DrivingDynamics::BeginAirbornePresentation(state.airPresentation, launch.verticalSpeed,
			pitchRelease * 0.35f, rollRelease * 0.35f, wheelBias);
		state.fPitchVel = state.fRollVel = 0;
		Log("evt: AIR begin vz %.1f release %.1f/%.1f seed %.0f/%.0f",
			launch.verticalSpeed, pitchRelease, rollRelease, seedPitchRate, seedRollRate);
	}
}
