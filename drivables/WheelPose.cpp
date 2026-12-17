#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "WheelPose.h"
#include "SceneApi.h"
#include "Tyres.h"
#include "PuncturedTyre.h"
#include "MotorcycleContact.h"
#include "WheelClearanceQueries.h"
#include "VehicleAddonParts.h"
#include "OneBody.h"
#include "../dynamics/HavokBody.h"
#include "../dynamics/TyreDeformation.h"
#include <cmath>

namespace Drivables { bool HkActive(); }
namespace Drivables::WheelPose
{
	using SuspensionRuntime::SuspensionRenderDroopLimit;
	//steering pivots are dedicated bones the turn kfs pose as static local-Y rotations,
	//neutral 1.7646 rad (mtidle), authored ackermann deltas inner -0.432 / outer +0.350.
	//mtforward/mtbackward never key them, so direct writes are uncontested while driving
	static void SetSteerBone(UInt8* root, const char* boneName, float angle)
	{
		UInt8* bone = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, boneName);
		if (!bone) return;
		float w = cosf(angle * 0.5f), y = sinf(angle * 0.5f);
		float* m = (float*)(bone + 0x34);
		m[0] = 1.0f - 2.0f * y * y; m[1] = 0; m[2] = 2.0f * w * y;
		m[3] = 0; m[4] = 1.0f; m[5] = 0;
		m[6] = -2.0f * w * y; m[7] = 0; m[8] = 1.0f - 2.0f * y * y;
		UpdateSceneObject(bone);
	}

	//positive steer is a right turn, axis 0 matches 0xA59540(-angle, 0, 0)
	static void TurnSteeringWheel(TESObjectREFR* veh, UInt8* root, float steer)
	{
		if (!veh->baseForm) return;
		const UInt32 profile = OneBody::ProfileFormForRef(veh);
		if (const auto* wheel = VehicleAddonParts::SteeringWheel(profile ? profile : veh->baseForm->refID))
			SetNodeAxisRot(root, wheel->node, 0, steer * wheel->lockDegrees * 0.01745329252f);
	}

	UInt8* Node(const Config& config, const float* deflate, UInt8* root, const char* name, float spinAng, float travel)
	{
		UInt8* n = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, name);
		if (!n) return nullptr;
		float c = cosf(spinAng), s = sinf(spinAng);
		float* m = (float*)(n + 0x34);
		m[0]=c; m[1]=0; m[2]=s; m[3]=0; m[4]=1; m[5]=0; m[6]=-s; m[7]=0; m[8]=c;
		//flat tyre reads from the node name, WheelFL/FR/RL/RR/R2L/R2R each own a deflate slot
		int wheel = -1;
		if (name[5] == 'F') wheel = name[6] == 'L' ? 0 : 1;
		else if (name[5] == 'R') {
			if (name[6] == '2') wheel = name[7] == 'L' ? 4 : 5;
			else wheel = name[6] == 'L' ? 2 : 3;
		}
		float flat = wheel >= 0 ? deflate[wheel] : 0;
		UInt8* tyre = flat > 0 ? FindTyreBone(root, name) : nullptr;
		NiNode* puncture = PuncturedTyre::Find((NiAVObject*)n);
		//an unrigged wheel shrinks about its hub by the same drop the stance uses, so it stays on the ground
		float radius = wheel >= 0 && wheel < 2 ? config.wheelRadF : config.wheelRadR;
		float flatDrop = puncture ? PuncturedTyre::Drop(puncture, flat)
			: TyreDeformation::StanceDrop(radius, flat, FlatStanceLimit(config));
		float shrink = radius > 1.0f ? 1.0f - flatDrop / radius : 1.0f;
		if (puncture) *(float*)(n + 0x64) = 1.0f;
		else if (tyre) {
			*(float*)(n + 0x64) = 1.0f;
			((NiAVObject*)tyre)->m_transformLocal.scale = shrink;
		}
		else *(float*)(n + 0x64) = shrink;
		((float*)(n + 0x58))[2] = RestZ(n, name) + travel - flatDrop;
		UpdateSceneObject(n);
		return n;
	}

	void Steer(State& state, const Config& config, TESObjectREFR* veh, float steer, float dt)
	{
		float delta = steer - state.steerVis;
		float step = 4.0f * dt;
		if (delta > step) delta = step;
		else if (delta < -step) delta = -step;
		state.steerVis += delta;
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		TurnSteeringWheel(veh, root, state.steerVis);
		if (config.nodeWheels) {
			float ang = -state.steerVis * config.wheelSteerScale * 0.5236f;	//30 degree visual lock
			SetNodeAxisRot(root, "SteerFR", 2, ang);
			SetNodeAxisRot(root, "SteerFL", 2, ang);
			return;
		}
		float f = state.steerVis * config.wheelSteerScale;
		constexpr float kNeutral = 1.7646f, kInner = 0.4320f, kOuter = 0.3496f;
		float dL = (f < 0) ? kInner * f : kOuter * f;
		float dR = (f < 0) ? -kOuter * f : -kInner * f;
		SetSteerBone(root, "Bip01 SteeringLeft", kNeutral + dL);
		SetSteerBone(root, "Bip01 SteeringRight", kNeutral + dR);
	}

	void Place(State& state, ChassisPresentation::State& chassis, const Config& config,
		const Suspension& suspension, UInt8* root, const float railTravel[4],
		SuspensionWheelVisualFrame& frame)
	{
		frame = SuspensionWheelVisualFrame();
		const Config& c = config;
		float restF = -c.restLenF + 58.0f - c.wheelRadF;
		float restR = -c.restLenR + 58.0f - c.wheelRadR;
		float travel[4];
		for (int w = 0; w < 4; w++) {
			travel[w] = suspension.travel[w] - (w < 2 ? restF : restR)
				+ railTravel[w] + suspension.airOffset[w];
			float travelUp = w < 2 ? c.wheelTravelUpF : c.wheelTravelUpR;
			frame.rawTravel[w] = travel[w];
			frame.travelCap[w] = travelUp;
			float travelDown = SuspensionRenderDroopLimit(c, w);
			if (travelDown >= 0) {
				SuspensionContactShadow::RenderTravelSolution limit =
					SuspensionContactShadow::ClampRenderTravel(
						travel[w], travelUp, travelDown);
				if (limit.valid) travel[w] = limit.applied;
			}
			else if (travel[w] > travelUp) travel[w] = travelUp;
			frame.appliedTravel[w] = travel[w];
		}
		frame.node[0] = Node(c, suspension.deflate, root, "WheelFL", state.wheelAng, travel[0]);
		frame.hit[0] = suspension.hit[0];
		frame.ground[0] = suspension.ground[0];
		frame.support[0] = suspension.support[0];
		frame.rail[0] = railTravel[0];
		if (c.bicycle) {
			frame.node[2] = Node(c, suspension.deflate, root, "WheelRL", state.rearWheelAng, travel[2]);
			frame.hit[2] = suspension.hit[2];
			frame.ground[2] = suspension.ground[2];
			frame.support[2] = suspension.support[2];
			frame.rail[2] = railTravel[2];
			SetNodeAxisRot(root, "Crank", 1, state.crankAng);
			return;
		}
		frame.node[1] = Node(c, suspension.deflate, root, "WheelFR", state.wheelAng, travel[1]);
		frame.hit[1] = suspension.hit[1];
		frame.ground[1] = suspension.ground[1];
		frame.support[1] = suspension.support[1];
		frame.rail[1] = railTravel[1];
		if (c.tandemRear) {
			static const char* names[4] = {
				"WheelRL", "WheelRR", "WheelR2L", "WheelR2R"
			};
			frame.count = 6;
			for (int wheel = 0; wheel < 4; wheel++) {
				int side = wheel & 1;
				float tandemTravel = suspension.tandemTravel[wheel] - restR
					+ railTravel[side + 2] + suspension.airOffset[side + 2];
				float rawTandemTravel = tandemTravel;
				if (c.wheelTravelDownR >= 0) {
					SuspensionContactShadow::RenderTravelSolution limit =
						SuspensionContactShadow::ClampRenderTravel(tandemTravel,
							c.wheelTravelUpR, c.wheelTravelDownR);
					if (limit.valid) tandemTravel = limit.applied;
				}
				else if (tandemTravel > c.wheelTravelUpR)
					tandemTravel = c.wheelTravelUpR;
				int visual = wheel + 2;
				frame.rawTravel[visual] = rawTandemTravel;
				frame.appliedTravel[visual] = tandemTravel;
				frame.travelCap[visual] = c.wheelTravelUpR;
				frame.node[visual] = Node(c, suspension.deflate, root, names[wheel],
					state.rearWheelAng, tandemTravel);
				frame.hit[visual] = suspension.tandemHit[wheel];
				frame.ground[visual] = suspension.tandemGround[wheel];
				frame.support[visual] = suspension.tandemSupport[wheel];
				frame.rail[visual] = railTravel[side + 2];
			}
			return;
		}
		for (int wheel = 2; wheel < 4; wheel++) {
			frame.node[wheel] = Node(c, suspension.deflate, root,
				wheel == 2 ? "WheelRL" : "WheelRR", state.rearWheelAng, travel[wheel]);
			frame.hit[wheel] = suspension.hit[wheel];
			frame.ground[wheel] = suspension.ground[wheel];
			frame.support[wheel] = suspension.support[wheel];
			frame.rail[wheel] = railTravel[wheel];
		}
		if (chassis.hkMountVisualActive && !suspension.passive) {
			chassis.hkMountVisualTime += suspension.dt;
			float blend = HavokBody::MountVisualBlend(
				chassis.hkMountVisualTime, kMountVisualDuration);
			for (int wheel = 0; wheel < 4; wheel++) {
				if (!frame.node[wheel]) continue;
				float* z = &((NiAVObject*)frame.node[wheel])->m_transformLocal.translate.z;
				float blendedZ = chassis.hkMountWheelZ[wheel]
					+ (*z - chassis.hkMountWheelZ[wheel]) * blend;
				float travelDown = SuspensionRenderDroopLimit(c, wheel);
				if (travelDown >= 0) {
					float flat = suspension.deflate[wheel];
					float flatOffset = TyreDeformation::StanceDrop(wheel < 2 ? c.wheelRadF : c.wheelRadR,
						flat, FlatStanceLimit(c));
					if (NiNode* rig = PuncturedTyre::Find((NiAVObject*)frame.node[wheel]))
						flatOffset = PuncturedTyre::Drop(rig, flat);
					float restZ = RestZ(frame.node[wheel], kWheelNames6[wheel]);
					float requested = blendedZ - restZ + flatOffset;
					float travelUp = wheel < 2 ? c.wheelTravelUpF : c.wheelTravelUpR;
					SuspensionContactShadow::RenderTravelSolution limit =
						SuspensionContactShadow::ClampRenderTravel(requested,
							travelUp, travelDown);
					if (limit.valid) {
						frame.appliedTravel[wheel] = limit.applied;
						frame.node[wheel] = Node(c, suspension.deflate, root, kWheelNames6[wheel],
							wheel < 2 ? state.wheelAng : state.rearWheelAng, limit.applied);
						continue;
					}
				}
				*z = blendedZ;
				UpdateSceneObject(frame.node[wheel]);
			}
			if (chassis.hkMountVisualTime >= kMountVisualDuration)
				chassis.hkMountVisualActive = false;
		}
	}

	bool Contacts(State& state, const Config& config, const MotorcyclePitch::State& pitch,
		const ContactMode& mode,
		TESObjectREFR* veh, TESObjectREFR* ignore, UInt32 filterInfo,
		SuspensionWheelVisualFrame& frame)
	{
		state.motorcycleRearContactValid = false;
		state.motorcycleTyreMeasured = 0;
		for (unsigned i = 0; i < 2; ++i)
			state.motorcycleTyreGap[i] = state.motorcycleTyreResidual[i] = 0;
		auto& fork = state.motorcycleFork;
		if (!config.motorcycle || !HkActive() || mode.airborne || mode.rollover
			|| mode.havokRollover || mode.upDot < .55f) { fork = {}; return false; }
		for (unsigned i = 0; i < 2; ++i) {
			unsigned w = i * 2;
			if (w == 2 && MotorcyclePitch::StoppieAngle(pitch) > 0.001f) continue;
			NiAVObject* wheel = (NiAVObject*)frame.node[w];
			float forkBlend = 0, forkTarget = 0;
			if (w == 0) {
				if (!wheel || fork.wheel != wheel || fork.parent != wheel->m_parent) fork = {};
				if (!wheel || !wheel->m_parent) continue;
				float angle = MotorcyclePitch::WheelieAngle(pitch);
				if (angle > 0 && !fork.valid) continue;
				forkBlend = DrivingDynamics::Clamp(angle / MotorcyclePitch::kForkContactAngle, 0, 1);
				forkBlend = forkBlend * forkBlend * (3 - 2 * forkBlend);
				forkTarget = fork.settled - MotorcyclePitch::kForkExtension * MotorcyclePitch::Amount(pitch);
			}
			if (!wheel || !wheel->m_parent) continue;
			bool supported = frame.hit[w] && frame.support[w] >= .5f;
			if (!supported && forkBlend == 0) { if (w == 0) fork = {}; continue; }
			//the baked hull is the inflated tyre, a flat one carries the bike that much nearer the axle
			float flatDrop = PuncturedTyre::CurrentDrop(wheel);
			float lift = flatDrop * wheel->m_transformWorld.scale;
			auto support = [&](const NiVector3& direction, NiVector3& out) {
				if (!MotorcycleContact::Support(wheel, direction, out)) return false;
				out.x += direction.x * lift; out.y += direction.y * lift; out.z += direction.z * lift;
				return true;
			};
			NiVector3 normal = {0, 0, 1}, point;
			if (!support(normal, point)) continue;
			float rest = RestZ((UInt8*)wheel, kWheelNames6[w]);
			float droop = SuspensionRenderDroopLimit(config, w);
			if (droop < 0) droop = w == 0 ? config.travelF : config.travelR;
			float compression = w == 0 ? config.wheelTravelUpF : config.wheelTravelUpR;
			//travel limits bound the suspension, the flat tyre sits below them
			float lowest = rest - droop - flatDrop, highest = rest + compression - flatDrop;
			for (unsigned pass = 0; pass < 2 && supported && forkBlend < 1; ++pass) {
				float ground = 0;
				GroundContactTrace trace;
				if (!ProbeVisualWheelSupport(point.x, point.y, wheel->WorldTranslate().z,
					filterInfo, &ground, veh, ignore, &trace) || !trace.valid) break;
				NiVector3 plane = { point.x, point.y, ground };
				normal = trace.normal;
				float length = sqrtf(normal.x*normal.x + normal.y*normal.y + normal.z*normal.z);
				if (!std::isfinite(length) || length < .01f) break;
				normal.x /= length; normal.y /= length; normal.z /= length;
				if (normal.z < .5f || !support(normal, point)) break;
				float gap = (point.x-plane.x)*normal.x + (point.y-plane.y)*normal.y
					+ (point.z-plane.z)*normal.z;
				const auto& parent = wheel->m_parent->m_transformWorld;
				float gain = parent.scale * (normal.x*parent.rotate.cr[0][2]
					+ normal.y*parent.rotate.cr[1][2] + normal.z*parent.rotate.cr[2][2]);
				if (!std::isfinite(gap) || !std::isfinite(gain) || gain < .25f) break;
				if (!pass) {
					state.motorcycleTyreGap[i] = gap;
					state.motorcycleTyreMeasured |= 1 << i;
				}
				float current = wheel->LocalTranslate().z;
				float target = DrivingDynamics::Clamp(current-gap/gain, lowest, highest);
				wheel->LocalTranslate().z = target;
				frame.appliedTravel[w] += target-current;
				UpdateSceneObject((UInt8*)wheel);
				if (!support(normal, point)) break;
				float residual = gap + (target-current)*gain;
				state.motorcycleTyreResidual[i] = residual;
				if (w == 2) {
					state.motorcycleRearContact = point;
					state.motorcycleRearContactValid = fabsf(residual) < .75f;
				}
			}
			if (w == 0) {
				if (forkBlend > 0) {
					//keep the settled fork pose when the physical solver still sees both tyres grounded
					float current = wheel->LocalTranslate().z;
					float blend = (state.motorcycleTyreMeasured & 1) ? forkBlend : 1;
					float target = DrivingDynamics::Clamp(current + (forkTarget-current)*blend,
						lowest, highest);
					wheel->LocalTranslate().z = target;
					frame.appliedTravel[w] += target-current;
					UpdateSceneObject((UInt8*)wheel);
					const auto& parent = wheel->m_parent->m_transformWorld;
					float gain = parent.scale * (normal.x*parent.rotate.cr[0][2]
						+ normal.y*parent.rotate.cr[1][2] + normal.z*parent.rotate.cr[2][2]);
					if (state.motorcycleTyreMeasured & 1)
						state.motorcycleTyreResidual[0] += (target-current)*gain;
				}
				else if (state.motorcycleTyreMeasured & 1) {
					fork.wheel = wheel;
					fork.parent = wheel->m_parent;
					fork.settled = wheel->LocalTranslate().z;
					fork.valid = std::isfinite(fork.settled);
				}
				else fork = {};
			}
		}
		return MotorcyclePitch::ContactTouchdown(fork, pitch,
			(state.motorcycleTyreMeasured & 1) != 0, state.motorcycleTyreResidual[0]);
	}
}
