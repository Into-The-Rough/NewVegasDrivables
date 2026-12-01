#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "ActorAnimationApi.h"
#include "../audio/CueApi.h"
#include "HavokBodyApi.h"
#include "../dynamics/HopperDynamics.h"
#include "../dynamics/HavokBody.h"
#include "Log.h"
#include "ControllerSupport.h"
#include "RideContinuation.h"
#include "HorseTravel.h"
#include "HorseImpactAudio.h"
#include <cmath>
namespace Drivables { float Remap(float v, float inA, float inB, float outA, float outB); }
namespace Drivables::ControllerSupport
{
	bool BeginLaunch(State& state, Actor* actor, bhkCharacterController* controller, const Config& c,
		bool playerHorse)
	{
		if (!actor || !controller || state.launchMS <= 0) return false;
		if (controller->chrContext.hkState != hkpCharacterState::kState_OnGround) {
			if (playerHorse) state.launchMS = 0;
			return false;
		}
		float launch = state.launchMS;
		float heightM = HopperDynamics::JumpHeight(launch);
		if (heightM <= 0) {
			state.launchMS = 0;
			return false;
		}
		auto continuation = playerHorse ? RideContinuation::Capture(actor) : RideContinuation::Token{};
		auto ride = playerHorse ? RideContinuation::CapturePlayer(actor) : RideContinuation::PlayerToken{};
		uint32_t horseID = actor->refID;
		uint32_t generation = HorseTravel::CurrentGeneration();
		auto* requestedController = controller;
		if (playerHorse) state.launchMS = 0;
		actor->Jump();
		if (playerHorse && (!RideContinuation::Current(continuation)
			|| !RideContinuation::CurrentPlayer(ride)
			|| !HorseTravel::CurrentBinding(horseID, generation))) return false;
		controller = (bhkCharacterController*)GetCharCtrl(actor);
		if (!controller || controller != requestedController || controller->wantState != 1) {
			if (c.dynamicsTrace)
				Log("hopper: native launch request failed state %u",
					controller ? controller->wantState : 0xFFFFFFFF);
			return false;
		}
		//jump height is a native character length, not the rigid-body velocity calibration.
		controller->jumpHeight = c.livingMount
			? CdeclCall<float>(0x4A3E90, heightM * HavokBody::kMetresToGame)
			: heightM * HavokBody::kMetresToGame * HavokBody::kVelScale;
		//consume the queued state before move dispatches the current state; the ground
		//state otherwise gates jump requests on its transient contact callback flag
		ThisCall<void>(0xC6CBA0, controller); //wantstate +0x520 -> hkstate +0x3f0, then clears to 11
		if (!playerHorse) state.launchMS = 0;
		if (c.dynamicsTrace)
			Log("hopper: native launch %.2fm/s height %.2fm state %u",
				launch, heightM, controller->chrContext.hkState);
		bool launched = controller->chrContext.hkState == 1;
		if (launched && playerHorse && c.mountSurfaceJumpSounds)
			HorseImpactAudio::Launch(horseID, generation);
		if (launched && !(playerHorse && c.mountSurfaceJumpSounds))
			PlayAttachedVehicleSound(c.sndJump, 0.90f);
		return launched;
	}

	void TryBodyLaunch(State& state, const Config& c, bool blocked, bool supported)
	{
		if (HkActive() && state.launchMS > 0
			&& !blocked
			&& supported
			&& HkSetVerticalVelocity(state.launchMS)) {
			float launch = state.launchMS;
			state.launchMS = 0;
			if (!c.hopper) {
				//grace spans the whole flight so the landing pop-out runs unclamped,
				//the guard's slow rise was the board easing out of the terrain
				float grace = 2.0f * launch / 19.6f + 0.5f;	//gravity runs at scale 2
				if (state.jumpGrace < grace) state.jumpGrace = grace;
			}
			PlayAttachedVehicleSound(c.sndJump, 0.90f);
			Log(c.deckPropulsion ? "deck: ollie launch %.2fm/s"
				: "hopper: launch %.2fm/s", launch);
		}
	}

	void Apply(State& state, bhkCharacterController* controller, const Config& c,
		const LandingRuntime::State& landing, const Support& support, Frame frame,
		float heaveVelocity, Diagnostics diagnostics)
	{
		float* hvz = &controller->velocity.z;
		//A tumbling body has to be thrown by the corner it lands on. Actor z stays
		//controller-owned per the note above, so the contact bounce is added here rather
		//than the sim taking vertical over.
		if (frame.rollover && state.tumbleBounceHk != 0) {
			*hvz += state.tumbleBounceHk;
			auto* bounceProxy = (hkpCharacterProxy*)controller->refObject;
			if (bounceProxy) bounceProxy->velocity.z += state.tumbleBounceHk;
			state.tumbleBounceHk = 0;
		}
		if (state.jumpGrace <= 0 && landing.landReboundTime <= 0) {
			float capHk = heaveVelocity > 0 ? heaveVelocity * 10.0f : 0;
			if (capHk > 18.0f) capHk = 18.0f;
			if (landing.landCaptureTime > 0 && capHk > 3.6f) capHk = 3.6f;
			if (*hvz > capHk) {
				*hvz = capHk;
				diagnostics.zCaps++;
			}
		}
		float roadGap = frame.z - (support.ground[0] + support.ground[1] + support.ground[2] + support.ground[3]) * 0.25f;
		UInt32 roadHits = (support.hit[0] ? 1 : 0) + (support.hit[1] ? 1 : 0) + (support.hit[2] ? 1 : 0) + (support.hit[3] ? 1 : 0);
		bool nearRoad = roadHits >= 2 && roadGap > 0 && roadGap < 250.0f;
		//frame.leftSpeed is leftward and positive terrain roll means the left side is high
		float roadRateMS = frame.forwardSpeed * tanf(support.pitch) + frame.leftSpeed * tanf(support.roll);
		float roadGain = c.roadFollow > 0 ? c.roadFollow : 0;
		float planeFollowMS = roadRateMS < -0.25f ? -roadRateMS * roadGain : 0;
		float gapFollowMS = 0;
		if (state.jumpGrace <= 0 && landing.landReboundTime <= 0 && nearRoad && !frame.airborne) {
			float supportGap = support.restHeight + (c.travelF + c.travelR) * 0.5f;
			float gapError = roadGap - supportGap;
			if (gapError > 0) {
				float gapTime = c.roadGapTime > 0.08f ? c.roadGapTime : 0.08f;
				float gapMax = c.roadGapMax > 0 ? c.roadGapMax : 0;
				gapFollowMS = gapError / (70.0f * gapTime);
				if (gapFollowMS > gapMax) gapFollowMS = gapMax;
				if (gapFollowMS > diagnostics.roadGap) diagnostics.roadGap = gapFollowMS;
				diagnostics.roadGapFrames++;
			}
		}
		if (state.jumpGrace <= 0 && landing.landReboundTime <= 0 && nearRoad) {
			float followMS = planeFollowMS + gapFollowMS;
			if (followMS > 14.0f) followMS = 14.0f;
			if (followMS > 0.05f) {
				if (planeFollowMS > diagnostics.roadPlane) diagnostics.roadPlane = planeFollowMS;
				float followHk = -followMS * 70.0f * 0.0699219f;
				state.roadFollowHk = followHk;
				if (*hvz > followHk) {
					*hvz = followHk;
					diagnostics.airTethers++;
				}
			}
		}
		if (frame.airborne) {
			*hvz -= c.extraGravity * frame.dt * 0.0699219f;
			//ground within a car length below indicates a descent hop, so pull down hard
			//real drops with distant ground stay ballistic
			if (state.jumpGrace <= 0 && landing.landReboundTime <= 0 && nearRoad) {
				*hvz -= 1750.0f * roadGain * frame.dt * 0.0699219f;
				float gapMS = Remap(roadGap, 45.0f, 230.0f, 0, 12.0f);
				float gapAirMS = gapMS * roadGain;
				float followMS = planeFollowMS > gapAirMS ? planeFollowMS : gapAirMS;
				if (followMS > 18.0f) followMS = 18.0f;
				if (landing.airDur > 0.04f && followMS > 0.5f) {
					float followHk = -followMS * 70.0f * 0.0699219f;
					if (*hvz > followHk) {
						*hvz = followHk;
						diagnostics.airTethers++;
					}
				}
			}
		}
		else if (state.jumpGrace <= 0 && landing.landReboundTime <= 0) {
			//one push per frame through the engine's displacement API. this only
			//delivers solver motion; grade resistance is already in the tyre model
			float pxU = state.pushUX, pyU = state.pushUY;
			float pushForward = frame.sinHeading * pxU + frame.cosHeading * pyU;
			float pushLeft = -frame.cosHeading * pxU + frame.sinHeading * pyU;
			float pzU = pushForward * tanf(support.pitch) + pushLeft * tanf(support.roll);
			if (pzU > 180.0f) pzU = 180.0f; else if (pzU < -180.0f) pzU = -180.0f;
			if (pxU != 0 || pyU != 0 || pzU != 0) {
				NiVector3 pv = { pxU, pyU, pzU };
				ThisCall<void>(0xC6D4D0, controller, &pv, 0.2f); //set throwback displacement and duration
				diagnostics.assists++;
				float pxy = sqrtf(pxU * pxU + pyU * pyU);
				if (pxy > diagnostics.pushXY) diagnostics.pushXY = pxy;
				if (fabsf(pzU) > diagnostics.pushZ) diagnostics.pushZ = fabsf(pzU);
			}
		}
	}
}
