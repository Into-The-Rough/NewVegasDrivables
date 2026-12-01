#include "RolloverPose.h"
#include "RolloverPoseAccess.h"
#include "SupportHullApi.h"
#include "Log.h"
#include <cstdlib>

namespace Drivables::RolloverPose
{
	constexpr float kTumbleBounceCapHk = 22.0f;
	constexpr float kTumbleAirDrag = 0.35f;
	constexpr float kTumbleDwell = 0.60f;
	constexpr float kTumbleRestRate = 22.0f;
	constexpr float kTumbleRestSpeed = 1.2f;
	constexpr float kTumbleSettleStrength = 1600.0f;
	constexpr float kTumbleSettleDamping = 10.0f;
	constexpr float kTumbleSettleKnee = 200.0f;

	void Advance(State& state, const Config& config, TESObjectREFR* vehicle,
		const Frame& frame, Motion motion, Attitude& attitude, float& controllerBounce)
	{
		attitude.recovered = false;
		if (state.rollover) {
			state.rolloverTimer += frame.dt;
			if (state.rolloverRecoveryArmed && !state.rolloverRecovering) {
				UInt32 groundHits = (frame.groundHit[0] ? 1 : 0) + (frame.groundHit[1] ? 1 : 0)
					+ (frame.groundHit[2] ? 1 : 0) + (frame.groundHit[3] ? 1 : 0);
				bool landingTransient = frame.landingCandidate || frame.captureTime > 0
					|| frame.reboundTime > 0 || frame.reboundPending;
				float tumbleSpeed = sqrtf(frame.worldX * frame.worldX + frame.worldY * frame.worldY);
				//hand over only once the tumble has genuinely come to rest, so the vehicle sits a
				//beat on its roof rather than the righting being what produces the motion
				//a wreck creeping on a steep slope never passes the speed gate, cap the wait
				bool tumbleTimeout = state.rolloverTimer > 6.0f && groundHits > 0;
				if (!frame.passive
					&& ((!frame.flight && !landingTransient && groundHits > 0
					&& DrivingDynamics::TumbleSettled(state.tumble, tumbleSpeed, state.tumbleRest,
						kTumbleDwell + config.rolloverRecoveryDelay, kTumbleRestRate, kTumbleRestSpeed))
						|| tumbleTimeout)) {
					//Right the vehicle behind a fade, the same path the T key uses. The flip itself is fake,
					//so there is no spring arc to get the wrong way round and no scripted rotation to watch.
					//BeginRecovery no-ops while another transition is running, so this retries next frame.
					Log("evt: ROLLOVER settled pitch %.1f roll %.1f after %.2fs, righting behind a fade",
						state.tumble.pitch, state.tumble.roll, state.rolloverTimer);
					RolloverPoseAccess::Settled(vehicle);
				}
			}
			if (state.rolloverRecovering) {
				if (!DrivingDynamics::AdvanceRolloverRecovery(state.rolloverRoll,
					state.rolloverVel, state.rolloverTarget, frame.dt)) {
					state.rolloverRecoveryArmed = state.rolloverRecovering = false;
					state.rolloverTarget = state.rolloverRoll < 0 ? -180.0f : 180.0f;
					state.rolloverVel = 0;
					Log("sim: rollover recovery reset");
				}
				float pitchError = -state.rolloverPitch;
				state.rolloverPitchVel += pitchError * 5.0f * frame.dt;
				state.rolloverPitchVel *= powf(0.10f, frame.dt);
				state.rolloverPitch += state.rolloverPitchVel * frame.dt;
				if (fabsf(pitchError) < 0.5f && fabsf(state.rolloverPitchVel) < 1.0f) {
					state.rolloverPitch = 0;
					state.rolloverPitchVel = 0;
				}
				state.tumble.pitch = state.rolloverPitch;
				state.tumble.roll = state.rolloverRoll;
				state.tumble.pitchRate = state.rolloverPitchVel;
				state.tumble.rollRate = state.rolloverVel;
			}
			else if (!frame.followerOwnsTumble) {
				//free rotation, the contacts resolved after the pose is applied take the energy out.
				//a solver-owned follower writes these from the real body instead
				DrivingDynamics::AdvanceTumble(state.tumble, frame.dt, kTumbleAirDrag);
				state.rolloverRoll = state.tumble.roll;
				state.rolloverVel = state.tumble.rollRate;
				state.rolloverPitch = state.tumble.pitch;
				state.rolloverPitchVel = state.tumble.pitchRate;
			}
			attitude.pitch = state.tumble.pitch;
			attitude.roll = state.tumble.roll;
			attitude.forcePitch *= 0.25f;
			attitude.forceRoll = 0;
			if (state.rolloverRecovering && fabsf(state.rolloverTarget - state.rolloverRoll) < 0.5f
				&& fabsf(state.rolloverVel) < 1.0f && fabsf(state.rolloverPitch) < 0.5f
				&& fabsf(state.rolloverPitchVel) < 1.0f) {
				Log("evt: ROLLOVER recovery complete after %.2fs", state.rolloverTimer);
				RolloverPoseAccess::RetainRecoveryMotion(motion);
				attitude.recovered = true;
				ClearAttitude(state, controllerBounce);
				state.tripCooldown = 1.0f;
				RolloverPoseAccess::FinishRecoveryPresentation(attitude);
			}
		}
	}

	ContactResult Contacts(State& state, const Config& config, UInt32 hullID, float dt, float clip,
		const DrivingDynamics::SupportPose& pose, ContactMotion motion)
	{
		ContactResult result;
		//contacts are measured against the pose just applied, so their impulses land on the next
		//frame. Angular only, linear motion stays with the landing and rebound path.
		if (!state.rollover) { state.tumbleRest = 0; state.tumbleGrounded = false; result.bounce = true; result.bounceHk = 0; }
		else if (!state.rolloverRecovering && clip < 999.0f) {
			const DrivingDynamics::SupportPoint* hullPoints = nullptr;
			size_t hullCount = 0;
			if (ResolveSupportHull(hullID, hullPoints, hullCount)) {
				DrivingDynamics::TumbleContact contacts[8];
				int hits = DrivingDynamics::ResolveTumbleContacts(hullPoints, (int)hullCount,
					pose, contacts, 8);
				state.tumbleGrounded = hits > 0;
				if (hits <= 0) state.tumbleRest = 0;
				else {
					state.tumbleRest += dt;
					//the tumble owns yaw while it is grounded and rolled, so contact friction scrubs the
					//spin the same way it scrubs the slide. clockwiseYaw is clockwise, the tumble is
					//right handed, hence the sign flip both ways.
					state.tumble.yawRate = -motion.yawRate * 57.29578f;
					DrivingDynamics::TumbleContactInput contactInput;
					contactInput.dt = dt;
					contactInput.mass = config.mass;
					contactInput.wheelbase = (config.dynamicsFrontDistance + config.dynamicsRearDistance) / 70.0f;
					contactInput.track = config.dynamicsHalfTrack * 2.0f / 70.0f;
					contactInput.inertiaScale = config.dynamicsInertiaScale;
					contactInput.velX = motion.worldX * 70.0f;	//hull levers are game units, so is the velocity
					contactInput.velY = motion.worldY * 70.0f;
					contactInput.velZ = motion.vertical * 70.0f;
					float velZBefore = contactInput.velZ;
					contactInput.supportShare = 1.0f / (float)hits;	//corners share the weight
					for (int i = 0; i < hits; i++) {
						DrivingDynamics::TumbleResponse hit =
							DrivingDynamics::ResolveTumbleResponse(state.tumble, contacts[i], contactInput);
						if (!hit.valid) continue;
						state.tumble.pitchRate += hit.pitchRateDelta;
						state.tumble.rollRate += hit.rollRateDelta;
						state.tumble.yawRate += hit.yawRateDelta;
						contactInput.velX += hit.velXDelta;
						contactInput.velY += hit.velYDelta;
						contactInput.velZ += hit.velZDelta;
					}
					DrivingDynamics::TumbleSettleToFace(state.tumble, dt, kTumbleSettleStrength,
						kTumbleSettleDamping, kTumbleSettleKnee);
					//friction at the contacts is what scrubs a slide, vertical stays with the landing path
					if (DrivingDynamics::Finite(contactInput.velX)
						&& DrivingDynamics::Finite(contactInput.velY)) {
						result.horizontal = true;
						result.worldX = contactInput.velX / 70.0f;
						result.worldY = contactInput.velY / 70.0f;
					}
					float bounce = (contactInput.velZ - velZBefore) * 0.0699219f;
					if (DrivingDynamics::Finite(bounce)) {
						if (bounce > kTumbleBounceCapHk) bounce = kTumbleBounceCapHk;
						else if (bounce < -kTumbleBounceCapHk) bounce = -kTumbleBounceCapHk;
						if (bounce > 0) { result.bounce = true; result.bounceHk = bounce; }	//contacts throw, they never pull down
					}
					if (DrivingDynamics::Finite(state.tumble.yawRate)) {
						result.yaw = true;
						result.yawRate = -state.tumble.yawRate * 0.01745329f;
						result.clockwiseYaw = -result.yawRate;
					}
				}
			}
		}
		return result;
	}

	void ClearAttitude(State& state, float& controllerBounce)
	{
		//grounded and cooldown survive the existing partial resets
		state.rollover = false;
		state.rolloverRoll = state.rolloverVel = state.rolloverTarget = state.rolloverTimer = 0;
		state.rolloverPitch = state.rolloverPitchVel = 0;
		state.tumble = DrivingDynamics::TumbleAttitude();
		state.tumbleRest = 0;
		controllerBounce = 0;
		state.rolloverRecoveryArmed = state.rolloverRecovering = false;
		state.rolloverRecoveryDraw = 1.0f;
		state.rolloverWheel = -1;
	}

	void ArmRecovery(State& state, const Config& config)
	{
		state.rolloverRecoveryDraw = (rand() % 1000) * 0.001f;
		state.rolloverRecoveryArmed = !config.bicycle
			&& DrivingDynamics::ChooseRolloverRecovery(
				state.rolloverRecoveryDraw, config.rolloverRecoveryChance);
		state.rolloverRecovering = false;
	}

	void SeedTrip(State& state, int wheel, float direction, float speed,
		float score, float startRoll, float pitch, float pitchVelocity,
		float& controllerBounce)
	{
		state.rollover = true;
		state.rolloverWheel = wheel;
		state.rolloverTimer = 0;
		state.rolloverRoll = startRoll;
		state.rolloverVel = direction * (48.0f + speed * 3.2f);
		state.rolloverPitch = pitch;
		state.rolloverPitchVel = pitchVelocity * 8.0f;
		state.tumble = DrivingDynamics::TumbleAttitude();
		state.tumble.pitch = state.rolloverPitch;
		state.tumble.roll = state.rolloverRoll;
		state.tumble.pitchRate = state.rolloverPitchVel;
		state.tumble.rollRate = state.rolloverVel;
		state.tumbleRest = 0;
		controllerBounce = 0;
		state.rolloverTarget = direction * (score > 1.05f ? 180.0f : 98.0f);
	}

	void SeedAir(State& state, float pitch, float roll, float pitchRate,
		float rollRate, float direction, float& controllerBounce)
	{
		state.rollover = true;
		state.rolloverWheel = -1;
		state.rolloverTimer = 0;
		state.rolloverRoll = roll;
		state.rolloverVel = DrivingDynamics::Clamp(rollRate, -720.0f, 720.0f);
		state.rolloverPitch = pitch;
		state.rolloverPitchVel = DrivingDynamics::Clamp(pitchRate, -720.0f, 720.0f);
		state.rolloverTarget = direction * 180.0f;
		state.tumble = DrivingDynamics::TumbleAttitude();
		state.tumble.pitch = pitch;
		state.tumble.roll = roll;
		state.tumble.pitchRate = state.rolloverPitchVel;
		state.tumble.rollRate = state.rolloverVel;
		state.tumbleRest = 0;
		controllerBounce = 0;
	}
}
