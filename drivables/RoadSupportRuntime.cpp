#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "RoadSupportRuntime.h"
#include "SuspensionSpringState.h"
#include "MountSuspension.h"
#include "ChassisPresentation.h"
#include "ContactSampling.h"
#include "Log.h"
#include "../dynamics/HavokBody.h"
#include <cmath>

namespace Drivables::RoadSupportRuntime
{
	static bool Probe(float x, float y, float z, UInt32 filterInfo, float* height,
		TESObjectREFR* vehicle, TESObjectREFR* ignore, const Services& services)
	{
		//height-only requests keep material lookup lazy and reacquire context per ray
		return SceneQueries::ProbeGroundSelected(services.queryContext(),
			{ { x, y, z }, filterInfo, vehicle, ignore }, { height });
	}

	bool ProbeTandem(TESObjectREFR* veh, TESObjectREFR* ignoreB, const Config& c,
		float sh, float ch, float pz, UInt32 filterInfo, float lateral, float* ground, const Services& services)
	{
		float heights[2] = {};
		bool hits[2] = {};
		const float forward[2] = { c.probeRearX, c.probeRear2X };
		for (int axle = 0; axle < 2; axle++) {
			float x = veh->position.x + sh * forward[axle] + ch * lateral;
			float y = veh->position.y + ch * forward[axle] - sh * lateral;
			hits[axle] = Probe(x, y, pz, filterInfo, &heights[axle], veh, ignoreB, services);
		}
		return DrivingDynamics::TandemBogieHeight(hits[0], heights[0],
			hits[1], heights[1], *ground);
	}

	Calibration Prepare(State& state, SuspensionSprings::State& springs,
		MountSuspension::State& mount, ChassisPresentation::State& chassis,
		const ContactSampling::State& contacts, const Config& c,
		const ProbeInput& input, const Services& services)
	{
		TESObjectREFR* veh = input.vehicle;
		TESObjectREFR* pc = input.ignore;
		UInt32 fi = input.filterInfo;
		const auto& g = input.geometry;
		float dynamicsFront = g.dynamicsFront, dynamicsRear = g.dynamicsRear;
		float dynamicsHalfTrack = g.dynamicsHalfTrack;
		float dynamicsWheelbase = g.dynamicsWheelbase, dynamicsTrack = g.dynamicsTrack;
		if (springs.fCalibrated) {
			//ground is from the previous sample
			bool probed = contacts.fPhHit[0] && contacts.fPhHit[1] && contacts.fPhHit[2] && contacts.fPhHit[3];
			float gap = veh->position.z - (springs.fGndZ[0] + springs.fGndZ[1] + springs.fGndZ[2] + springs.fGndZ[3]) * 0.25f;
			bool trusted = state.datum.settled;
			auto step = RideDatumSettle::Advance(state.datum, probed, gap,
				veh->position.x, veh->position.y, input.dt);
			if (step == RideDatumSettle::Step::Rested) {
				springs.fCalibrated = false;
				if (!trusted) mount.hkRigDrop = -1;
				Log("sim: hull at rest, gap %.1f, resampling ride datum", gap);
			}
			else if (step == RideDatumSettle::Step::Expired)
				Log("sim: hull never rested, keeping %s ride datum", trusted ? "settled" : "provisional");
		}
		if (!springs.fCalibrated) {
			float sA = sinf(input.heading), cA = cosf(input.heading);
			float gFL, gFR, gRL, gRR;
			TESObjectREFR* ignoreVeh = veh;
			TESObjectREFR* ignorePlayer = pc;
			bool rearLeft = c.tandemRear
				? ProbeTandem(veh, pc, c, sA, cA, veh->position.z,
					fi, -dynamicsHalfTrack, &gRL, services)
				: Probe(veh->position.x - sA * dynamicsRear - cA * dynamicsHalfTrack,
					veh->position.y - cA * dynamicsRear + sA * dynamicsHalfTrack,
					veh->position.z, fi, &gRL, ignoreVeh, ignorePlayer, services);
			bool rearRight = c.tandemRear
				? ProbeTandem(veh, pc, c, sA, cA, veh->position.z,
					fi, dynamicsHalfTrack, &gRR, services)
				: Probe(veh->position.x - sA * dynamicsRear + cA * dynamicsHalfTrack,
					veh->position.y - cA * dynamicsRear - sA * dynamicsHalfTrack,
					veh->position.z, fi, &gRR, ignoreVeh, ignorePlayer, services);
			if (Probe(veh->position.x + sA * dynamicsFront - cA * dynamicsHalfTrack, veh->position.y + cA * dynamicsFront + sA * dynamicsHalfTrack, veh->position.z, fi, &gFL, ignoreVeh, ignorePlayer, services)
				&& Probe(veh->position.x + sA * dynamicsFront + cA * dynamicsHalfTrack, veh->position.y + cA * dynamicsFront - sA * dynamicsHalfTrack, veh->position.z, fi, &gFR, ignoreVeh, ignorePlayer, services)
				&& rearLeft && rearRight) {
				float rideF = veh->position.z - (gFL + gFR) * 0.5f;
				float rideR = veh->position.z - (gRL + gRR) * 0.5f;
				state.rideRawF = rideF;
				state.rideRawR = rideR;
				bool coupledRide = UsesCoupledRideDatum(c);
				float planeRide = 0;
				bool planeValid = coupledRide && DrivingDynamics::PlaneRideDatum(rideF, rideR,
					dynamicsFront, dynamicsRear, -5.0f, 90.0f, 0.80f, planeRide);
				state.rideFallback = coupledRide ? !planeValid
					: rideF < -5.0f || rideF > 90.0f || rideR < -5.0f || rideR > 90.0f;
				Log("sim: ride raw F %.1f R %.1f", rideF, rideR);
				if (state.rideFallback) state.datum.settled = false;
				if (c.havokDrive && state.rideFallback && chassis.hkMountAlignValid) {
					chassis.hkMountAlignValid = false;
					chassis.hkWheelBaselinePending = false;
					chassis.hkLeanTrim = 0;
					Log("hk: rejected parked height handoff, invalid ride %.1f/%.1f",
						rideF, rideR);
				}
				float mountLift = 0;
				if (planeValid) {
					//rolling tyres measure from the hull origin, a floating mount is above both springs' travel
					if (c.motorcycle && c.bicycle && c.supportRide && c.havokDrive && !c.hoverBike
						&& !state.datum.settled && planeRide > c.travelF && planeRide > c.travelR) {
						mountLift = planeRide;
						planeRide = 0;
					}
					Log("sim: coupled ride plane %.1f from %.1f/%.1f", planeRide, rideF, rideR);
					rideF = rideR = planeRide;
				}
				else if (coupledRide) {
					rideF = rideR = 6.0f;
				}
				else {
					//creature origin stands essentially ON the ground (measured 5-8 units)
					if (rideF < -5.0f || rideF > 90.0f) rideF = 6.0f;
					if (rideR < -5.0f || rideR > 90.0f) rideR = 6.0f;
				}
				springs.fAnchorF = (c.restLenF + c.wheelRadF) - rideF;
				springs.fAnchorR = (c.restLenR + c.wheelRadR) - rideR;
				state.rideRest = (rideF + rideR) * 0.5f;
				state.zConst = (c.wheelRadF + c.wheelRadR + c.restLenF + c.restLenR) * 0.5f - state.rideRest;
				float gc[4] = { gFL, gFR, gRL, gRR };
				float calibrationPitch = atanf(((gFL + gFR) - (gRL + gRR)) * 0.5f / dynamicsWheelbase);
				float calibrationRoll = c.bicycle ? 0
					: -atanf(((gFR + gRR) - (gFL + gRL)) * 0.5f / dynamicsTrack);
				if (calibrationPitch > 0.80f) calibrationPitch = 0.80f;
				else if (calibrationPitch < -0.80f) calibrationPitch = -0.80f;
				if (calibrationRoll > 0.80f) calibrationRoll = 0.80f;
				else if (calibrationRoll < -0.80f) calibrationRoll = -0.80f;
				float hov = MountSuspension::RestHover(mount, veh, c, gc) - mountLift;
				if (c.havokDrive) {
					if (UsesSuspensionContactAuthority(c) || mount.restingWheelPose) mount.hkRigDrop = 0;
					else {
						float captured = HavokBody::CaptureMountRigDrop(mount.hkRigDrop, hov,
							!state.rideFallback);
						if (captured >= 0 && captured != mount.hkRigDrop)
							Log("hk: parked rig datum %.2f captured", captured);
						mount.hkRigDrop = captured;
					}
				}
				mount.rigDropAuto = (UsesSuspensionContactAuthority(c) || mount.restingWheelPose) ? 0
					: HavokBody::MountRigDrop(hov, c.rigDrop,
						!c.havokDrive || !state.rideFallback);
				//seed springs from the same probes so the first body-z target starts at zero
				for (int w = 0; w < 4; w++) {
					float sdRad = w < 2 ? c.wheelRadF : c.wheelRadR;
					float sdRest = w < 2 ? c.restLenF : c.restLenR;
					float sdTrav = w < 2 ? c.travelF : c.travelR;
					float sdForward = w < 2 ? dynamicsFront : -dynamicsRear;
					float sdLateral = (w == 0 || w == 2) ? -dynamicsHalfTrack : dynamicsHalfTrack;
					float sdLen;
					if (planeValid)
						sdLen = DrivingDynamics::PlaneNormalDistance(veh->position.z,
							w < 2 ? springs.fAnchorF : springs.fAnchorR, gc[w], sdForward,
							sdLateral, calibrationPitch, calibrationRoll) - sdRad;
					else if (coupledRide) sdLen = sdRest;
					else sdLen = veh->position.z + (w < 2 ? springs.fAnchorF : springs.fAnchorR) - gc[w] - sdRad;
					if (sdLen < sdRest - sdTrav) sdLen = sdRest - sdTrav;
					else if (sdLen > sdRest + sdTrav) sdLen = sdRest + sdTrav;
					springs.fSpringLen[w] = springs.fLastLen[w] = springs.fLastEff[w] = sdLen;
				}
				return { true, rideF, rideR };
			}
		}
		return {};
	}

	void DiscardDatum(State& state, SuspensionSprings::State& springs)
	{
		if (RideDatumSettle::Invalidate(state.datum, false)) springs.fCalibrated = false;
	}

	void RequestSettledDatum(State& state, SuspensionSprings::State& springs)
	{
		if (RideDatumSettle::Invalidate(state.datum, true)) springs.fCalibrated = false;
	}

	void Commit(SuspensionSprings::State& springs,
		const MountSuspension::State& mount, const Calibration& calibration)
	{
		springs.fCalibrated = true;
		Log("sim: spring anchors F %.0f R %.0f (rideF %.0f rideR %.0f) rigDrop %.1f",
			springs.fAnchorF, springs.fAnchorR, calibration.rideF, calibration.rideR, mount.rigDropAuto);
	}
}
