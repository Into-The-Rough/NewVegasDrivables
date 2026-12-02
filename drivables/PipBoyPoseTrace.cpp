#include "PipBoyPoseTrace.h"

#if DRIVABLES_BUILD_MODE == 0
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "camera/RiderFirstPerson.h"
#include "Log.h"
#include "PipBoyRideAccess.h"

namespace Drivables::PipBoyPoseTrace {
	struct Pose {
		bool present = false;
		NiTransform world;
	};

	struct SampleData {
		UInt32 tick, mode, vehicle;
		bool third, povTarget, headHidden, instant;
		SInt32 action, armState;
		UInt32 bodyFlags, rootFlags, bodyIdle;
		float clock, armTime, armOffset;
		NiVector3 rootLocal, actorAngles;
		Pose camera, armCamera, root, marker, hand, head;
		char armName[260];
	};

	static void Copy(Pose& pose, NiAVObject* object)
	{
		pose.present = object != nullptr;
		if (object) pose.world = object->m_transformWorld;
	}

	static void Read(SampleData& row, unsigned vehicle)
	{
		row.tick = GetTickCount();
		row.vehicle = vehicle;
		auto ui = InterfaceManager::GetSingleton();
		row.mode = ui ? ui->pipBoyMode : 0;
		auto pc = PlayerCharacter::GetSingleton();
		auto body = pc ? pc->GetRefNiNode() : nullptr;
		auto root = pc ? pc->node1stPerson : nullptr;
		auto arms = pc ? pc->animData1stPerson : nullptr;
		auto arm = arms ? arms->animSequence[AnimData::kSequence_LeftArm] : nullptr;
		auto process = pc ? pc->baseProcess : nullptr;
		auto anim = process ? process->GetAnimData() : nullptr;
		row.bodyIdle = anim && anim != arms && anim->idleAnim && anim->idleAnim->idleForm ? anim->idleAnim->idleForm->refID : 0;
		row.action = process ? process->GetCurrentAction() : -1;
		row.third = pc && pc->IsThirdPerson();
		row.povTarget = pc && pc->byte64C;
		row.headHidden = RiderFirstPerson::Hidden();
		row.instant = PipBoyRideAccess::Enabled();
		row.bodyFlags = body ? body->m_flags : 0;
		row.rootFlags = root ? root->m_flags : 0;
		row.actorAngles = pc ? pc->rotation : NiVector3(0, 0, 0);
		row.rootLocal = root ? root->m_transformLocal.translate : NiVector3(0, 0, 0);
		row.armState = arm ? (SInt32)arm->state : -1;
		row.clock = arms ? arms->timePassed : 0;
		row.armTime = arm ? arm->lastScaledTime : 0;
		row.armOffset = arm ? arm->offset : 0;
		strncpy_s(row.armName, arm && arm->sequenceName ? arm->sequenceName : "-", _TRUNCATE);
		static NiFixedString cameraName = NiFixedString::Intern("Camera1st");
		static NiFixedString handName = NiFixedString::Intern("Bip01 L Hand");
		static NiFixedString headName = NiFixedString::Intern("Bip01 Head");
		SceneGraph* scene = *(SceneGraph**)0x11DEB7C;
		Copy(row.camera, scene ? scene->camera : nullptr);
		auto main = OSGlobals::GetSingleton();
		Copy(row.armCamera, main ? main->cameraA0 : nullptr);
		Copy(row.root, root);
		Copy(row.marker, root ? root->GetObjectByName(&cameraName) : nullptr);
		Copy(row.hand, root ? root->GetObjectByName(&handName) : nullptr);
		Copy(row.head, body ? body->GetObjectByName(&headName) : nullptr);
	}

	static void PrintPose(const char* name, const Pose& pose)
	{
		if (!pose.present) {
			Log("pip pose: %s absent", name);
			return;
		}
		const auto& p = pose.world.translate;
		const auto& r = pose.world.rotate.cr;
		Log("pip pose: %s world %.2f %.2f %.2f rot %.4f %.4f %.4f / %.4f %.4f %.4f / %.4f %.4f %.4f",
			name, p.x, p.y, p.z, r[0][0], r[0][1], r[0][2], r[1][0], r[1][1], r[1][2], r[2][0], r[2][1], r[2][2]);
	}

	static void Print(const char* stage, const SampleData& row)
	{
		Log("pip pose: %s tick %u veh %08X mode %u instant %u third %u pov64c %u headHidden %u bodyFlags %08X rootFlags %08X idle %08X action %d actorRot %.3f %.3f %.3f rootLocal %.2f %.2f %.2f arm %s state %d time %.4f clock %.4f offset %.4g",
			stage, row.tick, row.vehicle, row.mode, row.instant, row.third, row.povTarget, row.headHidden, row.bodyFlags, row.rootFlags, row.bodyIdle, row.action,
			row.actorAngles.x, row.actorAngles.y, row.actorAngles.z, row.rootLocal.x, row.rootLocal.y, row.rootLocal.z, row.armName, row.armState, row.armTime, row.clock, row.armOffset);
		PrintPose("world-camera", row.camera);
		PrintPose("arm-camera", row.armCamera);
		PrintPose("arms", row.root);
		PrintPose("Camera1st", row.marker);
		PrintPose("hand", row.hand);
		PrintPose("head", row.head);
	}

	void Sample(const char* stage, unsigned vehicle)
	{
		SampleData row{};
		Read(row, vehicle);
		Print(stage, row);
	}

	void Frame(unsigned mode, unsigned vehicle)
	{
		static SampleData last{};
		static unsigned prior = 0, frames = 0;
		if (!mode && !prior) return;
		bool changed = mode != prior || last.vehicle != vehicle;
		if (changed && prior) Print("last", last);
		if (changed) frames = 0;
		Read(last, vehicle);
		if (frames++ % 30 == 0) Print(mode ? "menu-frame" : "closed", last);
		prior = mode;
	}

	bool Camera(unsigned mode, unsigned vehicle)
	{
		static unsigned prior = 0;
		if (mode == prior) return false;
		prior = mode;
		Sample("before-camera", vehicle);
		return mode != 0;
	}
}
#endif
