#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "drivables/HorseGunPose.h"
#include "drivables/HorseGunPosePolicy.h"
#include "drivables/HorseMount.h"
#include "drivables/LivingMount.h"
#include "drivables/Log.h"
#include "drivables/RiderArmIK.h"
#include "drivables/SceneApi.h"
#include "dynamics/RiderIK.h"
#include <cfloat>
#include <cmath>
#include <cstring>

namespace Drivables
{
	bool CameraAimRay(NiVector3& origin, NiVector3& direction);
}

namespace HorseGunPose
{
	constexpr UInt32 kBoneCount = 43;
	constexpr UInt32 kTorsoBoneCount = 5;
	constexpr UInt32 kSectorCount = HorseGunPosePolicy::kSectorCount;
	constexpr UInt32 kLeftClavicleBone = 5;
	constexpr UInt32 kLeftUpperArmBone = 6;
	constexpr UInt32 kLeftForearmBone = 7;
	constexpr UInt32 kLeftHandBone = 8;
	constexpr UInt32 kLeftDigitFirst = 9;
	constexpr UInt32 kLeftDigitLast = 23;
	constexpr UInt32 kRightClavicleBone = 24;
	constexpr UInt32 kRightUpperArmBone = 25;
	constexpr UInt32 kRightForearmBone = 26;
	constexpr UInt32 kRightHandBone = 27;
	constexpr UInt32 kRightDigitFirst = 28;
	constexpr UInt64 kFullBoneMask = (1ULL << kBoneCount) - 1;
	constexpr UInt64 kTorsoMask = (1ULL << kTorsoBoneCount) - 1;
	constexpr UInt64 kRightArmMask = ((1ULL << (kBoneCount - kRightClavicleBone)) - 1)
		<< kRightClavicleBone;
	constexpr UInt64 kPistolHorseMask = kTorsoMask | kRightArmMask;
	constexpr float kPoseEase = 0.18f;
	constexpr float kFireLength = 0.266667f;
	constexpr float kReloadLength = 3.0f;
	static const char* const kBoneNames[kBoneCount] = {
		"Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2", "Bip01 Neck1", "Bip01 Head",
		"Bip01 L Clavicle", "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand",
		"Bip01 L Thumb1", "Bip01 L Thumb11", "Bip01 L Thumb12",
		"Bip01 L Finger1", "Bip01 L Finger11", "Bip01 L Finger12",
		"Bip01 L Finger2", "Bip01 L Finger21", "Bip01 L Finger22",
		"Bip01 L Finger3", "Bip01 L Finger31", "Bip01 L Finger32",
		"Bip01 L Finger4", "Bip01 L Finger41", "Bip01 L Finger42",
		"Bip01 R Clavicle", "Bip01 R UpperArm", "Bip01 R Forearm", "Bip01 R Hand",
		"Bip01 R Thumb1", "Bip01 R Thumb11", "Bip01 R Thumb12",
		"Bip01 R Finger1", "Bip01 R Finger11", "Bip01 R Finger12",
		"Bip01 R Finger2", "Bip01 R Finger21", "Bip01 R Finger22",
		"Bip01 R Finger3", "Bip01 R Finger31", "Bip01 R Finger32",
		"Bip01 R Finger4", "Bip01 R Finger41", "Bip01 R Finger42"
	};
	static const char* const kSectorNames[kSectorCount] = {
		"back-right", "right", "forward", "left", "back-left"
	};

	struct Clip
	{
		const char* path;
		UInt64 boneMask = kFullBoneMask;
		KFModel* model = nullptr;
		NiControllerSequence* sequence = nullptr;
		NiTransformInterpolator* tracks[kBoneCount] = {};
	};

	struct WeaponIdentity
	{
		NiNode* root = nullptr;
		BipedAnim* biped = nullptr;
		AnimData* animData = nullptr;
		NiNode* weaponBone = nullptr;
		NiAVObject* model = nullptr;
	};

	struct NativeClip
	{
		const char* path;
		KFModel* model = nullptr;
		NiControllerSequence* sequence = nullptr;
		NiInterpolator* tracks[kBoneCount] = {};
		NiInterpolator* weaponTrack = nullptr;
	};

	struct AnimGraph
	{
		BipedAnim* biped = nullptr;
		AnimData* animData = nullptr;
	};

	static Clip s_aim[kSectorCount] = {
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\aim_back_right.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\aim_right.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\aim_forward.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\aim_left.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\aim_back_left.kf" }
	};
	static Clip s_fire[kSectorCount] = {
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\fire_back_right.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\fire_right.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\fire_forward.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\fire_left.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\fire_back_left.kf" }
	};
	static Clip s_reload = {
		"characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\reload.kf"
	};
	static Clip s_rifleAim[kSectorCount] = {
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\rifle_aim_back_right.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\rifle_aim_right.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\rifle_aim_forward.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\rifle_aim_left.kf" },
		{ "characters\\_male\\idleanims\\drivables\\horse_pack\\gun\\rifle_aim_back_left.kf" }
	};
	static Clip s_rightArmAim[kSectorCount] = {
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\aim_back_right.kf", kRightArmMask },
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\aim_right.kf", kRightArmMask },
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\aim_forward.kf", kRightArmMask },
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\aim_left.kf", kRightArmMask },
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\aim_back_left.kf", kRightArmMask }
	};
	static Clip s_rightArmFire[kSectorCount] = {
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\fire_back_right.kf", kRightArmMask },
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\fire_right.kf", kRightArmMask },
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\fire_forward.kf", kRightArmMask },
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\fire_left.kf", kRightArmMask },
		{ "characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\fire_back_left.kf", kRightArmMask }
	};
	static Clip s_rightArmReload = {
		"characters\\_male\\idleanims\\drivables\\bicycle_pack\\gun\\reload.kf",
		kRightArmMask
	};
	static NativeClip s_nativeRifleAim[2] = {
		{ "characters\\_male\\2hraim.kf" },
		{ "characters\\_male\\2haaim.kf" }
	};
	static NativeClip s_nativeRifleGrip[2][3] = {
		{
			{ "characters\\_male\\2hrhandgrip1_railwayrifle.kf" },
			{ "characters\\_male\\2hrhandgrip2_bbgun.kf" },
			{ "characters\\_male\\2hrhandgrip3_combatshotgun.kf" }
		},
		{
			{ "characters\\_male\\2hahandgrip1_plasmarifle.kf" },
			{ "characters\\_male\\2hahandgrip2_22smg.kf" },
			{ nullptr }
		}
	};
	static NiNode* s_root = nullptr;
	static NiAVObject* s_spine = nullptr;
	static NiAVObject* s_nodes[kBoneCount] = {};
	static bool s_loadAttempted = false;
	static bool s_pistolLoaded = false;
	static bool s_rifleLoaded = false;
	static bool s_rightArmLoadAttempted = false;
	static bool s_rightArmLoaded = false;
	static RiderMode s_mode = kRiderNone;
	static float s_facingYaw = 0;
	static bool s_facingValid = false;
	static bool s_active = false;
	static bool s_rifle = false;
	static bool s_rifleAutomatic = false;
	static bool s_aimSuppressed = false;
	static UInt8 s_rifleHandGrip = TESObjectWEAP::eHandGrip_Default;
	static bool s_firing = false;
	static bool s_reloading = false;
	static bool s_nativeReload = false;
	static bool s_reloadActionHandled = false;
	static bool s_appliedLogged = false;
	static bool s_sampleFailureLogged = false;
	static bool s_gripReadyLogged = false;
	static bool s_gripFailureLogged = false;
	static UInt8 s_gripRetryFrames = 0;
	static bool s_supportGripValid = false;
	static bool s_supportGripLogged = false;
	static bool s_supportGripFailureLogged = false;
	static NiVector3 s_supportGripPosition = {};
	static NiMatrix33 s_supportGripRotation = {};
	static bool s_nativeReloadLogged = false;
	static bool s_nativeReloadFailureLogged = false;
	static bool s_wantsFailureLogged = false;
	static bool s_forcedDrawn = false;
	static bool s_switchYielded = false;
	static bool s_forceDelay = false;
	static bool s_lastThirdPerson = false;
	static UInt32 s_weaponID = 0;
	static UInt32 s_forcedWeaponID = 0;
	static UInt32 s_sectorLogCount = 0;
	static UInt32 s_forceAttempts = 0;
	static UInt32 s_forceRetryFrames = 0;
	static SInt32 s_lastSector = -1;
	static float s_fireTime = 0;
	static float s_reloadTime = 0;
	static float s_lastPoseYaw = 0;
	static bool s_lastPoseYawValid = false;
	//the pose's yaw steps once for each update, however often the pose is applied in the frame
	static float s_poseDt = 0;
	static bool s_poseStep = false;
	static float s_poseBlend = 0;
	static NiNode* s_forcedRoot = nullptr;
	static BipedAnim* s_forcedBiped = nullptr;
	static AnimData* s_forcedAnimData = nullptr;
	static NiNode* s_forcedWeaponBone = nullptr;
	static NiAVObject* s_forcedModel = nullptr;
	static NiAVObject* s_forcedRightHand = nullptr;
	static UInt32 s_attemptWeaponID = 0;
	static WeaponIdentity s_attemptIdentity;

	static bool UsesRightArmClips(RiderMode mode)
	{
		return mode == kRiderBicycle || mode == kRiderDeck
			|| mode == kRiderUnicycle || mode == kRiderMotorcycle
			|| mode == kRiderWheelchair || mode == kRiderHopper
			|| mode == kRiderPogo || mode == kRiderHoverBike;
	}

	static int BoneIndex(const char* name)
	{
		if (!name) return -1;
		for (UInt32 i = 0; i < kBoneCount; ++i)
			if (!strcmp(name, kBoneNames[i])) return (int)i;
		return -1;
	}

	static bool DescendsFrom(NiAVObject* object, NiAVObject* ancestor)
	{
		//the engine exposes parent links but no ancestry query
		for (UInt32 depth = 0; object && depth < 32; ++depth) {
			if (object == ancestor) return true;
			object = object->m_parent;
		}
		return false;
	}

	static NiAVObject* FindNode(NiNode* root, const char* name)
	{
		return root && name ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			Drivables::kAddr_GetObjectByName)((UInt8*)root, name) : nullptr;
	}

	static bool SameIdentity(const WeaponIdentity& first, const WeaponIdentity& second)
	{
		return first.root == second.root && first.biped == second.biped
			&& first.animData == second.animData
			&& first.weaponBone == second.weaponBone && first.model == second.model;
	}

	static void ResetForceAttempts()
	{
		s_attemptWeaponID = 0;
		s_attemptIdentity = WeaponIdentity();
		s_forceAttempts = 0;
		s_forceRetryFrames = 0;
	}

	static UInt32 BoneMaskCount(UInt64 mask)
	{
		UInt32 count = 0;
		while (mask) {
			count += (UInt32)(mask & 1);
			mask >>= 1;
		}
		return count;
	}

	static bool LoadClip(Clip& clip)
	{
		memset(clip.tracks, 0, sizeof(clip.tracks));
		ModelLoader* loader = ModelLoader::GetSingleton();
		clip.model = loader ? loader->LoadKFModel(clip.path) : nullptr;
		clip.sequence = clip.model ? clip.model->controllerSequence : nullptr;
		NiControllerSequence* sequence = clip.sequence;
		if (!sequence || sequence->numControlledBlocks != BoneMaskCount(clip.boneMask)
			|| !sequence->controlledBlocks || !sequence->idTags) {
			Log("horse gun: invalid clip %s", clip.path);
			clip.model = nullptr;
			clip.sequence = nullptr;
			return false;
		}
		bool seen[kBoneCount] = {};
		for (UInt32 i = 0; i < sequence->numControlledBlocks; ++i) {
			NiControllerSequence::IDTag* tag = &sequence->idTags[i];
			const char* name = tag ? tag->m_kAVObjectName.Get() : nullptr;
			int index = BoneIndex(name);
			NiInterpolator* interpolator = sequence->controlledBlocks[i].interpolator;
			if (index < 0 || !(clip.boneMask & (1ULL << index)) || seen[index] || !interpolator
				|| *(UInt32*)interpolator != kVtbl_NiTransformInterpolator) {
				Log("horse gun: unsafe control %s in %s", name ? name : "?", clip.path);
				clip.model = nullptr;
				clip.sequence = nullptr;
				memset(clip.tracks, 0, sizeof(clip.tracks));
				return false;
			}
			seen[index] = true;
			clip.tracks[index] = (NiTransformInterpolator*)interpolator;
		}
		for (UInt32 i = 0; i < kBoneCount; ++i) {
			if ((clip.boneMask & (1ULL << i)) && !seen[i]) {
				Log("horse gun: clip %s lacks %s", clip.path, kBoneNames[i]);
				clip.model = nullptr;
				clip.sequence = nullptr;
				memset(clip.tracks, 0, sizeof(clip.tracks));
				return false;
			}
		}
		return true;
	}

	static bool LoadNativeTracks(NativeClip& clip, UInt32 first, UInt32 last,
		UInt32 secondFirst = kBoneCount, UInt32 secondLast = kBoneCount,
		bool requireWeapon = false)
	{
		if (!clip.path) return true;
		memset(clip.tracks, 0, sizeof(clip.tracks));
		clip.weaponTrack = nullptr;
		ModelLoader* loader = ModelLoader::GetSingleton();
		clip.model = loader ? loader->LoadKFModel(clip.path) : nullptr;
		clip.sequence = clip.model ? clip.model->controllerSequence : nullptr;
		NiControllerSequence* sequence = clip.sequence;
		if (!sequence || !sequence->controlledBlocks || !sequence->idTags
			|| sequence->numControlledBlocks > 256) {
			Log("horse gun: invalid native rifle clip %s", clip.path);
			return false;
		}
		for (UInt32 i = 0; i < sequence->numControlledBlocks; ++i) {
			const char* name = sequence->idTags[i].m_kAVObjectName.Get();
			if (name && !strcmp(name, "Weapon")) {
				if (!clip.weaponTrack)
					clip.weaponTrack = sequence->controlledBlocks[i].interpolator;
				continue;
			}
			int bone = BoneIndex(name);
			bool wanted = bone >= (int)first && bone <= (int)last;
			if (secondFirst < kBoneCount)
				wanted = wanted || (bone >= (int)secondFirst && bone <= (int)secondLast);
			if (!wanted || clip.tracks[bone]) continue;
			clip.tracks[bone] = sequence->controlledBlocks[i].interpolator;
		}
		for (UInt32 i = first; i <= last; ++i) {
			if (!clip.tracks[i]) {
				Log("horse gun: native rifle clip %s lacks %s", clip.path, kBoneNames[i]);
				return false;
			}
		}
		if (secondFirst < kBoneCount) {
			for (UInt32 i = secondFirst; i <= secondLast; ++i) {
				if (!clip.tracks[i]) {
					Log("horse gun: native rifle clip %s lacks %s", clip.path, kBoneNames[i]);
					return false;
				}
			}
		}
		if (requireWeapon && !clip.weaponTrack) {
			Log("horse gun: native rifle clip %s lacks Weapon", clip.path);
			return false;
		}
		return true;
	}

	static bool EnsureLoaded(bool rifle)
	{
		if (UsesRightArmClips(s_mode)) {
			if (!s_rightArmLoadAttempted) {
				s_rightArmLoadAttempted = true;
				s_rightArmLoaded = true;
				for (UInt32 i = 0; i < kSectorCount; ++i) {
					if (!LoadClip(s_rightArmAim[i])) s_rightArmLoaded = false;
					if (!LoadClip(s_rightArmFire[i])) s_rightArmLoaded = false;
				}
				if (!LoadClip(s_rightArmReload)) s_rightArmLoaded = false;
				Log("horse gun: right-arm pistol aim, recoil and reload clips %s",
					s_rightArmLoaded ? "ready" : "unavailable");
			}
			return !rifle && s_rightArmLoaded;
		}
		if (s_mode != kRiderHorse) return false;
		if (s_loadAttempted) return rifle ? s_rifleLoaded : s_pistolLoaded;
		s_loadAttempted = true;
		s_pistolLoaded = true;
		s_rifleLoaded = true;
		for (UInt32 i = 0; i < kSectorCount; ++i) {
			if (!LoadClip(s_aim[i])) s_pistolLoaded = false;
			if (!LoadClip(s_fire[i])) s_pistolLoaded = false;
			if (!LoadClip(s_rifleAim[i])) s_rifleLoaded = false;
		}
		for (UInt32 i = 0; i < 2; ++i) {
			if (!LoadNativeTracks(s_nativeRifleAim[i], kLeftClavicleBone, kLeftDigitLast,
				kRightClavicleBone, kBoneCount - 1, true))
				s_rifleLoaded = false;
			for (UInt32 grip = 0; grip < 3; ++grip) {
				NativeClip& clip = s_nativeRifleGrip[i][grip];
				if (!LoadNativeTracks(clip, kLeftDigitFirst, kLeftDigitLast)) {
					clip.model = nullptr;
					clip.sequence = nullptr;
					memset(clip.tracks, 0, sizeof(clip.tracks));
					clip.weaponTrack = nullptr;
				}
			}
		}
		if (!LoadClip(s_reload)) s_pistolLoaded = false;
		Log("horse gun: HAP pistol aim, recoil and reload clips %s",
			s_pistolLoaded ? "ready" : "unavailable");
		Log("horse gun: HAP rifle upper body and native grip clips %s",
			s_rifleLoaded ? "ready" : "unavailable");
		return rifle ? s_rifleLoaded : s_pistolLoaded;
	}

	static bool IsRifleWeapon(const TESObjectWEAP* weapon)
	{
		if (!weapon) return false;
		UInt8 type = weapon->eWeaponType;
		return type == TESObjectWEAP::kWeapType_TwoHandRifle
			|| type == TESObjectWEAP::kWeapType_TwoHandAutomatic
			|| type == TESObjectWEAP::kWeapType_TwoHandRifleEnergy;
	}

	static bool IsReloadAction(SInt16 action)
	{
		return action == kAnimAction_Reload || action == kAnimAction_ReloadLoopStart
			|| action == kAnimAction_ReloadLoopEnd || action == kAnimAction_ReloadLoop;
	}

	bool SupportsWeapon(const TESObjectWEAP* weapon)
	{
		if (!weapon) return false;
		UInt8 type = weapon->eWeaponType;
		return type == TESObjectWEAP::kWeapType_OneHandPistol
			|| type == TESObjectWEAP::kWeapType_OneHandPistolEnergy
			|| IsRifleWeapon(weapon);
	}

	static bool ReadWeaponIdentity(PlayerCharacter* pc, UInt32 weaponID,
		WeaponIdentity& identity)
	{
		if (!pc || pc != PlayerCharacter::GetSingleton() || !weaponID) return false;
		BaseProcess* process = pc->baseProcess;
		BipedAnim* biped = pc->bipedAnims;
		AnimData* animData = process ? process->GetAnimData() : nullptr;
		ContChangesEntry* entry = process ? process->GetWeaponInfo() : nullptr;
		NiNode* root = pc->GetRefNiNode();
		if (!process || !biped || !biped->bip01 || !animData || !animData->nSceneRoot
			|| animData == pc->animData1stPerson || !root || !entry || !entry->type
			|| entry->type->typeID != kFormType_TESObjectWEAP
			|| entry->type->refID != weaponID) return false;
		BipedAnim::OptionalBone& optional = biped->bones[BipedAnim::kOptionalBone_Weapon];
		BipedAnim::Data& slot = biped->slotData[BipedAnim::kSlot_Weapon];
		if (!optional.exists || !optional.bone || slot.item != entry->type || !slot.object)
			return false;
		identity.root = root;
		identity.biped = biped;
		identity.animData = animData;
		identity.weaponBone = optional.bone;
		identity.model = slot.object;
		return true;
	}

	static void ClearForcedIdentity()
	{
		s_forcedDrawn = false;
		s_forcedWeaponID = 0;
		s_forcedRoot = nullptr;
		s_forcedBiped = nullptr;
		s_forcedAnimData = nullptr;
		s_forcedWeaponBone = nullptr;
		s_forcedModel = nullptr;
		s_forcedRightHand = nullptr;
		s_supportGripValid = false;
		s_supportGripLogged = false;
		s_supportGripFailureLogged = false;
	}

	static bool ForcedIdentityMatches(PlayerCharacter* pc, UInt32 weaponID)
	{
		if (!s_forcedDrawn || weaponID != s_forcedWeaponID) return false;
		BaseProcess* process = pc ? pc->baseProcess : nullptr;
		if (!process || !process->IsWeaponOut() || !s_forcedRightHand) return false;
		WeaponIdentity identity;
		return ReadWeaponIdentity(pc, weaponID, identity)
			&& identity.root == s_forcedRoot && identity.biped == s_forcedBiped
			&& identity.animData == s_forcedAnimData
			&& identity.weaponBone == s_forcedWeaponBone
			&& identity.model == s_forcedModel
			&& FindNode(identity.root, "Bip01 R Hand") == s_forcedRightHand
			&& DescendsFrom(identity.weaponBone, s_forcedRightHand)
			&& DescendsFrom(identity.model, identity.weaponBone);
	}

	static bool GraphUsable(BipedAnim* biped, AnimData* animData)
	{
		return biped && biped->bip01 && animData && animData->nSceneRoot;
	}

	static bool SameGraph(const AnimGraph& first, const AnimGraph& second)
	{
		return first.biped == second.biped && first.animData == second.animData;
	}

	static bool YieldNativeWeapon(PlayerCharacter* pc, const char* reason, bool log)
	{
		BaseProcess* process = pc ? pc->baseProcess : nullptr;
		if (process) {
			pc->SetWantsWeaponOut(false);
			if (process->GetWantsWeaponOut()) process->SetWantsWeaponOut(false);
			AnimGraph setterGraph = { pc->GetBipedAnim(), pc->GetAnimData() };
			bool wasOut = process->IsWeaponOut();
			if (wasOut) process->SetWeaponOut(pc, false);
			AnimGraph graphs[3] = {
				{ pc->GetBipedAnim(), pc->GetAnimData() },
				{ pc->bipedAnims, process->GetAnimData() },
				{ pc->bipedAnims1stPerson, pc->animData1stPerson }
			};
			for (UInt32 i = 0; i < 3; ++i) {
				AnimGraph& graph = graphs[i];
				if (!GraphUsable(graph.biped, graph.animData)
					|| (wasOut && SameGraph(graph, setterGraph))) continue;
				bool handled = false;
				for (UInt32 prior = 0; prior < i; ++prior)
					if (SameGraph(graph, graphs[prior])) handled = true;
				if (!handled) process->Unk_73(false, graph.biped, graph.animData, pc);
			}
			process->SetProjectileNode(nullptr);
			if (process->GetWantsWeaponOut()) {
				if (!s_wantsFailureLogged) {
					s_wantsFailureLogged = true;
					Log("horse gun: native weapon intent refused release");
				}
				return false;
			}
		}
		if (log) Log("horse gun: native weapon yielded (%s)", reason ? reason : "reset");
		return true;
	}

	static bool ReleaseForcedWeapon(PlayerCharacter* pc, const char* reason)
	{
		if (!s_forcedDrawn) return true;
		if (!YieldNativeWeapon(pc, reason, true)) return false;
		ClearForcedIdentity();
		return true;
	}

	bool WeaponChangeQueued(const BaseProcess* process)
	{
		if (!process || process->processLevel > 1) return false;
		const auto* queue = static_cast<const MiddleHighProcess*>(process)->queuedEquipList;
		//isitemqueued requires a specific item and direction
		for (auto* node = queue ? queue->Head() : nullptr; node && node->data; node = node->next) {
			const auto* item = node->data->itemForm;
			if (item && item->typeID == kFormType_TESObjectWEAP) return true;
		}
		return false;
	}

	static bool ForceNativeWeapon(PlayerCharacter* pc, UInt32 weaponID)
	{
		BaseProcess* process = pc ? pc->baseProcess : nullptr;
		if (!process || WeaponChangeQueued(process)) return false;
		WeaponIdentity identity;
		if (!ReadWeaponIdentity(pc, weaponID, identity)) return false;
		if (weaponID != s_attemptWeaponID || !SameIdentity(identity, s_attemptIdentity)) {
			s_attemptWeaponID = weaponID;
			s_attemptIdentity = identity;
			s_forceAttempts = 0;
			s_forceRetryFrames = 0;
		}
		if (s_forceAttempts >= 3) return false;
		++s_forceAttempts;
		pc->SetWantsWeaponOut(true);
		if (!process->GetWantsWeaponOut()) process->SetWantsWeaponOut(true);
		if (!process->GetWantsWeaponOut()) {
			if (!s_wantsFailureLogged) {
				s_wantsFailureLogged = true;
				Log("horse gun: native weapon intent refused draw");
			}
			return false;
		}
		s_wantsFailureLogged = false;
		process->SetWeaponOut(pc, true);
		WeaponIdentity liveThird;
		if (!ReadWeaponIdentity(pc, weaponID, liveThird)) {
			YieldNativeWeapon(pc, "draw failed", false);
			s_forceRetryFrames = 6;
			return false;
		}
		process->Unk_73(true, liveThird.biped, liveThird.animData, pc);
		AnimGraph graphs[2] = {
			{ pc->bipedAnims1stPerson, pc->animData1stPerson },
			{ pc->GetBipedAnim(), pc->GetAnimData() }
		};
		AnimGraph thirdGraph = { liveThird.biped, liveThird.animData };
		for (UInt32 i = 0; i < 2; ++i) {
			AnimGraph& graph = graphs[i];
			if (!GraphUsable(graph.biped, graph.animData)
				|| SameGraph(graph, thirdGraph)) continue;
			if (i && SameGraph(graph, graphs[0])) continue;
			process->Unk_73(true, graph.biped, graph.animData, pc);
		}
		process->SetProjectileNode(nullptr);
		WeaponIdentity drawnIdentity;
		bool identityStable = ReadWeaponIdentity(pc, weaponID, drawnIdentity)
			&& SameIdentity(liveThird, drawnIdentity);
		NiAVObject* rightHand = identityStable
			? FindNode(drawnIdentity.root, "Bip01 R Hand") : nullptr;
		if (!rightHand || !DescendsFrom(drawnIdentity.weaponBone, rightHand)
			|| !DescendsFrom(drawnIdentity.model, drawnIdentity.weaponBone)) {
			Log("horse gun: native draw failed hierarchy proof, attempt %u/3",
				s_forceAttempts);
			YieldNativeWeapon(pc, "draw failed", false);
			s_forceRetryFrames = 6;
			return false;
		}
		s_forcedDrawn = true;
		s_forcedWeaponID = weaponID;
		s_forcedRoot = drawnIdentity.root;
		s_forcedBiped = drawnIdentity.biped;
		s_forcedAnimData = drawnIdentity.animData;
		s_forcedWeaponBone = drawnIdentity.weaponBone;
		s_forcedModel = drawnIdentity.model;
		s_forcedRightHand = rightHand;
		s_gripRetryFrames = 0;
		s_supportGripValid = false;
		Log("horse gun: native weapon %08X drawn root %p bone %p model %p",
			weaponID, drawnIdentity.root, drawnIdentity.weaponBone, drawnIdentity.model);
		return true;
	}

	static void ResetClip(Clip& clip)
	{
		if (!clip.sequence) return;
		for (UInt32 bone = 0; bone < kBoneCount; ++bone) {
			if (!(clip.boneMask & (1ULL << bone))) continue;
			NiTransformInterpolator* interpolator = clip.tracks[bone];
			if (!interpolator) continue;
			interpolator->flt08 = -FLT_MAX;
			interpolator->lastTransIdx = 0;
			interpolator->lastRotIdx = 0;
			interpolator->lastScaleIdx = 0;
		}
	}

	static void ResetFireClips()
	{
		bool rightArm = UsesRightArmClips(s_mode);
		Clip* clips = rightArm ? s_rightArmFire : s_fire;
		if (rightArm ? !s_rightArmLoaded : !s_pistolLoaded) return;
		for (UInt32 sector = 0; sector < kSectorCount; ++sector)
			ResetClip(clips[sector]);
	}

	static void StartFire()
	{
		if (s_reloading) return;
		s_firing = true;
		s_fireTime = 0;
		if (!s_rifle) ResetFireClips();
	}

	static void StartReload()
	{
		s_firing = false;
		s_fireTime = 0;
		s_reloading = true;
		s_nativeReload = false;
		s_reloadTime = 0;
		ResetClip(UsesRightArmClips(s_mode) ? s_rightArmReload : s_reload);
		Log("horse gun: mounted reload pose started");
	}

	static void ClearRuntime()
	{
		s_root = nullptr;
		s_spine = nullptr;
		memset(s_nodes, 0, sizeof(s_nodes));
		s_active = false;
		s_rifle = false;
		s_rifleAutomatic = false;
		s_aimSuppressed = false;
		s_rifleHandGrip = TESObjectWEAP::eHandGrip_Default;
		s_firing = false;
		s_reloading = false;
		s_nativeReload = false;
		s_reloadActionHandled = false;
		s_appliedLogged = false;
		s_sampleFailureLogged = false;
		s_gripReadyLogged = false;
		s_gripFailureLogged = false;
		s_gripRetryFrames = 0;
		s_supportGripValid = false;
		s_supportGripLogged = false;
		s_supportGripFailureLogged = false;
		s_nativeReloadLogged = false;
		s_nativeReloadFailureLogged = false;
		s_wantsFailureLogged = false;
		s_switchYielded = false;
		s_forceDelay = false;
		s_lastThirdPerson = false;
		s_weaponID = 0;
		s_fireTime = 0;
		s_reloadTime = 0;
		s_lastPoseYaw = 0;
		s_lastPoseYawValid = false;
		s_mode = kRiderNone;
		s_facingYaw = 0;
		s_facingValid = false;
		s_lastSector = -1;
		s_sectorLogCount = 0;
		s_poseBlend = 0;
		ClearForcedIdentity();
		ResetForceAttempts();
	}

	void Reset()
	{
		ClearRuntime();
	}

	void End(PlayerCharacter* pc)
	{
		s_active = false;
		s_firing = false;
		s_reloading = false;
		s_nativeReload = false;
		s_reloadTime = 0;
		//a held release keeps its retry, the posed nodes are found again
		s_root = nullptr;
		s_spine = nullptr;
		memset(s_nodes, 0, sizeof(s_nodes));
		if (ReleaseForcedWeapon(pc, "end")) ClearRuntime();
	}

	void Update(PlayerCharacter* pc, UInt32 weaponID, bool switchPending, float dt,
		bool suppressAim, RiderMode mode, float facingYaw, bool facingValid)
	{
		s_poseDt = dt;
		s_poseStep = true;
		BaseProcess* process = pc ? pc->baseProcess : nullptr;
		if (!pc || !process) {
			Reset();
			return;
		}
		if (mode != s_mode) {
			if (s_forcedDrawn && !ReleaseForcedWeapon(pc, "rider changed")) {
				s_active = false;
				return;
			}
			ClearRuntime();
			s_mode = mode;
		}
		s_facingYaw = facingYaw;
		s_facingValid = facingValid && std::isfinite(facingYaw);
		s_aimSuppressed = suppressAim;
		if (s_aimSuppressed) {
			s_firing = false;
			s_fireTime = 0;
		}
		bool mounted = UsesRightArmClips(s_mode)
			|| (s_mode == kRiderHorse && HorseMount::Active());
		bool thirdPerson = pc->IsThirdPerson();
		if (thirdPerson != s_lastThirdPerson) {
			process->SetProjectileNode(nullptr);
			s_gripRetryFrames = 0;
			s_supportGripValid = false;
			s_supportGripLogged = false;
			s_supportGripFailureLogged = false;
			if (s_forcedDrawn) {
				BipedAnim* currentBiped = pc->GetBipedAnim();
				AnimData* currentAnimData = pc->GetAnimData();
				if (GraphUsable(currentBiped, currentAnimData)
					&& (currentBiped != s_forcedBiped
						|| currentAnimData != s_forcedAnimData))
					process->Unk_73(true, currentBiped, currentAnimData, pc);
			}
		}
		s_lastThirdPerson = thirdPerson;
		if (mounted && switchPending) {
			if (!s_switchYielded) {
				bool yielded = s_forcedDrawn
					? ReleaseForcedWeapon(pc, "weapon switch")
					: YieldNativeWeapon(pc, "weapon switch", true);
				if (!yielded) {
					s_active = false;
					s_firing = false;
					s_reloading = false;
					s_fireTime = 0;
					s_reloadTime = 0;
					return;
				}
				ResetForceAttempts();
				s_switchYielded = true;
			}
			s_active = false;
			s_firing = false;
			s_reloading = false;
			s_reloadActionHandled = false;
			s_fireTime = 0;
			s_reloadTime = 0;
			return;
		}
		if (s_switchYielded) {
			s_switchYielded = false;
			s_forceDelay = true;
		}
		bool owns = mounted && weaponID != 0;
		if (!owns) {
			if (!ReleaseForcedWeapon(pc, mounted ? "holster" : "dismount")) {
				s_active = false;
				s_firing = false;
				s_reloading = false;
				s_fireTime = 0;
				s_reloadTime = 0;
				return;
			}
			s_active = false;
			s_firing = false;
			s_reloading = false;
			s_reloadActionHandled = false;
			s_fireTime = 0;
			s_reloadTime = 0;
			s_weaponID = 0;
			s_rifle = false;
			s_rifleAutomatic = false;
			s_rifleHandGrip = TESObjectWEAP::eHandGrip_Default;
			ResetForceAttempts();
			return;
		}
		ContChangesEntry* weaponEntry = process->GetWeaponInfo();
		TESObjectWEAP* weapon = weaponEntry && weaponEntry->type
			&& weaponEntry->type->typeID == kFormType_TESObjectWEAP
			&& weaponEntry->type->refID == weaponID
			? (TESObjectWEAP*)weaponEntry->type : nullptr;
		bool rifleWeapon = IsRifleWeapon(weapon);
		bool rifleAutomatic = weapon
			&& weapon->eWeaponType == TESObjectWEAP::kWeapType_TwoHandAutomatic;
		if (weaponID != s_weaponID) {
			if (s_forcedDrawn) {
				if (!ReleaseForcedWeapon(pc, "weapon changed")) {
					s_active = false;
					s_firing = false;
					s_reloading = false;
					s_fireTime = 0;
					s_reloadTime = 0;
					return;
				}
				s_forceDelay = true;
			}
			s_firing = false;
			s_reloading = false;
			s_reloadActionHandled = false;
			s_fireTime = 0;
			s_reloadTime = 0;
			s_weaponID = weaponID;
			s_rifle = rifleWeapon;
			s_rifleAutomatic = rifleAutomatic;
			s_rifleHandGrip = weapon ? weapon->handGrip : TESObjectWEAP::eHandGrip_Default;
			s_appliedLogged = false;
			s_supportGripValid = false;
			s_supportGripLogged = false;
			s_supportGripFailureLogged = false;
			s_lastSector = -1;
			ResetForceAttempts();
		}
		if (s_forcedDrawn && !ForcedIdentityMatches(pc, weaponID)) {
			if (!ReleaseForcedWeapon(pc, "3d changed")) {
				s_active = false;
				s_firing = false;
				s_reloading = false;
				s_fireTime = 0;
				s_reloadTime = 0;
				return;
			}
			s_forceDelay = true;
		}
		if (s_forceDelay) s_forceDelay = false;
		else if (s_forceRetryFrames) --s_forceRetryFrames;
		else if (!s_forcedDrawn) ForceNativeWeapon(pc, weaponID);
		SInt16 action = process->GetCurrentAction();
		bool reloadAction = IsReloadAction(action);
		if (!reloadAction) {
			if (s_reloading) Log("horse gun: mounted reload pose ended with native action");
			s_reloading = false;
			s_nativeReload = false;
			s_reloadActionHandled = false;
			s_reloadTime = 0;
		}
		else if (!s_reloadActionHandled && s_forcedDrawn) {
			s_reloadActionHandled = true;
			s_nativeReloadLogged = false;
			s_nativeReloadFailureLogged = false;
			if (!s_rifle && action == kAnimAction_Reload) StartReload();
			else {
				s_firing = false;
				s_fireTime = 0;
				s_reloading = true;
				s_nativeReload = true;
				Log("horse gun: native mounted reload overlay started, action %d", action);
			}
		}
		if (reloadAction) s_nativeReload = s_rifle || action != kAnimAction_Reload;
		bool poseBusy = action == kAnimAction_Unequip_Weapon
			|| action == kAnimAction_Stagger;
		s_active = s_forcedDrawn && !poseBusy;
		if (!s_active) {
			s_firing = false;
			s_reloading = false;
			s_nativeReload = false;
			s_fireTime = 0;
			s_reloadTime = 0;
			s_poseBlend = 0;
			return;
		}
		if (std::isfinite(dt) && dt > 0) {
			s_poseBlend += dt / kPoseEase;
			if (s_poseBlend > 1.0f) s_poseBlend = 1.0f;
		} else s_poseBlend = 1.0f;
		if (s_reloading) {
			if (s_nativeReload) return;
			BSAnimGroupSequence* sequence = process->GetCurrentSequence();
			float duration = sequence ? sequence->endKeyTime - sequence->beginKeyTime : 0;
			if (sequence && std::isfinite(duration) && duration > 0.0001f
				&& std::isfinite(sequence->lastScaledTime)) {
				float progress = (sequence->lastScaledTime - sequence->beginKeyTime) / duration;
				if (progress < 0) progress = 0;
				else if (progress > 1) progress = 1;
				s_reloadTime = progress * kReloadLength;
			}
			return;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		if (!s_firing) return;
		s_fireTime += dt;
		if (s_fireTime >= kFireLength) {
			s_fireTime = 0;
			s_firing = false;
		}
	}

	void Shot(UInt32 weaponID)
	{
		if (!s_active || s_aimSuppressed || s_reloading || !weaponID
			|| weaponID != s_weaponID)
			return;
		StartFire();
	}

	bool OwnsRightArm()
	{
		return s_active && UsesRightArmClips(s_mode);
	}

	bool RightArmRider()
	{
		return UsesRightArmClips(s_mode) && s_weaponID != 0;
	}

	bool HoldsLeftRein()
	{
		return s_active && s_mode == kRiderHorse && !s_rifle && !s_reloading;
	}

	static bool ResolveNodes(NiNode* root)
	{
		for (UInt32 i = 0; i < kBoneCount; ++i) {
			s_nodes[i] = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				Drivables::kAddr_GetObjectByName)((UInt8*)root, kBoneNames[i]);
			if (!s_nodes[i]) {
				Log("horse gun: rider bone %s missing", kBoneNames[i]);
				return false;
			}
		}
		return true;
	}

	static bool NormalizeRotation(const NiQuaternion& input, NiQuaternion& output)
	{
		HorseGunPosePolicy::Quaternion normalized;
		if (!HorseGunPosePolicy::Normalize(
			{ input.w, input.x, input.y, input.z }, normalized)) return false;
		output = NiQuaternion(normalized.w, normalized.x, normalized.y, normalized.z);
		return true;
	}

	static bool BlendRotation(const NiQuaternion& first, const NiQuaternion& second,
		float amount, NiQuaternion& output)
	{
		HorseGunPosePolicy::Quaternion blended;
		if (!HorseGunPosePolicy::BlendQuaternion(
			{ first.w, first.x, first.y, first.z },
			{ second.w, second.x, second.y, second.z }, amount, blended)) return false;
		output = NiQuaternion(blended.w, blended.x, blended.y, blended.z);
		return true;
	}

	static bool SampleClip(Clip& clip, float localTime, NiQuaternion* rotations)
	{
		NiControllerSequence* sequence = clip.sequence;
		if (!sequence) return false;
		float time = sequence->beginKeyTime + localTime;
		if (time < sequence->beginKeyTime) time = sequence->beginKeyTime;
		if (time > sequence->endKeyTime) time = sequence->endKeyTime;
		for (UInt32 i = 0; i < kBoneCount; ++i) {
			if (!(clip.boneMask & (1ULL << i))) continue;
			NiQuatTransform value = {};
			NiTransformInterpolator* interpolator = clip.tracks[i];
			if (!interpolator || !interpolator->Update(time, s_nodes[i], value)
				|| !NormalizeRotation(value.rotate, rotations[i])) {
				if (!s_sampleFailureLogged)
					Log("horse gun: sample failed for %s in %s at %.3f",
						kBoneNames[i], clip.path, time);
				s_sampleFailureLogged = true;
				return false;
			}
		}
		return true;
	}

	static bool SampleNativeDigits(NiQuaternion* rotations)
	{
		NativeClip& clip = s_nativeRifleAim[s_rifleAutomatic ? 1 : 0];
		if (!clip.sequence) return false;
		float time = clip.sequence->beginKeyTime;
		for (UInt32 i = kLeftDigitFirst; i <= kLeftDigitLast; ++i) {
			NiQuatTransform value = {};
			NiInterpolator* interpolator = clip.tracks[i];
			if (!interpolator || !interpolator->Update(time, s_nodes[i], value)
				|| !NormalizeRotation(value.rotate, rotations[i])) {
				if (!s_sampleFailureLogged)
					Log("horse gun: native rifle finger sample failed for %s", kBoneNames[i]);
				s_sampleFailureLogged = true;
				return false;
			}
		}
		for (UInt32 i = kRightDigitFirst; i < kBoneCount; ++i) {
			NiQuatTransform value = {};
			NiInterpolator* interpolator = clip.tracks[i];
			if (!interpolator || !interpolator->Update(time, s_nodes[i], value)
				|| !NormalizeRotation(value.rotate, rotations[i])) {
				if (!s_sampleFailureLogged)
					Log("horse gun: native rifle finger sample failed for %s", kBoneNames[i]);
				s_sampleFailureLogged = true;
				return false;
			}
		}
		SInt32 gripIndex = s_rifleHandGrip >= TESObjectWEAP::eHandGrip_1
			&& s_rifleHandGrip <= TESObjectWEAP::eHandGrip_3
			? s_rifleHandGrip - TESObjectWEAP::eHandGrip_1 : -1;
		if (gripIndex >= 0) {
			NativeClip& grip = s_nativeRifleGrip[s_rifleAutomatic ? 1 : 0][gripIndex];
			if (grip.sequence) {
				float gripTime = grip.sequence->beginKeyTime;
				for (UInt32 i = kLeftDigitFirst; i <= kLeftDigitLast; ++i) {
					NiQuatTransform value = {};
					NiInterpolator* interpolator = grip.tracks[i];
					if (!interpolator || !interpolator->Update(gripTime, s_nodes[i], value)
						|| !NormalizeRotation(value.rotate, rotations[i])) return false;
				}
			}
		}
		return true;
	}

	static void SectorBlend(float yaw, UInt32& lower, float& amount)
	{
		HorseGunPosePolicy::SectorBlend blend = HorseGunPosePolicy::SelectSector(yaw);
		lower = blend.lower;
		amount = blend.amount;
	}

	static bool SamplePose(float yaw, NiQuaternion* rotations,
		UInt32& lower, float& amount)
	{
		SectorBlend(yaw, lower, amount);
		if (s_reloading && !s_nativeReload)
			return SampleClip(UsesRightArmClips(s_mode) ? s_rightArmReload : s_reload,
				s_reloadTime, rotations);
		Clip* clips = UsesRightArmClips(s_mode)
			? (s_firing ? s_rightArmFire : s_rightArmAim)
			: (s_rifle ? s_rifleAim : (s_firing ? s_fire : s_aim));
		float time = s_rifle ? 0 : (s_firing ? s_fireTime : 0);
		if (amount <= 0) return SampleClip(clips[lower], time, rotations);
		if (amount >= 1) return SampleClip(clips[lower + 1], time, rotations);
		NiQuaternion second[kBoneCount];
		if (!SampleClip(clips[lower], time, rotations)
			|| !SampleClip(clips[lower + 1], time, second)) return false;
		if (clips[lower].boneMask != clips[lower + 1].boneMask) return false;
		for (UInt32 i = 0; i < kBoneCount; ++i) {
			if (!(clips[lower].boneMask & (1ULL << i))) continue;
			NiQuaternion blended;
			if (!BlendRotation(rotations[i], second[i], amount, blended)) {
				if (!s_sampleFailureLogged)
					Log("horse gun: blend failed for %s at %.3f", kBoneNames[i], amount);
				s_sampleFailureLogged = true;
				return false;
			}
			rotations[i] = blended;
		}
		return true;
	}

	static bool MatrixFinite(const NiMatrix33& matrix)
	{
		const float* values = matrix;
		for (UInt32 i = 0; i < 9; ++i)
			if (!std::isfinite(values[i])) return false;
		return true;
	}

	static void Transpose(const NiMatrix33& source, NiMatrix33& target)
	{
		//xnvse's member implementation lives in Ni_types.cpp, which this target omits
		for (UInt32 row = 0; row < 3; ++row)
			for (UInt32 column = 0; column < 3; ++column)
				target.cr[row][column] = source.cr[column][row];
	}

	static NiVector3 RotateVector(const NiMatrix33& rotation, const NiVector3& vector)
	{
		return {
			rotation.cr[0][0] * vector.x + rotation.cr[0][1] * vector.y
				+ rotation.cr[0][2] * vector.z,
			rotation.cr[1][0] * vector.x + rotation.cr[1][1] * vector.y
				+ rotation.cr[1][2] * vector.z,
			rotation.cr[2][0] * vector.x + rotation.cr[2][1] * vector.y
				+ rotation.cr[2][2] * vector.z
		};
	}

	static bool VectorFinite(const NiVector3& vector)
	{
		return std::isfinite(vector.x) && std::isfinite(vector.y)
			&& std::isfinite(vector.z);
	}

	static bool NormalizeVector(NiVector3& vector)
	{
		float length = sqrtf(vector.x * vector.x + vector.y * vector.y
			+ vector.z * vector.z);
		if (!std::isfinite(length) || length < 0.0001f) return false;
		float inverse = 1.0f / length;
		vector.x *= inverse;
		vector.y *= inverse;
		vector.z *= inverse;
		return true;
	}

	struct GripTransform
	{
		NiMatrix33 rotation;
		NiVector3 position;
		float scale;
	};

	static bool UsablePosition(const NiVector3& position)
	{
		return VectorFinite(position) && std::fabs(position.x) < 100000.0f
			&& std::fabs(position.y) < 100000.0f
			&& std::fabs(position.z) < 100000.0f;
	}

	static bool UsableScale(float scale)
	{
		return std::isfinite(scale) && std::fabs(scale) > 0.0001f
			&& std::fabs(scale) < 1000.0f;
	}

	static bool SampleNativeTransform(NiInterpolator* interpolator,
		NiAVObject* fallback, float time, GripTransform& transform)
	{
		if (!interpolator || !fallback) return false;
		NiQuatTransform value = {};
		NiQuaternion rotation;
		if (!interpolator->Update(time, fallback, value)
			|| !NormalizeRotation(value.rotate, rotation)) return false;
		((NiMatrix33*(__thiscall*)(const NiQuaternion*, NiMatrix33*))0x4F0180)(
			&rotation, &transform.rotation);
		transform.position = UsablePosition(value.translate)
			? value.translate : fallback->m_transformLocal.translate;
		transform.scale = UsableScale(value.scale)
			? value.scale : fallback->m_transformLocal.scale;
		return UsablePosition(transform.position) && UsableScale(transform.scale)
			&& MatrixFinite(transform.rotation);
	}

	static bool ComposeTransform(const GripTransform& parent,
		const GripTransform& local, GripTransform& world)
	{
		if (!UsablePosition(parent.position) || !UsablePosition(local.position)
			|| !UsableScale(parent.scale) || !UsableScale(local.scale)
			|| !MatrixFinite(parent.rotation) || !MatrixFinite(local.rotation))
			return false;
		NiMatrix33 parentRotation;
		NiMatrix33 localRotation;
		parentRotation = parent.rotation;
		localRotation = local.rotation;
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))
			Drivables::kAddr_MatrixMultiply)(&parentRotation, &world.rotation,
				&localRotation);
		NiVector3 position = {
			local.position.x * parent.scale,
			local.position.y * parent.scale,
			local.position.z * parent.scale
		};
		NiVector3 offset = RotateVector(parent.rotation, position);
		world.position = {
			parent.position.x + offset.x,
			parent.position.y + offset.y,
			parent.position.z + offset.z
		};
		world.scale = parent.scale * local.scale;
		return UsablePosition(world.position) && UsableScale(world.scale)
			&& MatrixFinite(world.rotation);
	}

	static bool ReadLocalTransform(NiAVObject* object, GripTransform& transform)
	{
		if (!object) return false;
		transform.rotation = object->m_transformLocal.rotate;
		transform.position = object->m_transformLocal.translate;
		transform.scale = object->m_transformLocal.scale;
		return UsablePosition(transform.position) && UsableScale(transform.scale)
			&& MatrixFinite(transform.rotation);
	}

	static bool ComposeTrackedPath(GripTransform& transform, NiAVObject* endpoint,
		NiAVObject* ancestor, NiInterpolator* endpointTrack, float time, UInt32& depth)
	{
		//the engine exposes parent links but no path transform primitive
		depth = 0;
		if (!endpoint || !ancestor || !endpointTrack || endpoint == ancestor) return false;
		NiAVObject* path[32] = {};
		NiAVObject* node = endpoint;
		while (node && node != ancestor && depth < 32) {
			path[depth++] = node;
			node = node->m_parent;
		}
		if (!depth || node != ancestor) return false;
		GripTransform local, composed;
		for (UInt32 i = depth; i > 0; --i) {
			node = path[i - 1];
			bool valid = node == endpoint
				? SampleNativeTransform(endpointTrack, node, time, local)
				: ReadLocalTransform(node, local);
			if (!valid || !ComposeTransform(transform, local, composed)) return false;
			transform = composed;
		}
		return true;
	}

	static NiAVObject* FindCommonAncestor(NiAVObject* first, NiAVObject* second)
	{
		if (!first || !second) return nullptr;
		NiAVObject* secondPath[32] = {};
		UInt32 secondDepth = 0;
		for (NiAVObject* node = second->m_parent; node && secondDepth < 32;
			node = node->m_parent)
			secondPath[secondDepth++] = node;
		UInt32 firstDepth = 0;
		for (NiAVObject* node = first->m_parent; node && firstDepth < 32;
			node = node->m_parent, ++firstDepth) {
			for (UInt32 i = 0; i < secondDepth; ++i)
				if (node == secondPath[i]) return node;
		}
		return nullptr;
	}

	static bool CalibrateSupportGrip()
	{
		if (s_supportGripValid) return true;
		NativeClip& clip = s_nativeRifleAim[s_rifleAutomatic ? 1 : 0];
		if (!clip.sequence || !clip.weaponTrack || !s_forcedWeaponBone) return false;
		NiAVObject* commonParent = FindCommonAncestor(s_nodes[kLeftClavicleBone],
			s_nodes[kRightClavicleBone]);
		if (!commonParent) {
			if (!s_supportGripFailureLogged) {
				s_supportGripFailureLogged = true;
				Log("horse gun: native support-hand arms have no common ancestor");
			}
			return false;
		}
		GripTransform left = { { 1,0,0, 0,1,0, 0,0,1 }, { 0,0,0 }, 1.0f };
		GripTransform right = left;
		float time = clip.sequence->beginKeyTime;
		const char* failedPath = nullptr;
		UInt32 failedDepth = 0;
		auto append = [&](GripTransform& transform, UInt32 bone, NiAVObject* ancestor,
			const char* name) {
			UInt32 depth = 0;
			bool valid = ComposeTrackedPath(transform, s_nodes[bone], ancestor,
				clip.tracks[bone], time, depth);
			if (!valid && !failedPath) {
				failedPath = name;
				failedDepth = depth;
			}
			return valid;
		};
		bool valid = append(left, kLeftClavicleBone, commonParent, "left clavicle")
			&& append(left, kLeftUpperArmBone, s_nodes[kLeftClavicleBone], "left upper arm")
			&& append(left, kLeftForearmBone, s_nodes[kLeftUpperArmBone], "left forearm")
			&& append(left, kLeftHandBone, s_nodes[kLeftForearmBone], "left hand")
			&& append(right, kRightClavicleBone, commonParent, "right clavicle")
			&& append(right, kRightUpperArmBone, s_nodes[kRightClavicleBone], "right upper arm")
			&& append(right, kRightForearmBone, s_nodes[kRightUpperArmBone], "right forearm")
			&& append(right, kRightHandBone, s_nodes[kRightForearmBone], "right hand");
		GripTransform weapon = right;
		if (valid) {
			UInt32 depth = 0;
			valid = ComposeTrackedPath(weapon, s_forcedWeaponBone,
				s_nodes[kRightHandBone], clip.weaponTrack, time, depth);
			if (!valid) {
				failedPath = "weapon";
				failedDepth = depth;
			}
		}
		if (valid) {
			NiMatrix33 weaponInverse;
			Transpose(weapon.rotation, weaponInverse);
			NiVector3 delta = {
				left.position.x - weapon.position.x,
				left.position.y - weapon.position.y,
				left.position.z - weapon.position.z
			};
			s_supportGripPosition = RotateVector(weaponInverse, delta);
			s_supportGripPosition.x /= weapon.scale;
			s_supportGripPosition.y /= weapon.scale;
			s_supportGripPosition.z /= weapon.scale;
			NiMatrix33 leftRotation;
			leftRotation = left.rotation;
			((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))
				Drivables::kAddr_MatrixMultiply)(&weaponInverse,
					&s_supportGripRotation, &leftRotation);
			valid = UsablePosition(s_supportGripPosition)
				&& MatrixFinite(s_supportGripRotation);
		}
		s_supportGripValid = valid;
		if (!valid && !s_supportGripFailureLogged) {
			s_supportGripFailureLogged = true;
			Log("horse gun: native support-hand calibration failed at %s depth %u",
				failedPath ? failedPath : "transform", failedDepth);
		}
		return valid;
	}

	static bool ApplySupportGrip(NiAVObject* weaponBone,
		const NiVector3& cameraDirection)
	{
		NiAVObject* leftUpperArm = s_nodes[kLeftUpperArmBone];
		NiAVObject* leftForearm = s_nodes[kLeftForearmBone];
		NiAVObject* leftHand = s_nodes[kLeftHandBone];
		NiAVObject* rightUpperArm = s_nodes[kRightUpperArmBone];
		float scale = weaponBone ? weaponBone->m_transformWorld.scale : 0;
		if (!s_supportGripValid || !weaponBone || !leftUpperArm || !leftForearm
			|| !leftHand || !rightUpperArm || !std::isfinite(scale)
			|| std::fabs(scale) < 0.0001f)
			return false;
		NiVector3 local = {
			s_supportGripPosition.x * scale,
			s_supportGripPosition.y * scale,
			s_supportGripPosition.z * scale
		};
		NiVector3 offset = RotateVector(weaponBone->m_transformWorld.rotate, local);
		NiVector3 target = {
			weaponBone->m_transformWorld.translate.x + offset.x,
			weaponBone->m_transformWorld.translate.y + offset.y,
			weaponBone->m_transformWorld.translate.z + offset.z
		};
		NiMatrix33 handRotation;
		auto multiply = (void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))
			Drivables::kAddr_MatrixMultiply;
		multiply(&weaponBone->m_transformWorld.rotate, &handRotation,
			&s_supportGripRotation);
		NiVector3 pole = leftForearm->m_transformWorld.translate;
		NiVector3 shoulder = leftUpperArm->m_transformWorld.translate;
		NiVector3 upperDelta = {
			leftForearm->m_transformWorld.translate.x - shoulder.x,
			leftForearm->m_transformWorld.translate.y - shoulder.y,
			leftForearm->m_transformWorld.translate.z - shoulder.z
		};
		NiVector3 lowerDelta = {
			leftHand->m_transformWorld.translate.x - leftForearm->m_transformWorld.translate.x,
			leftHand->m_transformWorld.translate.y - leftForearm->m_transformWorld.translate.y,
			leftHand->m_transformWorld.translate.z - leftForearm->m_transformWorld.translate.z
		};
		float armReach = sqrtf(upperDelta.x * upperDelta.x + upperDelta.y * upperDelta.y
			+ upperDelta.z * upperDelta.z)
			+ sqrtf(lowerDelta.x * lowerDelta.x + lowerDelta.y * lowerDelta.y
				+ lowerDelta.z * lowerDelta.z);
		NiVector3 outward = {
			shoulder.x - rightUpperArm->m_transformWorld.translate.x,
			shoulder.y - rightUpperArm->m_transformWorld.translate.y,
			shoulder.z - rightUpperArm->m_transformWorld.translate.z
		};
		NiVector3 reach = {
			target.x - shoulder.x,
			target.y - shoulder.y,
			target.z - shoulder.z
		};
		float targetDistance = sqrtf(reach.x * reach.x + reach.y * reach.y
			+ reach.z * reach.z);
		float gripSlide = 0;
		float maximumReach = armReach - RiderIK::kReachPad;
		if (!VectorFinite(target) || !MatrixFinite(handRotation)
			|| !std::isfinite(targetDistance) || !std::isfinite(maximumReach)
			|| maximumReach < 0.0001f) return false;
		if (targetDistance > maximumReach) {
			NiVector3 barrel = cameraDirection;
			if (NormalizeVector(barrel)) {
				float projection = reach.x * barrel.x + reach.y * barrel.y
					+ reach.z * barrel.z;
				float discriminant = projection * projection
					- (targetDistance * targetDistance - maximumReach * maximumReach);
				if (discriminant >= 0) {
					float root = sqrtf(discriminant);
					float first = -projection - root;
					float second = -projection + root;
					gripSlide = std::fabs(first) < std::fabs(second) ? first : second;
					if (std::fabs(gripSlide) <= 8.0f) {
						target.x += barrel.x * gripSlide;
						target.y += barrel.y * gripSlide;
						target.z += barrel.z * gripSlide;
						reach = { target.x - shoulder.x, target.y - shoulder.y,
							target.z - shoulder.z };
						targetDistance = sqrtf(reach.x * reach.x + reach.y * reach.y
							+ reach.z * reach.z);
					}
					else gripSlide = 0;
				}
			}
		}
		if (!NormalizeVector(reach)) return false;
		float along = outward.x * reach.x + outward.y * reach.y + outward.z * reach.z;
		outward.x -= reach.x * along;
		outward.y -= reach.y * along;
		outward.z -= reach.z * along;
		if (!NormalizeVector(outward)) return false;
		float miss;
		bool solved = Drivables::SolveRiderArm(leftUpperArm, leftForearm, leftHand,
			target, pole, outward, &handRotation, miss);
		bool contact = solved && miss <= 0.25f;
		if (!s_supportGripLogged && contact) {
			s_supportGripLogged = true;
			Log("horse gun: native left-hand support grip active, target %.2f reach %.2f slide %.2f miss %.2f",
				targetDistance, armReach, gripSlide, miss);
		}
		if (!contact && !s_supportGripFailureLogged) {
			s_supportGripFailureLogged = true;
			Log("horse gun: native left-hand support grip failed, target %.2f reach %.2f miss %.2f",
				targetDistance, armReach, solved ? miss : 999.0f);
		}
		return contact;
	}

	static float RiflePitch(const NiVector3& direction)
	{
		float horizontal = sqrtf(direction.x * direction.x + direction.y * direction.y);
		if (!std::isfinite(horizontal) || horizontal < 0.0001f) return 0;
		float angle = atan2f(direction.z, horizontal);
		if (angle > 0.8726646f) angle = 0.8726646f;
		else if (angle < -0.8726646f) angle = -0.8726646f;
		return angle;
	}

	static float RifleRecoil()
	{
		if (!s_firing) return 0;
		float phase = s_fireTime / kFireLength;
		if (phase < 0) phase = 0;
		else if (phase > 1) phase = 1;
		return sinf(phase * 3.1415927f) * 0.0872665f;
	}

	static bool ApplyRiflePitch(const NiVector3& direction, float angle)
	{
		NiAVObject* spine2 = s_nodes[2];
		NiAVObject* parent = spine2 ? spine2->m_parent : nullptr;
		float horizontal = sqrtf(direction.x * direction.x + direction.y * direction.y);
		if (!spine2 || !parent || !std::isfinite(horizontal) || horizontal < 0.0001f)
			return false;
		NiVector3 axis = { direction.y / horizontal, -direction.x / horizontal, 0 };
		float cosine = cosf(angle), sine = sinf(angle), oneMinus = 1.0f - cosine;
		float x = axis.x, y = axis.y, z = axis.z;
		NiMatrix33 delta = {
			cosine + x*x*oneMinus, x*y*oneMinus - z*sine, x*z*oneMinus + y*sine,
			y*x*oneMinus + z*sine, cosine + y*y*oneMinus, y*z*oneMinus - x*sine,
			z*x*oneMinus - y*sine, z*y*oneMinus + x*sine, cosine + z*z*oneMinus
		};
		NiMatrix33 world, parentInverse, local;
		auto multiply = (void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))
			Drivables::kAddr_MatrixMultiply;
		multiply(&delta, &world, &spine2->m_transformWorld.rotate);
		Transpose(parent->m_transformWorld.rotate, parentInverse);
		multiply(&parentInverse, &local, &world);
		if (!MatrixFinite(local)) return false;
		spine2->m_transformLocal.rotate = local;
		Drivables::UpdateSceneObject((UInt8*)spine2);
		return true;
	}

	static bool AlignGrip(PlayerCharacter* pc, const NiVector3& cameraDirection)
	{
		if (s_gripRetryFrames) {
			--s_gripRetryFrames;
			return false;
		}
		NiAVObject* hand = s_nodes[kRightHandBone];
		NiAVObject* parent = hand ? hand->m_parent : nullptr;
		NiNode* fireNode = pc ? pc->GetProjectileNode() : nullptr;
		bool weaponValid = hand && s_forcedWeaponBone
			&& DescendsFrom(s_forcedWeaponBone, hand);
		bool muzzleValid = weaponValid && fireNode
			&& DescendsFrom(fireNode, s_forcedWeaponBone);
		if (pc && pc->baseProcess && hand && !muzzleValid) {
			pc->baseProcess->SetProjectileNode(nullptr);
			fireNode = pc->GetProjectileNode();
			muzzleValid = weaponValid && fireNode
				&& DescendsFrom(fireNode, s_forcedWeaponBone);
		}
		if (!hand || !parent || !muzzleValid) {
			s_gripRetryFrames = 2;
			if (!s_gripFailureLogged) {
				s_gripFailureLogged = true;
				Log("horse gun: native muzzle unavailable or outside weapon (%p/%p/%p)",
					hand, s_forcedWeaponBone, fireNode);
			}
			return false;
		}
		float length = sqrtf(cameraDirection.x * cameraDirection.x
			+ cameraDirection.y * cameraDirection.y + cameraDirection.z * cameraDirection.z);
		float horizontal = sqrtf(cameraDirection.x * cameraDirection.x
			+ cameraDirection.y * cameraDirection.y);
		if (!std::isfinite(length) || length < 0.0001f || horizontal < 0.0001f)
			return false;
		NiVector3 direction = { cameraDirection.x / length,
			cameraDirection.y / length, cameraDirection.z / length };
		float horizontalUnit = horizontal / length;
		NiVector3 right = { direction.y / horizontalUnit,
			-direction.x / horizontalUnit, 0 };
		NiVector3 up = { right.y * direction.z, -right.x * direction.z,
			right.x * direction.y - right.y * direction.x };
		NiMatrix33 desiredFire;
		desiredFire.cr[0][0] = right.x;
		desiredFire.cr[1][0] = right.y;
		desiredFire.cr[2][0] = right.z;
		desiredFire.cr[0][1] = direction.x;
		desiredFire.cr[1][1] = direction.y;
		desiredFire.cr[2][1] = direction.z;
		desiredFire.cr[0][2] = up.x;
		desiredFire.cr[1][2] = up.y;
		desiredFire.cr[2][2] = up.z;
		NiMatrix33 fireInverse, fireToHand, desiredHandWorld, parentInverse, desiredLocal;
		Transpose(fireNode->m_transformWorld.rotate, fireInverse);
		Transpose(parent->m_transformWorld.rotate, parentInverse);
		auto multiply = (void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))
			Drivables::kAddr_MatrixMultiply;
		multiply(&fireInverse, &fireToHand, &hand->m_transformWorld.rotate);
		multiply(&desiredFire, &desiredHandWorld, &fireToHand);
		multiply(&parentInverse, &desiredLocal, &desiredHandWorld);
		if (!MatrixFinite(desiredLocal)) return false;
		hand->m_transformLocal.rotate = desiredLocal;
		Drivables::UpdateSceneObject((UInt8*)s_spine);
		if (!s_gripReadyLogged) {
			s_gripReadyLogged = true;
			Log("horse gun: native right-hand muzzle alignment active (%p)", fireNode);
		}
		return true;
	}

	static bool ApplyNativeReload(PlayerCharacter* pc)
	{
		BaseProcess* process = pc ? pc->baseProcess : nullptr;
		BSAnimGroupSequence* sequence = process ? process->GetCurrentSequence() : nullptr;
		if (!sequence || !sequence->controlledBlocks || !sequence->idTags
			|| sequence->numControlledBlocks > 256
			|| !std::isfinite(sequence->lastScaledTime)) {
			if (!s_nativeReloadFailureLogged) {
				s_nativeReloadFailureLogged = true;
				Log("horse gun: native reload sequence unavailable");
			}
			return false;
		}
		float time = sequence->lastScaledTime;
		if (time < sequence->beginKeyTime) time = sequence->beginKeyTime;
		else if (time > sequence->endKeyTime) time = sequence->endKeyTime;
		NiQuaternion rotations[kBoneCount];
		bool sampled[kBoneCount] = {};
		UInt32 count = 0;
		for (UInt32 i = 0; i < sequence->numControlledBlocks; ++i) {
			const char* name = sequence->idTags[i].m_kAVObjectName.Get();
			int bone = BoneIndex(name);
			NiInterpolator* interpolator = sequence->controlledBlocks[i].interpolator;
			if (bone < (int)kTorsoBoneCount || !interpolator) continue;
			NiQuatTransform value = {};
			if (!interpolator->Update(time, s_nodes[bone], value)
				|| !NormalizeRotation(value.rotate, rotations[bone])) continue;
			if (!sampled[bone]) ++count;
			sampled[bone] = true;
		}
		bool arms = sampled[kRightUpperArmBone]
			&& sampled[kRightForearmBone] && sampled[kRightHandBone];
		if (!UsesRightArmClips(s_mode))
			arms = arms && sampled[kLeftUpperArmBone] && sampled[kLeftForearmBone]
				&& sampled[kLeftHandBone];
		if (!arms) {
			if (!s_nativeReloadFailureLogged) {
				s_nativeReloadFailureLogged = true;
				Log("horse gun: native reload sequence lacks complete arm tracks (%u)", count);
			}
			return false;
		}
		for (UInt32 i = kTorsoBoneCount; i < kBoneCount; ++i) {
			if (!sampled[i] || (UsesRightArmClips(s_mode) && i < kRightClavicleBone))
				continue;
			((NiMatrix33*(__thiscall*)(const NiQuaternion*, NiMatrix33*))0x4F0180)(
				&rotations[i], &s_nodes[i]->m_transformLocal.rotate);
		}
		Drivables::UpdateSceneObject((UInt8*)s_spine);
		if (!s_nativeReloadLogged) {
			s_nativeReloadLogged = true;
			Log("horse gun: native mounted reload overlay active, %u bones", count);
		}
		return true;
	}

	static bool MatrixToQuaternion(const NiMatrix33& matrix, NiQuaternion& out)
	{
		const float* m = &matrix.cr[0][0];
		float trace = m[0] + m[4] + m[8];
		float s = 0;
		if (trace > 0) {
			s = sqrtf(trace + 1.0f) * 2.0f;
			if (!(s > 0.0001f)) return false;
			out = NiQuaternion(0.25f * s, (m[7] - m[5]) / s, (m[2] - m[6]) / s, (m[3] - m[1]) / s);
		} else if (m[0] > m[4] && m[0] > m[8]) {
			float v = 1.0f + m[0] - m[4] - m[8];
			s = v > 0 ? sqrtf(v) * 2.0f : 0;
			if (!(s > 0.0001f)) return false;
			out = NiQuaternion((m[7] - m[5]) / s, 0.25f * s, (m[1] + m[3]) / s, (m[2] + m[6]) / s);
		} else if (m[4] > m[8]) {
			float v = 1.0f + m[4] - m[0] - m[8];
			s = v > 0 ? sqrtf(v) * 2.0f : 0;
			if (!(s > 0.0001f)) return false;
			out = NiQuaternion((m[2] - m[6]) / s, (m[1] + m[3]) / s, 0.25f * s, (m[5] + m[7]) / s);
		} else {
			float v = 1.0f + m[8] - m[0] - m[4];
			s = v > 0 ? sqrtf(v) * 2.0f : 0;
			if (!(s > 0.0001f)) return false;
			out = NiQuaternion((m[3] - m[1]) / s, (m[2] + m[6]) / s, (m[5] + m[7]) / s, 0.25f * s);
		}
		return NormalizeRotation(out, out);
	}

	bool Apply(PlayerCharacter* pc)
	{
		if (!s_active || !pc || s_mode == kRiderNone
			|| (s_mode == kRiderHorse && !pc->IsThirdPerson()) || !EnsureLoaded(s_rifle)
			|| !ForcedIdentityMatches(pc, s_weaponID)) return false;
		NiNode* root = pc->GetRefNiNode();
		if (!root) return false;
		NiAVObject* spine = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			Drivables::kAddr_GetObjectByName)((UInt8*)root, "Bip01 Spine");
		if (!spine) return false;
		if (root != s_root || spine != s_spine) {
			s_root = root;
			s_spine = spine;
			memset(s_nodes, 0, sizeof(s_nodes));
			s_gripReadyLogged = false;
			s_gripFailureLogged = false;
			s_gripRetryFrames = 0;
			s_supportGripValid = false;
			s_supportGripLogged = false;
			s_supportGripFailureLogged = false;
			s_nativeReloadLogged = false;
			s_nativeReloadFailureLogged = false;
			s_lastSector = -1;
			if (!ResolveNodes(root)) {
				s_root = nullptr;
				s_spine = nullptr;
				return false;
			}
		}
		NiVector3 cameraOrigin, cameraDirection;
		float facingYaw = s_facingYaw;
		bool facingValid = s_facingValid;
		bool cameraValid = false;
		if (s_aimSuppressed && facingValid) {
			cameraOrigin = {};
			cameraDirection = { sinf(facingYaw), cosf(facingYaw), 0 };
			cameraValid = true;
			s_lastPoseYaw = 0;
			s_lastPoseYawValid = true;
		}
		else cameraValid = Drivables::CameraAimRay(cameraOrigin, cameraDirection);
		float horizontal = cameraValid ? sqrtf(cameraDirection.x * cameraDirection.x
			+ cameraDirection.y * cameraDirection.y) : 0;
		if (!s_aimSuppressed && cameraValid && horizontal > 0.0001f && facingValid) {
			float cameraYaw = atan2f(cameraDirection.x, cameraDirection.y);
			float aimYaw = HorseGunPosePolicy::ClampMountedAimYaw(LivingMount::WrapAngle(facingYaw - cameraYaw));
			if (!s_lastPoseYawValid) s_lastPoseYaw = aimYaw;
			else if (s_poseStep) s_lastPoseYaw = HorseGunPosePolicy::FollowMountedAimYaw(s_lastPoseYaw, aimYaw, s_poseDt);
			s_poseStep = false;
			s_lastPoseYawValid = true;
			cameraYaw = facingYaw - s_lastPoseYaw;
			cameraDirection.x = sinf(cameraYaw) * horizontal;
			cameraDirection.y = cosf(cameraYaw) * horizontal;
		}
		float poseYaw = s_lastPoseYawValid ? s_lastPoseYaw : 0;
		NiQuaternion rotations[kBoneCount];
		UInt32 lower = 0;
		float amount = 0;
		if (!SamplePose(poseYaw, rotations, lower, amount)) return false;
		if (s_rifle && !SampleNativeDigits(rotations)) return false;
		UInt64 poseMask = UsesRightArmClips(s_mode)               ? kRightArmMask
			: (s_mode == kRiderHorse && !s_rifle && !s_reloading) ? kPistolHorseMask
																  : kFullBoneMask;
		float blend = s_poseBlend * s_poseBlend * (3.0f - 2.0f * s_poseBlend);
		for (UInt32 i = 0; i < kBoneCount; ++i) {
			if (!(poseMask & (1ULL << i))) continue;
			float weight = (s_mode == kRiderHorse && i == 0) ? blend * 0.65f : blend;
			NiQuaternion target = rotations[i];
			if (weight < 0.999f) {
				NiQuaternion live;
				if (MatrixToQuaternion(s_nodes[i]->m_transformLocal.rotate, live))
					BlendRotation(live, target, weight, target);
			}
			((NiMatrix33 * (__thiscall*)(const NiQuaternion*, NiMatrix33*))0x4F0180)(
				&target, &s_nodes[i]->m_transformLocal.rotate);
		}
		Drivables::UpdateSceneObject((UInt8*)s_spine);
		if (s_reloading && s_nativeReload) ApplyNativeReload(pc);
		else if (cameraValid && !s_reloading) {
			if (s_rifle) ApplyRiflePitch(cameraDirection, RiflePitch(cameraDirection));
			else if (s_mode == kRiderHorse) ApplyRiflePitch(cameraDirection, RiflePitch(cameraDirection) * 0.55f);
			bool gripAligned = AlignGrip(pc, cameraDirection);
			if (s_rifle && gripAligned && CalibrateSupportGrip())
				ApplySupportGrip(s_forcedWeaponBone, cameraDirection);
			if (s_rifle && s_firing)
				ApplyRiflePitch(cameraDirection, RifleRecoil());
		}
		SInt32 sector = amount < 0.5f ? (SInt32)lower : (SInt32)lower + 1;
		if (!s_reloading && sector != s_lastSector && s_sectorLogCount < 12) {
			s_lastSector = sector;
			++s_sectorLogCount;
			Log("horse gun: aim %.1f deg, %s to %s %.2f",
				poseYaw * 57.2957795f, kSectorNames[lower], kSectorNames[lower + 1], amount);
		}
		if (!s_appliedLogged) {
			s_appliedLogged = true;
			Log("horse gun: mounted %s upper-body pose active",
				s_rifle ? "rifle" : "pistol");
		}
		return true;
	}
}
