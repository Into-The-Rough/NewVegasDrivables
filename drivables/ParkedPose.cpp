#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/CanonicalPose.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/Config.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <vector>
#include "drivables/CoreState.h"
#include "drivables/ParkedVehicles.h"
#include "drivables/RiderAnim.h"
#include "drivables/Tyres.h"
#include "drivables/ParkedPose.h"
#include "drivables/HavokBodyApi.h"

namespace Drivables
{
	static const char* const kPoseWheels[6] = {
		"WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R" };

	static const CanonicalPose::Tolerances kTolerances;

	//a pose the module could not prove. it holds an eternal faller still, but it never
	//earns a solid hull
	constexpr uint16_t kPoseFlag_Unverified = 1 << 0;

	constexpr UInt32 kVerifyAttempts = 3;
	constexpr UInt32 kVerifySpacing = 10;	//frames between verification attempts
	constexpr UInt32 kSettleAttempts = 8;
	constexpr UInt32 kSettleSpacing = 30;	//frames between settle captures
	constexpr float kSettleStillTime = 0.25f;
	constexpr float kSettleStillDistSq = 0.25f;
	constexpr float kSettleSupportGrace = 5.0f;
	constexpr float kApplyWarpEpsilonSq = 0.25f;
	constexpr UInt32 kAdoptVisits = 20;

	enum ParkedPhase : UInt8 { kPhase_Verifying, kPhase_Settling };

	struct ParkedTransition
	{
		CanonicalPose::PoseV3 candidate;
		//one of the two static session banks, so it cannot dangle. null once the session ended
		VehicleSessionState* bank = nullptr;
		UInt8* root = nullptr;		//identity value, compared and never dereferenced
		NiVector3 lastPosition = {};
		char source[16] = {};
		float stillTime = 0;
		float phaseTime = 0;
		UInt32 lastFrame = 0;
		UInt32 attempts = 0;
		UInt8 phase = kPhase_Verifying;
		bool everSupported = false;
	};

	static std::map<UInt32, CanonicalPose::PoseV3> s_canonicalPoses;
	static std::map<UInt32, ParkedTransition> s_poseTransitions;
	static std::map<UInt32, HavokBody::Rotation> s_mountHandoff;
	static std::map<UInt32, UInt32> s_adoptVisits;	//v2 adoption tries, kAdoptVisits + 1 = spent
	//vehicles whose settle budget ran out. held where they stand, never sent settling again
	//by a later claim, cleared when a session takes the vehicle back
	static std::set<UInt32> s_holdSpent;
	//settle entries since the last commit or mount. settle success resets the verify budget
	//and verify failure resets the settle budget, so without this cross-phase count two
	//healthy budgets compose into an endless visible oscillation
	static std::map<UInt32, UInt32> s_settleSpent;
	constexpr UInt32 kSettleEntries = 3;

	bool CanonicalParkedEnabled() { return s_cfgGlobal.canonicalParked != 0; }

	//one-body vehicles never enrol, their parked truth is the persistent hull's own
	//body and every pose this module stages is solved in the actor frame
	static bool PoseEligible(Actor* veh)
	{
		Config* p = veh && veh->baseForm ? ProfileForForm(veh->baseForm->refID) : nullptr;
		return !p || !p->oneBody;
	}

	const CanonicalPose::PoseV3* ParkedPoseFind(UInt32 refID)
	{
		auto found = s_canonicalPoses.find(refID);
		return found != s_canonicalPoses.end() ? &found->second : nullptr;
	}

	//name lookup only, gathering must not splice a node into the rig
	static UInt8* PoseNode(UInt8* root, const char* name)
	{
		return ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, name);
	}

	static void PoseSetSource(ParkedTransition& record, const char* source)
	{
		const char* tag = source && source[0] ? source : "?";
		size_t n = strlen(tag);
		if (n > sizeof(record.source) - 1) n = sizeof(record.source) - 1;
		memcpy(record.source, tag, n);
		record.source[n] = 0;
	}

	static float PoseAngleError(const float* a9, const float* b9)
	{
		HavokBody::Rotation qa = HavokBody::RotationFromMatrix(a9);
		HavokBody::Rotation qb = HavokBody::RotationFromMatrix(b9);
		float dot = fabsf(qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w);
		if (!HavokBody::Finite(dot)) return 3.14159265f;
		if (dot > 1.0f) dot = 1.0f;
		return 2.0f * acosf(dot);
	}

	static void PoseZs(const CanonicalPose::PoseV3& pose, float& shellZ, float& anchorZ,
		float& chassisZ)
	{
		shellZ = pose.shell.position.z;
		anchorZ = CanonicalPose::WorldFromShell(pose.shell, pose.actorAnchorInShell).z;
		chassisZ = CanonicalPose::WorldFromShell(pose.shell, pose.modelOffsetInShell).z;
	}

	static void PoseClearanceText(const CanonicalPose::StanceEvidence& e, char* buf, int size)
	{
		int used = 0;
		for (int w = 0; w < 6 && used < size - 1; w++) {
			if (!(e.wheelMask & (1 << w))) continue;
			int n = e.wheelMeasured[w]
				? snprintf(buf + used, size - used, used ? "/%.1f" : "%.1f", e.wheelClearance[w])
				: snprintf(buf + used, size - used, used ? "/n/a" : "n/a");
			if (n < 0) break;
			used += n;
			if (used > size - 1) used = size - 1;
		}
		if (!used) snprintf(buf, size, "n/a");
	}

	struct StanceGather
	{
		CanonicalPose::StanceEvidence evidence{};
		CanonicalPose::RigidPose liveShell{};
		uint32_t geometrySignature = 0;
		bool liveShellValid = false;
	};

	static bool GatherStance(Actor* veh, VehicleSessionState* bank, StanceGather& out)
	{
		if (!veh || !veh->parentCell || !veh->baseForm) return false;
		Config* profile = ProfileForForm(veh->baseForm->refID);
		if (!profile) return false;
		const Config& c = *profile;
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;

		//lean child slot 0 is the chassis, the one ApplyLeanMatrix counter-rotates about
		UInt8* lean = PoseNode(root, "##DrvLean");
		UInt8** kids = lean ? *(UInt8***)(lean + 0xA0) : nullptr;
		UInt8* chassis = kids ? kids[0] : nullptr;
		if (!chassis) chassis = PoseNode(root, "Bip01");
		if (!chassis) chassis = root;
		NiAVObject* chassisObj = (NiAVObject*)chassis;
		CanonicalPose::StanceEvidence& e = out.evidence;
		memcpy(e.chassisWorld9, &chassisObj->m_transformWorld.rotate.cr[0][0],
			sizeof(float) * 9);
		e.chassisWorldPos = { chassisObj->m_transformWorld.translate.x,
			chassisObj->m_transformWorld.translate.y,
			chassisObj->m_transformWorld.translate.z };
		e.actorWorldPos = { veh->position.x, veh->position.y, veh->position.z };
		e.actorYaw = veh->rotation.z;

		if (c.nodeWheels) {
			UInt32 fi = 0;
			//actor group with layer 37, the ground filter ParkedSupportDatum probes with
			((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(veh, &fi);
			fi = (fi & 0xFFFF0000) | 37;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			//find, never operator[], gathering must not insert a baseline entry
			auto base = s_tyreVisualBase.find(veh->refID);
			int wheels = c.tandemRear ? 6 : 4;
			for (int w = 0; w < wheels; w++) {
				UInt8* node = FindWheelNode(root, kPoseWheels[w]);
				if (!node) continue;
				e.wheelMask |= (uint8_t)(1 << w);
				NiAVObject* wheel = (NiAVObject*)node;
				float localZ = wheel->m_transformLocal.translate.z;
				//ApplyParkedFlats drops this same local z, the baseline holds the neutral one
				if (base != s_tyreVisualBase.end() && (base->second.valid & (1 << w)))
					localZ = base->second.z[w];
				e.wheelLocalZ[w] = localZ;
				float groundZ = 0;
				bool hit = ProbeGround(wheel->m_transformWorld.translate.x,
					wheel->m_transformWorld.translate.y, veh->position.z + 150.0f,
					fi, &groundZ, nullptr, nullptr, veh, pc);
				float radius = w < 2 ? c.wheelRadF : c.wheelRadR;
				//a missed ray is a consumed budget or a cold cell, never evidence
				e.wheelMeasured[w] = hit;
				e.wheelClearance[w] = hit
					? wheel->m_transformWorld.translate.z - radius - groundZ : 0;
			}
		}

		float datum = 0, corners[6] = {};
		if (ParkedSupportDatum(veh, &datum, corners)) {
			//corners carry the probe front and rear, half track is the same clamped read
			float front = corners[4], rear = corners[5];
			float halfTrack = c.bicycle ? 0
				: EffectiveDynamicsHalfTrack(c);
			float sh = sinf(veh->rotation.z), ch = cosf(veh->rotation.z);
			float px = veh->position.x, py = veh->position.y;
			e.cornerWorld[0] = { px + sh * front - ch * halfTrack,
				py + ch * front + sh * halfTrack, corners[0] };
			e.cornerWorld[1] = { px + sh * front + ch * halfTrack,
				py + ch * front - sh * halfTrack, corners[1] };
			e.cornerWorld[2] = { px - sh * rear - ch * halfTrack,
				py - ch * rear + sh * halfTrack, corners[2] };
			e.cornerWorld[3] = { px - sh * rear + ch * halfTrack,
				py - ch * rear - sh * halfTrack, corners[3] };
			e.supportDatum = datum;
			e.supportValid = true;
		}

		UInt8* worldObj = nullptr;
		NiAVObject* bodyRoot = nullptr;
		hkpRigidBody* body = bank ? (hkpRigidBody*)HkResolveBodyByID(bank->hkProxyID, &worldObj, &bodyRoot) : nullptr;
		if (bank && bank->hkLive && body) {
			//GetPosition is raw havok space and the engine publish applies a world origin
			//beyond the x7 scale, so the game-space body position is the published root
			const NiVector3& rootPos = bodyRoot->m_transformWorld.translate;
			hkQuaternion bodyRot;
			//CaptureParkedPose takes its fromProxy rotation from this same wrapper
			((bhkRigidBody*)worldObj)->GetRotation(&bodyRot);
			if (HavokBody::Finite(rootPos.x) && HavokBody::Finite(rootPos.y)
				&& HavokBody::Finite(rootPos.z) && HavokBody::Finite(bodyRot.x)
				&& HavokBody::Finite(bodyRot.y) && HavokBody::Finite(bodyRot.z)
				&& HavokBody::Finite(bodyRot.w)) {
				out.liveShell.position = { rootPos.x, rootPos.y, rootPos.z };
				out.liveShell.rotation = { bodyRot.x, bodyRot.y, bodyRot.z, bodyRot.w };
				out.liveShellValid = true;
			}
		}

		e.transientsActive = bank && (bank->chassisPresentation.hkMountAlignValid || fabsf(bank->chassisPresentation.hkPresZ) > 0.5f
			|| fabsf(bank->chassisPresentation.hkLeanTrim) > 8.0f);
		e.motionSettled = true;
		if (body) {
			//motion at hkpRigidBody+0xE0, linVelocity +0x1B0 and angVelocity +0x1C0, the
			//pair StopDriving's exit settle test reads
			const hkVector4& linear = body->motion.linVelocity;
			const hkVector4& angular = body->motion.angVelocity;
			e.motionSettled = HavokBody::RestingMotion(
				linear.x * linear.x + linear.y * linear.y + linear.z * linear.z,
				angular.x * angular.x + angular.y * angular.y + angular.z * angular.z);
		}

		CanonicalPose::GeometryInputs geometry{};
		geometry.baseFormLow = veh->baseForm->refID & 0x00FFFFFF;
		geometry.proxyLow = c.proxyLow;
		geometry.parkedProxyLow = c.parkedProxyLow;
		geometry.frontDistance = c.dynamicsFrontDistance;
		geometry.rearDistance = c.dynamicsRearDistance;
		geometry.halfTrack = c.dynamicsHalfTrack;
		geometry.wheelRadF = c.wheelRadF;
		geometry.wheelRadR = c.wheelRadR;
		geometry.restLenF = c.restLenF;
		geometry.restLenR = c.restLenR;
		geometry.travelF = c.travelF;
		geometry.travelR = c.travelR;
		geometry.tandemRear = c.tandemRear;
		geometry.assetRevision = 1;
		geometry.bindingRevision = 1;
		out.geometrySignature = CanonicalPose::GeometrySignature(geometry);
		return true;
	}

	static void ApplyWheelStance(Actor* veh, UInt8* root, const CanonicalPose::PoseV3& pose)
	{
		if (!veh || !root) return;
		for (int w = 0; w < 6; w++) {
			if (!(pose.wheelMask & (1 << w))) continue;
			UInt8* node = FindWheelNode(root, kPoseWheels[w]);
			if (!node) continue;
			((NiAVObject*)node)->m_transformLocal.translate.z = pose.wheelLocalZ[w];
			UpdateSceneObject(node);
		}
		auto flats = s_tyreStateMap.find(veh->refID);
		UInt8 mask = flats != s_tyreStateMap.end() ? flats->second : 0;
		//the accepted wheel z is the neutral, the current flats ride back on top of it
		if (mask && !DeflateJobActive(veh->refID)) ApplyParkedFlats(veh, mask, mask);
	}

	static bool ApplyPose(Actor* veh, const CanonicalPose::PoseV3& pose,
		CanonicalPose::V2Projection& projection)
	{
		if (!veh) return false;
		if (CanonicalPose::ValidateFinite(pose) != CanonicalPose::kPass) return false;
		CanonicalPose::ProjectV2(pose, projection);
		if (!GetVehicleNode(veh)) return false;
		//the projected lean is solved against a yaw-only root, so any inherited pitch or roll
		//on the reference has to go whether or not the yaw itself moved
		SetAngleZ(veh, 0, 0, projection.refYaw);
		float dx = veh->position.x - projection.refPosition.x;
		float dy = veh->position.y - projection.refPosition.y;
		float dz = veh->position.z - projection.refPosition.z;
		//a warp the actor does not need costs a controller reseat, so filter the no-ops only:
		//anything the anchor tolerance would forgive still lands in the visual error
		if (dx * dx + dy * dy + dz * dz > kApplyWarpEpsilonSq) {
			if (AnySessionDriving(veh->refID))
				Log("bbox: parked-pose apply warped DRIVEN %08X to %.0f/%.0f/%.0f",
					veh->refID, projection.refPosition.x,
					projection.refPosition.y, projection.refPosition.z);
			NiVector3 anchor = { projection.refPosition.x, projection.refPosition.y,
				projection.refPosition.z };
			TeleportActor(veh, anchor);
		}
		ResetParkedPoseChannels(veh);
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;
		//the projection is solved against a yaw-only root, but an unstaged root carries
		//stale tilt the engine never clears for anim-less creatures, and the chassis
		//residual equals that tilt exactly. stage the root the way the
		//pre-publication seam does so every later frame sees the same convention
		((void(__thiscall*)(UInt8*, float))kAddr_MakeZRotation)(root + 0x34, projection.refYaw);
		((void(__thiscall*)(UInt8*, const NiVector3*))kAddr_NiNodeSetLocalTranslate)(root,
			&veh->position);
		UpdateSceneObject(root);
		UInt8* lean = SpliceNode(root, "Bip01", "##DrvLean");
		UInt8** kids = lean ? *(UInt8***)(lean + 0xA0) : nullptr;
		UInt8* chassis = kids ? kids[0] : nullptr;
		if (!chassis) return false;
		//the lean node's parent frame is the actor root, so ApplyLeanMatrix's zOff is a world
		//z offset and the gap to close is the pose's chassis point over the neutral rig
		float chassisLocalZ = ((NiAVObject*)chassis)->m_transformLocal.translate.z;
		float rootZ = ((NiAVObject*)root)->m_transformWorld.translate.z;
		if (!HavokBody::Finite(rootZ)) rootZ = veh->position.z;
		CanonicalPose::Vec3 chassisTarget =
			CanonicalPose::WorldFromShell(pose.shell, pose.modelOffsetInShell);
		float zOff = chassisTarget.z - rootZ - chassisLocalZ;
		if (!HavokBody::Finite(zOff)) return false;
		if (!ApplyLeanMatrix(veh, projection.leanLocal9, zOff)) return false;
		ApplyWheelStance(veh, root, pose);
		return true;
	}

	//the hold ParkVehicle performs on the frame it takes a vehicle: sequences frozen, the
	//controller stilled, the reference owning its own position again
	static void HoldFrozen(Actor* veh)
	{
		FreezeAllSequences(veh);
		ClearWalkerVelocity(veh);
		ResetFallTime(veh, GetCharCtrl(veh));
		MarkParkedFrozen(veh);
	}

	static bool CommitPose(Actor* veh, const CanonicalPose::PoseV3& pose,
		const CanonicalPose::V2Projection& projection)
	{
		if (!veh) return false;
		UInt32 refID = veh->refID;
		ParkedPose legacy;
		legacy.refPosition = { projection.refPosition.x, projection.refPosition.y,
			projection.refPosition.z };
		legacy.refYaw = projection.refYaw;
		legacy.bodyRotation = hkQuaternion(projection.bodyRotation.x, projection.bodyRotation.y,
			projection.bodyRotation.z, projection.bodyRotation.w);
		memcpy(&legacy.leanRotation.cr[0][0], projection.leanLocal9, sizeof(float) * 9);
		//the solved translation is what ApplyLeanMatrix wrote, not what the projection predicted
		UInt8* root = GetVehicleNode(veh);
		UInt8* lean = root ? PoseNode(root, "##DrvLean") : nullptr;
		if (lean) legacy.leanTranslation = ((NiAVObject*)lean)->m_transformLocal.translate;
		legacy.fromProxy = true;
		//both records land together or neither does, the hull reads the legacy one
		if (!ParkedPoseFinite(legacy)) {
			Log("parked-pose: %08X projection unusable, nothing committed", refID);
			return false;
		}
		s_canonicalPoses[refID] = pose;
		s_parkedPoses[refID] = legacy;
		s_settleSpent.erase(refID);	//a committed pose proves the pipeline, fresh budget
		return true;
	}

	static void HoldUnverified(Actor* veh, const char* source);

	//false = the settle budget is spent and the vehicle was held instead. the transition
	//record is NOT touched on that path, the caller owns its disposal because the update
	//pass may be iterating the map
	static bool EnterNativeSettling(Actor* veh, const char* source)
	{
		if (!veh) return false;
		UInt32 refID = veh->refID;
		if (++s_settleSpent[refID] > kSettleEntries) {
			HoldUnverified(veh, source);
			return false;
		}
		//the save-baked charCtrl+0x414 0x800 authority makes the proxy chase the stale ref,
		//so nothing settles until the frozen-set helper clears it
		ParkedFrozenRemove(refID);
		ParkedHullGhost(refID);
		ResetParkedPoseChannels(veh);
		s_parkedMotion.erase(refID);
		//an actor stranded far above or below its support gravity-steps down in jerks and
		//can outlast every budget, so seat it on the probed ground the way the command park
		//always did. a probe miss is a consumed budget or a cold cell and the native fall
		//still owns that case
		{
			float oldZ = veh->position.z;
			float groundZ = 0;
			float corners[6];
			//the corner datum beats a single centre ray, a truck bed can straddle a crest
			bool have = ParkedSupportDatum(veh, &groundZ, corners);
			if (!have) {
				UInt32 fi = 0;
				((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(veh, &fi);
				fi = (fi & 0xFFFF0000) | 37;
				have = ProbeGround(veh->position.x, veh->position.y, oldZ + 150.0f, fi,
					&groundZ, nullptr, nullptr, veh, PlayerCharacter::GetSingleton());
			}
			if (have && fabsf(oldZ - (groundZ + 10.0f)) > 16.0f) {
				if (AnySessionDriving(refID))
					Log("bbox: settle snap warped DRIVEN %08X", refID);
				NiVector3 seat = veh->position;
				seat.z = groundZ + 10.0f;
				TeleportActor(veh, seat);
				ClearWalkerVelocity(veh);
				ResetFallTime(veh, GetCharCtrl(veh));
				Log("parked-pose: %08X settle snap z %.1f to %.1f", refID, oldZ, seat.z);
			}
		}
		ParkedTransition& record = s_poseTransitions[refID];
		record = ParkedTransition();
		record.phase = kPhase_Settling;
		record.root = GetVehicleNode(veh);
		record.lastPosition = veh->position;
		record.lastFrame = DrivablesFrame();
		PoseSetSource(record, source);
		Log("parked-pose: %08X settle %s", refID, record.source);
		return true;
	}

	static void BeginVerifying(Actor* veh, const CanonicalPose::PoseV3& candidate,
		VehicleSessionState* bank, const char* source)
	{
		ParkedTransition& record = s_poseTransitions[veh->refID];
		record = ParkedTransition();
		record.candidate = candidate;
		//only the static banks are ever stored, they outlive every transition
		record.bank = (bank == &s_playerSession || IsAiBank(bank)) ? bank : nullptr;
		record.root = GetVehicleNode(veh);
		record.lastPosition = veh->position;
		record.lastFrame = DrivablesFrame();
		record.phase = kPhase_Verifying;
		PoseSetSource(record, source);
	}

	static void LogCandidate(UInt32 refID, const char* event, const char* source,
		const CanonicalPose::PoseV3& pose, const CanonicalPose::StanceEvidence& e)
	{
		float shellZ, anchorZ, chassisZ;
		PoseZs(pose, shellZ, anchorZ, chassisZ);
		char clearText[80];
		PoseClearanceText(e, clearText, (int)sizeof(clearText));
		Log("parked-pose: %08X %s %s shellZ %.1f anchorZ %.1f chassisZ %.1f supportZ %.1f sup %u"
			" modelOff %.2f/%.2f/%.2f wheelClr %s mask %02X mode %u sig %08X",
			refID, event, source, shellZ, anchorZ, chassisZ,
			e.supportValid ? e.supportDatum : 0.0f, e.supportValid ? 1u : 0u,
			pose.modelOffsetInShell.x, pose.modelOffsetInShell.y, pose.modelOffsetInShell.z,
			clearText, pose.wheelMask, pose.supportMode, pose.geometrySignature);
	}

	//the outputs are re-read from the scene, never used to repair the pose that produced them
	static bool VerifyOutputs(Actor* veh, const CanonicalPose::PoseV3& pose,
		float& visualErr, float& angleErr, float& anchorErr)
	{
		visualErr = angleErr = anchorErr = 1.0e9f;
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;
		UInt8* lean = PoseNode(root, "##DrvLean");
		UInt8** kids = lean ? *(UInt8***)(lean + 0xA0) : nullptr;
		UInt8* chassis = kids ? kids[0] : nullptr;
		if (!chassis) chassis = PoseNode(root, "Bip01");
		if (!chassis) chassis = root;
		NiAVObject* chassisObj = (NiAVObject*)chassis;
		CanonicalPose::Vec3 chassisTarget =
			CanonicalPose::WorldFromShell(pose.shell, pose.modelOffsetInShell);
		float dx = chassisObj->m_transformWorld.translate.x - chassisTarget.x;
		float dy = chassisObj->m_transformWorld.translate.y - chassisTarget.y;
		float dz = chassisObj->m_transformWorld.translate.z - chassisTarget.z;
		visualErr = sqrtf(dx * dx + dy * dy + dz * dz);
		float shell9[9], expected9[9];
		HavokBody::MatrixFromRotation(pose.shell.rotation, shell9);
		CanonicalPose::ModelFromShellMatrix(shell9, expected9);
		angleErr = PoseAngleError(expected9, &chassisObj->m_transformWorld.rotate.cr[0][0]);
		CanonicalPose::Vec3 anchor =
			CanonicalPose::WorldFromShell(pose.shell, pose.actorAnchorInShell);
		float ax = veh->position.x - anchor.x;
		float ay = veh->position.y - anchor.y;
		float az = veh->position.z - anchor.z;
		anchorErr = sqrtf(ax * ax + ay * ay + az * az);
		if (!HavokBody::Finite(visualErr) || !HavokBody::Finite(angleErr)
			|| !HavokBody::Finite(anchorErr))
			return false;
		return visualErr <= kTolerances.visual && angleErr <= kTolerances.yaw
			&& anchorErr <= kTolerances.anchor;
	}

	static void HoldUnverified(Actor* veh, const char* source)
	{
		if (!veh) return;
		UInt32 refID = veh->refID;
		StanceGather gather;
		CanonicalPose::PoseV3 pose{};
		bool synthesised = false;
		if (GatherStance(veh, nullptr, gather)) {
			pose = CanonicalPose::SynthesisePose(gather.evidence, nullptr,
				gather.geometrySignature);
			pose.flags |= kPoseFlag_Unverified;
			synthesised = CanonicalPose::ValidateFinite(pose) == CanonicalPose::kPass;
		}
		if (synthesised) {
			CanonicalPose::V2Projection projection{};
			synthesised = ApplyPose(veh, pose, projection)
				&& CommitPose(veh, pose, projection);
		}
		HoldFrozen(veh);
		//fail inert and visible: the vehicle stops falling, the hull never goes solid on it
		ParkedHullGhost(refID);
		s_holdSpent.insert(refID);
		float shellZ = 0, anchorZ = 0, chassisZ = 0;
		if (synthesised) PoseZs(pose, shellZ, anchorZ, chassisZ);
		Log("parked-pose: %08X hold unverified %s pose %u shellZ %.1f anchorZ %.1f chassisZ %.1f",
			refID, source, synthesised ? 1u : 0u, shellZ, anchorZ, chassisZ);
	}

	bool ParkedPoseBeginCapture(Actor* veh, VehicleSessionState* bank, const char* source)
	{
		if (!veh || !PoseEligible(veh)) return false;
		const char* tag = source && source[0] ? source : "?";
		UInt32 refID = veh->refID;
		s_holdSpent.erase(refID);	//a fresh transition earns a fresh settle budget
		s_settleSpent.erase(refID);
		StanceGather gather;
		if (!GatherStance(veh, bank, gather)) {
			s_parkedPoses.erase(refID);
			s_canonicalPoses.erase(refID);
			Log("parked-pose: %08X reject %s reason %u", refID, tag,
				(UInt32)CanonicalPose::kReason_None);
			if (!EnterNativeSettling(veh, tag)) s_poseTransitions.erase(refID);
			return false;
		}
		CanonicalPose::PoseV3 candidate = CanonicalPose::SynthesisePose(gather.evidence,
			gather.liveShellValid ? &gather.liveShell : nullptr, gather.geometrySignature);
		CanonicalPose::ValidateReason reason = CanonicalPose::kReason_None;
		CanonicalPose::Outcome outcome = CanonicalPose::ValidateStance(gather.evidence,
			candidate, kTolerances, &reason);
		if (outcome != CanonicalPose::kPass) {
			//nothing unproven is kept, not even the record this transition replaced
			s_parkedPoses.erase(refID);
			s_canonicalPoses.erase(refID);
			Log("parked-pose: %08X reject %s reason %u", refID, tag, (UInt32)reason);
			if (!EnterNativeSettling(veh, tag)) s_poseTransitions.erase(refID);
			return false;
		}
		CanonicalPose::V2Projection projection{};
		if (!ApplyPose(veh, candidate, projection)) {
			s_parkedPoses.erase(refID);
			s_canonicalPoses.erase(refID);
			Log("parked-pose: %08X reject %s reason %u", refID, tag,
				(UInt32)CanonicalPose::kReason_NotFinite);
			if (!EnterNativeSettling(veh, tag)) s_poseTransitions.erase(refID);
			return false;
		}
		//the superseded legacy record goes now: while it stands the hull arm pass reads it as
		//a held pose and arms against the old transform. an abort leaves the claim to rebuild
		//it from a surviving canonical pose, or to send the vehicle settling
		s_parkedPoses.erase(refID);
		MarkParkedFrozen(veh);
		//an existing hull is re-armed inert here and only goes solid once the commit has
		//written the v2 record, a hull that does not exist yet is queued at that commit so
		//ParkedHullSpawn does not burn its retry backoff on a pose it cannot see
		if (s_parkedHull.count(refID)) ParkedHullEnsure(veh);
		BeginVerifying(veh, candidate, bank, tag);
		LogCandidate(refID, "capture", tag, candidate, gather.evidence);
		return true;
	}

	void ParkedPoseOnMountCommit(Actor* veh, VehicleSessionState* bank)
	{
		if (!veh || !PoseEligible(veh)) return;
		UInt32 refID = veh->refID;
		auto found = s_canonicalPoses.find(refID);
		bool handoff = found != s_canonicalPoses.end();
		if (handoff) s_mountHandoff[refID] = found->second.shell.rotation;
		//a save made mid-drive must not carry the pre-drive pose back
		s_canonicalPoses.erase(refID);
		s_parkedPoses.erase(refID);
		s_poseTransitions.erase(refID);
		s_adoptVisits.erase(refID);
		s_holdSpent.erase(refID);
		s_settleSpent.erase(refID);
		Log("parked-pose: %08X supersede mount %s handoff %u", refID,
			IsAiBank(bank) ? "ai" : "player", handoff ? 1u : 0u);
	}

	bool ParkedPoseMountHandoff(UInt32 vehRefID, HavokBody::Rotation& outRotation)
	{
		auto found = s_mountHandoff.find(vehRefID);
		if (found == s_mountHandoff.end()) return false;
		outRotation = found->second;
		s_mountHandoff.erase(found);
		return true;
	}

	static void ClaimHull(Actor* veh, const CanonicalPose::PoseV3& pose)
	{
		if (pose.flags & kPoseFlag_Unverified) ParkedHullGhost(veh->refID);
		else ParkedHullEnsure(veh);
	}

	bool ParkedPoseClaim(Actor* veh)
	{
		if (!veh || !veh->parentCell || veh->GetDead() || !veh->baseForm) return false;
		if (!PoseEligible(veh)) return false;
		UInt32 refID = veh->refID;
		if (AnySessionDriving(refID)) return false;
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;
		auto transition = s_poseTransitions.find(refID);
		//a vehicle mid-transition belongs to the update pass
		if (transition != s_poseTransitions.end())
			return transition->second.phase == kPhase_Verifying;

		auto canonical = s_canonicalPoses.find(refID);
		if (canonical != s_canonicalPoses.end()) {
			CanonicalPose::PoseV3 pose = canonical->second;
			auto motion = s_parkedMotion.find(refID);
			//an aborted transition can leave the pose committed with no legacy projection,
			//and the hull arm pass needs that projection, so re-apply until it is back
			bool bound = ParkedFrozenContains(refID) && motion != s_parkedMotion.end()
				&& motion->second.root == root && s_parkedPoses.count(refID);
			if (bound) {
				ClaimHull(veh, pose);
				return true;
			}
			CanonicalPose::V2Projection projection{};
			if (!ApplyPose(veh, pose, projection) || !CommitPose(veh, pose, projection)) {
				s_canonicalPoses.erase(refID);
				s_parkedPoses.erase(refID);
				Log("parked-pose: %08X reject claim reason %u", refID,
					(UInt32)CanonicalPose::kReason_NotFinite);
				if (!EnterNativeSettling(veh, "claim")) {
					s_poseTransitions.erase(refID);
					return true;
				}
				return false;
			}
			HoldFrozen(veh);
			ClaimHull(veh, pose);
			float shellZ, anchorZ, chassisZ;
			PoseZs(pose, shellZ, anchorZ, chassisZ);
			Log("parked-pose: %08X apply claim shellZ %.1f anchorZ %.1f chassisZ %.1f"
				" mode %u flags %04X", refID, shellZ, anchorZ, chassisZ, pose.supportMode,
				pose.flags);
			return true;
		}

		auto legacy = s_parkedPoses.find(refID);
		if (legacy != s_parkedPoses.end()) {
			ParkedPose loaded = legacy->second;
			auto motion = s_parkedMotion.find(refID);
			bool bound = ParkedFrozenContains(refID) && motion != s_parkedMotion.end()
				&& motion->second.root == root;
			if (!bound && !ApplyParkedPose(veh, loaded)) {
				s_parkedPoses.erase(refID);
				Log("parked-pose: %08X reject load reason %u", refID,
					(UInt32)CanonicalPose::kReason_NotFinite);
				if (!EnterNativeSettling(veh, "load")) {
					s_poseTransitions.erase(refID);
					return true;
				}
				return false;
			}
			UInt32& visits = s_adoptVisits[refID];
			if (visits > kAdoptVisits) {
				//budget spent, the legacy pose is the standing answer and the gather stops
				if (!bound) HoldFrozen(veh);
				ParkedHullEnsure(veh);
				return true;
			}
			StanceGather gather;
			CanonicalPose::Outcome outcome = CanonicalPose::kUnmeasurable;
			CanonicalPose::ValidateReason reason = CanonicalPose::kReason_None;
			CanonicalPose::PoseV3 candidate{};
			if (GatherStance(veh, nullptr, gather)) {
				candidate = CanonicalPose::SynthesisePose(gather.evidence, nullptr,
					gather.geometrySignature);
				outcome = CanonicalPose::ValidateStance(gather.evidence, candidate,
					kTolerances, &reason);
			}
			if (outcome == CanonicalPose::kPass) {
				CanonicalPose::V2Projection projection{};
				if (ApplyPose(veh, candidate, projection)
					&& CommitPose(veh, candidate, projection)) {
					s_adoptVisits.erase(refID);
					HoldFrozen(veh);
					ParkedHullEnsure(veh);
					LogCandidate(refID, "adopt", "load", candidate, gather.evidence);
					return true;
				}
				//the adoption did not land, the legacy stance is still the standing answer
				ApplyParkedPose(veh, loaded);
				outcome = CanonicalPose::kUnmeasurable;
			}
			if (outcome == CanonicalPose::kFail) {
				//the poisoned-pose heal: a load record that measures wrong is deleted, not held
				s_parkedPoses.erase(refID);
				s_adoptVisits.erase(refID);
				Log("parked-pose: %08X reject load reason %u", refID, (UInt32)reason);
				if (!EnterNativeSettling(veh, "load")) {
					s_poseTransitions.erase(refID);
					return true;
				}
				return false;
			}
			if (++visits > kAdoptVisits)
				Log("parked-pose: %08X adopt load budget spent, held on the legacy pose", refID);
			if (!bound) HoldFrozen(veh);
			ParkedHullEnsure(veh);
			return true;
		}

		if (s_holdSpent.count(refID)) {
			//its settle budget is gone, sending it back would only restart the same loop
			if (!ParkedFrozenContains(refID)) HoldFrozen(veh);
			ParkedHullGhost(refID);
			return true;
		}
		//no pose at all, usually a save made mid-drive. the engine placed this vehicle and
		//its stance is often already right, so validate it as it stands and adopt quietly,
		//a motionless accept beats a visible conform swing on every such load
		{
			StanceGather gather;
			if (GatherStance(veh, nullptr, gather)) {
				CanonicalPose::PoseV3 candidate = CanonicalPose::SynthesisePose(
					gather.evidence, nullptr, gather.geometrySignature);
				CanonicalPose::ValidateReason reason = CanonicalPose::kReason_None;
				if (CanonicalPose::ValidateStance(gather.evidence, candidate, kTolerances,
						&reason) == CanonicalPose::kPass) {
					CanonicalPose::V2Projection projection{};
					if (ApplyPose(veh, candidate, projection)
						&& CommitPose(veh, candidate, projection)) {
						HoldFrozen(veh);
						ParkedHullEnsure(veh);
						LogCandidate(refID, "adopt", "place", candidate, gather.evidence);
						return true;
					}
				}
			}
		}
		if (!EnterNativeSettling(veh, "claim")) {
			s_poseTransitions.erase(refID);
			return true;
		}
		return false;
	}

	void ParkedPoseRightForMount(Actor* veh)
	{
		if (!veh || !veh->baseForm) return;
		Config* profile = ProfileForForm(veh->baseForm->refID);
		if (!profile || profile->havokDrive) return;	//hk rollover righting owns those
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		//element 8 of the world matrix is the z of the up axis, the updot FrameFromMatrix reads
		float upDot = ((NiAVObject*)root)->m_transformWorld.rotate.cr[2][2];
		auto found = s_canonicalPoses.find(veh->refID);
		bool rolled = found != s_canonicalPoses.end()
			&& found->second.supportMode == CanonicalPose::kSupport_Body;
		if (!rolled && !(HavokBody::Finite(upDot) && upDot < 0.5f)) return;
		ResetParkedPoseChannels(veh);
		if (AnySessionDriving(veh->refID))
			Log("bbox: right-mount warped DRIVEN %08X", veh->refID);
		SetAngleZ(veh, 0, 0, veh->rotation.z);
		NiVector3 seat = veh->position;
		TeleportActor(veh, seat);
		ParkedConform(veh);
		Log("parked-pose: %08X right mount upDot %.2f mode %u", veh->refID, upDot,
			rolled ? 1u : 0u);
	}

	static void UpdateVerifying(Actor* veh, ParkedTransition& record, bool& done)
	{
		UInt32 refID = veh->refID;
		UInt32 frame = DrivablesFrame();
		//one full frame has to publish before the outputs mean anything
		if (frame - record.lastFrame < kVerifySpacing) return;
		//another writer is still moving the outputs, defer rather than spend a try. the bank
		//is only evidence while it still holds this vehicle, it gets reused by the next ride
		if (record.bank && record.bank->vehRefID == refID
			&& (record.bank->chassisPresentation.hkMountAlignValid || fabsf(record.bank->chassisPresentation.hkPresZ) > 0.5f
				|| fabsf(record.bank->chassisPresentation.hkLeanTrim) > 8.0f)) {
			record.lastFrame = frame;
			return;
		}
		record.lastFrame = frame;
		UInt32 attempt = ++record.attempts;
		float visualErr = 0, angleErr = 0, anchorErr = 0;
		if (VerifyOutputs(veh, record.candidate, visualErr, angleErr, anchorErr)) {
			CanonicalPose::V2Projection projection{};
			CanonicalPose::ProjectV2(record.candidate, projection);
			if (CommitPose(veh, record.candidate, projection)) {
				float shellZ, anchorZ, chassisZ;
				PoseZs(record.candidate, shellZ, anchorZ, chassisZ);
				Log("parked-pose: %08X accept %s shellZ %.1f anchorZ %.1f chassisZ %.1f"
					" visualErr %.2f/%.3fdeg anchorErr %.2f mode %u sig %08X",
					refID, record.source, shellZ, anchorZ, chassisZ, visualErr,
					angleErr * 57.2957795f, anchorErr, record.candidate.supportMode,
					record.candidate.geometrySignature);
				ParkedHullEnsure(veh);
				done = true;
				return;
			}
			attempt = kVerifyAttempts;	//an uncommittable projection is not worth another look
		}
		if (attempt < kVerifyAttempts) return;
		{
			float shell9[9], expected9[9];
			HavokBody::MatrixFromRotation(record.candidate.shell.rotation, shell9);
			CanonicalPose::ModelFromShellMatrix(shell9, expected9);
			HavokBody::Rotation qe = HavokBody::RotationFromMatrix(expected9);
			HavokBody::Rotation qm{}, ql{}, qr{};
			if (UInt8* root = GetVehicleNode(veh)) {
				UInt8* lean = PoseNode(root, "##DrvLean");
				UInt8** kids = lean ? *(UInt8***)(lean + 0xA0) : nullptr;
				UInt8* chassis = kids ? kids[0] : nullptr;
				if (!chassis) chassis = PoseNode(root, "Bip01");
				if (chassis) qm = HavokBody::RotationFromMatrix(
					&((NiAVObject*)chassis)->m_transformWorld.rotate.cr[0][0]);
				if (lean) ql = HavokBody::RotationFromMatrix(
					&((NiAVObject*)lean)->m_transformLocal.rotate.cr[0][0]);
				qr = HavokBody::RotationFromMatrix(
					&((NiAVObject*)root)->m_transformWorld.rotate.cr[0][0]);
			}
			Log("parked-pose: %08X reject %s visualErr %.2f/%.3fdeg anchorErr %.2f, outputs diverged"
				" exp %.3f/%.3f/%.3f/%.3f meas %.3f/%.3f/%.3f/%.3f lean %.3f/%.3f/%.3f/%.3f"
				" root %.3f/%.3f/%.3f/%.3f yaw %.3f",
				refID, record.source, visualErr, angleErr * 57.2957795f, anchorErr,
				qe.x, qe.y, qe.z, qe.w, qm.x, qm.y, qm.z, qm.w, ql.x, ql.y, ql.z, ql.w,
				qr.x, qr.y, qr.z, qr.w, veh->rotation.z);
		}
		ParkedHullGhost(refID);
		ParkedFrozenRemove(refID);
		s_canonicalPoses.erase(refID);
		s_parkedPoses.erase(refID);
		char source[16];
		memcpy(source, record.source, sizeof(source));
		//this rewrites the same map node into a settling record, so it must survive the pass.
		//a spent budget holds instead and touches no record, the loop erases on done
		if (!EnterNativeSettling(veh, source)) done = true;
	}

	static void UpdateSettling(Actor* veh, ParkedTransition& record, float dt, bool& done)
	{
		UInt32 refID = veh->refID;
		record.phaseTime += dt;
		//the vehicle is out of the frozen set here, so the engine services it every frame and
		//hkpSurfaceInfo 2 is a fresh answer rather than a constructor leftover
		bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(veh);
		bool supported = cc && cc->surfaceInfo.supportedState == 2;
		if (supported) record.everSupported = true;
		float dx = veh->position.x - record.lastPosition.x;
		float dy = veh->position.y - record.lastPosition.y;
		float dz = veh->position.z - record.lastPosition.z;
		if (dx * dx + dy * dy + dz * dz > kSettleStillDistSq) {
			record.lastPosition = veh->position;
			record.stillTime = 0;
		}
		else record.stillTime += dt;
		if (!record.everSupported && record.phaseTime >= kSettleSupportGrace) {
			//held beats an eternal faller, the precedent ParkVehicle already sets
			char source[16];
			memcpy(source, record.source, sizeof(source));
			HoldUnverified(veh, source);
			done = true;
			return;
		}
		if (!supported || record.stillTime < kSettleStillTime) return;
		UInt32 frame = DrivablesFrame();
		if (record.attempts && frame - record.lastFrame < kSettleSpacing) return;
		record.lastFrame = frame;
		UInt32 attempt = ++record.attempts;
		PrepareFreshParkedPose(veh);
		StanceGather gather;
		CanonicalPose::Outcome outcome = CanonicalPose::kUnmeasurable;
		CanonicalPose::ValidateReason reason = CanonicalPose::kReason_None;
		CanonicalPose::PoseV3 candidate{};
		if (GatherStance(veh, nullptr, gather)) {
			candidate = CanonicalPose::SynthesisePose(gather.evidence, nullptr,
				gather.geometrySignature);
			outcome = CanonicalPose::ValidateStance(gather.evidence, candidate, kTolerances,
				&reason);
		}
		if (outcome == CanonicalPose::kPass) {
			CanonicalPose::V2Projection projection{};
			if (ApplyPose(veh, candidate, projection)) {
				HoldFrozen(veh);
				if (s_parkedHull.count(refID)) ParkedHullEnsure(veh);
				LogCandidate(refID, "capture", "settle", candidate, gather.evidence);
				BeginVerifying(veh, candidate, nullptr, "settle");
				return;
			}
			outcome = CanonicalPose::kUnmeasurable;
		}
		if (attempt >= kSettleAttempts) {
			Log("parked-pose: %08X reject settle reason %u", refID, (UInt32)reason);
			char source[16];
			memcpy(source, record.source, sizeof(source));
			HoldUnverified(veh, source);
			done = true;
		}
	}

	void ParkedPoseUpdate(float dt)
	{
		if (!CanonicalParkedEnabled()) {
			if (!s_canonicalPoses.empty() || !s_poseTransitions.empty()) ParkedPoseReset();
			return;
		}
		if (s_poseTransitions.empty()) return;
		for (auto it = s_poseTransitions.begin(); it != s_poseTransitions.end(); ) {
			UInt32 refID = it->first;
			ParkedTransition& record = it->second;
			TESForm* form = LookupForm(refID);
			Actor* veh = form && form->IsActor() ? (Actor*)form : nullptr;
			const char* interrupt = nullptr;
			if (!veh || !veh->parentCell) interrupt = "unloaded";
			else if (veh->GetDead()) interrupt = "dead";
			else if (AnySessionDriving(refID)) interrupt = "driving";
			if (!interrupt && record.phase == kPhase_Verifying) {
				UInt8* root = GetVehicleNode(veh);
				if (!root) interrupt = "no3d";
				else if (record.root && root != record.root) interrupt = "root";
			}
			if (interrupt) {
				//the candidate is discarded, whatever was committed before still stands
				Log("parked-pose: %08X abort %s event %s", refID, record.source, interrupt);
				it = s_poseTransitions.erase(it);
				continue;
			}
			if (record.phase == kPhase_Settling) {
				UInt8* root = GetVehicleNode(veh);
				//a rebuilt scene root during settling is streaming, not a failed transition
				if (root && root != record.root) {
					record.root = root;
					record.lastPosition = veh->position;
					record.stillTime = 0;
				}
			}
			bool done = false;
			if (record.phase == kPhase_Verifying) UpdateVerifying(veh, record, done);
			else UpdateSettling(veh, record, dt, done);
			if (done) it = s_poseTransitions.erase(it);
			else ++it;
		}
	}

	void ParkedPoseReset()
	{
		s_canonicalPoses.clear();
		s_poseTransitions.clear();
		s_mountHandoff.clear();
		s_adoptVisits.clear();
		s_holdSpent.clear();
		s_settleSpent.clear();
	}
}
