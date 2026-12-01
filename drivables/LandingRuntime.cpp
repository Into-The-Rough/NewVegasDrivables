#include "LandingRuntime.h"
#include "Log.h"
#include <cmath>
namespace Drivables::LandingRuntime
{
	void Capture(State& state, const Config& c, const DrivingDynamics::AirborneAttitude& attitude,
		const Support& support, DrivingDynamics::LandingContactEvent contactEvent,
		float verticalSpeed, float speed)
	{
		if (contactEvent == DrivingDynamics::kLandingContactCandidate) {
			state.landCandidateImpact = LandingImpact();
			float landingImpact = verticalSpeed < 0 ? -verticalSpeed : 0;
			float impact = (landingImpact - 1.0f) / 8.0f;
			if (impact < 0) impact = 0; else if (impact > 1.0f) impact = 1.0f;
			float flight = (state.airDur - 0.08f) / 0.25f;
			if (flight < 0) flight = 0; else if (flight > 1.0f) flight = 1.0f;
			impact *= flight;
			bool leftGnd = support.grounded[0] || support.grounded[2];
			bool rightGnd = support.grounded[1] || support.grounded[3];
			float axle = support.front && !support.rear ? -1.0f : (!support.front && support.rear ? 1.0f : 0);
			float side = rightGnd && !leftGnd ? 1.0f : (leftGnd && !rightGnd ? -1.0f : 0);
			if (support.chassis) {
				float pitchSignal = sinf(attitude.pitch * 0.0174532925f);
				float rollSignal = cosf(attitude.pitch * 0.0174532925f)
					* sinf(attitude.roll * 0.0174532925f);
				if (fabsf(pitchSignal) > 0.15f) axle = pitchSignal > 0 ? 1.0f : -1.0f;
				if (fabsf(rollSignal) > 0.15f) side = rollSignal > 0 ? 1.0f : -1.0f;
			}
			bool bottomed = false;
			for (int w = 0; w < 4; w++) {
				float minLen = w < 2 ? c.restLenF - c.travelF : c.restLenR - c.travelR;
				if (support.length[w] <= minLen + 0.5f) {
					bottomed = true;
					break;
				}
			}
			UInt32 wheelContacts = (support.grounded[0] ? 1 : 0) + (support.grounded[1] ? 1 : 0)
				+ (support.grounded[2] ? 1 : 0) + (support.grounded[3] ? 1 : 0);
			bool chassis = support.chassis || bottomed || (landingImpact >= 4.0f && support.total < 0.12f
				&& wheelContacts <= 1);
			if (landingImpact >= state.landCandidateImpact.vertical) {
				state.landCandidateImpact.vertical = landingImpact;
				state.landCandidateImpact.horizontal = speed;
				state.landCandidateImpact.energyKJ = 0.5f * c.mass * landingImpact * landingImpact * 0.001f;
				state.landCandidateImpact.severity = impact;
				state.landCandidateImpact.flight = state.airDur;
				state.landCandidateImpact.axle = (signed char)axle;
				state.landCandidateImpact.side = (signed char)side;
				state.landCandidateImpact.bottomed = bottomed;
				state.landCandidateImpact.chassis = chassis;
				state.landCandidateImpact.tumbled = support.chassis
					&& AllowsSyntheticRollover(c);
				state.landCandidateImpact.pitch = attitude.pitch;
				state.landCandidateImpact.roll = attitude.roll;
				state.landCandidateImpact.pitchRate = attitude.pitchRate;
				state.landCandidateImpact.rollRate = attitude.rollRate;
				state.landCandidateImpact.upDot = support.airValid ? support.air.upDot : 1.0f;
			}
			else {
				state.landCandidateImpact.bottomed = state.landCandidateImpact.bottomed || bottomed;
				state.landCandidateImpact.chassis = state.landCandidateImpact.chassis || chassis;
				state.landCandidateImpact.tumbled = state.landCandidateImpact.tumbled
					|| (support.chassis && AllowsSyntheticRollover(c));
				if (support.chassis) {
					state.landCandidateImpact.pitch = attitude.pitch;
					state.landCandidateImpact.roll = attitude.roll;
					state.landCandidateImpact.pitchRate = attitude.pitchRate;
					state.landCandidateImpact.rollRate = attitude.rollRate;
					state.landCandidateImpact.upDot = support.airValid ? support.air.upDot : 1.0f;
				}
			}
			if (state.airDur > 0.1f) {
				const char* axleName = axle < 0 ? "F" : (axle > 0 ? "R" : "B");
				const char* sideName = side < 0 ? "L" : (side > 0 ? "R" : "B");
				Log("evt: LAND candidate vz %.1f axle %s%s support %.2f flight %.2f body %u up %.2f gap %.0f/%.0f",
					-landingImpact, axleName, sideName, support.total, state.airDur,
					support.chassis ? 1 : 0, support.airValid ? support.air.upDot : 1.0f,
					support.airValid ? support.airGap : 0, support.airValid ? support.air.contactGap : 0);
			}
		}
		if (state.landingGate.candidate || contactEvent == DrivingDynamics::kLandingContactCommit) {
			for (int w = 0; w < 4; w++) {
				float minLen = w < 2 ? c.restLenF - c.travelF : c.restLenR - c.travelR;
				if (support.length[w] <= minLen + 0.5f) {
					state.landCandidateImpact.bottomed = true;
					state.landCandidateImpact.chassis = true;
					break;
				}
			}
		}
	}
	bool QueueResponse(State& state, DrivingDynamics::AirborneAttitude& attitude,
		const Config& c, UInt32 vehicleID, float frontDistance, float rearDistance, float halfTrack,
		void (*queueDetonation)(UInt32))
	{
		if (state.landImpact.vertical < 4.0f || state.landImpact.flight <= 0.08f) return false;
		if (c.crashDetonateSpeed > 0 && state.landImpact.vertical > c.crashDetonateSpeed)
			queueDetonation(vehicleID);
		DrivingDynamics::LandingImpulseInput input;
		input.verticalSpeed = state.landImpact.vertical;
		input.mass = c.mass;
		input.frontDistance = frontDistance / 70.0f;
		input.rearDistance = rearDistance / 70.0f;
		input.halfTrack = c.bicycle ? 0.10f : halfTrack / 70.0f;
		input.inertiaScale = c.dynamicsInertiaScale;
		input.axle = state.landImpact.axle;
		input.side = state.landImpact.side;
		input.chassis = state.landImpact.chassis;
		input.bottomed = state.landImpact.bottomed;
		DrivingDynamics::LandingImpulse impulse = DrivingDynamics::ResolveLandingImpulse(input);
		float requestedRebound = impulse.reboundSpeed;
		if (impulse.valid) {
			bool secondaryResponse = state.landResponse.responseCount > 0;
			float authorizedRebound = DrivingDynamics::AuthorizeLandingResponse(
				state.landResponse, state.landImpact.vertical, requestedRebound);
			if (authorizedRebound <= 0) impulse.valid = false;
			else {
				float angularScale = (state.landImpact.vertical + authorizedRebound)
					/ (state.landImpact.vertical + requestedRebound);
				if (secondaryResponse)
					angularScale *= authorizedRebound / requestedRebound;
				impulse.reboundSpeed = authorizedRebound;
				impulse.restitution = authorizedRebound / state.landImpact.vertical;
				impulse.pitchRate *= angularScale;
				impulse.rollRate *= angularScale;
			}
		}
		if (!impulse.valid) return false;
		state.landReboundHk = impulse.reboundSpeed * 70.0f * 0.0699219f;
		state.landReboundPending = state.landReboundHk > 0;
		state.landReboundTime = impulse.reboundSpeed / 9.81f + 0.10f;
		if (state.landReboundTime < 0.18f) state.landReboundTime = 0.18f;
		else if (state.landReboundTime > 0.45f) state.landReboundTime = 0.45f;
		attitude.pitchRate = DrivingDynamics::Clamp(
			attitude.pitchRate + impulse.pitchRate, -360.0f, 360.0f);
		attitude.rollRate = DrivingDynamics::Clamp(
			attitude.rollRate + impulse.rollRate, -360.0f, 360.0f);
		state.landCaptureTime = 0;
		state.landCaptureHk = 0;
		float usedKJ = 0.5f * c.mass * state.landResponse.reboundSpeedSquared * 0.001f;
		float budgetKJ = 0.5f * c.mass
			* DrivingDynamics::LandingResponseBudgetSpeedSquared(state.landResponse) * 0.001f;
		Log("evt: LAND impulse vz %.1f rebound %.1f req %.1f rest %.2f rate %.1f/%.1f response %u energy %.1f/%.1fkJ chassis %u bottom %u",
			-state.landImpact.vertical, impulse.reboundSpeed, requestedRebound,
			impulse.restitution, impulse.pitchRate, impulse.rollRate,
			state.landResponse.responseCount, usedKJ, budgetKJ,
			state.landImpact.chassis ? 1 : 0, state.landImpact.bottomed ? 1 : 0);
		return true;
	}
	void Settle(State& state, bool airborne, bool front, bool rear, float supportTotal, float dt)
	{
		bool responseSettled = !state.landingGate.flight && !state.landingGate.candidate
			&& !airborne && front && rear && supportTotal >= 0.70f
			&& state.landCaptureTime <= 0 && state.landReboundTime <= 0
			&& !state.landReboundPending;
		if (DrivingDynamics::AdvanceLandingResponseSettling(
			state.landResponse, responseSettled, dt))
			Log("evt: LAND response settled");
		if (airborne && state.landReboundTime <= 0) {
			state.landCaptureTime = 0;
			state.landCaptureHk = 0;
		}
		else {
			if (state.landCaptureTime > 0) {
				float support = supportTotal * 0.25f;
				if (support < 0) support = 0; else if (support > 1) support = 1;
				float maxDescentMS = 0.25f + (1.0f - support) * 2.25f;
				state.landCaptureHk = -maxDescentMS * 70.0f * 0.0699219f;
			}
		}
	}
}
