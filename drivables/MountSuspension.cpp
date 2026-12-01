#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "MountSuspension.h"
#include "SuspensionSpringState.h"
#include "ChassisPresentation.h"
#include "ContactSampling.h"
#include "WheelClearance.h"
#include "WheelPose.h"
#include "SceneApi.h"
#include "RestingVehicle.h"
#include "PuncturedTyre.h"
#include "OneBody.h"
#include "Log.h"
#include "../dynamics/HavokBody.h"
#include "../dynamics/TyreDeformation.h"
#include <cmath>

namespace Drivables::MountSuspension
{
	void Bind(State& state, UInt8* root)
	{
		if (root == state.nodeRestRoot) return;
		state.nodeRestRoot = root;
		state.nodeRestCount = 0;
	}

	void Restore(State& state, UInt8* root)
	{
		if (!root || root != state.nodeRestRoot) return;
		bool rebuilt = false;
		for (UInt32 i = 0; i < state.nodeRestCount; i++) {
			//the cached pointers belong to the 3d that was live when they were measured.
			//a rebuild can hand the pool the same root address, so root identity still
			//says bound while every child is freed - resolve from the name and trust that
			if (!state.nodeRest[i].name) continue;
			//0x4aae30 checks the controller palette before the root tree
			UInt8* node = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(
				root, state.nodeRest[i].name);
			if (!node) continue;
			if (node != state.nodeRest[i].node) rebuilt = true;
			//restore neutral suspension travel without erasing the puncture's visual drop
			((NiAVObject*)node)->LocalTranslate().z = state.nodeRest[i].z
				- PuncturedTyre::CurrentDrop((NiAVObject*)node);
			UpdateSceneObject(node);
		}
		if (rebuilt)
			Log("nodeRest: nodes moved under an unchanged root %p, 3d was rebuilt on a reused address",
				root);
	}

	float RestZ(State& state, UInt8* n, const char* name)
	{
		float authored = 0;
		if (PuncturedTyre::WheelRest((NiAVObject*)n, authored)) return authored;
		for (UInt32 i = 0; i < state.nodeRestCount; i++)
			if (state.nodeRest[i].node == n) return state.nodeRest[i].z;
		float z = ((NiAVObject*)n)->LocalTranslate().z;
		z += PuncturedTyre::CurrentDrop((NiAVObject*)n);
		if (state.nodeRestCount < 24) state.nodeRest[state.nodeRestCount++] = { n, z, name };
		return z;
	}

	void InvalidateScene(State& state) { state.nodeRestRoot = nullptr; }

	void RestoreAfterLoad(State& state, UInt32 vehicleID, UInt8* root)
	{
		Log("nodeRest: post-load restore %08X cache %u root %p bound %p",
			vehicleID, state.nodeRestCount, root, state.nodeRestRoot);
		for (UInt32 i = 0; i < state.nodeRestCount; i++)
			if (state.nodeRest[i].name) {
				UInt8* n = ((UInt8*(__cdecl*)(UInt8*, const char*))
					kAddr_GetObjectByName)(root, state.nodeRest[i].name);
				Log("nodeRest: %s rest %.1f live %.1f", state.nodeRest[i].name,
					state.nodeRest[i].z, n ? ((NiAVObject*)n)->LocalTranslate().z : -999.0f);
			}
		//the world reset nulled the binding so a recycled root address can
		//never lie, but a same-cell reload keeps this 3d alive with the
		//drive's wheel writes still in it. the cache belongs to this
		//vehicle, and the name-resolved restore is a no-op on a truly
		//rebuilt rig, so rebinding here is safe
		if (!state.nodeRestRoot && state.nodeRestCount) state.nodeRestRoot = root;
		Restore(state, root);
	}

	static bool CaptureResting(State& state, SuspensionSprings::State& springs,
		ChassisPresentation::State& chassis, WheelClearance::State& clearance,
		const Config& config, TESObjectREFR* veh)
	{
		RestingVehicle::MountPose pose;
		if (!RestingVehicle::ReadMountPose(veh, config, pose)) return false;
		for (UInt32 w = 0; w < pose.count; w++) {
			state.restingWheelTravel[w] = pose.travel[w];
			float baseline = -(w < 2 ? config.restLenF : config.restLenR) + 58
				- (w < 2 ? config.wheelRadF : config.wheelRadR) + pose.travel[w];
			if (w < 4) springs.fWheelXl[w] = baseline;
			if (config.tandemRear && w >= 2) springs.tandemWheelXl[w - 2] = baseline;
		}
		state.hkRigDrop = state.rigDropAuto = 0;
		state.restingWheelPose = true;
		state.restingSeedPending = true;
		state.restingHeaveRest = 0;
		NiVector3 lift = WorldDeltaToLocal(pose.root, { 0, 0, pose.lift });
		chassis.hkLeanTrim = pose.leanZ - lift.z;
		state.restingLeanX = pose.leanX - lift.x;
		state.restingLeanY = pose.leanY - lift.y;
		clearance.wheelClearanceLift = pose.lift;
		chassis.hkMountVisualActive = chassis.hkMountAlignValid = chassis.hkWheelBaselinePending = false;
		chassis.hkWheelParkValid = false;
		Log("resting: %08X mount retains wheel pose", veh->refID);
		return true;
	}

	void Capture(State& state, SuspensionSprings::State& springs,
		ChassisPresentation::State& chassis, WheelClearance::State& clearance,
		const Config& config, TESObjectREFR* veh)
	{
		state.restingWheelPose = false;
		state.restingSeedPending = false;
		state.restingLeanX = state.restingLeanY = clearance.wheelClearanceLift = 0;
		//a rammed or toppled hull carries the body-follow pose frozen in Base,
		//clean it before any capture below blesses it as rest or stance
		OneBody::ResetBaseRest(veh);
		chassis.hkLeanTrim = 0;
		state.rigDropAuto = UsesSuspensionContactAuthority(config)
			? 0 : HavokBody::MountRigDrop(-1000.0f, config.rigDrop, false);
		chassis.hkMountChassisZ = 0;
		chassis.hkMountCompression = 0;
		chassis.hkMountTime = 0;
		chassis.hkMountStableTime = 0;
		chassis.hkMountAlignValid = false;
		chassis.hkMountVisualTime = 0;
		chassis.hkMountVisualActive = false;
		chassis.hkWheelParkValid = false;
		chassis.hkWheelBaselinePending = false;
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		Bind(state, root);
		if (CaptureResting(state, springs, chassis, clearance, config, veh)) return;
		if (UsesSuspensionContactAuthority(config)) {
			state.hkRigDrop = 0;
			for (int w = 0; w < 4; w++)
				chassis.hkLenPark[w] = w < 2 ? config.restLenF : config.restLenR;
			Log("susp-authority: mount uses authored chassis and wheel datum");
			return;
		}
		if (config.suspensionRenderShadow && config.wheelTravelDownF >= 0
			&& config.wheelTravelDownR >= 0)
			Log("susp-shadow: visual wheel envelope is diagnostic only; legacy physics retains support");
		UInt8* lean = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, "##DrvLean");
		NiAVObject** kids = lean ? ((NiNode*)lean)->m_children.data : nullptr;
		if (kids && kids[0]) {
			chassis.hkMountChassisZ = kids[0]->WorldTranslate().z;
			float freq = config.rideFrequencyHz > 0.05f ? config.rideFrequencyHz : 1.8f;
			chassis.hkMountCompression = IsPedalBike(config)
				? 0 : HavokBody::MountCompression(config.mass, freq);
			chassis.hkMountAlignValid = HavokBody::Finite(chassis.hkMountChassisZ);
		}
		if (!config.nodeWheels) return;
		static const char* names[4] = { "WheelFL", "WheelFR", "WheelRL", "WheelRR" };
		bool complete = true;
		float rawPark[4] = {};
		for (int w = 0; w < 4; w++) {
			UInt8* wheel = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, names[w]);
			if (!wheel) { complete = false; continue; }
			chassis.hkMountWheelZ[w] = ((NiAVObject*)wheel)->m_transformLocal.translate.z;
			float restLen = w < 2 ? config.restLenF : config.restLenR;
			float radius = w < 2 ? config.wheelRadF : config.wheelRadR;
			float parkedTravel = ((NiAVObject*)wheel)->m_transformLocal.translate.z - RestZ(state, wheel, names[w]);
			parkedTravel += PuncturedTyre::CurrentDrop((NiAVObject*)wheel);
			//the -restLen + 58 - radius form reconstructs the car axle convention, a
			//rigid vehicle with no visible travel keeps the model's own rest instead,
			//the unicycle's axle rests at 28 where the formula said 10
			rawPark[w] = -restLen + 58.0f - radius + parkedTravel;
			float wheelUp = w < 2 ? config.wheelUpF : config.wheelUpR;
			chassis.hkWheelPark[w] = config.hkTravelGain == 0
				? RestZ(state, wheel, names[w])
				: config.hkTravelFromWheelUp
					? HavokBody::MountWheelBaseline(rawPark[w], wheelUp)
					: rawPark[w];
			chassis.hkLenPark[w] = restLen;
		}
		chassis.hkWheelParkValid = complete;
		chassis.hkWheelBaselinePending = complete && config.oneBody
			&& chassis.hkMountAlignValid && config.hkTravelGain > 0;
		chassis.hkMountVisualActive = complete && config.oneBody;
		if (complete && config.hkTravelGain > 0)
			Log("hk: wheel park raw %.2f/%.2f/%.2f/%.2f base %.2f/%.2f/%.2f/%.2f up %.2f/%.2f gain %.2f fromUp %u",
				rawPark[0], rawPark[1], rawPark[2], rawPark[3],
				chassis.hkWheelPark[0], chassis.hkWheelPark[1], chassis.hkWheelPark[2], chassis.hkWheelPark[3],
				config.wheelUpF, config.wheelUpR, config.hkTravelGain,
				config.hkTravelFromWheelUp);
		if (chassis.hkMountVisualActive)
			Log("hk: mount wheel blend %.2fs", WheelPose::kMountVisualDuration);
	}

	void Seed(State& state, SuspensionSprings::State& springs,
		ChassisPresentation::State& chassis, const ContactSampling::State& contacts,
		const Config& config, TESObjectREFR* veh,
		const SuspensionContactFrame& frame, const float (&deflate)[6])
	{
		const float* ground = frame.ground;
		float pitch = frame.contactPitch, roll = frame.contactRoll;
		if (!state.restingSeedPending || !veh) return;
		for (int w = 0; w < 4; w++)
			if (!contacts.fPhHit[w] || (config.tandemRear && !contacts.tandemPhHit[w])) return;
		float half = config.dynamicsHalfTrack;
		NiAVObject* root = (NiAVObject*)GetVehicleNode(veh);
		if (!root) return;
		const float* matrix = &root->WorldRotate().cr[0][0];
		float heaveRest = 0;
		for (int w = 0; w < 4; w++) {
			float forward = w < 2 ? config.dynamicsFrontDistance : -config.dynamicsRearDistance;
			float rad = w < 2 ? config.wheelRadF : config.wheelRadR;
			float rest = w < 2 ? config.restLenF : config.restLenR;
			float flat = deflate[w];
			if (config.tandemRear && w >= 2) flat = (flat + deflate[w + 2]) * 0.5f;
			float len = DrivingDynamics::PlaneNormalDistance(veh->position.z,
				w < 2 ? springs.fAnchorF : springs.fAnchorR, ground[w], forward, (w & 1) ? half : -half,
				pitch, roll) - rad + TyreDeformation::StanceDrop(rad, flat, FlatStanceLimit(config));
			float travel = w < 2 ? config.travelF : config.travelR;
			len = DrivingDynamics::Clamp(len, rest - travel, rest + travel);
			state.restingWheelLength[w] = len;
			chassis.hkLenPark[w] = springs.fSpringLen[w] = springs.fLastLen[w] = springs.fLastEff[w] = len;
			chassis.hkWheelPark[w] = -rest + 58 - rad + state.restingWheelTravel[w];
			springs.fWheelXl[w] = chassis.hkWheelPark[w];
			float axleHalf = SuspensionContactShadow::AxleHalfTrack(w, half,
				config.suspensionHalfTrackF, config.suspensionHalfTrackR);
			float u = (ground[w] - veh->position.z - matrix[6] * forward
				- matrix[7] * ((w & 1) ? -axleHalf : axleHalf)) / 70;
			float limit = travel / 70; if (limit < 0.05f) limit = 0.05f;
			if (u < -2 * limit) u = -2 * limit; else if (u > limit) u = limit;
			heaveRest += u * 0.25f;
		}
		if (config.tandemRear) for (int i = 0; i < 4; i++) {
			float forward = i < 2 ? config.probeRearX : config.probeRear2X;
			float len = DrivingDynamics::PlaneNormalDistance(veh->position.z, springs.fAnchorR,
				contacts.tandemGndZ[i], forward, (i & 1) ? half : -half, pitch, roll) - config.wheelRadR;
			len = DrivingDynamics::Clamp(len, config.restLenR - config.travelR, config.restLenR + config.travelR);
			state.restingWheelLength[i + 2] = len;
			springs.tandemWheelXl[i] = -config.restLenR + 58 - config.wheelRadR + state.restingWheelTravel[i + 2];
		}
		state.restingHeaveRest = heaveRest;
		state.restingSeedPending = false;
		state.hkRigDrop = state.rigDropAuto = 0;
		chassis.hkWheelParkValid = true;
		Log("resting: %08X spring history seeded %.3f/%.3f/%.3f/%.3f",
			veh->refID, chassis.hkLenPark[0], chassis.hkLenPark[1], chassis.hkLenPark[2], chassis.hkLenPark[3]);
	}

	float RestHover(State& state, TESObjectREFR* veh, const Config& c, const float* gnd)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root) return -1000.0f;
		UInt8* base = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, "Base");
		float baseOff = base ? ((NiAVObject*)base)->LocalTranslate().z - RestZ(state, base, "Base") : 0;
		static const char* wn[4] = { "WheelFL", "WheelFR", "WheelRL", "WheelRR" };
		float sum = 0;
		int cnt = 0;
		for (int w = 0; w < 4; w++) {
			UInt8* n = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, wn[w]);
			if (!n) continue;
			float rad = w < 2 ? c.wheelRadF : c.wheelRadR;
			sum += (((NiAVObject*)n)->WorldTranslate().z - rad) - gnd[w];
			cnt++;
		}
		if (!cnt) return -1000.0f;
		return sum / cnt - baseOff;
	}
}
