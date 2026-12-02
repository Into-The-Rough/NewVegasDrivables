#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/nvse/SafeWrite.h"
#include <algorithm>
#include <cmath>
#include "PipBoyRide.h"
#include "PipBoyRideAccess.h"
#include "PipBoyRidePolicy.h"
#include "Log.h"

namespace Drivables::PipBoyRide
{
	//InterfaceManager pip-boy update 0x70EE80: state 2 waits for the left-arm hit key, state 4 pops the menu
	constexpr UInt32 kOpenWaitCall = 0x70F0A4;
	constexpr UInt32 kClosePopCall = 0x70F30F;
	constexpr UInt32 kResetSequence = 0x496080;
	constexpr SInt32 kSequenceStateHit = 1;
	constexpr UInt8 kGroupPipBoy = 0xE2, kGroupPipBoyChild = 0xF0;
	//NiControllerSequence::Activate 0xA34F20 parks the offset here until the first update
	constexpr float kUnsetOffset = -3.4028235e38f;
	constexpr float kArmInViewDistance = 8.0f;
	constexpr UInt32 kSceneGraph = 0x11DEB7C;

	using SequenceStateFn = SInt32 (__thiscall*)(AnimData*, UInt32);
	using PopMenuFn = SInt32 (__thiscall*)(void*, SInt32, UInt8);
	static CallDetour s_openWait, s_closePop;
	static SequenceStateFn s_originalState = nullptr;
	static PopMenuFn s_originalPop = nullptr;

	static const BSAnimGroupSequence* PipBoyArm(const AnimData* arms)
	{
		if (!arms) return nullptr;
		const BSAnimGroupSequence* sequence = arms->animSequence[AnimData::kSequence_LeftArm];
		if (!sequence || !sequence->animGroup) return nullptr;
		UInt8 group = sequence->animGroup->groupIndex & 0xFF;
		return group == kGroupPipBoy || group == kGroupPipBoyChild ? sequence : nullptr;
	}

	//a clip another plugin put on the arm plays in full, raise and lower
	static bool HoldsOwnPipBoyArm(const AnimData* arms)
	{
		const BSAnimGroupSequence* arm = PipBoyArm(arms);
		return arm && PipBoyRidePolicy::OwnArmClip(arm->sequenceName);
	}

	//the hit pose sets the clock to hit time minus offset, so end the blend as Update 0xA34BA0 does first
	static bool SettleArm(AnimData* arms)
	{
		BSAnimGroupSequence* sequence = arms->animSequence[AnimData::kSequence_LeftArm];
		UInt32 state = sequence->state;
		if (state == NiControllerSequence::kState_Animating) return sequence->offset > kUnsetOffset;
		if (sequence->startTime <= kUnsetOffset) return false;
		float frame;
		if (state == NiControllerSequence::kState_TransDest && sequence->destFrame > kUnsetOffset)
			frame = sequence->destFrame;
		else if (state == NiControllerSequence::kState_EaseIn && sequence->offset > kUnsetOffset)
			frame = arms->timePassed + sequence->offset;
		else
			return false;
		float end = (std::max)(arms->timePassed, sequence->endTime);
		sequence->offset = frame - end;
		sequence->destFrame = kUnsetOffset;
		sequence->startTime = 0;
		sequence->state = NiControllerSequence::kState_Animating;
		Log("pipboy: seated open ends the arm blend (state %u, frame %.3f, clock %.3f to %.3f)",
			state, frame, arms->timePassed, end);
		return true;
	}

	//the first-person root is placed at the camera only on world frames, the menu freezes it where it stands
	static bool ArmCameraReady(PlayerCharacter* player, float& distance)
	{
		NiNode* root = player ? player->node1stPerson : nullptr;
		SceneGraph* scene = *(SceneGraph**)kSceneGraph;
		NiCamera* camera = scene ? scene->camera : nullptr;
		if (!root || !camera || (root->m_flags & 1)) return false;
		static NiFixedString markerName = NiFixedString::Intern("Camera1st");
		NiAVObject* marker = root->GetObjectByName(&markerName);
		if (!marker) return false;
		NiVector3& a = marker->m_transformWorld.translate;
		NiVector3& b = camera->m_transformWorld.translate;
		distance = std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
		return distance <= kArmInViewDistance && PipBoyRidePolicy::CameraAligned(camera->m_transformWorld.rotate.cr, marker->m_transformWorld.rotate.cr);
	}

	static bool Seated()
	{
		return PipBoyRideAccess::Enabled() && PipBoyRideAccess::PlayerSeated();
	}

	//a hit state makes the engine set the arm to the hit key time and open the menu at once
	static SInt32 __fastcall OpenWait(AnimData* arms, void*, UInt32 sequence)
	{
		SInt32 state = s_originalState(arms, sequence);
		static UInt32 waited = 0;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (state == kSequenceStateHit || !Seated() || !player || player->animData1stPerson != arms || !HoldsOwnPipBoyArm(arms)) {
			if (waited) Log("pipboy: seated open, native raise continued after %u frames", waited);
			waited = 0;
			return state;
		}
		float distance = -1.0f;
		bool cameraReady = ArmCameraReady(player, distance);
		if (!cameraReady || !SettleArm(arms)) {
			if (!waited || waited % 10 == 0) Log("pipboy: seated open waits for %s (marker %.1f)", cameraReady ? "arm blend" : "first-person camera", distance);
			++waited;
			return state;
		}
		Log("pipboy: seated open, arm raise skipped after %u frames (marker %.1f)", waited, distance);
		waited = 0;
		return kSequenceStateHit;
	}

	static SInt32 __fastcall ClosePop(void* ui, void*, SInt32 mode, UInt8 force)
	{
		SInt32 result = s_originalPop(ui, mode, force);
		if (result < 0 || !Seated()) return result;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		AnimData* arms = player ? player->animData1stPerson : nullptr;
		if (!HoldsOwnPipBoyArm(arms)) {
			const BSAnimGroupSequence* arm = PipBoyArm(arms);
			if (arm) Log("pipboy: seated close keeps the arm lower for %s", arm->sequenceName ? arm->sequenceName : "an unnamed clip");
			return result;
		}
		ThisCall(kResetSequence, arms, (UInt32)AnimData::kSequence_LeftArm, 0.0f);
		Log("pipboy: seated close, arm lower skipped");
		return result;
	}

	bool InstallHooks()
	{
		if (s_originalState) return true;
		if (*(UInt8*)kOpenWaitCall != 0xE8 || *(UInt8*)kClosePopCall != 0xE8) {
			Log("pipboy ride: native sites are not calls, hooks skipped");
			return false;
		}
		s_openWait.ReplaceCall(kOpenWaitCall, (UInt32)OpenWait);
		s_originalState = (SequenceStateFn)s_openWait.GetOverwrittenAddr();
		s_closePop.ReplaceCall(kClosePopCall, (UInt32)ClosePop);
		s_originalPop = (PopMenuFn)s_closePop.GetOverwrittenAddr();
		Log("pipboy ride: open and close hooks installed (chained %08X/%08X)",
			(UInt32)s_originalState, (UInt32)s_originalPop);
		return true;
	}
}
