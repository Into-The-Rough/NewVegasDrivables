#pragma once

#include "CowboyLassoPolicy.h"

class Actor;
class NiAVObject;
class PlayerCharacter;
class TESObjectCELL;
struct NiVector3;

namespace Drivables::CowboyLassoVisuals {
	enum class AudioCue : UInt8 {
		Whirl = 0,
		Throw = 1,
		Catch = 2,
		Snap = 3,
		Hogtie = 4,
		Creak = 5,
		Heave = 6,
	};

	enum class HogtiePosture : UInt8 {
		Ground = 0,
		OnShoulder = 1,
		OnHorse = 2,
		InBoot = 3,
	};

	enum class HogtieVisualKind : UInt8 {
		Cuff = 0,
		TrussRope = 1,
	};

	struct HogtieVisual {
		NiVector3 pos;
		NiVector3 axis;
		NiVector3 rightAxis = {};
		float scale = 0.78f;
		HogtieVisualKind kind = HogtieVisualKind::Cuff;
	};

	struct HogtiePoseResult {
		bool posed = false;
		bool isCreature = false;
		NiVector3 chestPos = {};
		NiVector3 spineAxis = {0, 0, 1.0f};
		NiVector3 bodyRight = {1.0f, 0, 0};
		NiVector3 wristsPos = {};
		NiVector3 wristsAxis = {0, 0, 1.0f};
		NiVector3 anklesPos = {};
		NiVector3 anklesAxis = {0, 0, 1.0f};
	};

	struct BonePath {
		UInt8 slots[16] = {};
		UInt8 depth = 0;
	};

	//valid while the actor's scene root is the one they were found under
	struct HogtieBones {
		BonePath paths[23];
		std::uintptr_t root = 0;
		NiAVObject* nonAccum = nullptr;
		NiAVObject* pelvis = nullptr;
		NiAVObject* bipPelvis = nullptr;
		NiAVObject* spine = nullptr;
		NiAVObject* spine1 = nullptr;
		NiAVObject* spine2 = nullptr;
		NiAVObject* neck = nullptr;
		NiAVObject* head = nullptr;
		NiAVObject* lUpper = nullptr;
		NiAVObject* lFore = nullptr;
		NiAVObject* lHand = nullptr;
		NiAVObject* rUpper = nullptr;
		NiAVObject* rFore = nullptr;
		NiAVObject* rHand = nullptr;
		NiAVObject* lThigh = nullptr;
		NiAVObject* lCalf = nullptr;
		NiAVObject* lFoot = nullptr;
		NiAVObject* rThigh = nullptr;
		NiAVObject* rCalf = nullptr;
		NiAVObject* rFoot = nullptr;
	};

	void UpdateActive(TESObjectCELL* cell, bool showRope,
		const CowboyLassoPolicy::Vec3 ropeBones[CowboyLassoPolicy::kRopeBoneCount],
		bool showLoop, const NiVector3& loopCenter, float loopYaw, float loopPitch,
		float loopRoll, float loopScale, const NiVector3* loopAxis = nullptr);
	void HideActive();
	void PrepareRope();
	bool Blending();
	bool BindHogtieBones(Actor* npc, HogtieBones& bones);
	void ApplyHogtiePose(Actor* npc, const HogtieBones& bones, bool isRagdoll, const NiVector3& anchorPos,
		float bodyYaw, float animPhase, HogtiePosture posture, HogtiePoseResult& out,
		float bindFrac = 1.0f, HogtiePosture fromPosture = HogtiePosture::Ground, float postureMix = 1.0f);
	void ApplyCarryArmIK(PlayerCharacter* pc, bool carrying, float dt);
	void ApplyPlayerActionPose(PlayerCharacter* pc, CowboyLassoPolicy::PlayerActionKind kind,
		float progress, const NiVector3& targetPos, bool haveCamera,
		const NiVector3& camOrigin, const NiVector3& camFwd,
		const NiVector3& camRight, const NiVector3& camUp);
	void UpdateHogties(TESObjectCELL* cell, const HogtieVisual* items, UInt32 count);
	void UpdateSaddleCoil(Actor* horse, bool show);
	void SetHeldWeaponHidden(PlayerCharacter* pc, bool hidden);
	void ApplyArmIK(PlayerCharacter* pc, CowboyLassoPolicy::Phase phase,
		float spinAngle, float chargeFrac, float throwWind, bool reeling, bool reelTap,
		const NiVector3& pullTarget, bool mounted, float dt,
		bool haveCamera, const NiVector3& camOrigin, const NiVector3& camFwd,
		const NiVector3& camRight, const NiVector3& camUp);
	void PlayCue(const NiVector3& at, AudioCue cue, float volume = 0.85f);
	void Reset();
}
