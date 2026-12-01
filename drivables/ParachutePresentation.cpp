#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "ParachuteRuntime.h"
#include "ParachuteAccess.h"
#include "ParachutePresentation.h"
#include "ParachutePolicy.h"
#include "ParachuteLivery.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "HavokBodyApi.h"
#include "ActorAnimationApi.h"
#include "ActorVelocity.h"
#include "LivingMount.h"
#include "Log.h"
#include <cmath>
#include <algorithm>

namespace Drivables
{
	static UInt32 s_chuteModelRefs = 0;
	static const char* s_chuteModelPath = nullptr;
	static ChuteAnimOverrideFn s_chuteAnimOverride = nullptr;
	static bool s_chuteAnimBindTried = false;
	hkVector4 ChuteVelocity(bhkCharacterController* controller)
	{
		hkVector4 velocity = {};
		if (!controller) return velocity;
		//jip setactorvelocity writes the proxy; +0x4f0 is the controller mirror
		if (hkpCharacterProxy* proxy = (hkpCharacterProxy*)controller->refObject)
			velocity = proxy->velocity;
		else velocity = controller->velocity;
		return velocity;
	}

	NiNode* PlayerSceneRoot(PlayerCharacter* pc)
	{
		UInt8* rs = *(UInt8**)((UInt8*)pc + 0x64);
		return rs ? *(NiNode**)(rs + 0x14) : nullptr;
	}

	NiAVObject* FindCanopy(NiNode* root)
	{
		return root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)root, "DrvChuteCanopy") : nullptr;
	}

	static NiFloatInterpolator* ChuteWindRate(NiAVObject* root, const char* name)
	{
		if (!root) return nullptr;
		NiFixedString key = NiFixedString::Intern(name);
		NiAVObject* object = root->GetObjectByName(&key);
		if (!object || *(UInt32*)object != kVtbl_BSStripParticleSystem) return nullptr;
		NiTimeController* controller = object->m_controller;
		if (!controller || *(UInt32*)controller != kVtbl_NiPSysEmitterCtlr
			|| controller->target != object) return nullptr;
		NiInterpolator* interpolator = ((NiInterpController*)controller)->GetInterpolator(0);
		if (!interpolator || *(UInt32*)interpolator != kVtbl_NiFloatInterpolator) return nullptr;
		NiFloatInterpolator* rate = (NiFloatInterpolator*)interpolator;
		return rate->data ? nullptr : rate;
	}

	void UpdateChuteWind(NiAVObject* canopy, float speed)
	{
		float births = ParachutePolicy::CanopyWindBirths(speed);
		bool missing = false;
		const char* names[] = { "ChuteVapourL", "ChuteVapourR" };
		for (UInt32 i = 0; i < 2; i++) {
			NiFloatInterpolator* rate = ChuteWindRate(canopy, names[i]);
			if (rate) rate->value = births;
			else missing = true;
		}
		static int reported = -1;
		if ((int)missing != reported) {
			reported = missing;
			Log("chute: canopy wind %s", missing ? "missing particle contract" : "ready");
		}
	}

	static NiAVObject* LoadCanopyModel(void* loader, const char* path)
	{
		return loader ? ThisCall<NiAVObject*>(0x447080, loader,
			path, 0, 1, 0, 0, 0) : nullptr;
	}

	const char* ChuteModelPath()
	{
		return s_chuteModelPath ? s_chuteModelPath : ParachuteLivery::SelectModel();
	}

	//the canopy rides the player's scene root as a spliced child, the engine's own
	//actor update carries it, so it never trails the player the way a glued ref does.
	//0x447080 hands back the model cache's root (model+0xC) and interlocked-bumps the
	//model refcount, 0x445300 is the paired release, both proven in ida and darts
	void SpliceCanopy(PlayerCharacter* pc)
	{
		NiNode* root = PlayerSceneRoot(pc);
		if (!root || FindCanopy(root)) return;
		if (!s_chuteModelPath) s_chuteModelPath = ChuteModelPath();
		void* loader = *(void**)0x11C3B3C;
		NiAVObject* canopy = LoadCanopyModel(loader, s_chuteModelPath);
		if (!canopy && !s_chuteModelRefs && strcmp(s_chuteModelPath, kChutePath)) {
			Log("chute: livery model missing %s, using plain canopy", s_chuteModelPath);
			s_chuteModelPath = kChutePath;
			canopy = LoadCanopyModel(loader, s_chuteModelPath);
		}
		if (!canopy) { Log("chute: canopy model missing %s", s_chuteModelPath); return; }
		s_chuteModelRefs++;
		const char* name = canopy->GetName();
		if (!name || strcmp(name, "DrvChuteCanopy"))
			*(const char**)((UInt8*)canopy + 8) = ((const char*(__cdecl*)(const char*))
				kAddr_InternString)("DrvChuteCanopy");
		if (canopy->m_parent && canopy->m_parent != root)
			canopy->m_parent->RemoveObject(canopy);
		if (canopy->m_parent != root) root->AddObject(canopy, true);
		NiVector3 off = { 0, 0, 130.0f };	//harness at the shoulders, root sits at the feet
		((void(__thiscall*)(NiAVObject*, const NiVector3*))
			kAddr_NiNodeSetLocalTranslate)(canopy, &off);
		UpdateSceneObject((UInt8*)root);
	}

	void UnspliceCanopy()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		NiNode* root = pc ? PlayerSceneRoot(pc) : nullptr;
		NiAVObject* canopy = FindCanopy(root);
		if (canopy && canopy->m_parent) canopy->m_parent->RemoveObject(canopy);
		void* loader = *(void**)0x11C3B3C;
		while (loader && s_chuteModelRefs) {
			((void(__thiscall*)(void*, const char*, UInt8, UInt32))0x445300)(
				loader, s_chuteModelPath, 1, 1);
			s_chuteModelRefs--;
		}
		if (!s_chuteModelRefs) s_chuteModelPath = nullptr;
	}

	static const char* const kChuteFreefallKfs[] = {
		"characters\\_male\\idleanims\\drivables\\chute\\freefall\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\freefall\\JumpLoopForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\freefall\\JumpLoopBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\freefall\\JumpLoopLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\freefall\\JumpLoopRight.kf",
	};
	static const char* const kChuteOpenKfs[] = {
		"characters\\_male\\idleanims\\drivables\\chute\\open\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\open\\JumpLoopForward.kf",
	};
	static const char* const kChuteHangKfs[] = {
		"characters\\_male\\idleanims\\drivables\\chute\\hang\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\hang\\JumpLoopForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\hang\\JumpLoopBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\hang\\JumpLoopLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\hang\\JumpLoopRight.kf",
	};
	static const char* const kChuteCrouchKfs[] = {
		"characters\\_male\\idleanims\\drivables\\chute\\crouch\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crouch\\JumpLoopForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crouch\\JumpLoopBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crouch\\JumpLoopLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crouch\\JumpLoopRight.kf",
	};
	static const char* const kChuteFastKfs[] = {
		"characters\\_male\\idleanims\\drivables\\chute\\fast\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\fast\\JumpLoopForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\fast\\JumpLoopBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\fast\\JumpLoopLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\fast\\JumpLoopRight.kf",
	};
	static const char* const kChuteDiveInKfs[] = {
		"characters\\_male\\idleanims\\drivables\\chute\\divein\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\divein\\JumpLoopForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\divein\\JumpLoopBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\divein\\JumpLoopLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\divein\\JumpLoopRight.kf",
	};
	static const char* const kChuteDiveOutKfs[] = {
		"characters\\_male\\idleanims\\drivables\\chute\\diveout\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\diveout\\JumpLoopForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\diveout\\JumpLoopBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\diveout\\JumpLoopLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\diveout\\JumpLoopRight.kf",
	};
	static const char* const kChuteTumbleKfs[] = {
		"characters\\_male\\idleanims\\drivables\\chute\\tumble\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\tumble\\JumpLoopForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\tumble\\JumpLoopBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\tumble\\JumpLoopLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\tumble\\JumpLoopRight.kf",
	};

	static const char* const kChuteLandKfs[6][5] = {
		{ "characters\\_male\\idleanims\\drivables\\chute\\land1\\JumpLand.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land1\\JumpLandForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land1\\JumpLandBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land1\\JumpLandLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land1\\JumpLandRight.kf" },
		{ "characters\\_male\\idleanims\\drivables\\chute\\land2\\JumpLand.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land2\\JumpLandForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land2\\JumpLandBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land2\\JumpLandLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land2\\JumpLandRight.kf" },
		{ "characters\\_male\\idleanims\\drivables\\chute\\land3\\JumpLand.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land3\\JumpLandForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land3\\JumpLandBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land3\\JumpLandLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\land3\\JumpLandRight.kf" },
		{ "characters\\_male\\idleanims\\drivables\\chute\\crash1\\JumpLand.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash1\\JumpLandForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash1\\JumpLandBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash1\\JumpLandLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash1\\JumpLandRight.kf" },
		{ "characters\\_male\\idleanims\\drivables\\chute\\crash2\\JumpLand.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash2\\JumpLandForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash2\\JumpLandBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash2\\JumpLandLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash2\\JumpLandRight.kf" },
		{ "characters\\_male\\idleanims\\drivables\\chute\\crash3\\JumpLand.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash3\\JumpLandForward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash3\\JumpLandBackward.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash3\\JumpLandLeft.kf",
		"characters\\_male\\idleanims\\drivables\\chute\\crash3\\JumpLandRight.kf" },
	};
	void ChuteAnimFiles(UInt32 set, const char* const** kfs, UInt32* count)
	{
		switch (set) {
		case kChuteAnimFreefall: *kfs = kChuteFreefallKfs; *count = 5; break;
		case kChuteAnimOpen: *kfs = kChuteOpenKfs; *count = 2; break;
		case kChuteAnimHang: *kfs = kChuteHangKfs; *count = 5; break;
		case kChuteAnimCrouch: *kfs = kChuteCrouchKfs; *count = 5; break;
		case kChuteAnimFreefallFast: *kfs = kChuteFastKfs; *count = 5; break;
		case kChuteAnimDiveIn: *kfs = kChuteDiveInKfs; *count = 5; break;
		case kChuteAnimDiveOut: *kfs = kChuteDiveOutKfs; *count = 5; break;
		case kChuteAnimTumble: *kfs = kChuteTumbleKfs; *count = 5; break;
		default: *kfs = nullptr; *count = 0; break;
		}
	}

	void BindChuteAnimations()
	{
		if (!s_chuteAnimBindTried) {
			s_chuteAnimBindTried = true;
			if (HMODULE knvse = GetModuleHandleA("kNVSE.dll"))
				s_chuteAnimOverride = (ChuteAnimOverrideFn)GetProcAddress(
					knvse, "PluginOverrideFormAnimation");
			Log("chute: knvse override %s", s_chuteAnimOverride ? "bound" : "unavailable");
		}
	}

	bool IsChuteLoopGroup(UInt32 group)
	{
		return group == LivingMount::kJumpLoopGroup
			|| group == LivingMount::kJumpLoopForwardGroup
			|| group == LivingMount::kJumpLoopBackwardGroup
			|| group == LivingMount::kJumpLoopLeftGroup
			|| group == LivingMount::kJumpLoopRightGroup;
	}

	ChuteAnimOverrideFn GetChuteAnimOverride() { return s_chuteAnimOverride; }
	const char* const* ChuteLandFiles(UInt32 variant) { return kChuteLandKfs[variant]; }
}
