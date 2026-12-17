#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "ChassisPresentation.h"
#include "../dynamics/HoverBikeHandling.h"
#include "SceneApi.h"
#include "PuncturedTyre.h"
#include "Log.h"
#include "../dynamics/HavokBody.h"
#include "Balloon.h"
#include "HangGlider.h"
#include <cmath>
#include <cstring>

namespace Drivables { float Approach(float, float, float, float); float Remap(float, float, float, float, float); }
namespace Drivables::ChassisPresentation
{
	constexpr float kHkMountCompressionDuration = 0.65f;
	constexpr float kHkMountAlignTimeout = 1.25f;

	//the basket swings about the point it hangs from and tips about its leading floor edge, so the
	//model origin moves by what each turn carries its pivot through
	static NiVector3 HangingShift(const float* out, const BalloonSwing::Pose& pose, float pivot, float edge)
	{
		auto carried = [](float pitch, float roll, const float* at, float* by) {
			float cr = cosf(roll), sr = sinf(roll), cp = cosf(pitch), sp = sinf(pitch);
			float m[9] = {cp, 0, sp, sp * sr, cr, -cp * sr, -sp * cr, sr, cp * cr};
			for (int r = 0; r < 3; r++) by[r] = at[r] - (m[r * 3] * at[0] + m[r * 3 + 1] * at[1] + m[r * 3 + 2] * at[2]);
		};
		float hang[3] = {0, 0, pivot}, foot[3] = {pose.tipForward * edge, pose.tipLeft * edge, 0}, a[3], b[3];
		carried(pose.pitch, pose.roll, hang, a);
		carried(pose.tipPitch, pose.tipRoll, foot, b);
		float local[3] = {a[0] + b[0], a[1] + b[1], a[2] + b[2] + pose.heave};
		return {out[0] * local[0] + out[1] * local[1] + out[2] * local[2],
			out[3] * local[0] + out[4] * local[1] + out[5] * local[2],
			out[6] * local[0] + out[7] * local[1] + out[8] * local[2]};
	}
	void Apply(State& state, TESObjectREFR* veh, NiAVObject* bodyRoot,
		UInt32& diagnostic, const Config& config, const Motion& motion,
		const Support& support, const Rider& rider)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root || !bodyRoot) {
			if (diagnostic != 1) { diagnostic = 1; Log("hkL: bail root=%p body=%p", root, bodyRoot); }
			return;
		}
		UInt8* node = SpliceNode(root, "Bip01", "##DrvLean");
		if (!node) {
			if (diagnostic != 2) { diagnostic = 2; Log("hkL: bail no splice"); }
			return;
		}
		UInt8** kids = *(UInt8***)(node + 0xA0);
		UInt8* chassis = kids ? kids[0] : nullptr;
		if (!chassis) {
			if (diagnostic != 3) { diagnostic = 3; Log("hkL: bail no chassis child"); }
			return;
		}
		if (diagnostic != 4) { diagnostic = 4; Log("hkL: writing, drop %.1f motorcycle cornering %u", support.fallbackDrop, config.motorcycle && !config.hoverBike); }
		//lean = rootWorld^T * bodyWorld * M, M maps the vehicle model's axes onto the
		//body's, so the chassis wears the body's full attitude including rollovers.
		//the creature model (x right, y forward) against its separate proxy body
		//(x forward, y left) needs the 90 degree bridge. when the model root IS the
		//body's own root the frames coincide and M is identity
		const float* R = &((NiAVObject*)root)->m_transformWorld.rotate.cr[0][0];
		const float* B = &bodyRoot->m_transformWorld.rotate.cr[0][0];
		float bc[9];
		if ((NiAVObject*)root == bodyRoot)
			memcpy(bc, B, sizeof(bc));
		else {
			bc[0] = -B[1]; bc[1] = B[0]; bc[2] = B[2];
			bc[3] = -B[4]; bc[4] = B[3]; bc[5] = B[5];
			bc[6] = -B[7]; bc[7] = B[6]; bc[8] = B[8];
		}
		float* out = (float*)(node + 0x34);
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				out[r * 3 + c] = R[r] * bc[c] + R[r + 3] * bc[c + 3] + R[r + 6] * bc[c + 6];
		//kickflip spins the board about its long axis, a manual pitches the nose up
		//with a growing wobble, idle rock and speed wobble breathe the balance,
		//all compose onto the lean basis in model space
		float noseLift = 0;
		NiVector3 stuntShift = {};
		bool motorcyclePose = config.motorcycle && !config.hoverBike
			&& !rider.passive && !rider.flight
			&& !rider.rollover && !rider.physicalRollover;
		float wheelieAngle = motorcyclePose ? MotorcyclePitch::WheelieAngle(rider.motorcyclePitch) : 0;
		float stoppieAngle = motorcyclePose ? MotorcyclePitch::StoppieAngle(rider.motorcyclePitch) : 0;
		float corneringRoll = motorcyclePose && std::isfinite(rider.bicycleLean)
			? rider.bicycleLean * (1 - 0.75f * MotorcyclePitch::Amount(rider.motorcyclePitch))
				* (1 - 0.5f * MotorcyclePitch::StoppieAmount(rider.motorcyclePitch)) : 0;
		if (config.deckPropulsion && config.balanceSteering && !rider.passive && !rider.flight
			&& !rider.rollover && !rider.physicalRollover && std::isfinite(rider.bicycleLean)) {
			//the deck and both axles share this pivot, limiting bank to half a unit at the tread
			constexpr float kMaxDeckBank = 0.08f;
			corneringRoll = DrivingDynamics::Clamp(rider.bicycleLean * 0.25f, -kMaxDeckBank, kMaxDeckBank);
		}
		float tailYaw = (motorcyclePose ? MotorcyclePitch::TailYaw(rider.motorcyclePitch) + rider.whipYaw : 0) + rider.spinYaw;
		if (motorcyclePose) corneringRoll += MotorcyclePitch::BalanceRoll(rider.motorcyclePitch)
			+ MotorcyclePitch::TailRoll(rider.motorcyclePitch);
		bool leanExtras = (config.deckPropulsion
							  && (rider.deckFlipTime > 0 || rider.deckManualTime > 0 || rider.spinYaw != 0))
			|| rider.wheelieTime > 0
			|| config.idleRock > 0 || config.speedWobble > 0
			|| (config.hoverBike && rider.flight) || corneringRoll != 0 || wheelieAngle != 0 || stoppieAngle != 0;
		BalloonSwing::Pose basket;
		bool hanging = config.hoverBike && rider.flight && IsBalloon(config) && Balloon::Pose(veh->refID, motion.heading, basket);
		float gliderPitch = 0, gliderRoll = 0;
		bool gliding = config.hoverBike && rider.flight && IsHangGlider(config) && HangGlider::Pose(veh->refID, gliderPitch, gliderRoll);
		if (leanExtras) {
			float roll = corneringRoll + (motorcyclePose ? rider.whipRoll : 0), pitch = stoppieAngle - wheelieAngle;
			if (config.idleRock > 0 || config.speedWobble > 0) {
				float frameDt = *(float*)0x11F63A0;
				if (frameDt > 0 && frameDt < 0.2f) state.leanRockPhase += frameDt;
				if (state.leanRockPhase > 3600.0f) state.leanRockPhase -= 3600.0f;
				float speedMS = fabsf(motion.speed) / 70.0f;
				float still = 1.0f - speedMS / 1.5f;
				if (still < 0) still = 0;
				roll += sinf(state.leanRockPhase * 2.2f) * config.idleRock * still
					+ sinf(state.leanRockPhase * 1.4f + 0.9f) * config.idleRock * 0.4f * still;
				float top = config.topSpeed > 70.0f ? config.topSpeed / 70.0f : 1.0f;
				float pace = speedMS / top;
				if (pace > 1.0f) pace = 1.0f;
				roll += sinf(state.leanRockPhase * 7.3f) * config.speedWobble * pace;
			}
			if (hanging) {
				pitch += basket.pitch + basket.tipPitch;
				roll += basket.roll + basket.tipRoll;
			} else if (gliding) {
				pitch += gliderPitch;
				roll += gliderRoll;
			} else if (config.hoverBike && rider.flight) {
				//flight body language: nose down under acceleration, flare on
				//braking, bank into the turn (yaw alpha is clockwise positive and a
				//positive roll drops the right side). presentation only, the
				//physical shell stays upright inside the planner's tilt envelope
				float frameDt = *(float*)0x11F63A0;
				float vf = motion.worldX * sinf(motion.heading) + motion.worldY * cosf(motion.heading);
				float ax = frameDt > 0.001f && frameDt < 0.2f
					? (vf - state.hoverLeanPrevV) / frameDt : 0;
				state.hoverLeanPrevV = vf;
				float pitchTgt = ax * 0.028f * config.hoverPitchScale;
				if (pitchTgt > 0.22f * config.hoverPitchScale) pitchTgt = 0.22f * config.hoverPitchScale;
				else if (pitchTgt < -0.16f * config.hoverPitchScale) pitchTgt = -0.16f * config.hoverPitchScale;
				//coordinated turn: the bank a level turn needs at this speed and
				//yaw rate, a pedal turn at hover shows only a hint, and the skids
				//stay level near the ground where a wing would touch first
				float speedMS = sqrtf(motion.worldX * motion.worldX + motion.worldY * motion.worldY);
				float rollTgt = (atanf(speedMS * motion.yawRate / 9.81f) + motion.yawRate * 0.12f) * config.hoverBankScale;
				bool planted = UsesHoverBikeThrusters(config) && config.hoverRigidFlight;
				if (planted) rollTgt = HoverBikeHandling::Bank(vf, -motion.yawRate);
				if (UsesHoverBikeThrusters(config) && rider.hoverDodge.active)
					rollTgt += rider.hoverDodge.direction * .22f;
				float gapAbove = rider.supportSeen
					? rider.supportGap - config.hoverHeight : 0;
				float bankCap = config.hoverBankCap * 0.01745329f * (gapAbove >= 600.0f ? 1.0f
					: 0.15f + 0.85f * (gapAbove > 0 ? gapAbove / 600.0f : 0));
				if (planted) bankCap = .4f;
				if (rollTgt > bankCap) rollTgt = bankCap;
				else if (rollTgt < -bankCap) rollTgt = -bankCap;
				float k = frameDt > 0 && frameDt < 0.2f ? frameDt * 3.5f : 0;
				if (k > 1.0f) k = 1.0f;
				float kRoll = frameDt > 0 && frameDt < 0.2f
					? 1.0f - expf(-frameDt / (planted ? .09f : .5f)) : 0;
				state.hoverLeanPitch += (pitchTgt - state.hoverLeanPitch) * k;
				state.hoverLeanRoll += (rollTgt - state.hoverLeanRoll) * kRoll;
				pitch += state.hoverLeanPitch;
				roll += state.hoverLeanRoll;
				//a slow sway aloft, gone on the gear and settling as speed builds
				if (config.hoverWobble > 0 && frameDt > 0 && frameDt < 0.2f) {
					state.hoverWobblePhase = std::fmod(state.hoverWobblePhase + frameDt, 3600.0f);
					float aloft = gapAbove > 0 ? (gapAbove < 150.0f ? gapAbove / 150.0f : 1.0f) : 0;
					float calm = 1.0f - speedMS / 8.0f;
					if (calm < 0.3f) calm = 0.3f;
					float sway = config.hoverWobble * aloft * calm * (1.0f - rider.station);
					roll += sinf(state.hoverWobblePhase * 1.9f) * sway + sinf(state.hoverWobblePhase * 0.7f + 1.3f) * sway * 0.5f;
					pitch += sinf(state.hoverWobblePhase * 1.3f + 0.6f) * sway * 0.7f;
				}
			}
			if (config.deckPropulsion && rider.deckFlipTime > 0)
				roll += (0.45f - rider.deckFlipTime) / 0.45f * 6.2831853f;
			//a wheelie pitches the nose up like a deck manual, wobbling as it holds
			if (rider.wheelieTime > 0) {
				float ramp = rider.wheelieTime / 0.35f;
				if (ramp > 1.0f) ramp = 1.0f;
				float wobble = rider.wheelieTime > 1.6f
					? sinf(rider.wheelieTime * 9.0f)
						* (rider.wheelieTime - 1.6f) * 0.10f : 0;
				pitch += -config.wheelieMax * ramp + wobble;
			}
			if (config.deckPropulsion && rider.deckManualTime > 0) {
				float ramp = rider.deckManualTime / 0.25f;
				if (ramp > 1.0f) ramp = 1.0f;
				float wobble = rider.deckManualTime > 1.5f
					? sinf(rider.deckManualTime * 11.0f)
						* (rider.deckManualTime - 1.5f) * 0.12f : 0;
				pitch = -0.35f * ramp + wobble;
			}
			//the pose turns about the model origin, so a lifted nose buries the tail
			//by the rear arm times the sine, raise the render by exactly that much
			if (!hanging && pitch < 0 && wheelieAngle == 0 && stoppieAngle == 0) noseLift = -sinf(pitch) * config.dynamicsRearDistance;
			float cr = cosf(roll), sr = sinf(roll);
			float cp = cosf(pitch), sp = sinf(pitch);
			//model axes x forward y left z up (wheel geometry proves it), so roll
			//turns about x and pitch about y, negative pitch lifts the nose
			float m[9] = {
				cp, 0, sp,
				sp * sr, cr, -cp * sr,
				-sp * cr, sr, cp * cr };
			if (tailYaw != 0) {
				//the tail wags about the model vertical before the pitch lays it over
				float cy = cosf(tailYaw), sy = sinf(tailYaw);
				float yawed[9];
				for (int r = 0; r < 3; r++) {
					yawed[r * 3] = m[r * 3] * cy + m[r * 3 + 1] * sy;
					yawed[r * 3 + 1] = -m[r * 3] * sy + m[r * 3 + 1] * cy;
					yawed[r * 3 + 2] = m[r * 3 + 2];
				}
				memcpy(m, yawed, sizeof(m));
			}
			float composed[9];
			for (int r = 0; r < 3; r++)
				for (int c2 = 0; c2 < 3; c2++)
					composed[r * 3 + c2] = out[r * 3] * m[c2]
						+ out[r * 3 + 1] * m[c2 + 3] + out[r * 3 + 2] * m[c2 + 6];
			if (wheelieAngle != 0 || stoppieAngle != 0) {
				//keep the supporting axle fixed; tyre correction resolves the tread contact
				float pivot = stoppieAngle != 0 ? config.dynamicsFrontDistance : -config.dynamicsRearDistance;
				stuntShift = { (out[0] - composed[0]) * pivot,
					(out[3] - composed[3]) * pivot, (out[6] - composed[6]) * pivot };
				//the body settles onto the fork as the load goes forward
				if (stoppieAngle != 0) stuntShift.z -= MotorcyclePitch::ForkDive(rider.motorcyclePitch);
			}
			if (hanging) stuntShift = HangingShift(out, basket, config.balloonParams.swingPivot, config.dynamicsFrontDistance);
			memcpy(out, composed, sizeof(composed));
		}
		//the ball tips along its flight and squashes about its base, the seat beside the
		//body node keeps its height so only the rider's own lag moves the rider
		if (config.hopper && rider.hopper) {
			HopperFeel::TiltLean(R, rider.hopper->tilt, motion.worldX, motion.worldY, out);
			if (UInt8* body = ((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, "Body")) {
				static const float kUpright[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
				HopperFeel::SquashMatrix(HopperFeel::HeightScale(*rider.hopper), kUpright, (float*)(body + 0x34));
			}
		}
		float* q = (float*)(chassis + 0x58);
		float* t = (float*)(node + 0x58);
		t[0] = q[0] - (out[0] * q[0] + out[1] * q[1] + out[2] * q[2]) + stuntShift.x;
		t[1] = q[1] - (out[3] * q[0] + out[4] * q[1] + out[5] * q[2]) + stuntShift.y;
		//the rig rests hovering above its wheels, dropped by the measured hover. the legacy
		//support.fallbackDrop clamps at 45 which is calibrated against the phantom probe floor,
		//the true hover is larger, so use the live unclamped measurement once available
		float drop = (UsesSuspensionContactAuthority(config) || support.resting)
			? 0 : (support.rigDrop >= 0 ? support.rigDrop : support.fallbackDrop);
		//a negative drop floats the render above the body, a rigid model with no
		//visible travel mismeasures its rest hover and pegs the -20 floor
		if (config.hkTravelGain == 0 && drop < 0) drop = 0;
		//the drop hangs the visual below the body and must never pass the measured
		//ground, a full-droop landing buried the chassis and eased it back out
		float minGnd = support.ground[0];
		for (int w = 1; w < 4; w++) if (support.ground[w] < minGnd) minGnd = support.ground[w];
		//continuous through zero: a buried body must clamp to nothing, switching
		//the clamp off there flickered the render between surface and full droop
		float clearance = bodyRoot->m_transformWorld.translate.z - minGnd;
		if (drop > clearance) drop = clearance > 0 ? clearance : 0;
		drop -= noseLift;
		//the body's real heave is honest and therefore nearly invisible. amplify the
		//measured spring deviation and run it through TF's underdamped chase, so every
		//real event rings with overshoot and rebound instead of being critically absorbed
		float heave = 0;
		if (config.hkHeaveGain > 1.0f) {
			float avgU = 0;
			int n = 0;
			for (int w = 0; w < 4; w++)
				if (support.lengthRest[w] > -900.0f) { avgU += support.lengthRest[w]; n++; }
			float target = 0;
			if (n) {
				target = (avgU / n - (support.resting ? support.heaveRest : 0))
					* 70.0f * (config.hkHeaveGain - 1.0f);
				if (target > 18.0f) target = 18.0f; else if (target < -18.0f) target = -18.0f;
			}
			//the rendered chassis is a second sprung mass riding the physical body: real
			//vertical jolts ring it, and on flat mesh a surface-scaled texture keeps it
			//alive. the jolt is capped so a crash landing rings the designed few units
			//instead of a 300 unit kick, ordinary bumps sit well under the cap and are untouched
			float jolt = motion.vertical - state.hkPresPrevVz;
			if (jolt > 3.0f) jolt = 3.0f; else if (jolt < -3.0f) jolt = -3.0f;
			state.hkPresVel -= jolt * 70.0f * 0.5f;
			state.hkPresPrevVz = motion.vertical;
			if (config.hkRoughness > 0) {
				float speedRamp = fabsf(motion.speed) / 900.0f;
				if (speedRamp > 1.0f) speedRamp = 1.0f;
				float amp = (motion.surface == 0 ? 110.0f : (motion.surface == 3 ? 70.0f : 30.0f));
				state.hkNoise = state.hkNoise * 1664525u + 1013904223u;
				float r = ((state.hkNoise >> 8) & 0xFFFF) / 32768.0f - 1.0f;
				state.hkPresVel += r * amp * speedRamp * config.hkRoughness * motion.dt * 30.0f;
			}
			float remaining = motion.dt > 0.1f ? 0.1f : motion.dt;
			while (remaining > 0) {
				float step = remaining > 0.0167f ? 0.0167f : remaining;
				state.hkPresVel += (target - state.hkPresZ) * 140.0f * step;
				state.hkPresVel *= powf(0.008f, step);
				state.hkPresZ += state.hkPresVel * step;
				remaining -= step;
			}
			if (state.hkPresZ > 24.0f) state.hkPresZ = 24.0f;
			else if (state.hkPresZ < -24.0f) state.hkPresZ = -24.0f;
			//the ring may never render the chassis beneath what the body stands on: a
			//grounded car dips a few units at most, and the velocity bleeds at the floor
			//so the overdamped spring cannot pin it there for seconds
			bool grounded = support.wheel[0] > 0 || support.wheel[1] > 0
				|| support.wheel[2] > 0 || support.wheel[3] > 0;
			if (grounded && state.hkPresZ < -6.0f) {
				state.hkPresZ = -6.0f;
				if (state.hkPresVel < 0) state.hkPresVel = 0;
			}
			heave = state.hkPresZ;
		}
		t[2] = q[2] - (out[6] * q[0] + out[7] * q[1] + out[8] * q[2]) - drop + state.hkLeanTrim
			- heave + stuntShift.z + (config.hoverBike && !rider.flight ? rider.hoverAscend : 0) - rider.grindSink;
		t[0] += support.leanX;
		t[1] += support.leanY;
		if (support.clearanceLift > 0 && ((NiAVObject*)node)->m_parent) {
			NiVector3 lift = WorldDeltaToLocal(((NiAVObject*)node)->m_parent, { 0, 0, support.clearanceLift });
			t[0] += lift.x; t[1] += lift.y; t[2] += lift.z;
		}
		UpdateSceneObject(node);
		//the proxy datum falls several units while its springs find equilibrium. hold the
		//parked world pose through that physical settlement and reveal only the small
		//driver-weight compression; the resulting trim remains the proxy-to-model datum
		if (!UsesSuspensionContactAuthority(config) && state.hkMountAlignValid && support.calibrated) {
			float step = motion.dt;
			if (step < 0) step = 0; else if (step > 0.05f) step = 0.05f;
			state.hkMountTime += step;
			bool supported = support.wheel[0] > 0.99f && support.wheel[1] > 0.99f
				&& support.wheel[2] > 0.99f && support.wheel[3] > 0.99f;
			bool still = motion.worldX * motion.worldX + motion.worldY * motion.worldY < 0.01f
				&& fabsf(motion.vertical) < 0.15f && fabsf(motion.yawRate) < 0.08f;
			if (supported && still) state.hkMountStableTime += step;
			else state.hkMountStableTime = 0;
			float want = HavokBody::MountTargetZ(state.hkMountChassisZ,
				state.hkMountCompression, state.hkMountTime, kHkMountCompressionDuration);
			float got = ((NiAVObject*)chassis)->m_transformWorld.translate.z;
			float oldTrim = state.hkLeanTrim;
			float correction = want - got;
			if (HavokBody::Finite(correction)) state.hkLeanTrim += correction;
			if (state.hkLeanTrim > 60.0f) state.hkLeanTrim = 60.0f;
			else if (state.hkLeanTrim < -60.0f) state.hkLeanTrim = -60.0f;
			float applied = state.hkLeanTrim - oldTrim;
			if (applied != 0) {
				t[2] += applied;
				UpdateSceneObject(node);
			}
			HavokBody::MountSettleEvent settle = HavokBody::ResolveMountSettle(
				supported, still, state.hkMountTime, state.hkMountStableTime,
				kHkMountCompressionDuration, kHkMountAlignTimeout);
			if (settle != HavokBody::kMountSettleNone) {
				if (state.hkWheelBaselinePending && settle == HavokBody::kMountSettleCapture) {
					for (int w = 0; w < 4; w++) state.hkLenPark[w] = support.spring[w];
					Log("hk: wheel baseline %.1f/%.1f/%.1f/%.1f",
						state.hkLenPark[0], state.hkLenPark[1], state.hkLenPark[2], state.hkLenPark[3]);
				}
				else if (state.hkWheelBaselinePending)
					Log("hk: wheel baseline cancelled before settle");
				state.hkWheelBaselinePending = false;
				state.hkMountAlignValid = false;
				Log("hk: mount suspension aligned in %.2fs, compression %.2f trim %.2f",
					state.hkMountTime, state.hkMountCompression, state.hkLeanTrim);
			}
		}
		//re-assert the rig's Base bounce channel absolutely, residual writers accumulate
		//into it because frozen sequences never wipe node locals. a configured rest
		//also covers adopted hulls, whose spawn path never runs the capture
		bool truckRest = PuncturedTyre::FindTruckRig((NiAVObject*)root) != nullptr;
		if (truckRest || state.hkBaseRestValid || config.baseRest > -900.0f) {
			float rest = truckRest ? 0 : config.baseRest > -900.0f ? config.baseRest : state.hkBaseRest;
			if (UInt8* base = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, "Base"))
				if (((float*)(base + 0x58))[2] != rest) {
					((float*)(base + 0x58))[2] = rest;
					UpdateSceneObject(base);
				}
		}
	}
	void AdvanceSprung(State& state, float& blend, const Config& config,
		const DrivingDynamics::State& dynamics, float dt)
	{
		//sprung heave and roll-centre offsets render only, the physics never reads them;
		//sprung owns the landing bounce so the air heave stands down while valid
		//validity transitions ramp in, and fade the LAST DISPLAYED values out: after an
		//escape the state is already zeroed, so recomputing would still snap
		if (dynamics.sprungValid) {
			blend += dt / 0.3f;
			if (blend > 1.0f) blend = 1.0f;
			float visCap = config.mass > 2500.0f ? 25.0f : 18.0f;
			float z = dynamics.sprungHeave * 70.0f;
			if (z > visCap) z = visCap; else if (z < -visCap) z = -visCap;
			float lever = config.rollCentreDrop * 70.0f;
			float sway = -dynamics.sprungRoll * lever;
			float nod = -dynamics.sprungPitch * lever;
			if (sway > 8.0f) sway = 8.0f; else if (sway < -8.0f) sway = -8.0f;
			if (nod > 8.0f) nod = 8.0f; else if (nod < -8.0f) nod = -8.0f;
			state.sprungVisZOut = z * blend;
			state.sprungSwayOut = sway * blend;
			state.sprungNodOut = nod * blend;
		}
		else {
			blend = 0;
			float fade = expf(-dt / 0.1f);
			state.sprungVisZOut *= fade;
			state.sprungSwayOut *= fade;
			state.sprungNodOut *= fade;
		}
	}
	RailPose AdvanceRails(State& state, const Config& c, const RailFrame& frame,
		float& peakAmplitude, UInt32& activeFrames)
	{
		RailPose pose;
		float railSpeed = fabsf(frame.speed);
		float railBefore = state.railDistance;
		if (frame.active && !frame.airborne) state.railDistance += frame.speed * 70.0f * frame.dt;
		float railSpacing = c.railSleeperSpacing > 48.0f ? c.railSleeperSpacing : 48.0f;
		float railAmpMax = c.railWheelJiggle > 0 ? c.railWheelJiggle : 0;
		float railAmp = railAmpMax > 0 ? Remap(railSpeed, 1.0f, 25.0f, railAmpMax * 0.1f, railAmpMax) : 0;
		for (int w = 0; w < 4; w++) {
			float target = frame.onRail[w] && !frame.airborne && railSpeed > 1.0f ? 1.0f : 0;
			state.railBlend[w] = Approach(state.railBlend[w], target, 10.0f, frame.dt);
			if (state.railBlend[w] <= 0) continue;
			float sidePhase = (w & 1) ? 2.0f : -2.0f;
			float phase = (state.railDistance + frame.forward[w] + sidePhase) * (6.2831853f / railSpacing);
			float pulse = sinf(phase);
			if (pulse < 0) pulse = 0;
			pulse *= pulse;
			pulse *= pulse;
			pose.travel[w] = railAmp * state.railBlend[w] * (pulse - 0.16f);
			pose.body += pose.travel[w] * c.railBodyJiggle * 0.25f;
		}
		if (frame.active && railSpeed > 1.0f) {
			if (railAmp > peakAmplitude) peakAmplitude = railAmp;
			activeFrames++;
		}
		//one clack per sleeper the visible pulse rides over
		if (c.railTickVolume > 0 && railAmpMax > 0 && railAmp > 0
			&& (state.railBlend[0] > 0.5f || state.railBlend[1] > 0.5f || state.railBlend[2] > 0.5f || state.railBlend[3] > 0.5f)
			&& floorf(railBefore / railSpacing) != floorf(state.railDistance / railSpacing))
			pose.tick = c.railTickVolume * (0.5f + 0.5f * railAmp / railAmpMax);
		return pose;
	}
	ForceLean AdvanceForceLean(State& state, const Config& config,
		const DrivingDynamics::State& dynamics, float dt,
		float maxLongitudinalForce, float maxLateralForce, float rpm)
	{
		float leanLong = dynamics.loadAccelLong;
		float leanLat = dynamics.loadAccelLat;
		float pitchStep = config.ampPitch * dt;
		state.fCarPitch = state.fCarPitch * (1.0f - pitchStep)
			+ leanLong / (maxLongitudinalForce * config.kYung * config.carHeight) * pitchStep;
		float rollStep = config.ampRoll * dt;
		state.fCarRoll = state.fCarRoll * (1.0f - rollStep)
			+ leanLat / (maxLateralForce * config.kYung * config.carWidth) * rollStep;
		float pitch = state.fCarPitch * 57.29578f * 0.8f;
		float roll = -state.fCarRoll * 57.29578f - (rpm / 6300.0f * 0.35f);
		return { pitch, roll };
	}

}
