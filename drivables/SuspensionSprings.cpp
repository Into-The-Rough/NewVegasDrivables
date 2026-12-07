#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "SuspensionSprings.h"
#include "MountSuspension.h"
#include "ContactSampling.h"
#include "ChassisPresentation.h"
#include "ChassisAttitude.h"
#include "WheelSurfacePresentation.h"
#include "SuspensionRuntime.h"
#include "RestingVehicle.h"
#include "SuspensionAudioApi.h"
#include "VehicleRecovery.h"
#include "DynamicsDiagnostics.h"
#include "../dynamics/WheelSurfaceFx.h"
#include "../dynamics/HavokBody.h"
#include "../dynamics/NativeTyreContact.h"
#include "../dynamics/TyreDeformation.h"
#include <cmath>

namespace Drivables
{
	UInt32 DrivablesFrame();
	float Remap(float value, float low, float high, float from, float to);
}
namespace Drivables::SuspensionSprings
{
	static Statistics s_statistics;
	constexpr float kSingleTrackRearContactGrace = 0.045f;
	const Statistics& Stats() { return s_statistics; }
	void ResetRange() { s_statistics.minimum = 999.0f; s_statistics.maximum = 0; }
	void ResetRearGrace() { s_statistics.rearGraceMasked = s_statistics.rearGraceReleased = 0; }
	void ResetContactLeash() { s_statistics.contactLeash = 0; }
	void ResetTandem(State& state, ContactSampling::State& contacts, const Config& c, float groundZ)
	{
		float rest = -c.restLenR + 58.0f - c.wheelRadR;
		for (int w = 0; w < 4; w++) {
			contacts.tandemGndZ[w] = groundZ;
			state.tandemWheelXl[w] = rest;
			state.tandemWheelSupport[w] = 1.0f;
			contacts.tandemPhHit[w] = false;
		}
	}
	bool BeginFrame(State& state, ContactSampling::State& contacts,
		const Config& c, TESObjectREFR* veh, SuspensionContactFrame& frame)
	{
		float frontDistance = EffectiveDynamicsFrontDistance(c);
		float rearDistance = EffectiveDynamicsRearDistance(c);
		float halfTrack = c.bicycle ? 0
			: EffectiveDynamicsHalfTrack(c);
		bool authority = SuspensionRuntime::Ready(veh, c);
		state.suspensionAuthorityValid = authority;
		if (authority) {
			for (int w = 0; w < 4; w++) {
				const SuspensionRuntime::WheelFrame& wheel = SuspensionRuntime::Wheel(w);
				const SuspensionContactShadow::Candidate& contact = wheel.contact;
				frame.hit[w] = contacts.fPhHit[w] = true;
				frame.ground[w] = contact.hitPoint.z;
				frame.material[w] = contact.identity.material;
				GroundContactTrace& trace = frame.groundTrace[w];
				trace = GroundContactTrace();
				trace.valid = true;
				trace.frame = DrivablesFrame();
				trace.hitZ = contact.hitPoint.z;
				trace.normal = { contact.normal.x, contact.normal.y, contact.normal.z };
				trace.ownerRefID = contact.identity.ownerRefID;
				trace.ownerBaseID = contact.identity.ownerBaseID;
				trace.layer = contact.identity.layer;
				trace.material = contact.identity.material;
				trace.collisionType = contact.collisionType;
				trace.motionType = contact.motionType;
				trace.surfaceClass = (UInt8)contact.identity.surface;
				state.suspensionAuthorityLength[w] = wheel.travel.clampedLength;
				state.suspensionAuthorityRawLength[w] = contact.requiredLength;
				state.suspensionAuthorityBodyGain[w] = contact.normalTravelPerUnit > 0.001f
					? contact.normal.z / contact.normalTravelPerUnit : 0;
			}
			ContactSampling::UpdatePlane(contacts, frame, c, frontDistance,
				rearDistance, halfTrack);
		}
		return authority;
	}
	WheelResult SolveWheel(State& state, ContactSampling::State& contacts,
		const Config& c, const MountSuspension::State& mount,
		const ChassisPresentation::State& chassis, SuspensionContactFrame& frame,
		int w, bool authority, const WheelInput& input, const float (&flatness)[6])
	{
		bool kick = false;
		if (w == 2) {
			if (c.bicycle) {
				bool rawRearHit = frame.hit[2];
				bool graceArmed = state.singleTrackRearContact.remaining > 0;
				bool inhibited = input.rearGraceInhibited;
				bool rearHit = DrivingDynamics::AdvanceContactReleaseGrace(
					state.singleTrackRearContact, rawRearHit, state.fWheelGnd[0], inhibited,
					input.dt, kSingleTrackRearContactGrace);
				if (!rawRearHit && rearHit) {
					frame.hit[2] = true;
					contacts.fPhHit[2] = true;
					s_statistics.rearGraceMasked++;
				}
				else if (!rawRearHit && graceArmed && !rearHit)
					s_statistics.rearGraceReleased++;
			}
			else state.singleTrackRearContact = DrivingDynamics::ContactReleaseGrace();
		}
		bool front = w < 2;
		float wheelRad = front ? c.wheelRadF : c.wheelRadR;
		float deflate = flatness[w];
		if (c.tandemRear && w >= 2)
			deflate = 0.5f * (deflate + flatness[w + 2]);
		wheelRad -= TyreDeformation::StanceDrop(wheelRad, deflate, FlatStanceLimit(c));
		float restLen = front ? c.restLenF : c.restLenR;
		float maximumCompression = authority
			? SuspensionRuntime::SuspensionCompressionLimit(c, w) : (front ? c.travelF : c.travelR);
		float maximumDroop = authority
			? SuspensionRuntime::SuspensionDroopLimit(c, w) : (front ? c.travelF : c.travelR);
		float stiff = front ? c.stiffF : c.stiffR;
		float damp = front ? c.dampF : c.dampR;
		float anchor = front ? state.fAnchorF : state.fAnchorR;
		float minLen = restLen - maximumCompression;
		float maxLen = restLen + maximumDroop;
		float rayLen = maxLen + wheelRad;
		const SuspensionRuntime::WheelFrame* authoritative = authority
			? &SuspensionRuntime::Wheel(w) : nullptr;
		bool hit = authority || contacts.fPhHit[w];
		float dist = authoritative
			? authoritative->contact.requiredLength + wheelRad
			: hit ? DrivingDynamics::PlaneNormalDistance(input.vehicleZ,
				anchor, frame.ground[w], frame.forward[w], frame.side[w],
				frame.contactPitch, frame.contactRoll) : 1000.0f;
		float requiredLength = dist - wheelRad;
		if (c.nativeTyreCollision && hit) {
			requiredLength = restLen + frame.nativeTyreGap[w];
			dist = requiredLength + wheelRad;
		}
		float renderDroop = SuspensionRuntime::SuspensionRenderDroopLimit(c, w);
		SuspensionContactShadow::ContactReachSolution reach;
		if (hit && renderDroop >= 0)
			reach = SuspensionContactShadow::ResolveContactReach(
				requiredLength, restLen, renderDroop);
		state.suspensionReachSupport[w] = renderDroop >= 0
			? (reach.valid ? reach.support : 0) : (hit ? 1.0f : 0);
		state.suspensionReachExcess[w] = reach.valid ? reach.excess : 0;
		state.fGndZ[w] = frame.ground[w];
		state.fPlus[w] = 0;
		if (hit && dist <= rayLen) {
			state.fLastLen[w] = state.fSpringLen[w];
			float len = authoritative
				? authoritative->travel.clampedLength : dist - wheelRad;
			if (!authoritative) {
				if (len < minLen) len = minLen;
				else if (len > maxLen) len = maxLen;
			}
			state.fSpringLen[w] = len;
			if (len < s_statistics.minimum) s_statistics.minimum = len;
			if (len > s_statistics.maximum) s_statistics.maximum = len;
			float effective = len + (input.hasBody ? 0 : input.bodyOffset);
			if (effective < minLen) effective = minLen;
			else if (effective > maxLen) effective = maxLen;
			float springVel = (state.fLastEff[w] - effective) / input.dt;
			state.fSuspF[w] = stiff * (restLen - effective) + damp * springVel;
			state.fLastEff[w] = effective;
			float plus = authoritative
				? authoritative->travel.unresolvedLength
				: minLen - (dist - wheelRad);
			if (plus > 0) {
				state.fPlus[w] = plus;
				if (plus > c.overshoot) kick = true;
			}
		}
		else {
			state.fSpringLen[w] = maxLen;
			if (authority) {
				state.suspensionAuthorityLength[w] = maxLen;
				state.suspensionAuthorityRawLength[w] = requiredLength;
			}
			state.fLastLen[w] = maxLen;
			state.fLastEff[w] = maxLen;
			state.fSuspF[w] = 0;
		}
		if (state.fSuspF[w] < 0) state.fSuspF[w] = 0;
		else if (state.fSuspF[w] > 3360200.0f) state.fSuspF[w] = 3360200.0f;
		if (!input.eligible) {
			state.fSuspF[w] = 0;
			state.fPlus[w] = 0;
		}
		float effectiveWheel = state.fSpringLen[w]
			+ (input.hasBody ? 0 : input.bodyOffset + chassis.sprungVisZOut);
		if (effectiveWheel < minLen) effectiveWheel = minLen;
		else if (effectiveWheel > maxLen) effectiveWheel = maxLen;
		float wheelTarget = -effectiveWheel + 58.0f - wheelRad;
		if (!authority && (input.hasBody || mount.restingWheelPose) && chassis.hkWheelParkValid)
			wheelTarget = HavokBody::MountWheelTarget(chassis.hkWheelPark[w],
				chassis.hkLenPark[w], state.fSpringLen[w], c.hkTravelGain,
				chassis.hkWheelBaselinePending);
		if (mount.restingSeedPending) wheelTarget = state.fWheelXl[w];
		float wheelDelta = wheelTarget - state.fWheelXl[w];
		float wheelStep = fabsf(wheelDelta) * 0.625f;
		float wheelCap = (wheelDelta > 0 ? 450.0f : 120.0f) * input.dt;
		if (wheelStep > wheelCap) wheelStep = wheelCap;
		state.fWheelXl[w] += wheelDelta < 0 ? -wheelStep : wheelStep;
		float wheelUp = front ? c.wheelUpF : c.wheelUpR;
		if (mount.restingWheelPose)
			wheelUp = -(front ? c.restLenF : c.restLenR) + 58
				- (front ? c.wheelRadF : c.wheelRadR) - RestingVehicle::Droop(c, w);
		state.fWheelXl[w] = HavokBody::ClampWheelPresentationFloor(
			state.fWheelXl[w], wheelUp);
		float support = hit ? DrivingDynamics::ContactSupport(dist,
			rayLen + (input.jumpGrace <= 0 ? kContactFullOvertravel : 0),
			rayLen + (input.jumpGrace <= 0 ? kContactReleaseOvertravel : 0)) : 0;
		support = SuspensionContactShadow::ContactSupportForVisualReach(
			support, state.suspensionReachSupport[w], authority && renderDroop >= 0);
		if (c.nativeTyreCollision) support = hit ? NativeTyreContact::Support(frame.nativeTyreGap[w]) : 0;
		if (!input.eligible) support = 0;
		state.fWheelSupport[w] = support;
		bool onGround = support > 0.0001f;
		if (onGround && dist > rayLen) s_statistics.contactLeash++;
		//require a genuine loss of wheel support before arming a landing thud
		if (support < 0.25f) state.wheelUnloaded[w] = true;
		bool landed = state.wheelUnloaded[w] && support >= 0.9999f;
		if (landed) state.wheelUnloaded[w] = false;
		state.fWheelGnd[w] = onGround;
		return { landed, onGround, kick };
	}
	void PresentWheel(State& state, ChassisAttitude::State& attitude,
		WheelSurfacePresentation::State& surface, const Config& config, int w, const WheelResult& result,
		float dt, float verticalSpeed, const float& jumpGrace)
	{
		if (result.kick) {
			if (w < 2) {
				attitude.fAddPitchF = 1.4f;
				if (w == 1) attitude.fAddRollR = 1.0f;
				else attitude.fAddRollL = -1.0f;
			}
			else {
				attitude.fAddPitchR = -0.46f;
				if (w == 3) attitude.fAddRollR = 1.0f;
				else attitude.fAddRollL = -1.0f;
			}
		}

		if (result.landed && verticalSpeed < -0.8f && attitude.fVertTimer <= 0.8f)
			WheelSurfaceFx::TriggerPulse(surface.tireFxPulse[w],
				Remap(-verticalSpeed, 0.8f, 7.0f, 0.35f, 1.10f));
		if (result.landed && state.thudCooldown <= 0 && verticalSpeed < -0.8f
			&& attitude.fVertTimer <= 0.8f) {
			state.thudCooldown = 0.4f;
			float volume = Remap(-verticalSpeed, 0.8f, 7.0f, 0.12f, 0.75f);
			if (volume < 0.12f) volume = 0.12f;
			else if (volume > 0.75f) volume = 0.75f;
			PlaySuspensionThud(volume,
				volume > 0.5f ? kSuspension_HardBump : kSuspension_Bump);
		}
		state.suspThudCool[w] -= dt;
		//rigid frames have minimal spring travel, so micro-jitter across minLen must not spam bump stops
		float travel = w < 2 ? config.travelF : config.travelR;
		bool rigid = config.rigidDeck || travel <= 2.5f;
		bool stopNow = state.fPlus[w] > (rigid ? 4.0f : 0.0f);
		bool stopHit = stopNow && !state.prevStopHit[w];
		state.prevStopHit[w] = stopNow;
		if (result.onGround && state.thudCooldown <= 0 && state.suspThudCool[w] <= 0
			&& jumpGrace <= 0 && dt > 0.001f) {
			float springStep = state.fLastLen[w] - state.fSpringLen[w];
			if (springStep > 4.0f) springStep = 4.0f;
			else if (springStep < -4.0f) springStep = -4.0f;
			float rate = springStep / dt / 70.0f;
			if (stopHit) {
				state.thudCooldown = 0.25f;
				state.suspThudCool[w] = 0.5f;
				PlaySuspensionThud(state.fPlus[w] > 4.0f ? 0.72f : 0.55f,
					kSuspension_HardBump);
				WheelSurfaceFx::TriggerPulse(surface.tireFxPulse[w],
					state.fPlus[w] > 4.0f ? 0.85f : 0.60f);
				DynamicsDiagnostics::NoteSuspensionStop();
			} else if (!rigid && rate > 1.2f) {
				state.thudCooldown = 0.18f;
				state.suspThudCool[w] = 0.5f;
				float volume = Remap(rate, 1.2f, 3.5f, 0.10f, 0.50f);
				PlaySuspensionThud(volume, kSuspension_Bump);
				WheelSurfaceFx::TriggerPulse(surface.tireFxPulse[w], 0.35f + volume);
				DynamicsDiagnostics::NoteSuspensionThud();
			}
		}
	}
	void SolveTandem(State& state, const ContactSampling::State& contacts,
		const Config& c, const MountSuspension::State& mount,
		const SuspensionContactFrame& frame, const WheelInput& input)
	{
		if (c.tandemRear) {
			float minLen = c.restLenR - c.travelR;
			float maxLen = c.restLenR + c.travelR;
			float rayLen = maxLen + c.wheelRadR;
			for (int wheel = 0; wheel < 4; wheel++) {
				bool hit = contacts.tandemPhHit[wheel];
				float dist = hit ? DrivingDynamics::PlaneNormalDistance(input.vehicleZ,
					state.fAnchorR, contacts.tandemGndZ[wheel], frame.tandemForward[wheel],
					frame.tandemSide[wheel], frame.contactPitch, frame.contactRoll) : 1000.0f;
				float len = maxLen;
				if (hit && dist <= rayLen) {
					len = dist - c.wheelRadR;
					if (len < minLen) len = minLen;
					else if (len > maxLen) len = maxLen;
				}
				float effective = len + (input.hasBody ? 0 : input.bodyOffset);
				if (effective < minLen) effective = minLen;
				else if (effective > maxLen) effective = maxLen;
				float target = -effective + 58.0f - c.wheelRadR;
				if (mount.restingWheelPose && !mount.restingSeedPending)
					target = -c.restLenR + 58 - c.wheelRadR
						+ mount.restingWheelTravel[wheel + 2]
						+ (mount.restingWheelLength[wheel + 2] - len) * c.hkTravelGain;
				if (mount.restingSeedPending) target = state.tandemWheelXl[wheel];
				float delta = target - state.tandemWheelXl[wheel];
				float step = fabsf(delta) * 0.625f;
				float cap = (delta > 0 ? 450.0f : 120.0f) * input.dt;
				if (step > cap) step = cap;
				state.tandemWheelXl[wheel] += delta < 0 ? -step : step;
				float floor = mount.restingWheelPose
					? -c.restLenR + 58 - c.wheelRadR - RestingVehicle::Droop(c, wheel + 2) : c.wheelUpR;
				if (state.tandemWheelXl[wheel] < floor) state.tandemWheelXl[wheel] = floor;
				float support = hit ? DrivingDynamics::ContactSupport(dist,
					rayLen + (input.jumpGrace <= 0 ? kContactFullOvertravel : 0),
					rayLen + (input.jumpGrace <= 0 ? kContactReleaseOvertravel : 0)) : 0;
				state.tandemWheelSupport[wheel] = input.eligible ? support : 0;
			}
		}
	}
}
