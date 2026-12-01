#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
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
#include <map>
#include <set>
#include <vector>
#include "drivables/CoreState.h"
#include "drivables/ParkedVehicles.h"
#include "drivables/Tyres.h"
#include "drivables/PoseShadow.h"
#include "drivables/HavokBodyApi.h"

namespace Drivables
{
	static const char* const kShadowWheels[6] = {
		"WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R" };

	struct ShadowStamp { UInt32 refID; UInt32 frame; };
	static ShadowStamp s_shadowStamps[16];
	static UInt32 s_shadowStampNext;

	static bool ShadowSameFrame(UInt32 refID, UInt32 frame)
	{
		for (ShadowStamp& stamp : s_shadowStamps)
			if (stamp.refID == refID) {
				if (stamp.frame == frame) return true;
				stamp.frame = frame;
				return false;
			}
		ShadowStamp& fresh = s_shadowStamps[s_shadowStampNext++ & 15];
		fresh.refID = refID;
		fresh.frame = frame;
		return false;
	}

	//name lookup only, splicing would insert a node and this pass writes nothing
	static UInt8* ShadowNode(UInt8* root, const char* name)
	{
		return ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, name);
	}

	static int ShadowAppend(char* buf, int size, int used, bool first, bool valid, float v)
	{
		if (used < 0 || used >= size - 1) return used;
		int n = valid
			? snprintf(buf + used, size - used, first ? "%.1f" : "/%.1f", v)
			: snprintf(buf + used, size - used, first ? "n/a" : "/n/a");
		if (n < 0) return used;
		used += n;
		return used > size - 1 ? size - 1 : used;
	}

	void PoseShadowRecord(Actor* veh, const char* source)
	{
		if (!veh || !veh->parentCell || !veh->baseForm) return;
		Config* profile = ProfileForForm(veh->baseForm->refID);
		if (!profile) return;
		const Config& c = *profile;
		const char* tag = source ? source : "?";
		if (ShadowSameFrame(veh->refID, DrivablesFrame())) return;
		UInt8* root = GetVehicleNode(veh);
		if (!root) {
			Log("pose-shadow: %08X %s no 3d", veh->refID, tag);
			return;
		}

		//lean child slot 0 is the chassis, the one ApplyLeanMatrix counter-rotates about
		UInt8* lean = ShadowNode(root, "##DrvLean");
		UInt8** kids = lean ? *(UInt8***)(lean + 0xA0) : nullptr;
		UInt8* chassis = kids ? kids[0] : nullptr;
		if (!chassis) chassis = ShadowNode(root, "Bip01");
		if (!chassis) chassis = root;
		NiAVObject* chassisObj = (NiAVObject*)chassis;
		const float* chassisWorld9 = &chassisObj->m_transformWorld.rotate.cr[0][0];
		CanonicalPose::Vec3 chassisPos{ chassisObj->m_transformWorld.translate.x,
			chassisObj->m_transformWorld.translate.y,
			chassisObj->m_transformWorld.translate.z };

		VehicleSessionState* bank = SessionForVehicle(veh->refID);
		if (!bank) bank = UnoccupiedCoastBank(veh->refID);
		CanonicalPose::RigidPose shell;
		bool hkAuth = false;
		UInt8* worldObj = nullptr;
		NiAVObject* bodyRoot = nullptr;
		if (bank && bank->hkLive && HkResolveBodyByID(bank->hkProxyID, &worldObj, &bodyRoot)) {
			//GetPosition is raw havok space and the engine's publish (0xC65A80 ->
			//0x560BC0 -> 0x458620) applies a world origin beyond the x7 scale, so the
			//game-space body position is the published proxy root, not GetPosition x7
			const NiVector3& rootPos = bodyRoot->m_transformWorld.translate;
			hkQuaternion bodyRot;
			//CaptureParkedPose takes its fromProxy rotation from this same wrapper
			((bhkRigidBody*)worldObj)->GetRotation(&bodyRot);
			if (HavokBody::Finite(rootPos.x) && HavokBody::Finite(rootPos.y)
				&& HavokBody::Finite(rootPos.z) && HavokBody::Finite(bodyRot.x)
				&& HavokBody::Finite(bodyRot.y) && HavokBody::Finite(bodyRot.z)
				&& HavokBody::Finite(bodyRot.w)) {
				shell.position = { rootPos.x, rootPos.y, rootPos.z };
				shell.rotation = { bodyRot.x, bodyRot.y, bodyRot.z, bodyRot.w };
				hkAuth = true;
			}
		}
		if (!hkAuth)
			shell = CanonicalPose::ShellFromPresentation(chassisWorld9, chassisPos,
				CanonicalPose::Vec3());

		CanonicalPose::PoseV3 pose{};
		pose.shell = shell;
		//zero for the synthesised shell by construction, the walker starting point
		pose.modelOffsetInShell = CanonicalPose::ShellFromWorld(shell, chassisPos);
		pose.actorAnchorInShell = CanonicalPose::ShellFromWorld(shell,
			CanonicalPose::Vec3{ veh->position.x, veh->position.y, veh->position.z });

		float shell9[9];
		HavokBody::MatrixFromRotation(shell.rotation, shell9);
		float upDot = shell9[8];	//world z of the body up axis, as HavokBody::FrameFromMatrix reads it
		pose.supportMode = upDot < 0.5f
			? CanonicalPose::kSupport_Body : CanonicalPose::kSupport_Wheels;

		HavokBody::Rotation presented;
		float qdot = -1.0f;	//-1 means the rig carries no lean node to cross-check against
		if (CapturePresentedBodyRotation(veh, presented))
			qdot = fabsf(shell.rotation.x * presented.x + shell.rotation.y * presented.y
				+ shell.rotation.z * presented.z + shell.rotation.w * presented.w);

		char wheelText[96], clearText[96];
		snprintf(wheelText, sizeof(wheelText), "n/a");
		snprintf(clearText, sizeof(clearText), "n/a");
		if (c.nodeWheels) {
			UInt32 fi = 0;
			//actor group with layer 37, the ground filter ParkedSupportDatum probes with
			((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(veh, &fi);
			fi = (fi & 0xFFFF0000) | 37;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			//find, never operator[], a diagnostic must not insert a baseline entry
			auto base = s_tyreVisualBase.find(veh->refID);
			int wheels = c.tandemRear ? 6 : 4;
			int wp = 0, cp = 0;
			for (int i = 0; i < wheels; i++) {
				UInt8* n = ShadowNode(root, kShadowWheels[i]);
				if (!n) {
					wp = ShadowAppend(wheelText, (int)sizeof(wheelText), wp, i == 0, false, 0);
					cp = ShadowAppend(clearText, (int)sizeof(clearText), cp, i == 0, false, 0);
					continue;
				}
				pose.wheelMask |= (UInt8)(1 << i);
				NiAVObject* wheel = (NiAVObject*)n;
				float localZ = wheel->m_transformLocal.translate.z;
				//ApplyParkedFlats drops this same local z, the baseline holds the neutral one
				if (base != s_tyreVisualBase.end() && (base->second.valid & (1 << i)))
					localZ = base->second.z[i];
				pose.wheelLocalZ[i] = localZ;
				wp = ShadowAppend(wheelText, (int)sizeof(wheelText), wp, i == 0, true, localZ);
				float groundZ = 0;
				bool hit = ProbeGround(wheel->m_transformWorld.translate.x,
					wheel->m_transformWorld.translate.y, veh->position.z + 150.0f,
					fi, &groundZ, nullptr, nullptr, veh, pc);
				float radius = i < 2 ? c.wheelRadF : c.wheelRadR;
				cp = ShadowAppend(clearText, (int)sizeof(clearText), cp, i == 0, hit,
					wheel->m_transformWorld.translate.z - radius - groundZ);
			}
		}

		char supportText[112];
		float datum = 0, corners[6] = {};
		if (ParkedSupportDatum(veh, &datum, corners)) {
			//corners carry the probe front and rear, half track is the same clamped read
			float front = corners[4], rear = corners[5];
			float halfTrack = c.bicycle ? 0
				: EffectiveDynamicsHalfTrack(c);
			float sh = sinf(veh->rotation.z), ch = cosf(veh->rotation.z);
			float px = veh->position.x, py = veh->position.y;
			CanonicalPose::Vec3 pts[4] = {
				{ px + sh * front - ch * halfTrack, py + ch * front + sh * halfTrack, corners[0] },
				{ px + sh * front + ch * halfTrack, py + ch * front - sh * halfTrack, corners[1] },
				{ px - sh * rear - ch * halfTrack, py - ch * rear + sh * halfTrack, corners[2] },
				{ px - sh * rear + ch * halfTrack, py - ch * rear - sh * halfTrack, corners[3] } };
			if (CanonicalPose::SupportPlaneInShell(shell, pts, 4,
					pose.supportNormalInShell, pose.supportPlaneOffsetInShell))
				snprintf(supportText, sizeof(supportText),
					"n %.3f/%.3f/%.3f d %.2f datum %.1f mode %u anchorClr %.2f",
					pose.supportNormalInShell.x, pose.supportNormalInShell.y,
					pose.supportNormalInShell.z, pose.supportPlaneOffsetInShell, datum,
					pose.supportMode,
					CanonicalPose::SupportClearance(pose.supportNormalInShell,
						pose.supportPlaneOffsetInShell, pose.actorAnchorInShell));
			else
				snprintf(supportText, sizeof(supportText), "unfit datum %.1f mode %u",
					datum, pose.supportMode);
		}
		else snprintf(supportText, sizeof(supportText), "n/a mode %u", pose.supportMode);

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
		pose.geometrySignature = CanonicalPose::GeometrySignature(geometry);

		Log("pose-shadow: %08X %s auth=%s shell %.1f/%.1f/%.1f q %.3f/%.3f/%.3f/%.3f"
			" hdg %.3f refYaw %.3f | chassis %.1f/%.1f/%.1f | actor %.1f/%.1f/%.1f"
			" | modelOff %.2f/%.2f/%.2f anchor %.2f/%.2f/%.2f qdot %.4f"
			" | support %s clr %s | wheelZ %s mask %02X"
			" | sig %08X heave %.2f trim %.2f align %u",
			veh->refID, tag, hkAuth ? "hk" : "syn",
			shell.position.x, shell.position.y, shell.position.z,
			shell.rotation.x, shell.rotation.y, shell.rotation.z, shell.rotation.w,
			CanonicalPose::HeadingFromShell(shell.rotation), veh->rotation.z,
			chassisPos.x, chassisPos.y, chassisPos.z,
			veh->position.x, veh->position.y, veh->position.z,
			pose.modelOffsetInShell.x, pose.modelOffsetInShell.y, pose.modelOffsetInShell.z,
			pose.actorAnchorInShell.x, pose.actorAnchorInShell.y, pose.actorAnchorInShell.z,
			qdot, supportText, clearText, wheelText, pose.wheelMask,
			pose.geometrySignature,
			bank ? bank->chassisPresentation.hkPresZ : 0.0f, bank ? bank->chassisPresentation.hkLeanTrim : 0.0f,
			bank && bank->chassisPresentation.hkMountAlignValid ? 1 : 0);
	}
}
