#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameExtraData.h"
#include "SeatedCorpse.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "internal/netimmerse.h"
#include "internal/RagdollSpring.h"
#include "CowboyLasso.h"
#include "CowboyLassoPolicy.h"
#include "CowboyLassoRagdoll.h"
#include "CowboyLassoVisuals.h"
#include "CowboyLassoAccess.h"
#include "BootBed.h"
#include "BootAccess.h"
#include "VehicleGarage.h"
#include "DumpsterHide.h"
#include "LassoDisarm.h"
#include "HorseCareAccess.h"
#include "HorseAppearance.h"
#include "HorseCommandMenu.h"
#include "HorseLead.h"
#include "HorseMount.h"
#include "HorseOwnership.h"
#include "HorseCommandRuntime.h"
#include "SeatOccupancy.h"
#include "HorsePetting.h"
#include "HorseStandingGround.h"
#include "HorseTethers.h"
#include "WildHorses.h"
#include "LivingMount.h"
#include "MountAnimation.h"
#include "MountProxyPair.h"
#include "ActorAnimationApi.h"
#include "CowboyLassoCarry.h"
#include "HorseWhistle.h"
#include "ActorPlacementApi.h"
#include "ReferenceMoveApi.h"
#include "Config.h"
#include "ConfigMenu.h"
#include "dynamics/ContactFilter.h"
#include "EngineUI.h"
#include "MountAbility.h"
#include "OneBody.h"
#include "src/CowboyLassoSave.h"
#include "PlayerSeat.h"
#include "RideApi.h"
#include "RideControls.h"
#include "Hints.h"
#include "RobbedRider.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "VehicleProfiles.h"
#include "audio/ContextActionAudio.h"
#include "Log.h"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace Drivables {
	extern Config s_cfgGlobal;
	void CornerMessage(const char* message);
	bool CameraAimRay(NiVector3& origin, NiVector3& direction);
	UInt32 VehicleFilterInfo(TESObjectREFR* ref, UInt8 layer);
	bool IsCombatSurrogate(UInt32 refID);
	bool AnySessionDriving(UInt32 refID);
}

namespace Drivables::CowboyLasso {
	using namespace CowboyLassoPolicy;

	constexpr UInt32 kLocalWeaponID = 0x000E50;
	constexpr UInt32 kGameControllerCurrent = 0x11F35A8;
	constexpr UInt32 kGameControllerPrevious = 0x11F35B8;
	constexpr UInt32 kAddr_RestoreActorValue = 0x88B740;
	constexpr UInt32 kAddr_AttackedBy = 0x8987F0; //Actor::AttackedBy(attacker, activeEffect), retn 8

	constexpr UInt32 kAddr_ActorIsAlerted = 0x8A5E80; //Actor::GetIsAlerted(), verified in IDA
	constexpr UInt32 kAddr_IsHeavyBodyArmor = 0x8D8270; //MiddleHighProcess::IsHeavyBodyArmorWorn()
	constexpr UInt32 kAddr_IsPowerBodyArmor = 0x8D8290; //MiddleHighProcess::IsPowerBodyArmorWorn()
	constexpr UInt32 kTopic_Hit = 0x000000DD; //vanilla FalloutNV.esm DIAL "Hit"
	constexpr UInt32 kAddr_GetInventoryChanges = 0x4BF220;
	constexpr UInt32 kAddr_GetItemCount = 0x4C8F30;
	constexpr UInt32 kMaxHogties = 8;
	constexpr float kHoldFatigue = -40.0f;
	constexpr float kHoldInterval = 0.45f;
	constexpr float kSpringMaxAccel = 1800.0f;

	bool ProtectedActor(Actor* actor)
	{
		return actor && (actor->BaseIsQuestItem() || ThisCall<bool>(0x87F3D0, actor));
	}

	static bool CanHogtieKind(TargetKind kind)
	{
		return kind == TargetKind::Humanoid || kind == TargetKind::MountedRider || kind == TargetKind::Creature;
	}

	struct HogtieEntry : Captive {
		float followWait = 0;
		bool transActive = false;
		NiVector3 transFrom = {};
		float transFromYaw = 0;
		float transDelay = 0;
		float transElapsed = 0;
		float transDuration = 0.28f;
		float transArcZ = 16.0f;
		CowboyLassoVisuals::HogtiePosture transFromPosture = CowboyLassoVisuals::HogtiePosture::Ground;
		CowboyLassoVisuals::HogtiePosture lastPosture = CowboyLassoVisuals::HogtiePosture::Ground;
		float squirmPhase = 0;
		float shoutTimer = 6.0f;
		NiVector3 lastPoseAnchor = {};
		float lastPoseYaw = 0;
		bool havePoseAnchor = false;
		CowboyLassoVisuals::HogtieBones bones;
	};

	struct LassoState {
		Phase phase = Phase::Idle;
		TargetKind targetKind = TargetKind::None;
		UInt32 targetRefID = 0;
		UInt32 targetBaseID = 0;
		std::uintptr_t targetRoot = 0;

		float chargeTime = 0;
		float spinAngle = 0;
		float whirlSoundTimer = 0;

		Vec3 flyPos = {};
		Vec3 flyVel = {};
		float flyElapsed = 0;
		float retractElapsed = 0;
		float retractFloorZ = 0;
		RopeSim ropeSim;
		float lastDt = 0.016f;
		float gameDt = 0;

		float ropeLength = 260.0f;
		float overStretch = 0;
		float holdTimer = 0;
		float heavyTimer = 0;
		float waitRagdollTimer = 0;
		float wildCalm = 0;
		bool wildCalmedAnnounced = false;
		bool wildRestrained = false;
		float horseHeading = 0;
		UInt8 horseLastGroup = 0xFF;
		MountAnimation::State horseAnim;

		bhkSerializable* spring = nullptr;
		bhkSerializable* pelvisSpring = nullptr;
		hkpRigidBody* springBody = nullptr;
		NiVector3 lastTargetPos = {};
		bool haveTargetPos = false;
		float targetSpeed = 0;

		bool mountedInput = false;
		float mountedActiveTimer = 0;
		CatchHandoff handoff;
		float restoreWait = 0;
		bool aimHeld = false;
		bool fireHeld = false;
		bool firePressed = false;
		bool pullHeld = false;
		bool pullPressed = false;
		bool pullActivePrev = false;
		bool tapKickPending = false;
		bool reelTapVisual = false;
		float pullImpulseTimer = 0;
		float pullLogTimer = 0;
		ResistReason heavyReason = ResistReason::HeavyOrMassive;
		float wakePulseTimer = 0;
		float throwWind = -1.0f;
		bool pendingReropeDrop = false;
		float reropeCalmTimer = 0;
		float creakSoundTimer = 0;
		float catchElapsed = 0;
		UInt8 ragdollRetries = 0;
		UInt32 disarmTargetID = 0;
		UInt32 hatTargetID = 0;
	};

	struct PlayerActionState {
		PlayerActionKind kind = PlayerActionKind::None;
		UInt32 targetRefID = 0;
		float elapsed = 0;
		float duration = 0;
		NiVector3 targetPos = {};
		bool midCuePlayed = false;
	};

	static UInt32 s_weaponRefID = 0;
	static LassoState s_state;
	static PlayerActionState s_action;
	static HogtieEntry s_hogties[kMaxHogties];
	static Captive s_beforeLoad[kMaxHogties];
	static bool s_loading = false;
	static SavedCatch s_beforeCatch, s_loadedCatch;
	static Releases s_owed, s_beforeOwed;
	static UInt32 s_releaseCursor = 0;
	static bool s_posePending = false;
	static CarryState s_carry[kMaxHogties];
	static bool s_ownsLasso = false;
	static float s_inventoryTimer = 0;
	static unsigned s_generation = 0;
	static bool s_stopping = false;
	static float s_dumpsterCloseTimer = 0;
	static NiVector3 s_dumpsterClosePos = {};

	//on-foot input snapshot written by InjectInput on the main/input pass
	static std::atomic<UInt32> s_footAim{0};
	static std::atomic<UInt32> s_footFire{0};
	static std::atomic<UInt32> s_footFireEdge{0};
	static std::atomic<UInt32> s_pullHeld{0};
	static std::atomic<UInt32> s_pullEdge{0};
	static std::atomic<UInt32> s_caughtActive{0};
	static std::atomic<UInt32> s_actionActive{0};
	static std::atomic<UInt32> s_footActivateTarget{0};
	static std::atomic<UInt32> s_footGrabTarget{0};
	static std::atomic<UInt32> s_footDumpsterTarget{0};
	static bool s_footPrevFire = false;
	static bool s_prevPull = false;
	static bool s_pullSwallow = false;
	static bool s_footPrevActivate = false;
	static bool s_swallowActivate = false;
	static bool s_footPrevGrab = false;
	constexpr UInt32 kGrabDropSentinel = 0xFFFFFFFFu;

	//lock-free horse movement & carry step-cap snapshots read by CreatureMoveHook / RiderAnim
	static std::atomic<UInt32> s_ropedHorse{0};
	static std::atomic<float> s_horseWX{0};
	static std::atomic<float> s_horseWY{0};
	static std::atomic<float> s_carryStepCap{-1.0f};
	static_assert(std::atomic<UInt32>::is_always_lock_free);
	static_assert(std::atomic<float>::is_always_lock_free);

	static bool PlayerSneaking(PlayerCharacter* pc)
	{
		return pc && pc->actorMover && (pc->actorMover->GetMovementFlags() & 0x200) != 0;
	}

	static NiAVObject* FindBone(NiAVObject* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
							  kAddr_GetObjectByName)((UInt8*)root, name)
					: nullptr;
	}

	static bool ValidVec(const NiVector3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	static bool PlayerOwnsLasso(PlayerCharacter* pc)
	{
		if (!pc || !s_weaponRefID) return false;
		TESForm* weap = LookupForm(s_weaponRefID);
		if (!weap) return false;
		void* inv = ((void*(__cdecl*)(TESObjectREFR*))kAddr_GetInventoryChanges)(pc);
		return inv && ((int(__thiscall*)(void*, TESForm*))kAddr_GetItemCount)(inv, weap) > 0;
	}

	static bool Child(Actor* actor)
	{
		//true skips the optional height test for short adults
		return actor->typeID == kFormType_Character && actor->GetIsChildSize(true);
	}

	static Actor* ResolveActor(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		Actor* actor = static_cast<Actor*>(form);
		if (actor->IsDeleted() || actor->GetDisabled() || !actor->parentCell) return nullptr;
		return actor;
	}

	static bool Local(PlayerCharacter* pc, TESObjectREFR* ref)
	{
		return HorseWhistleSameSpace(pc, ref) && !ref->IsDeleted() && !ref->GetDisabled()
			&& pc->parentCell->IsAttached() && ref->parentCell->IsAttached() && ref->GetRefNiNode();
	}

	static Actor* CaptiveActor(const Captive& entry)
	{
		TESForm* form = entry.refID ? LookupForm(entry.refID) : nullptr;
		Actor* actor = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
		if (!actor || actor == PlayerCharacter::GetSingleton() || actor->IsDeleted() || !actor->baseForm) return nullptr;
		if (entry.instance && (entry.instance != (std::uintptr_t)actor || entry.spawnBase != actor->baseForm->refID)) return nullptr;
		if (!CaptiveIdentity::Created(entry.refID) && CaptiveIdentity::Created(actor->baseForm->refID)) return actor;
		return CaptiveIdentity::Matches(actor, entry.baseID) ? actor : nullptr;
	}

	static Actor* ResolveCaptive(HogtieEntry& entry)
	{
		Actor* actor = CaptiveActor(entry);
		if (actor || !entry.instance || entry.isCorpse) return actor;
		auto* form = LookupForm(entry.refID);
		actor = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
		if (!actor || actor == PlayerCharacter::GetSingleton() || actor->IsDeleted() || actor->GetDead()
			|| actor->lifeState != Actor::kLifeState_Restrained || !CaptiveIdentity::Matches(actor, entry.baseID)) return nullptr;
		entry.Remember(actor);
		return actor;
	}

	static bool IsKnockedDown(Actor* actor)
	{
		if (!actor || !actor->baseProcess) return false;
		SInt32 state = actor->baseProcess->GetKnockedState();
		return state >= MiddleHighProcess::kState_KnockedDown
			&& state <= MiddleHighProcess::kState_Unknown4;
	}

	static bool ActorAnchorWorld(Actor* actor, TargetKind kind, NiVector3& out)
	{
		if (!actor) return false;
		NiNode* root = actor->GetRefNiNode();
		if (root) {
			const char* bone = (kind == TargetKind::WildHorse || kind == TargetKind::OwnedHorse)
				? "Bip01 Neck"
				: "Bip01 Spine1";
			if (NiAVObject* n = FindBone(root, bone)) {
				if (ValidVec(n->m_transformWorld.translate)) {
					out = n->m_transformWorld.translate;
					return true;
				}
			}
			if (NiAVObject* n = FindBone(root, "Bip01 Pelvis")) {
				if (ValidVec(n->m_transformWorld.translate)) {
					out = n->m_transformWorld.translate;
					return true;
				}
			}
		}
		if (!ValidVec(actor->position)) return false;
		out = {actor->position.x, actor->position.y, actor->position.z + 64.0f};
		return true;
	}

	//ActorAnchorWorld for a humanoid, read from the captive's bound bones
	static bool HogtieAnchor(Actor* actor, const CowboyLassoVisuals::HogtieBones& bones, NiVector3& out)
	{
		NiAVObject* const nodes[] = {bones.spine1, bones.bipPelvis};
		for (NiAVObject* n : nodes) {
			if (n && ValidVec(n->m_transformWorld.translate)) {
				out = n->m_transformWorld.translate;
				return true;
			}
		}
		if (!ValidVec(actor->position)) return false;
		out = {actor->position.x, actor->position.y, actor->position.z + 64.0f};
		return true;
	}

	static bool ComputeCameraBasis(NiVector3& origin, NiVector3& fwd, NiVector3& right, NiVector3& up)
	{
		if (!CameraAimRay(origin, fwd)) return false;
		float fl = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
		if (fl < 0.001f) return false;
		fwd.x /= fl;
		fwd.y /= fl;
		fwd.z /= fl;
		//right = normalize(fwd x worldUp)
		right = {fwd.y, -fwd.x, 0};
		float rl = std::sqrt(right.x * right.x + right.y * right.y);
		if (rl < 0.001f) {
			right = {1.0f, 0, 0};
		} else {
			right.x /= rl;
			right.y /= rl;
		}
		//up = right x fwd (true camera-perpendicular up, rotates cleanly with pitch)
		up = {
			right.y * fwd.z - right.z * fwd.y,
			right.z * fwd.x - right.x * fwd.z,
			right.x * fwd.y - right.y * fwd.x};
		return true;
	}

	static bool ActorBoneWorld(Actor* actor, const char* name, NiVector3& out)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root) return false;
		if (NiAVObject* n = FindBone(root, name)) {
			if (ValidVec(n->m_transformWorld.translate)) {
				out = n->m_transformWorld.translate;
				return true;
			}
		}
		return false;
	}

	static NiVector3 ActorSpineAxis(Actor* actor)
	{
		NiVector3 a = {}, b = {};
		if (ActorBoneWorld(actor, "Bip01 Pelvis", a)
			&& (ActorBoneWorld(actor, "Bip01 Spine2", b) || ActorBoneWorld(actor, "Bip01 Neck", b))) {
			float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
			float len = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (len > 2.0f) return {dx / len, dy / len, dz / len};
		}
		return {0, 0, 1.0f};
	}

	static bool PlayerHandAnchor(PlayerCharacter* pc, bool mounted, NiVector3& out)
	{
		if (!pc) return false;
		if (pc->IsThirdPerson()) {
			NiNode* root = pc->GetRefNiNode();
			if (NiAVObject* hand = FindBone(root, "Bip01 R Hand")) {
				if (ValidVec(hand->m_transformWorld.translate)) {
					out = hand->m_transformWorld.translate;
					return true;
				}
			}
		}
		NiVector3 origin, fwd, right, up;
		if (ComputeCameraBasis(origin, fwd, right, up)) {
			//1st person: anchor straight onto the visible 1st-person right hand when IK has posed it in view
			if (!pc->IsThirdPerson() && pc->node1stPerson) {
				if (NiAVObject* fpHand = FindBone(pc->node1stPerson, "Bip01 R Hand")) {
					const NiVector3& p = fpHand->m_transformWorld.translate;
					if (ValidVec(p)) {
						float dx = p.x - origin.x, dy = p.y - origin.y, dz = p.z - origin.z;
						float depth = dx * fwd.x + dy * fwd.y + dz * fwd.z;
						float distSq = dx * dx + dy * dy + dz * dz;
						if (depth >= 12.0f && distSq <= 55.0f * 55.0f) {
							out = {p.x + fwd.x * 1.8f, p.y + fwd.y * 1.8f, p.z + fwd.z * 1.8f};
							return true;
						}
					}
				}
			}
			float downOff = mounted ? 14.0f : 11.0f;
			out = {
				origin.x + fwd.x * 24.0f + right.x * 12.0f - up.x * downOff,
				origin.y + fwd.y * 24.0f + right.y * 12.0f - up.y * downOff,
				origin.z + fwd.z * 24.0f + right.z * 12.0f - up.z * downOff};
			return ValidVec(out);
		}
		out = {pc->position.x, pc->position.y, pc->position.z + 96.0f};
		return ValidVec(out);
	}

	static void ReleaseSpring()
	{
		if (s_state.spring) {
			RagdollSpring::Release(s_state.spring);
			s_state.spring = nullptr;
		}
		if (s_state.pelvisSpring) {
			RagdollSpring::Release(s_state.pelvisSpring);
			s_state.pelvisSpring = nullptr;
		}
		s_state.springBody = nullptr;
	}

	static void ClearRopedHorse()
	{
		UInt32 horseID = s_ropedHorse.exchange(0, std::memory_order_relaxed);
		s_horseWX.store(0, std::memory_order_relaxed);
		s_horseWY.store(0, std::memory_order_relaxed);
		TESForm* form = horseID ? LookupForm(horseID) : nullptr;
		Actor* horse = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
		if (horse && !horse->IsDeleted() && horse->baseForm && horse->baseForm->refID == s_state.targetBaseID) {
			ClearLivingMountMoveMode(horse);
			if (LookupForm(horseID) != horse || horse->IsDeleted()) return;
			if (s_state.wildRestrained && horse->lifeState == Actor::kLifeState_Restrained)
				ThisCall<void>(kAddr_SetLifeState, horse, Actor::kLifeState_Alive);
		}
		s_state.wildRestrained = false;
		s_state.horseLastGroup = 0xFF;
		s_state.horseAnim = MountAnimation::State();
	}

	static int FindHogtieIndex(UInt32 refID)
	{
		if (!refID) return -1;
		for (UInt32 i = 0; i < kMaxHogties; ++i)
			if (s_hogties[i].refID == refID) return (int)i;
		return -1;
	}

	static int FindCarriedHogtieIndex()
	{
		for (UInt32 i = 0; i < kMaxHogties; ++i)
			if (s_hogties[i].refID && s_hogties[i].mode == HogtieMode::Carried) return (int)i;
		return -1;
	}

	static int FindHorseHogtieIndex(UInt32 horseRefID)
	{
		if (!horseRefID) return -1;
		for (UInt32 i = 0; i < kMaxHogties; ++i)
			if (s_hogties[i].refID && s_hogties[i].mode == HogtieMode::OnHorse && s_hogties[i].horseRefID == horseRefID)
				return (int)i;
		return -1;
	}

	static int FindBootHogtieIndex(UInt32 vehicleRefID)
	{
		if (!vehicleRefID) return -1;
		for (UInt32 i = 0; i < kMaxHogties; ++i)
			if (s_hogties[i].refID && s_hogties[i].mode == HogtieMode::InBoot && s_hogties[i].bootRefID == vehicleRefID)
				return (int)i;
		return -1;
	}

	static int FindDumpsterHogtieIndex(UInt32 dumpsterRefID)
	{
		if (!dumpsterRefID) return -1;
		for (UInt32 i = 0; i < kMaxHogties; ++i)
			if (s_hogties[i].refID && s_hogties[i].mode == HogtieMode::InDumpster && s_hogties[i].bootRefID == dumpsterRefID)
				return (int)i;
		return -1;
	}

	static TESObjectREFR* ResolveBoot(UInt32 vehicleRefID)
	{
		TESForm* form = vehicleRefID ? LookupForm(vehicleRefID) : nullptr;
		auto ref = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() && !ref->GetDisabled() && ref->parentCell ? ref : nullptr;
	}

	void OweHorse(UInt32 id, UInt32 base, bool rollback)
	{
		auto& releases = rollback && s_loading ? s_beforeOwed : s_owed;
		UInt32 flags = OwedRelease::Horse;
		if (!base && CaptiveIdentity::Created(id)) flags |= OwedRelease::Rejected;
		if (id && !releases.Add(id, base, flags)) Log("lasso: could not retain horse release %08X", id);
	}

	static bool Claimed(UInt32 id)
	{
		return FindHogtieIndex(id) >= 0 || s_state.targetRefID == id || HorseLead::Active(id)
			|| HorseTethers::Contains(id) || HorseWaitOwnsRestraint(id);
	}

	static void RetryRelease()
	{
		if (!s_owed.count || s_loading) return;
		if (s_releaseCursor >= s_owed.count) s_releaseCursor = 0;
		UInt32 slot = s_releaseCursor++;
		auto entry = s_owed.entries[slot];
		auto* form = LookupForm(entry.id);
		if (!form) return;
		s_owed.Remove(slot);
		if (!form->IsActor() || Claimed(entry.id)) return;
		auto* actor = static_cast<Actor*>(form);
		if (actor == PlayerCharacter::GetSingleton() || actor->IsDeleted() || !actor->baseForm) return;
		bool horse = (entry.flags & OwedRelease::Horse) != 0;
		if (CowboyLassoIsHorse(actor) != horse) return;
		Captive identity;
		identity.refID = entry.id;
		identity.baseID = entry.base;
		if (actor->GetDead() || actor->lifeState != Actor::kLifeState_Restrained) return;
		if ((entry.flags & OwedRelease::KeepLife) && !actor->GetDisabled()) return;
		if ((entry.base || !(entry.flags & OwedRelease::Rejected)) && CaptiveActor(identity) != actor) return;
		if (entry.flags & (OwedRelease::Enable | OwedRelease::Unpin)) {
			unsigned gen = s_generation;
			auto base = actor->baseForm->refID;
			bool unpin = (entry.flags & OwedRelease::Unpin) != 0;
			bool enabled = true;
			if (entry.flags & OwedRelease::Enable) enabled = BootAccess::RestoreOrphan(actor, unpin);
			else if (unpin) BootAccess::Unpin(actor);
			if (gen != s_generation || LookupForm(entry.id) != actor || actor->IsDeleted() || !actor->baseForm
				|| actor->baseForm->refID != base || Claimed(entry.id)) return;
			if (!enabled) {
				s_owed.Add(entry.id, entry.base, entry.flags);
				return;
			}
		}
		if (!(entry.flags & OwedRelease::KeepLife) && !actor->GetDead() && actor->lifeState == Actor::kLifeState_Restrained)
			ThisCall<void>(kAddr_SetLifeState, actor, Actor::kLifeState_Alive);
	}

	static void ClearPlayerAction();

	static void ClearHogtieSlot(UInt32 idx, bool restoreLife)
	{
		if (idx >= kMaxHogties) return;
		unsigned gen = s_generation;
		Captive entry = s_hogties[idx];
		if (!entry.refID) return;
		if (restoreLife && !entry.isCorpse && !LookupForm(entry.refID)) {
			UInt32 flags = entry.stored || entry.lostHost || entry.legacyBoot ? OwedRelease::Enable : 0;
			if (entry.addedPersistence) flags |= OwedRelease::Unpin;
			if (flags && entry.priorLife != kLifeAlive) flags |= OwedRelease::KeepLife;
			if (flags || entry.priorLife == kLifeAlive) s_owed.Add(entry.refID, entry.baseID, flags);
		} else if (restoreLife && !entry.isCorpse && !CaptiveActor(entry)) {
			s_owed.Reject(entry.refID, entry.priorLife, entry.stored || entry.lostHost || entry.legacyBoot, entry.addedPersistence);
		}
		s_hogties[idx] = HogtieEntry();
		if (s_action.targetRefID == entry.refID) ClearPlayerAction();
		if (entry.mode == HogtieMode::Carried || entry.mode == HogtieMode::OnHorse || entry.mode == HogtieMode::InBoot)
			MountProxyPair::Unbind(entry.refID);
		Actor* actor = CaptiveActor(entry);
		s_carry[idx].Release(actor);
		if (gen != s_generation || s_hogties[idx].refID || CaptiveActor(entry) != actor) return;
		if (actor && entry.addedPersistence && restoreLife) {
			BootAccess::Unpin(actor);
			if (gen != s_generation || s_hogties[idx].refID || CaptiveActor(entry) != actor) return;
		}
		if (!restoreLife || !actor || actor->GetDead()) return;
		UInt8 state = kLifeAlive;
		if (ReleaseLifeState(actor->lifeState, entry.priorLife, state))
			ThisCall<void>(kAddr_SetLifeState, actor, (UInt32)state);
	}

	static bool ProbeFloorZ(Actor* ignoreA, Actor* ignoreB, float x, float y, float refZ, float& outZ)
	{
		outZ = refZ;
		if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(refZ)) return false;
		Actor* filtActor = ignoreB ? ignoreB : ignoreA;
		if (!filtActor) return false;
		SceneQueries::RayRequest req = {};
		req.from = {x, y, refZ + 48.0f};
		req.to = {x, y, refZ - 160.0f};
		req.filterInfo = VehicleFilterInfo(filtActor, 37);
		req.ignoreA = ignoreA ? ignoreA->refID : 0;
		req.ignoreB = ignoreB ? ignoreB->refID : 0;
		float frac = 1.0f;
		SceneQueries::RayOutputs res = {};
		res.fraction = &frac;
		if (SceneQueries::ProbeRay(CowboyLassoSceneContext(), req, res) && frac > 0.001f && frac < 1.0f) {
			outZ = (refZ + 48.0f) - 208.0f * frac;
			return std::isfinite(outZ);
		}
		return false;
	}

	static void SyncActorPos(Actor* npc, const NiVector3& pos)
	{
		if (!npc || !ValidVec(pos)) return;
		if (npc->position.x == pos.x && npc->position.y == pos.y && npc->position.z == pos.z) return;
		TeleportActor(npc, pos);
	}

	struct ShoutCooldownSlot {
		UInt32 refID = 0;
		DWORD tick = 0;
	};
	static ShoutCooldownSlot s_shoutCooldowns[4] = {};
	static UInt32 s_shoutNextSlot = 0;

	static void PlayCaptiveHitShout(Actor* npc, PlayerCharacter* pc)
	{
		if (!npc || !pc || npc->typeID != kFormType_Character || npc->GetDead()
			|| npc->IsDeleted() || npc->GetDisabled() || !npc->GetRefNiNode())
			return;
		if (!ValidVec(npc->position) || !ValidVec(pc->position)) return;
		if (Dist3({pc->position.x, pc->position.y, pc->position.z},
				{npc->position.x, npc->position.y, npc->position.z})
			> 1100.0f)
			return;
		UInt32 npcID = npc->refID;
		DWORD now = GetTickCount();
		for (auto& slot : s_shoutCooldowns) {
			if (slot.refID == npcID && (now - slot.tick) < 1600u) return;
		}
		TESForm* topicForm = LookupForm(kTopic_Hit);
		if (!topicForm || topicForm->typeID != kFormType_TESTopic) return;
		bool updated = false;
		for (auto& slot : s_shoutCooldowns) {
			if (slot.refID == npcID) {
				slot.tick = now;
				updated = true;
				break;
			}
		}
		if (!updated) {
			s_shoutCooldowns[s_shoutNextSlot] = {npcID, now};
			s_shoutNextSlot = (s_shoutNextSlot + 1) & 3u;
		}
		Sound sound;
		//vtable +0x13C (TESObjectREFR::SayTopic, 0x578A80) plays positional voice on alive ragdolled/restrained actors
		npc->SayTopic(&sound, static_cast<TESTopic*>(topicForm), pc, false, false, false, 0, false);
		if (sound.soundKey != 0xFFFFFFFFu)
			Log("cowboy lasso: hit shout %08X key=%08X", npcID, sound.soundKey);
	}

	static void ClearPlayerAction()
	{
		s_action = PlayerActionState();
		s_actionActive.store(0, std::memory_order_relaxed);
	}

	static void BeginPlayerAction(PlayerActionKind kind, UInt32 targetRefID, float duration, const NiVector3& targetPos)
	{
		s_action = PlayerActionState();
		s_action.kind = kind;
		s_action.targetRefID = targetRefID;
		s_action.duration = duration > 0.05f ? duration : 0.45f;
		s_action.targetPos = targetPos;
		s_actionActive.store(kind != PlayerActionKind::None ? 1u : 0u, std::memory_order_relaxed);
	}

	static void BeginHogtieTransition(HogtieEntry& entry, float duration, float arcZ, float delay = 0.0f)
	{
		NiVector3 from = entry.havePoseAnchor ? entry.lastPoseAnchor : entry.lastPos;
		if (!ValidVec(from)) return;
		entry.transActive = true;
		entry.transFrom = from;
		entry.transFromYaw = entry.havePoseAnchor ? entry.lastPoseYaw : entry.yaw;
		entry.transFromPosture = entry.lastPosture;
		entry.transDelay = delay > 0.0f ? delay : 0.0f;
		entry.transElapsed = 0.0f;
		entry.transDuration = duration > 0.05f ? duration : 0.25f;
		entry.transArcZ = arcZ;
	}

	static bool UnpinBoot(UInt32 idx, Actor* actor)
	{
		auto& entry = s_hogties[idx];
		if (!actor || !entry.addedPersistence) return true;
		unsigned gen = s_generation;
		UInt32 id = entry.refID;
		entry.addedPersistence = false;
		BootAccess::Unpin(actor);
		return gen == s_generation && entry.refID == id && CaptiveActor(entry) == actor;
	}

	static void DropHogtieToFloor(PlayerCharacter* pc, UInt32 idx, bool inFrontOfPlayer, bool announce, bool animate = false)
	{
		if (idx >= kMaxHogties || !s_hogties[idx].refID) return;
		UInt32 refID = s_hogties[idx].refID;
		if (s_hogties[idx].addedPersistence && !UnpinBoot(idx, CaptiveActor(s_hogties[idx]))) return;
		bool wasElevated = s_hogties[idx].mode != HogtieMode::Ground && s_hogties[idx].mode != HogtieMode::InDumpster;
		bool playAnim = animate && inFrontOfPlayer && wasElevated && pc
			&& CowboyLassoPlayerHorseRefID() == 0 && !pc->GetDead() && !pc->GetHasKnockedState();
		if (wasElevated) BeginHogtieTransition(s_hogties[idx], playAnim ? 0.36f : 0.26f, playAnim ? 8.0f : 12.0f, 0.0f);
		MountProxyPair::Unbind(refID);
		BootBed::Frame boot;
		auto* vehicle = s_hogties[idx].mode == HogtieMode::InBoot ? ResolveBoot(s_hogties[idx].bootRefID) : nullptr;
		bool fromBoot = Local(pc, vehicle) && BootBed::Find(vehicle, boot);
		TESObjectREFR* fromDumpster = s_hogties[idx].mode == HogtieMode::InDumpster ? DumpsterHide::ResolveDumpster(s_hogties[idx].bootRefID) : nullptr;
		bool haveExit = s_hogties[idx].haveExit;
		s_hogties[idx].haveExit = false;
		s_hogties[idx].mode = HogtieMode::Ground;
		s_hogties[idx].horseRefID = 0;
		s_hogties[idx].bootRefID = 0;
		s_hogties[idx].floorCheckTimer = 0;
		Actor* npc = CaptiveActor(s_hogties[idx]);
		s_carry[idx].Release(npc);
		s_hogties[idx].haveFloorZ = false;
		if (!Local(pc, npc)) {
			if (npc && haveExit && !npc->GetDisabled()) SyncActorPos(npc, s_hogties[idx].exitPos);
			s_hogties[idx].transActive = false;
			s_hogties[idx].havePoseAnchor = false;
			if (s_action.targetRefID == refID) ClearPlayerAction();
			return;
		}
		float tx = npc->position.x, ty = npc->position.y, tz = npc->position.z;
		if (fromBoot) {
			//a body left where it lay would be set down inside the hull
			NiVector3 tail = BootBed::Offset(boot, -BootBed::kTail, 0, 0);
			tx = tail.x;
			ty = tail.y;
			tz = tail.z;
		} else if (Local(pc, fromDumpster)) {
			NiVector3 out = DumpsterHide::ExitPos(fromDumpster, pc);
			tx = out.x;
			ty = out.y;
			tz = out.z;
		}
		if (inFrontOfPlayer && pc && ValidVec(pc->position)) {
			float yaw = std::isfinite(pc->rotation.z) ? pc->rotation.z : 0;
			tx = pc->position.x + std::sin(yaw) * 40.0f;
			ty = pc->position.y + std::cos(yaw) * 40.0f;
			tz = pc->position.z;
			s_hogties[idx].yaw = yaw + 1.5707963f;
		}
		float z = tz;
		ProbeFloorZ(npc, pc, tx, ty, tz, z);
		s_hogties[idx].floorZ = z;
		s_hogties[idx].haveFloorZ = true;
		SyncActorPos(npc, {tx, ty, z});
		s_hogties[idx].lastPos = {tx, ty, z + 12.0f};
		if (playAnim)
			BeginPlayerAction(PlayerActionKind::SetDown, refID, kSetDownAnimDuration, {tx, ty, z + 12.0f});
		else
			CowboyLassoVisuals::PlayCue({tx, ty, z}, CowboyLassoVisuals::AudioCue::Heave, 0.80f);
		if (announce) CornerMessage("Set captive down.");
		Log("cowboy lasso: placed hogtied %08X on floor z=%.1f", refID, z);
	}

	static void EnterHogtieRestraint(Actor* actor);
	static void ReleaseActive(const char* reason, bool playSound, const char* msg = nullptr);

	static const char* MountText(TESObjectREFR* mount, const char* text, char (&out)[160])
	{
		return MountNoun::Expand(text, MountAbility::Noun(ProfileForVehicle(mount)), out);
	}

	static void MountMessage(TESObjectREFR* mount, const char* text)
	{
		char message[160];
		CornerMessage(MountText(mount, text, message));
	}

	static bool PickUpHogtie(PlayerCharacter* pc, UInt32 idx)
	{
		if (!pc || idx >= kMaxHogties || !s_hogties[idx].refID) return false;
		if (FindCarriedHogtieIndex() >= 0) return false;
		Actor* npc = CaptiveActor(s_hogties[idx]);
		if (!Local(pc, npc) || npc->GetDead() || Child(npc)) return false;
		if (s_state.phase == Phase::CaughtRagdoll && s_state.targetRefID == npc->refID) {
			UInt32 id = npc->refID;
			ReleaseActive("picked-up", false);
			npc = CaptiveActor(s_hogties[idx]);
			if (!Local(pc, npc) || npc->GetDead() || s_hogties[idx].refID != id) return false;
		}
		HogtieMode prevMode = s_hogties[idx].mode;
		NiVector3 fromPos = s_hogties[idx].havePoseAnchor ? s_hogties[idx].lastPoseAnchor : s_hogties[idx].lastPos;
		if (!ValidVec(fromPos)) fromPos = npc->position;
		UInt32 npcID = npc->refID;
		unsigned gen = s_generation;
		EnterHogtieRestraint(npc);
		if (gen != s_generation || s_hogties[idx].refID != npcID) return false;
		npc = CaptiveActor(s_hogties[idx]);
		if (!Local(pc, npc) || npc->GetDead()) return false;
		if (!UnpinBoot(idx, npc)) return false;
		bool fromGround = prevMode == HogtieMode::Ground;
		BeginHogtieTransition(s_hogties[idx], fromGround ? 0.42f : 0.34f, 14.0f, fromGround ? 0.32f : 0.06f);
		MountProxyPair::Unbind(npc->refID);
		MountProxyPair::BindVehicle(npc, pc, 0);
		SyncActorPos(npc, pc->position);
		s_carry[idx].Hold(npc, false);
		s_hogties[idx].mode = HogtieMode::Carried;
		s_hogties[idx].followWait = 0;
		s_hogties[idx].haveExit = false;
		s_hogties[idx].horseRefID = 0;
		s_hogties[idx].bootRefID = 0;
		BeginPlayerAction(fromGround ? PlayerActionKind::PickUp : PlayerActionKind::Stow,
			npc->refID, fromGround ? kPickUpAnimDuration : kStowAnimDuration, fromPos);
		Log("cowboy lasso: picked up hogtied %08X", npc->refID);
		return true;
	}

	static bool AvailableMount(Actor* horse)
	{
		return !AnySessionDriving(horse->refID) && !SeatOccupancy::Count(horse->refID);
	}

	static bool StowCarriedOnHorse(PlayerCharacter* pc, UInt32 idx, Actor* horse)
	{
		if (!Local(pc, horse) || idx >= kMaxHogties || !s_hogties[idx].refID) return false;
		Actor* npc = CaptiveActor(s_hogties[idx]);
		if (!Local(pc, npc) || npc->GetDead()) return false;
		BeginHogtieTransition(s_hogties[idx], 0.34f, 14.0f, 0.06f);
		MountProxyPair::Unbind(npc->refID);
		MountProxyPair::BindVehicle(npc, horse, 0);
		s_hogties[idx].mode = HogtieMode::OnHorse;
		s_hogties[idx].horseRefID = horse->refID;
		float hyaw = std::isfinite(horse->rotation.z) ? horse->rotation.z : 0;
		NiVector3 behind = {
			horse->position.x - std::sin(hyaw) * 34.0f,
			horse->position.y - std::cos(hyaw) * 34.0f,
			horse->position.z};
		SyncActorPos(npc, behind);
		s_carry[idx].Hold(npc, false);
		BeginPlayerAction(PlayerActionKind::Stow, npc->refID, kStowAnimDuration,
			{behind.x, behind.y, horse->position.z + 96.0f});
		Log("cowboy lasso: stowed hogtied %08X on horse %08X", npc->refID, horse->refID);
		return true;
	}

	static bool StowCarriedInBoot(PlayerCharacter* pc, UInt32 idx, TESObjectREFR* vehicle)
	{
		BootBed::Frame boot;
		if (!Local(pc, vehicle) || idx >= kMaxHogties || !s_hogties[idx].refID || !BootBed::Find(vehicle, boot)) return false;
		Actor* npc = CaptiveActor(s_hogties[idx]);
		if (!Local(pc, npc) || npc->GetDead()) return false;
		unsigned gen = s_generation;
		UInt32 id = npc->refID;
		UInt32 car = vehicle->refID;
		bool pin = BootAccess::Pin(npc);
		if (gen != s_generation || s_hogties[idx].refID != id || CaptiveActor(s_hogties[idx]) != npc) return false;
		if (!npc->IsPersistent() || s_hogties[idx].mode != HogtieMode::Carried || ResolveBoot(car) != vehicle) {
			if (pin) BootAccess::Unpin(npc);
			return false;
		}
		s_hogties[idx].addedPersistence = pin;
		BeginHogtieTransition(s_hogties[idx], 0.34f, 14.0f, 0.06f);
		MountProxyPair::Unbind(npc->refID);
		MountProxyPair::BindVehicle(npc, vehicle, 0);
		s_hogties[idx].mode = HogtieMode::InBoot;
		s_hogties[idx].horseRefID = 0;
		s_hogties[idx].bootRefID = vehicle->refID;
		s_hogties[idx].exitPos = BootBed::Offset(boot, -BootBed::kTail, 0, 0);
		s_hogties[idx].haveExit = true;
		SyncActorPos(npc, boot.bed);
		s_carry[idx].Hold(npc, false);
		BeginPlayerAction(PlayerActionKind::Stow, npc->refID, kStowAnimDuration, boot.bed);
		Log("cowboy lasso: stowed hogtied %08X in the boot of %08X", npc->refID, vehicle->refID);
		return true;
	}

	static void ScheduleDumpsterCloseSound(const NiVector3& pos)
	{
		s_dumpsterClosePos = pos;
		s_dumpsterCloseTimer = DumpsterHide::kCloseDelay;
	}

	static bool StowCarriedInDumpster(PlayerCharacter* pc, UInt32 idx, TESObjectREFR* dumpster)
	{
		if (!Local(pc, dumpster) || idx >= kMaxHogties || !s_hogties[idx].refID || !DumpsterHide::IsDumpster(dumpster)) return false;
		if (FindDumpsterHogtieIndex(dumpster->refID) >= 0) {
			CornerMessage("There is already a body in this dumpster.");
			return false;
		}
		UInt32 npcID = s_hogties[idx].refID;
		UInt32 dumpsterID = dumpster->refID;
		Actor* npc = CaptiveActor(s_hogties[idx]);
		if (!Local(pc, npc)) return false;
		NiVector3 inside = DumpsterHide::InteriorPos(dumpster);
		unsigned gen = s_generation;
		if (!npc->GetDead()) PlayCaptiveHitShout(npc, pc);
		if (gen != s_generation || s_hogties[idx].refID != npcID) return false;
		npc = CaptiveActor(s_hogties[idx]);
		dumpster = DumpsterHide::ResolveDumpster(dumpsterID);
		if (!Local(pc, npc) || !Local(pc, dumpster)) return false;
		MountProxyPair::Unbind(npc->refID);
		s_hogties[idx].mode = HogtieMode::InDumpster;
		s_hogties[idx].horseRefID = 0;
		s_hogties[idx].bootRefID = dumpster->refID;
		s_hogties[idx].exitPos = DumpsterHide::ExitPos(dumpster, pc);
		s_hogties[idx].haveExit = true;
		s_hogties[idx].isCorpse = npc->GetDead();
		s_hogties[idx].lastPos = inside;
		SyncActorPos(npc, inside);
		s_carry[idx].Hold(npc, true);
		DumpsterHide::PlayLidSound(inside, true);
		CowboyLassoVisuals::PlayCue(inside, CowboyLassoVisuals::AudioCue::Heave, 0.85f);
		ScheduleDumpsterCloseSound(inside);
		BeginPlayerAction(PlayerActionKind::Stow, 0, kStowAnimDuration, inside);
		s_action.midCuePlayed = true;
		Log("cowboy lasso: hid captive %08X in dumpster %08X", npc->refID, dumpster->refID);
		return true;
	}

	static void UntieIndex(UInt32 idx, bool announce);

	//empty on return, kMaxHogties when the evicted captive could not be let go
	static UInt32 TakeHogtieSlot()
	{
		HogtieSlotFacts facts[kMaxHogties];
		for (UInt32 i = 0; i < kMaxHogties; ++i) {
			facts[i].used = s_hogties[i].refID != 0;
			facts[i].corpse = s_hogties[i].isCorpse && s_hogties[i].mode == HogtieMode::InDumpster;
			//evicting a garaged captive would strand a disabled actor
			facts[i].carried = s_hogties[i].mode != HogtieMode::Ground;
			facts[i].tiedAtTick = s_hogties[i].tiedAtTick;
		}
		UInt32 slot = PickHogtieSlot(facts, kMaxHogties, GetTickCount());
		if (slot >= kMaxHogties || !s_hogties[slot].refID) return slot;
		unsigned gen = s_generation;
		if (facts[slot].corpse) {
			Captive entry = s_hogties[slot];
			auto* body = CaptiveActor(entry);
			if (body && body->GetDead() && entry.haveExit) {
				SyncActorPos(body, entry.exitPos);
				if (gen != s_generation || s_hogties[slot].refID != entry.refID || CaptiveActor(entry) != body) return kMaxHogties;
			}
			ClearHogtieSlot(slot, false);
		} else if (!facts[slot].carried) UntieIndex(slot, false);
		if (gen != s_generation) return kMaxHogties;
		if (!s_hogties[slot].refID) return slot;
		CornerMessage("No room for another captive. Free one first.");
		return kMaxHogties;
	}

	static bool StowGrabbedCorpseInDumpster(PlayerCharacter* pc, Actor* corpse, TESObjectREFR* dumpster)
	{
		if (!Local(pc, dumpster) || !Local(pc, corpse) || Child(corpse) || !corpse->GetDead() || !DumpsterHide::IsDumpster(dumpster)) return false;
		if (FindDumpsterHogtieIndex(dumpster->refID) >= 0) {
			CornerMessage("There is already a body in this dumpster.");
			return false;
		}
		UInt32 corpseID = corpse->refID;
		if (CaptiveIdentity::Created(corpseID) && !CaptiveIdentity::Base(corpse)) return false;
		UInt32 baseID = corpse->baseForm ? corpse->baseForm->refID : 0;
		UInt32 dumpsterID = dumpster->refID;
		float yaw = std::isfinite(corpse->rotation.z) ? corpse->rotation.z : 0.0f;
		unsigned gen = s_generation;
		DumpsterHide::ReleasePlayerGrab(pc);
		if (gen != s_generation) return false;
		corpse = ResolveActor(corpseID);
		dumpster = DumpsterHide::ResolveDumpster(dumpsterID);
		if (!corpse || !dumpster) return false;

		int existing = FindHogtieIndex(corpseID);
		UInt32 slot = existing >= 0 ? (UInt32)existing : TakeHogtieSlot();
		if (slot >= kMaxHogties) return false;
		corpse = ResolveActor(corpseID);
		dumpster = DumpsterHide::ResolveDumpster(dumpsterID);
		if (gen != s_generation || !Local(pc, corpse) || !Local(pc, dumpster)
			|| !corpse->GetDead() || !corpse->baseForm || corpse->baseForm->refID != baseID
			|| FindDumpsterHogtieIndex(dumpsterID) >= 0) return false;
		if (existing >= 0) ClearHogtieSlot(slot, false);
		NiVector3 inside = DumpsterHide::InteriorPos(dumpster);
		s_hogties[slot] = HogtieEntry();
		s_hogties[slot].refID = corpseID;
		s_hogties[slot].Remember(corpse);
		s_hogties[slot].mode = HogtieMode::InDumpster;
		s_hogties[slot].bootRefID = dumpsterID;
		s_hogties[slot].exitPos = DumpsterHide::ExitPos(dumpster, pc);
		s_hogties[slot].haveExit = true;
		s_hogties[slot].isCorpse = true;
		s_hogties[slot].yaw = yaw;
		s_hogties[slot].lastPos = inside;
		s_hogties[slot].tiedAtTick = GetTickCount();
		SyncActorPos(corpse, inside);
		s_carry[slot].Hold(corpse, true);
		DumpsterHide::PlayLidSound(inside, true);
		CowboyLassoVisuals::PlayCue(inside, CowboyLassoVisuals::AudioCue::Heave, 0.85f);
		ScheduleDumpsterCloseSound(inside);
		BeginPlayerAction(PlayerActionKind::Stow, 0, kStowAnimDuration, inside);
		s_action.midCuePlayed = true;
		Log("cowboy lasso: hid corpse %08X in dumpster %08X", corpseID, dumpsterID);
		return true;
	}

	static bool PullOutOfDumpster(PlayerCharacter* pc, UInt32 idx)
	{
		if (!pc || idx >= kMaxHogties || !s_hogties[idx].refID || s_hogties[idx].mode != HogtieMode::InDumpster)
			return false;
		TESObjectREFR* dumpster = DumpsterHide::ResolveDumpster(s_hogties[idx].bootRefID);
		if (!Local(pc, dumpster)) return false;
		NiVector3 lidPos = DumpsterHide::InteriorPos(dumpster);
		UInt32 refID = s_hogties[idx].refID;
		bool isCorpse = s_hogties[idx].isCorpse;
		Actor* npc = CaptiveActor(s_hogties[idx]);
		if (!Local(pc, npc)) return false;
		DumpsterHide::PlayLidSound(lidPos, true);
		ScheduleDumpsterCloseSound(lidPos);
		if (isCorpse || npc->GetDead()) {
			NiVector3 out = DumpsterHide::ExitPos(dumpster, pc);
			float z = out.z;
			ProbeFloorZ(npc, pc, out.x, out.y, out.z, z);
			ClearHogtieSlot(idx, true);
			npc = ResolveActor(refID);
			if (!Local(pc, npc)) return false;
			SyncActorPos(npc, {out.x, out.y, z + 18.0f});
			hkpRigidBody* torso = Ragdoll::FindRagdollTorso(npc);
			if (torso && RagdollSpring::WritableWorld(torso)) {
				hkVector4 nudge = {0.0f, 0.0f, -0.4f, 0.0f};
				torso->motion.SetLinearVelocity(&nudge);
			}
			CowboyLassoVisuals::PlayCue({out.x, out.y, z}, CowboyLassoVisuals::AudioCue::Heave, 0.85f);
			CornerMessage("Pulled body out of the dumpster.");
			Log("cowboy lasso: pulled corpse %08X from dumpster", refID);
			return true;
		}
		return PickUpHogtie(pc, idx);
	}

	static void WakeActor(Actor* actor)
	{
		if (!actor || actor->GetDead()) return;
		//0x88B740 restores fatigue back up to base so 0x920150/0x920B80 lets them stand up
		unsigned gen = s_generation;
		UInt32 id = actor->refID;
		ThisCall<void>(kAddr_RestoreActorValue, actor, kAVCode_Fatigue, 1000.0f);
		if (gen != s_generation || ResolveActor(id) != actor) return;
		if (actor->baseProcess && actor->baseProcess->processLevel <= 1 && IsKnockedDown(actor))
			actor->baseProcess->FinishKnockdown(actor);
	}

	static bool IsRagdollState(Actor* actor)
	{
		if (!actor || !actor->baseProcess) return false;
		SInt32 state = actor->baseProcess->GetKnockedState();
		return state >= MiddleHighProcess::kState_KnockedDown
			&& state <= MiddleHighProcess::kState_Unknown5;
	}

	static void EnterHogtieRestraint(Actor* actor)
	{
		if (!actor || actor->GetDead()) return;
		UInt32 id = actor->refID;
		//exit dynamic Havok ragdoll into keyframed restrained state so the hogtied pose never fights Havok
		unsigned gen = s_generation;
		WakeActor(actor);
		if (gen != s_generation || ResolveActor(id) != actor) return;
		if (!actor->GetDead() && actor->lifeState == Actor::kLifeState_Alive)
			ThisCall<void>(kAddr_SetLifeState, actor, Actor::kLifeState_Restrained);
	}

	static void ReleaseActive(const char* reason, bool playSound, const char* msg)
	{
		if (s_stopping) return;
		s_stopping = true;
		++s_generation;
		UInt32 base = s_state.targetBaseID;
		UInt32 wakeID = 0;
		UInt32 reHogtieID = 0;
		if (s_state.phase == Phase::CaughtRagdoll && s_state.targetRefID
			&& (!reason || std::strcmp(reason, "hogtied") != 0)) {
			if (FindHogtieIndex(s_state.targetRefID) < 0)
				wakeID = s_state.targetRefID;
			else if (!reason || std::strcmp(reason, "untied") != 0)
				reHogtieID = s_state.targetRefID;
		}
		ReleaseSpring();
		ClearRopedHorse();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (playSound && pc)
			ContextActionAudio::PlayAt(pc->position, ContextActionAudio::Cue::Untether);
		if (msg) CornerMessage(msg);
		if (s_state.phase != Phase::Idle)
			Log("cowboy lasso: released (%s) target %08X", reason ? reason : "end", s_state.targetRefID);
		bool keepMounted = s_state.mountedInput;
		float keepMountedTimer = s_state.mountedActiveTimer;
		s_state = LassoState();
		s_state.mountedInput = keepMounted;
		s_state.mountedActiveTimer = keepMountedTimer;
		s_caughtActive.store(0, std::memory_order_relaxed);
		s_pullHeld.store(0, std::memory_order_relaxed);
		s_pullEdge.store(0, std::memory_order_relaxed);
		if (pc) CowboyLassoVisuals::SetHeldWeaponHidden(pc, false);
		CowboyLassoVisuals::HideActive();
		s_stopping = false;
		if (!wakeID && !reHogtieID) return;
		auto* target = ResolveActor(wakeID ? wakeID : reHogtieID);
		if (!Local(pc, target) || !target->baseForm || target->baseForm->refID != base) return;
		if (wakeID) WakeActor(target);
		else if (FindHogtieIndex(reHogtieID) >= 0) EnterHogtieRestraint(target);
	}

	static void UntieIndex(UInt32 idx, bool announce)
	{
		if (idx >= kMaxHogties || !s_hogties[idx].refID) return;
		UInt32 refID = s_hogties[idx].refID;
		Captive entry = s_hogties[idx];
		unsigned gen = s_generation;
		if (entry.haveExit) {
			auto* actor = CaptiveActor(entry);
			if (actor && !actor->GetDisabled() && !Local(PlayerCharacter::GetSingleton(), actor)) {
				SyncActorPos(actor, entry.exitPos);
				if (gen != s_generation || s_hogties[idx].refID != refID || CaptiveActor(entry) != actor) return;
			}
		}
		ClearHogtieSlot(idx, true);
		if (gen != s_generation || FindHogtieIndex(refID) >= 0) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		Actor* npc = CaptiveActor(entry);
		if (!Local(pc, npc) || npc->GetDead()) return;
		if (entry.mode != HogtieMode::Ground) {
			BootBed::Frame boot;
			auto* vehicle = entry.mode == HogtieMode::InBoot ? ResolveBoot(entry.bootRefID) : nullptr;
			auto* fromDumpster = entry.mode == HogtieMode::InDumpster ? DumpsterHide::ResolveDumpster(entry.bootRefID) : nullptr;
			bool fromBoot = Local(pc, vehicle) && BootBed::Find(vehicle, boot);
			//a captive untied in a boot or dumpster stands up outside it, never inside the hull
			NiVector3 at = fromBoot ? BootBed::Offset(boot, -BootBed::kTail, 0, 0)
									: (Local(pc, fromDumpster) ? DumpsterHide::ExitPos(fromDumpster, pc) : npc->position);
			float z = at.z;
			ProbeFloorZ(npc, pc, at.x, at.y, at.z, z);
			SyncActorPos(npc, {at.x, at.y, z});
		}
		NiVector3 cuePos = npc->position;
		WakeActor(npc);
		ContextActionAudio::PlayAt(cuePos, ContextActionAudio::Cue::Untether);
		if (announce) CornerMessage("Untied captive.");
		Log("cowboy lasso: untied %08X", refID);
	}

	static bool EligibleTarget(Actor* actor, PlayerCharacter* pc, UInt32 playerHorseID);

	static float PointSegmentDistSq(const Vec3& p, const Vec3& a, const Vec3& b)
	{
		float abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
		float lenSq = abx * abx + aby * aby + abz * abz;
		float t = 0;
		if (lenSq > 0.0001f) {
			t = ((p.x - a.x) * abx + (p.y - a.y) * aby + (p.z - a.z) * abz) / lenSq;
			t = Clamp(t, 0.0f, 1.0f);
		}
		float cx = a.x + abx * t - p.x;
		float cy = a.y + aby * t - p.y;
		float cz = a.z + abz * t - p.z;
		return cx * cx + cy * cy + cz * cz;
	}

	static bool InRange(Actor* actor, const Vec3& from, const Vec3& to)
	{
		if (!actor || actor->IsDeleted() || actor->GetDisabled() || !ValidVec(actor->position)) return false;
		constexpr float kReachFromOrigin = 256.0f;
		float padding = kReachFromOrigin * (actor->scale > 1 ? actor->scale : 1) + kCatchRadius * 1.45f;
		float distance = PointSegmentDistSq({actor->position.x, actor->position.y, actor->position.z}, from, to);
		if (distance <= padding * padding) return true;
		float fallen = padding + 384.0f;
		return distance <= fallen * fallen && (actor->GetDead() || IsKnockedDown(actor));
	}

	static void StartThrow(PlayerCharacter* pc, bool mounted, float chargeFrac)
	{
		if (!pc) return;
		NiVector3 camOrigin, camDir;
		if (!CameraAimRay(camOrigin, camDir)) return;
		NiVector3 hand;
		if (!PlayerHandAnchor(pc, mounted, hand)) return;

		//converge camera crosshair to actual hand origin so 3rd-person throws fly on crosshair
		NiVector3 aimPoint = {
			camOrigin.x + camDir.x * kMaxThrowRange,
			camOrigin.y + camDir.y * kMaxThrowRange,
			camOrigin.z + camDir.z * kMaxThrowRange};
		Vec3 aimEnd = {aimPoint.x, aimPoint.y, aimPoint.z};
		UInt32 horseID = CowboyLassoPlayerHorseRefID();
		SceneQueries::RayRequest req = {};
		req.from = camOrigin;
		req.to = aimPoint;
		req.filterInfo = VehicleFilterInfo(pc, 37);
		req.ignoreA = pc->refID;
		req.ignoreB = horseID;
		float frac = 1.0f;
		SceneQueries::RayOutputs res = {};
		res.fraction = &frac;
		if (SceneQueries::ProbeRay(CowboyLassoSceneContext(), req, res) && frac > 0.02f && frac < 1.0f) {
			aimPoint.x = camOrigin.x + (aimPoint.x - camOrigin.x) * frac;
			aimPoint.y = camOrigin.y + (aimPoint.y - camOrigin.y) * frac;
			aimPoint.z = camOrigin.z + (aimPoint.z - camOrigin.z) * frac;
		}

		//aim-based disarm & hat whip-off: weapon hand takes priority over head/hat, both over torso catch
		UInt32 disarmID = 0;
		UInt32 hatID = 0;
		if (ProcessManager* pm = ProcessManager::Get()) {
			float bestWepDistSq = 1e9f;
			NiVector3 bestWepPos = {};
			float bestHatDistSq = 1e9f;
			NiVector3 bestHatPos = {};
			for (auto* node = pm->highActors.Head(); node; node = node->next) {
				Actor* a = node->data;
				if (!a || a->GetDead() || !InRange(a, {camOrigin.x, camOrigin.y, camOrigin.z}, aimEnd)
					|| !EligibleTarget(a, pc, horseID) || FindHogtieIndex(a->refID) >= 0) continue;
				NiVector3 chestPos;
				if (!ActorAnchorWorld(a, TargetKind::Humanoid, chestPos)) continue;
				if (LassoDisarm::CanDisarm(a)) {
					NiVector3 wepPos;
					if (LassoDisarm::FindWeaponWorldPos(a, wepPos)
						&& AimSelectsDisarm({camOrigin.x, camOrigin.y, camOrigin.z}, {camDir.x, camDir.y, camDir.z},
							{wepPos.x, wepPos.y, wepPos.z}, {chestPos.x, chestPos.y, chestPos.z}, kMaxThrowRange)) {
						float along = 0.0f;
						float d2 = RayPointDistSq({camOrigin.x, camOrigin.y, camOrigin.z}, {camDir.x, camDir.y, camDir.z},
							{wepPos.x, wepPos.y, wepPos.z}, along);
						if (d2 < bestWepDistSq) {
							bestWepDistSq = d2;
							disarmID = a->refID;
							bestWepPos = wepPos;
						}
					}
				}
				if (LassoDisarm::CanKnockHat(a)) {
					NiVector3 hatPos;
					if (LassoDisarm::FindHatWorldPos(a, hatPos)
						&& AimSelectsHat({camOrigin.x, camOrigin.y, camOrigin.z}, {camDir.x, camDir.y, camDir.z},
							{hatPos.x, hatPos.y, hatPos.z}, {chestPos.x, chestPos.y, chestPos.z}, kMaxThrowRange)) {
						float along = 0.0f;
						float d2 = RayPointDistSq({camOrigin.x, camOrigin.y, camOrigin.z}, {camDir.x, camDir.y, camDir.z},
							{hatPos.x, hatPos.y, hatPos.z}, along);
						if (d2 < bestHatDistSq) {
							bestHatDistSq = d2;
							hatID = a->refID;
							bestHatPos = hatPos;
						}
					}
				}
			}
			if (disarmID) {
				hatID = 0;
				aimPoint = bestWepPos;
			} else if (hatID) {
				aimPoint = bestHatPos;
			}
		}

		float dx = aimPoint.x - hand.x;
		float dy = aimPoint.y - hand.y;
		float dz = aimPoint.z - hand.z;
		float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (dist < 1.0f) {
			dx = camDir.x;
			dy = camDir.y;
			dz = camDir.z;
			dist = 1.0f;
		}
		float speed = ComputeThrowSpeed(chargeFrac);
		//gentle ballistic loft so mid-range throws land cleanly on torso/neck
		float flightTime = Clamp(dist / speed, 0.05f, 0.75f);
		float loftZ = 0.42f * kThrowGravity * flightTime;

		s_state.phase = Phase::Flying;
		s_state.disarmTargetID = disarmID;
		s_state.hatTargetID = hatID;
		s_state.flyPos = {hand.x, hand.y, hand.z};
		s_state.flyVel = {
			(dx / dist) * speed,
			(dy / dist) * speed,
			(dz / dist) * speed + loftZ};
		s_state.flyElapsed = 0;
		s_state.overStretch = 0;
		CowboyLassoVisuals::PlayCue(hand, CowboyLassoVisuals::AudioCue::Throw, 0.9f);
		Log("cowboy lasso: throw charge %.2f speed %.0f disarm=%08X hat=%08X", chargeFrac, speed, disarmID, hatID);
	}

	static bool EligibleTarget(Actor* actor, PlayerCharacter* pc, UInt32 playerHorseID)
	{
		if (!actor || !pc || actor == pc || actor->refID == playerHorseID || actor->isTeammate) return false;
		if (!Local(pc, actor) || Child(actor)) return false;
		if (IsCombatSurrogate(actor->refID)) return false;
		if (CowboyLassoIsNonHorseVehicle(actor)) return false;
		if (CaptiveIdentity::Created(actor->refID) && !CaptiveIdentity::Base(actor)) return false;
		if (actor->GetDead()) {
			if (CowboyLassoIsHorse(actor) || SeatedCorpse::Holding(actor->refID) || BootAccess::Holding(actor->refID)) return false;
			NiNode* root = actor->GetRefNiNode();
			if (!root || (root->m_flags & NiAVObject::kNiFlag_Hidden)) return false;
			return Ragdoll::FindRagdollTorso(actor) != nullptr;
		}
		if (actor->lifeState != Actor::kLifeState_Alive
			&& actor->lifeState != Actor::kLifeState_Restrained)
			return false;
		if (!actor->baseProcess || actor->baseProcess->processLevel != 0) return false;
		//allow standing, chair-seated NPCs, and AI-mounted riders (sitSleepState 0..5); skip bed sleepers (>=6)
		if (actor->GetIsGhost() || actor->GetSitSleepState() >= 6) return false;
		return true;
	}

	static void ClearPushBlockAction(Actor* target)
	{
		//0x8845A0 (Actor::CanBePushed) refuses PushActorAway while currentAction is Reload (9) or ReloadLoop (17)
		if (!target || !target->baseProcess) return;
		SInt16 action = target->baseProcess->GetCurrentAction();
		if (action == kAnimAction_Reload || action == kAnimAction_ReloadLoop)
			target->baseProcess->SetCurrentActionAndSequence(kAnimAction_None, nullptr);
	}

	static void Provoke(Actor* target, PlayerCharacter* pc)
	{
		if (!target || !pc || target->GetDead()) return;
		if (target->typeID == kFormType_Character) RobbedRider::Answer(target->refID, pc->refID);
		else if (!CowboyLassoHostileOrCombat(target)) ThisCall<void>(kAddr_AttackedBy, target, pc, nullptr);
	}

	static void AttachTarget(PlayerCharacter* pc, Actor* target, const NiVector3& anchor)
	{
		if (!pc || !target || Child(target)) return;
		unsigned gen = ++s_generation;
		UInt32 targetID = target->refID;
		UInt32 baseID = target->baseForm ? target->baseForm->refID : 0;

		bool isHorse = CowboyLassoIsHorse(target);
		bool isWildHorse = isHorse && WildHorses::Untamed(targetID);
		bool isMountedRider = !isHorse && CowboyLassoIsMountedRider(targetID);
		bool isHumanoid = target->typeID == kFormType_Character;
		TESActorBase* base = (TESActorBase*)target->baseForm;
		bool knockdownImmune = base && (base->baseData.flags & (TESActorBaseData::kFlags_NoKnockdowns | TESActorBaseData::kFlags_NotPushable)) != 0;
		float scale = std::isfinite(target->scale) && target->scale > 0.1f ? target->scale : 1.0f;

		LassoResistInput rIn;
		rIn.isHorse = isHorse;
		rIn.isDead = target->GetDead();
		rIn.isAlreadyHogtied = FindHogtieIndex(targetID) >= 0;
		rIn.isMountedRider = isMountedRider;
		rIn.isHumanoid = isHumanoid;
		rIn.knockdownImmune = knockdownImmune;
		rIn.playerMounted = CowboyLassoPlayerHorseRefID() != 0;
		rIn.scale = scale;
		if (!isHumanoid && target->baseForm && target->baseForm->typeID == kFormType_TESCreature)
			rIn.creatureType = static_cast<TESCreature*>(target->baseForm)->type;
		if (isHumanoid && target->baseProcess && target->baseProcess->processLevel <= 1) {
			rIn.wearingHeavyArmor = ThisCall<bool>(kAddr_IsHeavyBodyArmor, target->baseProcess);
			rIn.wearingPowerArmor = ThisCall<bool>(kAddr_IsPowerBodyArmor, target->baseProcess);
		}
		if (isHumanoid && !rIn.isDead) {
			bool alerted = target->IsInCombat(false) || ThisCall<bool>(kAddr_ActorIsAlerted, target);
			if (alerted && ValidVec(target->position) && ValidVec(pc->position)) {
				float tyaw = std::isfinite(target->rotation.z) ? target->rotation.z : 0.0f;
				float toPcX = pc->position.x - target->position.x;
				float toPcY = pc->position.y - target->position.y;
				float toPcLen = std::sqrt(toPcX * toPcX + toPcY * toPcY);
				if (toPcLen > 1.0f) {
					float facingDot = (std::sin(tyaw) * toPcX + std::cos(tyaw) * toPcY) / toPcLen;
					rIn.alertedFacingPlayer = facingDot > 0.15f;
				} else {
					rIn.alertedFacingPlayer = true;
				}
			}
		}
		rIn.survival = pc->avOwner.GetActorValue(kAVCode_Survival);
		rIn.playerStrength = pc->avOwner.GetActorValue(kAVCode_Strength);
		rIn.targetStrength = target->avOwner.GetActorValue(kAVCode_Strength);
		float maxHp = target->avOwner.GetPermanentActorValue(kAVCode_Health);
		float curHp = target->avOwner.GetActorValue(kAVCode_Health);
		rIn.targetHealthFrac = (std::isfinite(maxHp) && maxHp > 1.0f && std::isfinite(curHp))
			? Clamp(curHp / maxHp, 0.0f, 1.0f)
			: 1.0f;
		ResistReason resist = EvaluateLassoResist(rIn);

		TargetKind kind = ClassifyTarget(isHorse, isWildHorse, isMountedRider,
			isHumanoid, knockdownImmune, scale);

		NiVector3 targetPt;
		ActorAnchorWorld(target, kind, targetPt);
		float initDist = Dist3({anchor.x, anchor.y, anchor.z}, {targetPt.x, targetPt.y, targetPt.z});
		float ropeLen = Clamp(initDist + 16.0f, kMinRopeLength, kMaxRopeLength);

		s_state.targetKind = kind;
		s_state.targetRefID = targetID;
		s_state.targetBaseID = baseID;
		s_state.targetRoot = (std::uintptr_t)target->GetRefNiNode();
		s_state.ropeLength = ropeLen;
		s_state.overStretch = 0;
		s_state.holdTimer = 0;
		s_state.heavyTimer = 0;
		s_state.waitRagdollTimer = 0;
		s_state.ragdollRetries = 0;
		s_state.creakSoundTimer = 0.6f;
		s_state.catchElapsed = 0;
		s_state.wildCalm = 0;
		s_state.wildCalmedAnnounced = false;
		s_state.lastTargetPos = targetPt;
		s_state.haveTargetPos = true;
		s_state.targetSpeed = 0;

		CowboyLassoVisuals::PlayCue(targetPt, CowboyLassoVisuals::AudioCue::Catch, 0.95f);

		//1. Resisted targets (robots, massive beasts, Power Armor, braced heavy armor, or alert stronger foes): tug & snap loose
		if (resist != ResistReason::None || kind == TargetKind::HeavyBeast) {
			s_state.phase = Phase::CaughtHeavy;
			s_state.heavyReason = resist != ResistReason::None ? resist : ResistReason::HeavyOrMassive;
			Provoke(target, pc);
			if (gen != s_generation) return;
			CowboyLassoVisuals::PlayCue(targetPt, CowboyLassoVisuals::AudioCue::Snap, 0.9f);
			Log("cowboy lasso: target %08X resisted reason=%u type=%u scale=%.2f pa=%d ha=%d alert=%d pcStr=%.0f tgtStr=%.0f hp=%.2f",
				targetID, (unsigned)s_state.heavyReason, (unsigned)rIn.creatureType, scale,
				rIn.wearingPowerArmor ? 1 : 0, rIn.wearingHeavyArmor ? 1 : 0,
				rIn.alertedFacingPlayer ? 1 : 0, rIn.playerStrength, rIn.targetStrength, rIn.targetHealthFrac);
			return;
		}

		//1b. Dead corpse with live dynamic ragdoll: drag/reel without hostility or hogtie
		if (target->GetDead()) {
			s_state.targetRoot = (std::uintptr_t)target->GetRefNiNode();
			s_state.phase = Phase::CaughtRagdoll;
			CornerMessage("Lassoed corpse.");
			Log("cowboy lasso: caught corpse %08X", targetID);
			return;
		}

		//2. Wild or owned horses: take clean movement ownership via CreatureMoveHook
		if (kind == TargetKind::WildHorse || kind == TargetKind::OwnedHorse) {
			if (HorseLead::Active(targetID)) {
				HorseLead::Stop("lasso", false);
				if (gen != s_generation) return;
				target = ResolveActor(targetID);
				if (!target || !target->baseForm || target->baseForm->refID != s_state.targetBaseID) {
					ReleaseActive("horse-lost", false);
					return;
				}
			}
			if (HorseTethers::Contains(targetID)) HorseTethers::Release(target);
			if (gen != s_generation) return;
			target = ResolveActor(targetID);
			if (!target || !target->baseForm || target->baseForm->refID != s_state.targetBaseID || AnySessionDriving(targetID)) {
				ReleaseActive("horse-occupied", false);
				return;
			}
			s_state.phase = Phase::CaughtHorse;
			s_state.horseHeading = std::isfinite(target->rotation.z) ? target->rotation.z : 0;
			s_state.horseLastGroup = 0xFF;
			s_state.horseAnim = MountAnimation::State();
			s_state.wildRestrained = target->lifeState == Actor::kLifeState_Alive;
			s_ropedHorse.store(targetID, std::memory_order_relaxed);
			if (s_state.wildRestrained)
				ThisCall<void>(kAddr_SetLifeState, target, Actor::kLifeState_Restrained);
			if (gen != s_generation) return;
			target = ResolveActor(targetID);
			if (!target) {
				ReleaseActive("horse-lost", false);
				return;
			}
			if (kind == TargetKind::WildHorse)
				MountMessage(target, "Wild {mount} roped! Tap or hold Sneak to reel and calm it.");
			else
				MountMessage(target, "{Mount} roped. Tap or hold Sneak to reel in, Fire to release.");
			Log("cowboy lasso: roped horse %08X wild=%d", targetID, isWildHorse ? 1 : 0);
			return;
		}

		//3. Mounted riders on horses, bikes, or open vehicles: yank them straight out of the seat
		if (kind == TargetKind::MountedRider) {
			if (!CowboyLassoEjectRider(targetID, anchor)) {
				ReleaseActive("eject-failed", false);
				return;
			}
			if (gen != s_generation) return;
			target = ResolveActor(targetID);
			if (!target) {
				ReleaseActive("eject-vanished", false);
				return;
			}
			s_state.targetRoot = (std::uintptr_t)target->GetRefNiNode();
			s_state.phase = Phase::CaughtRagdoll;
			if (isHumanoid) {
				PlayCaptiveHitShout(target, pc);
				if (gen != s_generation) return;
			}
			CornerMessage("Yanked rider from the saddle!");
			Log("cowboy lasso: yanked rider %08X", targetID);
			return;
		}

		//4. Already-hogtied captive: do NOT drop Fatigue or PushActorAway on this frame while ApplyHogtiePose
		//still has folded limbs in the scene graph — wait 0.08s for engine animation to restore neutral bones first
		if (FindHogtieIndex(targetID) >= 0) {
			if (target->lifeState == Actor::kLifeState_Restrained)
				ThisCall<void>(kAddr_SetLifeState, target, Actor::kLifeState_Alive);
			if (gen != s_generation) return;
			target = ResolveActor(targetID);
			if (!target) {
				ReleaseActive("rerope-vanished", false);
				return;
			}
			NiVector3 groundPt = {target->position.x, target->position.y, target->position.z + 14.0f};
			float gDist = Dist3({anchor.x, anchor.y, anchor.z}, {groundPt.x, groundPt.y, groundPt.z});
			s_state.ropeLength = Clamp(gDist + 24.0f, kMinRopeLength, kMaxRopeLength);
			s_state.lastTargetPos = groundPt;
			s_state.targetRoot = (std::uintptr_t)target->GetRefNiNode();
			s_state.phase = Phase::CaughtRagdoll;
			s_state.holdTimer = 0.14f;
			s_state.pendingReropeDrop = true;
			s_state.reropeCalmTimer = 0.65f;
			Log("cowboy lasso: re-roped hogtied %08X", targetID);
			return;
		}

		//5. Standing/seated humanoids and small/medium creatures: trigger hostility & yank off their feet
		Provoke(target, pc);
		if (gen != s_generation) return;
		target = ResolveActor(targetID);
		if (!target || target->GetDead()) {
			ReleaseActive("attack-vanished", false);
			return;
		}

		//origin placed behind the target relative to the thrower yanks them toward the player
		float dx = anchor.x - target->position.x;
		float dy = anchor.y - target->position.y;
		float d = std::sqrt(dx * dx + dy * dy);
		float ux = d > 1.0f ? dx / d : 0;
		float uy = d > 1.0f ? dy / d : 1.0f;
		bool chairSeated = target->GetSitSleepState() >= 1 && target->GetSitSleepState() <= 5;
		float pushForce = target->AdjustPushForce(chairSeated ? 5.0f : 3.2f);
		if (target->baseProcess && !IsKnockedDown(target)) {
			ClearPushBlockAction(target);
			//lift chair-seated NPCs off their seat; keep standing targets grounded instead of blasting skyward
			target->baseProcess->PushActorAway(target,
				target->position.x - ux * 28.0f,
				target->position.y - uy * 28.0f,
				chairSeated ? (target->position.z - 22.0f) : (target->position.z + 10.0f),
				pushForce);
		}
		if (gen != s_generation) return;
		target = ResolveActor(targetID);
		if (!target) {
			ReleaseActive("push-vanished", false);
			return;
		}
		s_state.targetRoot = (std::uintptr_t)target->GetRefNiNode();
		s_state.phase = Phase::CaughtRagdoll;
		if (isHumanoid) {
			PlayCaptiveHitShout(target, pc);
			if (gen != s_generation) return;
		}
		CornerMessage("Lassoed!");
		Log("cowboy lasso: caught %s %08X", isHumanoid ? "humanoid" : "creature", targetID);
	}

	static void StepFlightSweep(PlayerCharacter* pc, const NiVector3& hand, float dt)
	{
		Vec3 prev = s_state.flyPos;
		bool alive = StepFlight(s_state.flyPos, s_state.flyVel, s_state.spinAngle, s_state.flyElapsed, dt);
		Vec3 cur = s_state.flyPos;

		UInt32 playerHorseID = CowboyLassoPlayerHorseRefID();

		//check world terrain/wall collision along flight segment
		SceneQueries::RayRequest req = {};
		req.from = {prev.x, prev.y, prev.z};
		req.to = {cur.x, cur.y, cur.z};
		req.filterInfo = VehicleFilterInfo(pc, 37);
		req.ignoreA = pc->refID;
		req.ignoreB = playerHorseID;
		float wallFrac = 1.0f;
		SceneQueries::RayOutputs res = {};
		res.fraction = &wallFrac;
		bool hitWall = SceneQueries::ProbeRay(CowboyLassoSceneContext(), req, res) && wallFrac < 1.0f;
		Vec3 segEnd = hitWall
			? Vec3{prev.x + (cur.x - prev.x) * wallFrac,
				  prev.y + (cur.y - prev.y) * wallFrac,
				  prev.z + (cur.z - prev.z) * wallFrac}
			: cur;

		//scan high actors for closest catch (or aimed weapon disarm / hat whip-off) along the loop's swept path
		ProcessManager* pm = ProcessManager::Get();
		Actor* best = nullptr;
		float bestDistSq = 1e9f;
		UInt8 bestSpecial = 0; //0=catch, 1=disarm, 2=hat
		if (pm) {
			for (auto* node = pm->highActors.Head(); node; node = node->next) {
				Actor* a = node->data;
				if (!InRange(a, prev, segEnd) || !EligibleTarget(a, pc, playerHorseID)) continue;
				int hogIdx = FindHogtieIndex(a->refID);
				if (hogIdx >= 0 && s_hogties[hogIdx].mode != HogtieMode::Ground) continue;
				bool isHorse = CowboyLassoIsHorse(a);
				bool isHogtied = hogIdx >= 0;
				bool isCorpse = a->GetDead();
				NiVector3 chest;
				if (!ActorAnchorWorld(a, isHorse ? TargetKind::OwnedHorse : TargetKind::Humanoid, chest))
					continue;
				float d2 = PointSegmentDistSq({chest.x, chest.y, chest.z}, prev, segEnd);
				UInt8 specialHit = 0;
				if (!isHorse && !isHogtied && !isCorpse) {
					if (LassoDisarm::CanDisarm(a)) {
						NiVector3 wepPos;
						if (LassoDisarm::FindWeaponWorldPos(a, wepPos)) {
							float wd2 = PointSegmentDistSq({wepPos.x, wepPos.y, wepPos.z}, prev, segEnd);
							if (s_state.disarmTargetID == a->refID && wd2 <= (kCatchRadius * 1.15f) * (kCatchRadius * 1.15f)) {
								d2 = wd2;
								specialHit = 1;
							} else if (wd2 <= 20.0f * 20.0f && std::sqrt(wd2) + 4.0f < std::sqrt(d2)) {
								d2 = wd2;
								specialHit = 1;
							}
						}
					}
					if (!specialHit && LassoDisarm::CanKnockHat(a)) {
						NiVector3 hatPos;
						if (LassoDisarm::FindHatWorldPos(a, hatPos)) {
							float hd2 = PointSegmentDistSq({hatPos.x, hatPos.y, hatPos.z}, prev, segEnd);
							if (s_state.hatTargetID == a->refID && hd2 <= (kCatchRadius * 1.15f) * (kCatchRadius * 1.15f)) {
								d2 = hd2;
								specialHit = 2;
							} else if (hd2 <= 16.0f * 16.0f && std::sqrt(hd2) + 4.0f < std::sqrt(d2)) {
								d2 = hd2;
								specialHit = 2;
							}
						}
					}
				}
				if (isHogtied && ValidVec(a->position)) {
					//during Update() restrained skeleton bones sit at standing height while visual body lies on ground
					NiVector3 groundBody = {a->position.x, a->position.y, a->position.z + 14.0f};
					float gd2 = PointSegmentDistSq({groundBody.x, groundBody.y, groundBody.z}, prev, segEnd);
					if (gd2 < d2) d2 = gd2;
				}
				float radius = isHorse ? (kCatchRadius * 1.45f)
									   : ((isHogtied || isCorpse) ? (kCatchRadius * 1.40f)
																  : (specialHit ? (kCatchRadius * 1.15f) : kCatchRadius));
				if (d2 <= radius * radius && d2 < bestDistSq) {
					bestDistSq = d2;
					best = a;
					bestSpecial = specialHit;
				}
			}
		}

		if (best) {
			if (bestSpecial == 1 || bestSpecial == 2) {
				unsigned gen = ++s_generation;
				UInt32 targetID = best->refID;
				NiVector3 dropPos = {};
				char itemName[64] = {};
				bool ok = (bestSpecial == 1)
					? LassoDisarm::DisarmAndYank(best, hand, dropPos, itemName, sizeof(itemName))
					: LassoDisarm::KnockHatOff(best, hand, dropPos, itemName, sizeof(itemName));
				if (ok) {
					if (bestSpecial == 1 && gen == s_generation)
						RobbedRider::Answer(targetID, pc->refID);
					if (gen != s_generation) return;
					CowboyLassoVisuals::PlayCue(dropPos, CowboyLassoVisuals::AudioCue::Catch, 0.9f);
					CowboyLassoVisuals::PlayCue(dropPos, CowboyLassoVisuals::AudioCue::Snap, 0.75f);
					s_state.phase = Phase::Retracting;
					s_state.disarmTargetID = 0;
					s_state.hatTargetID = 0;
					s_state.flyPos = {dropPos.x, dropPos.y, dropPos.z};
					s_state.retractElapsed = 0;
					s_state.retractFloorZ = std::fmin(dropPos.z, pc->position.z + 2.0f);
					if (bestSpecial == 1) {
						if (itemName[0]) {
							char msg[96];
							std::snprintf(msg, sizeof(msg), "Disarmed %s!", itemName);
							CornerMessage(msg);
						} else {
							CornerMessage("Disarmed!");
						}
						Log("cowboy lasso: disarmed %08X (%s)", targetID, itemName[0] ? itemName : "weapon");
					} else {
						if (itemName[0]) {
							char msg[96];
							std::snprintf(msg, sizeof(msg), "Whipped off %s!", itemName);
							CornerMessage(msg);
						} else {
							CornerMessage("Whipped hat off!");
						}
						Log("cowboy lasso: knocked hat off %08X (%s)", targetID, itemName[0] ? itemName : "hat");
					}
					return;
				}
				best = ResolveActor(targetID);
				if (!best) return;
			}
			s_state.disarmTargetID = 0;
			s_state.hatTargetID = 0;
			AttachTarget(pc, best, hand);
			return;
		}
		if (hitWall || !alive || Dist3({hand.x, hand.y, hand.z}, cur) > kMaxThrowRange) {
			s_state.phase = Phase::Retracting;
			s_state.disarmTargetID = 0;
			s_state.hatTargetID = 0;
			s_state.flyPos = segEnd;
			s_state.retractElapsed = 0;
			s_state.retractFloorZ = std::fmin(segEnd.z, pc->position.z + 2.0f);
		}
	}

	static void StepCaughtRagdoll(PlayerCharacter* pc, const NiVector3& hand, bool mounted, float dt)
	{
		unsigned gen = s_generation;
		Actor* target = ResolveActor(s_state.targetRefID);
		if (!target || !target->baseForm || target->baseForm->refID != s_state.targetBaseID) {
			ReleaseActive("target-lost", true);
			return;
		}
		if (!Local(pc, target)) {
			ReleaseActive("cell-changed", true);
			return;
		}

		NiVector3 targetPos;
		if (!ActorAnchorWorld(target, s_state.targetKind, targetPos)) {
			ReleaseActive("no-anchor", true);
			return;
		}

		float actualDist = Dist3({hand.x, hand.y, hand.z}, {targetPos.x, targetPos.y, targetPos.z});
		s_state.catchElapsed += dt;
		if (s_state.pullImpulseTimer > 0.0f) {
			s_state.pullImpulseTimer -= dt;
			if (s_state.pullImpulseTimer < 0.0f) s_state.pullImpulseTimer = 0.0f;
		}
		if (s_state.pullLogTimer > 0.0f) s_state.pullLogTimer -= dt;
		bool tapThisFrame = false;
		if (s_state.pullPressed) {
			s_state.pullPressed = false;
			tapThisFrame = true;
			s_state.reelTapVisual = true;
			float chunk = mounted ? kMountedPullTapChunk : kPullTapChunk;
			if (s_state.ropeLength > actualDist) s_state.ropeLength = actualDist;
			s_state.ropeLength = Clamp(s_state.ropeLength - chunk, kMinRopeLength, kMaxRopeLength);
			s_state.pullImpulseTimer = kPullTapDuration;
			s_state.tapKickPending = true;
			if (s_state.creakSoundTimer <= 0.25f) {
				s_state.creakSoundTimer = 0.55f;
				CowboyLassoVisuals::PlayCue(hand, CowboyLassoVisuals::AudioCue::Creak, 0.60f);
			}
		}
		bool pullActive = s_state.pullHeld || s_state.pullImpulseTimer > 0.0f;
		if (s_state.pullHeld) {
			s_state.ropeLength = StepRopeLength(s_state.ropeLength, actualDist, true, mounted, dt);
			float minTrack = Clamp(actualDist - 80.0f, kMinRopeLength, kMaxRopeLength);
			if (s_state.ropeLength < minTrack) s_state.ropeLength = minTrack;
		} else if (!pullActive) {
			//releasing Sneak settles ropeLength to current distance so reeling stops on demand
			if (s_state.pullActivePrev)
				s_state.ropeLength = Clamp(actualDist + 6.0f, kMinRopeLength, kMaxRopeLength);
			else
				s_state.ropeLength = StepRopeLength(s_state.ropeLength, actualDist, false, mounted, dt);
			s_state.tapKickPending = false;
		}
		s_state.pullActivePrev = pullActive;
		if (ShouldSnap(actualDist, s_state.ropeLength, s_state.overStretch, dt)) {
			CowboyLassoVisuals::PlayCue(targetPos, CowboyLassoVisuals::AudioCue::Snap, 0.9f);
			ReleaseActive("snapped", false, "The lasso snapped free!");
			return;
		}

		//track drag speed for RDR2-style speed-scaled impact damage
		if (s_state.haveTargetPos && dt > 0.001f) {
			float instSpeed = Dist3({s_state.lastTargetPos.x, s_state.lastTargetPos.y, s_state.lastTargetPos.z},
								  {targetPos.x, targetPos.y, targetPos.z})
				/ dt;
			s_state.targetSpeed = s_state.targetSpeed * 0.8f + instSpeed * 0.2f;
		}
		s_state.lastTargetPos = targetPos;
		s_state.haveTargetPos = true;

		//keep live ragdolled target down via Fatigue < 0 (skip while pendingReropeDrop waits for neutral bones)
		if (!target->GetDead() && !s_state.pendingReropeDrop) {
			s_state.holdTimer -= dt;
			if (s_state.holdTimer <= 0) {
				s_state.holdTimer = kHoldInterval;
				float fatigue = target->avOwner.GetActorValue(kAVCode_Fatigue);
				if (std::isfinite(fatigue) && fatigue > kHoldFatigue * 0.5f)
					target->DamageActorValue(kAVCode_Fatigue, kHoldFatigue - fatigue, pc);
				if (gen != s_generation) return;
				target = ResolveActor(s_state.targetRefID);
				if (!target) {
					ReleaseActive("fatigue-vanished", false);
					return;
				}
			}

			//RDR2-style drag lethality: slow drags are non-lethal; fast gallop dragging deals terrain impact damage
			float dps = DragDamageRate(s_state.targetSpeed);
			if (dps > 0.05f && actualDist >= s_state.ropeLength - 24.0f) {
				target->DamageActorValue(kAVCode_Health, -dps * dt, pc);
				if (gen != s_generation) return;
				target = ResolveActor(s_state.targetRefID);
				if (!target) {
					ReleaseActive("damage-vanished", false);
					return;
				}
			}
		}

		if (s_state.reropeCalmTimer > 0) {
			s_state.reropeCalmTimer -= dt;
			if (s_state.reropeCalmTimer < 0) s_state.reropeCalmTimer = 0;
		}

		//wait briefly for PushActorAway or Fatigue knockdown to transition into dynamic ragdoll body
		hkpRigidBody* body = Ragdoll::FindRagdollTorso(target);
		if (!body) {
			ReleaseSpring();
			s_state.waitRagdollTimer += dt;
			if (s_state.pendingReropeDrop && s_state.waitRagdollTimer >= 0.08f) {
				//after 3+ frames without ApplyHogtiePose, skeleton is neutral -> native Fatigue collapse + tiny push
				s_state.pendingReropeDrop = false;
				float fatigue = target->avOwner.GetActorValue(kAVCode_Fatigue);
				if (std::isfinite(fatigue) && fatigue > kHoldFatigue * 0.5f)
					target->DamageActorValue(kAVCode_Fatigue, kHoldFatigue - fatigue, pc);
				if (gen != s_generation) return;
				target = ResolveActor(s_state.targetRefID);
				if (target && target->baseProcess && !IsRagdollState(target)) {
					target->baseProcess->PushActorAway(target,
						target->position.x, target->position.y, target->position.z + 28.0f,
						target->AdjustPushForce(0.10f));
				}
				return;
			}
			if (!target->GetDead() && !s_state.pendingReropeDrop) {
				bool wantRetry = (s_state.ragdollRetries == 0 && s_state.waitRagdollTimer >= 0.25f)
					|| (s_state.ragdollRetries == 1 && s_state.waitRagdollTimer >= 0.65f);
				if (wantRetry && target->baseProcess) {
					++s_state.ragdollRetries;
					ClearPushBlockAction(target);
					float dx = hand.x - target->position.x, dy = hand.y - target->position.y;
					float d = std::sqrt(dx * dx + dy * dy);
					float ux = d > 1.0f ? dx / d : 0, uy = d > 1.0f ? dy / d : 1.0f;
					target->baseProcess->PushActorAway(target,
						target->position.x - ux * 20.0f,
						target->position.y - uy * 20.0f,
						target->position.z + 18.0f,
						target->AdjustPushForce(IsKnockedDown(target) ? 0.5f : 3.2f));
					return;
				}
				if (s_state.waitRagdollTimer >= 1.20f && !IsKnockedDown(target)) {
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
					SInt16 act = target->baseProcess ? target->baseProcess->GetCurrentAction() : -2;
					AnimData* ad = target->baseProcess ? target->baseProcess->GetAnimData() : nullptr;
					UInt16 w122 = ad ? ad->word122 : 0xFFFF;
					SInt32 ks = target->baseProcess ? target->baseProcess->GetKnockedState() : -1;
					Log("cowboy lasso: no-ragdoll diag %08X act=%d w122=%u knock=%d canPush=%d",
						target->refID, (int)act, (unsigned)w122, (int)ks, ThisCall<bool>(0x8845A0, target) ? 1 : 0);
#endif
					ReleaseActive("no-ragdoll", true);
				}
			} else if (target->GetDead() && s_state.waitRagdollTimer >= 0.35f) {
				ReleaseActive("corpse-no-ragdoll", true);
			}
			return;
		}
		s_state.waitRagdollTimer = 0;
		s_state.ragdollRetries = 0;
		s_state.pendingReropeDrop = false;

		//only guard against upward launch spikes during initial re-rope settle (never touch downward gravity)
		if (s_state.reropeCalmTimer > 0.0f) {
			Ragdoll::ClampUpwardSpike(target, 1.0f, 4.5f);
		}
		if (s_state.reropeCalmTimer > 0.45f) {
			ReleaseSpring();
			return;
		}

		if (s_state.spring && (RagdollSpring::Body(s_state.spring) != body || (std::uintptr_t)target->GetRefNiNode() != s_state.targetRoot)) {
			ReleaseSpring();
			s_state.targetRoot = (std::uintptr_t)target->GetRefNiNode();
		}

		//dual RagdollSpring (torso + pelvis) plus closed-loop mass-scaled haul assist while Sneak is actively pulling
		bool reeling = pullActive && actualDist > kMinRopeLength + 4.0f;
		bool taut = actualDist > s_state.ropeLength + 2.0f || reeling;
		if (taut && (reeling || s_state.targetSpeed > 40.0f)) {
			s_state.creakSoundTimer -= dt;
			if (s_state.creakSoundTimer <= 0.0f) {
				s_state.creakSoundTimer = 1.65f;
				CowboyLassoVisuals::PlayCue(hand, CowboyLassoVisuals::AudioCue::Creak, 0.55f);
			}
		}
		if (taut && RagdollSpring::WritableWorld(body)) {
			float reelLead = mounted ? 155.0f : 135.0f;
			float pullDist = reeling
				? Clamp(actualDist - reelLead, kMinRopeLength * 0.55f, actualDist - 18.0f)
				: Clamp(s_state.ropeLength - 18.0f, kMinRopeLength * 0.70f, actualDist);
			float dx = targetPos.x - hand.x;
			float dy = targetPos.y - hand.y;
			float dz = targetPos.z - hand.z;
			float inv = actualDist > 1.0f ? 1.0f / actualDist : 0;
			NiVector3 pullWorld = {
				hand.x + dx * inv * pullDist,
				hand.y + dy * inv * pullDist,
				hand.z + dz * inv * pullDist};
			//follow uphill slope toward player without ever lifting airborne ragdolls against gravity
			float groundZ = std::isfinite(target->position.z) ? target->position.z : pc->position.z;
			float uphillRise = Clamp(pc->position.z - groundZ, 0.0f, 48.0f);
			float pullFrac = actualDist > 1.0f ? Clamp((actualDist - pullDist) / actualDist, 0.0f, 1.0f) : 0.0f;
			float slopeGroundZ = groundZ + uphillRise * pullFrac;
			float skimZ = slopeGroundZ + (reeling ? 26.0f : 16.0f);
			if (pullWorld.z > skimZ) pullWorld.z = skimZ;
			bool grounded = targetPos.z <= slopeGroundZ + 28.0f;
			if (grounded && pullWorld.z < slopeGroundZ + 14.0f)
				pullWorld.z = slopeGroundZ + 14.0f;
			//only shave severe upward rock-launch spikes while grounded; never touch airborne gravity
			if (grounded)
				Ragdoll::ClampUpwardSpike(target, mounted ? 2.4f : 1.8f, mounted ? 11.5f : 8.5f);
			hkVector4 targetHk = {
				pullWorld.x / kGameUnitsPerHavok,
				pullWorld.y / kGameUnitsPerHavok,
				pullWorld.z / kGameUnitsPerHavok,
				0};
			//pelvis spring trails 20u behind torso along the rope vector so hips never snag on terrain ledges
			float hLen = std::sqrt(dx * dx + dy * dy);
			float hx = hLen > 1.0f ? dx / hLen : 0;
			float hy = hLen > 1.0f ? dy / hLen : 1.0f;
			hkVector4 pelvisTargetHk = {
				(pullWorld.x + hx * 20.0f) / kGameUnitsPerHavok,
				(pullWorld.y + hy * 20.0f) / kGameUnitsPerHavok,
				(pullWorld.z - 2.0f) / kGameUnitsPerHavok,
				0};
			if (!s_state.spring) {
				hkVector4 localZero = {0, 0, 0, 0};
				s_state.spring = RagdollSpring::Create(body, localZero, targetHk, kSpringMaxAccel);
				s_state.springBody = s_state.spring ? body : nullptr;
				hkpRigidBody* pelvis = Ragdoll::PelvisBody(target);
				if (pelvis && pelvis != body && Ragdoll::DynamicBody(pelvis) && pelvis->pWorld == body->pWorld)
					s_state.pelvisSpring = RagdollSpring::Create(pelvis, localZero, pelvisTargetHk, kSpringMaxAccel * 0.85f);
			} else {
				RagdollSpring::Move(s_state.spring, targetHk);
				if (s_state.pelvisSpring) {
					auto* pelvis = Ragdoll::PelvisBody(target);
					if (pelvis == RagdollSpring::Body(s_state.pelvisSpring) && Ragdoll::DynamicBody(pelvis) && pelvis->pWorld == body->pWorld)
						RagdollSpring::Move(s_state.pelvisSpring, pelvisTargetHk);
					else {
						RagdollSpring::Release(s_state.pelvisSpring);
						s_state.pelvisSpring = nullptr;
					}
				}
			}
			if (reeling) {
				bool tapKick = s_state.tapKickPending;
				s_state.tapKickPending = false;
				float targetSpeed = (s_state.pullImpulseTimer > 0.0f)
					? (mounted ? 6.5f : 5.8f)
					: (mounted ? 5.5f : 4.6f);
				Ragdoll::ApplyReelingAssist(target, body, -hx, -hy, targetSpeed, dt, tapKick, grounded, uphillRise);
				if (tapThisFrame || s_state.pullLogTimer <= 0.0f) {
					if (!tapThisFrame) s_state.pullLogTimer = 0.50f;
					float vTowardU = (body->motion.linVelocity.x * -hx + body->motion.linVelocity.y * -hy) * kGameUnitsPerHavok;
					Log("cowboy lasso: sneak %s target %08X dist %.0f rope %.0f v=%.0f pcZ=%.0f tgtZ=%.0f pullZ=%.0f",
						tapThisFrame ? "tap" : "hold", s_state.targetRefID, actualDist, s_state.ropeLength,
						vTowardU, pc->position.z, target->position.z, pullWorld.z);
				}
			} else {
				//gentle wake-up nudge if passive leash drag stalled while player walks/rides away
				s_state.wakePulseTimer -= dt;
				if (s_state.wakePulseTimer <= 0 && s_state.targetSpeed < 18.0f) {
					s_state.wakePulseTimer = 0.22f;
					Ragdoll::ApplyReelingAssist(target, body, -hx, -hy, mounted ? 3.2f : 2.2f, dt, false, grounded, uphillRise);
				}
			}
		} else if (!taut && s_state.spring) {
			ReleaseSpring();
		}
	}

	static UInt32 HorseGaitToGroup(HorseGait gait)
	{
		switch (gait) {
			case HorseGait::Walk: return LivingMount::kForwardGroup;
			case HorseGait::Trot:
			case HorseGait::Gallop: return LivingMount::kFastForwardGroup;
			default: return LivingMount::kIdleGroup;
		}
	}

	static void StepCaughtHorse(PlayerCharacter* pc, const NiVector3& hand, bool mounted, float dt)
	{
		Actor* horse = ResolveActor(s_state.targetRefID);
		if (!horse || !horse->baseForm || horse->baseForm->refID != s_state.targetBaseID
			|| horse->GetDead() || AnySessionDriving(horse->refID)
			|| HorseTethers::Contains(horse->refID)) {
			ReleaseActive("horse-ended", true);
			return;
		}
		if (!Local(pc, horse)) {
			ReleaseActive("horse-cell", true);
			return;
		}

		NiVector3 horseAnchor;
		ActorAnchorWorld(horse, s_state.targetKind, horseAnchor);
		float actualDist = Dist3({hand.x, hand.y, hand.z}, {horseAnchor.x, horseAnchor.y, horseAnchor.z});
		s_state.catchElapsed += dt;
		if (s_state.pullImpulseTimer > 0.0f) {
			s_state.pullImpulseTimer -= dt;
			if (s_state.pullImpulseTimer < 0.0f) s_state.pullImpulseTimer = 0.0f;
		}
		if (s_state.pullLogTimer > 0.0f) s_state.pullLogTimer -= dt;
		bool tapThisFrame = false;
		if (s_state.pullPressed) {
			s_state.pullPressed = false;
			tapThisFrame = true;
			s_state.reelTapVisual = true;
			float chunk = mounted ? kMountedPullTapChunk : kPullTapChunk;
			if (s_state.ropeLength > actualDist) s_state.ropeLength = actualDist;
			s_state.ropeLength = Clamp(s_state.ropeLength - chunk, kMinRopeLength, kMaxRopeLength);
			s_state.pullImpulseTimer = kPullTapDuration;
			s_state.tapKickPending = true;
			if (s_state.creakSoundTimer <= 0.25f) {
				s_state.creakSoundTimer = 0.55f;
				CowboyLassoVisuals::PlayCue(hand, CowboyLassoVisuals::AudioCue::Creak, 0.60f);
			}
		}
		bool pullActive = s_state.pullHeld || s_state.pullImpulseTimer > 0.0f;
		if (s_state.pullHeld) {
			s_state.ropeLength = StepRopeLength(s_state.ropeLength, actualDist, true, mounted, dt);
			float minTrack = Clamp(actualDist - 80.0f, kMinRopeLength, kMaxRopeLength);
			if (s_state.ropeLength < minTrack) s_state.ropeLength = minTrack;
		} else if (!pullActive) {
			//releasing Sneak settles ropeLength to current distance so reeling stops on demand
			if (s_state.pullActivePrev)
				s_state.ropeLength = Clamp(actualDist + 6.0f, kMinRopeLength, kMaxRopeLength);
			else
				s_state.ropeLength = StepRopeLength(s_state.ropeLength, actualDist, false, mounted, dt);
			s_state.tapKickPending = false;
		}
		s_state.pullActivePrev = pullActive;
		s_state.tapKickPending = false;
		if (pullActive && (tapThisFrame || s_state.pullLogTimer <= 0.0f)) {
			if (!tapThisFrame) s_state.pullLogTimer = 0.50f;
			Log("cowboy lasso: sneak %s horse %08X dist %.0f rope %.0f",
				tapThisFrame ? "tap" : "hold", s_state.targetRefID, actualDist, s_state.ropeLength);
		}
		if (ShouldSnap(actualDist, s_state.ropeLength, s_state.overStretch, dt)) {
			CowboyLassoVisuals::PlayCue(horseAnchor, CowboyLassoVisuals::AudioCue::Snap, 0.9f);
			char broke[160];
			ReleaseActive("horse-snap", false, MountText(horse, "The {mount} broke free of the lasso!", broke));
			return;
		}

		bool wild = s_state.targetKind == TargetKind::WildHorse;
		HorsePullStep step = ComputeHorsePullMove(
			{hand.x, hand.y, hand.z},
			{horse->position.x, horse->position.y, horse->position.z},
			s_state.horseHeading, s_state.ropeLength, pullActive, wild, s_state.wildCalm, dt);
		s_state.horseHeading = step.heading;
		horse->rotation.z = step.heading;

		s_horseWX.store(step.vx, std::memory_order_relaxed);
		s_horseWY.store(step.vy, std::memory_order_relaxed);

		//drive matching horse gait animation via MountAnimation::Present
		UInt32 group = HorseGaitToGroup(step.gait);
		SetLivingMountMoveMode(horse, group);
		if (group != s_state.horseLastGroup) {
			MountAnimation::Present(s_state.horseAnim, horse, group);
			s_state.horseLastGroup = (UInt8)group;
		}
		float speed = std::sqrt(step.vx * step.vx + step.vy * step.vy);
		float rate = step.gait == HorseGait::Gallop ? 1.25f : (step.gait == HorseGait::Trot ? 1.0f : 0.9f);
		if (speed < 25.0f) rate = 1.0f;
		if (AnimData* anim = horse->GetAnimData()) {
			if (BSAnimGroupSequence* seq = anim->animSequence[AnimData::kSequence_Movement])
				SetSequenceFrequency(seq, rate);
		}

		if (wild) {
			bool calmed = StepWildHorseCalm(s_state.wildCalm, step.taut, pullActive, dt);
			if (calmed && !s_state.wildCalmedAnnounced) {
				s_state.wildCalmedAnnounced = true;
				MountMessage(horse, "The wild {mount} has calmed down! Walk up and press Activate to tame it.");
			}
		}
	}

	static bool PlayerOnRide()
	{
		return GetPlayerVehicle() != 0 || PlayerSeat::Rides();
	}

	//the horse or the vehicle carrying a captive, null once it is gone, disabled or a dead horse
	static TESObjectREFR* LiveHost(const HogtieEntry& entry)
	{
		bool horse = entry.mode == HogtieMode::OnHorse;
		UInt32 id = horse ? entry.horseRefID : entry.bootRefID;
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || (horse ? !form->IsActor() : form->typeID != kFormType_TESObjectREFR)) return nullptr;
		auto ref = static_cast<TESObjectREFR*>(form);
		if (ref->IsDeleted() || ref->GetDisabled() || (horse && static_cast<Actor*>(ref)->GetDead())) return nullptr;
		return ref;
	}

	static void UpdateHogtiePool(PlayerCharacter* pc, float dt)
	{
		if (s_dumpsterCloseTimer > 0.0f && dt > 0.0f) {
			s_dumpsterCloseTimer -= dt;
			if (s_dumpsterCloseTimer <= 0.0f) {
				s_dumpsterCloseTimer = 0.0f;
				DumpsterHide::PlayLidSound(s_dumpsterClosePos, false);
			}
		}
		if (!pc || !pc->parentCell) return;
		UInt32 ids[kMaxHogties];
		for (UInt32 i = 0; i < kMaxHogties; ++i) ids[i] = s_hogties[i].refID;
		unsigned gen = s_generation;

		for (UInt32 i = 0; i < kMaxHogties; ++i) {
			if (!ids[i] || s_hogties[i].refID != ids[i]) continue;
			Actor* npc = ResolveCaptive(s_hogties[i]);
			if (npc && npc->GetDead() && s_hogties[i].mode == HogtieMode::InDumpster)
				s_hogties[i].isCorpse = true;
			bool allowDead = s_hogties[i].mode == HogtieMode::InDumpster && s_hogties[i].isCorpse;
			if (!npc && !LookupForm(ids[i])) {
				if (s_hogties[i].mode == HogtieMode::InBoot) {
					ClearHogtieSlot(i, true);
					if (gen != s_generation) return;
					continue;
				}
				s_carry[i].Release(nullptr);
				if (dt > 0 && s_hogties[i].mode == HogtieMode::Carried)
					DropHogtieToFloor(pc, i, false, false);
				else if (dt > 0 && Progress(s_hogties[i], s_cfgGlobal.lassoBreakFreeSeconds))
					s_hogties[i].struggleTime += dt;
				continue;
			}
			if (npc && (s_hogties[i].lostHost || (s_hogties[i].mode == HogtieMode::InBoot
				&& (s_hogties[i].stored || (s_hogties[i].legacyBoot && npc->GetDisabled())) && !VehicleGarage::TracksCargo(s_hogties[i].bootRefID)))) {
				if (dt <= 0) continue;
				bool enabled = BootAccess::RestoreOrphan(npc, s_hogties[i].addedPersistence);
				if (gen != s_generation || s_hogties[i].refID != ids[i] || CaptiveActor(s_hogties[i]) != npc) return;
				if (enabled) {
					s_hogties[i].addedPersistence = false;
					UntieIndex(i, false);
				}
				if (gen != s_generation) return;
				continue;
			}
			if (!npc || (!allowDead && npc->GetDead())) {
				ClearHogtieSlot(i, true);
				if (gen != s_generation) return;
				continue;
			}
			if (s_hogties[i].pendingIdentity) s_hogties[i].Remember(npc);
			s_hogties[i].legacyBoot = false;
			if (!s_hogties[i].baseID && !CaptiveIdentity::Created(npc->baseForm->refID)) s_hogties[i].baseID = npc->baseForm->refID;
			bool stored = s_hogties[i].mode == HogtieMode::InBoot && (s_hogties[i].stored
				|| VehicleGarage::IsStored(s_hogties[i].bootRefID) || BootAccess::Pending(s_hogties[i].bootRefID));
			if (!s_hogties[i].checkedAge && Child(npc)) {
				if (stored && !BootAccess::Escape(s_hogties[i].bootRefID, ids[i])) {
					if (gen != s_generation) return;
					continue;
				}
				if (gen != s_generation || s_hogties[i].refID != ids[i]) return;
				UntieIndex(i, false);
				if (gen != s_generation) return;
				continue;
			}
			s_hogties[i].checkedAge = true;
			bool local = !stored && Local(pc, npc);
			bool activelyDragged = (s_state.phase == Phase::CaughtRagdoll && s_state.targetRefID == npc->refID);
			if (local && activelyDragged) {
				s_hogties[i].haveFloorZ = false;
				NiVector3 pos;
				if (ActorAnchorWorld(npc, TargetKind::Humanoid, pos)) s_hogties[i].lastPos = pos;
				continue;
			}

			float baseBreak = s_cfgGlobal.lassoBreakFreeSeconds;
			bool ground = s_hogties[i].mode == HogtieMode::Ground;
			if (!allowDead && dt > 0 && (!ground || !(baseBreak > 0)))
				s_hogties[i].escapeWhileStowed = ProtectedActor(npc);
			if (s_hogties[i].escapeWhileStowed && !(baseBreak > 0)) baseBreak = s_cfgGlobal.lassoQuestBreakFreeSeconds;
			if (dt > 0 && baseBreak > 0 && Progress(s_hogties[i], s_cfgGlobal.lassoBreakFreeSeconds)) {
				if (s_hogties[i].struggleLimit <= 0.0f) {
					float str = local ? npc->avOwner.GetActorValue(kAVCode_Strength) : 5.0f;
					s_hogties[i].struggleLimit = ComputeBreakFreeSeconds(baseBreak, str);
				}
				s_hogties[i].struggleTime += dt;
				if (local && !s_hogties[i].warnedBreakFree
					&& s_hogties[i].struggleTime >= s_hogties[i].struggleLimit - kBreakFreeWarnSeconds) {
					s_hogties[i].warnedBreakFree = true;
					CowboyLassoVisuals::PlayCue(s_hogties[i].lastPos, CowboyLassoVisuals::AudioCue::Creak, 0.85f);
					if (Dist3({pc->position.x, pc->position.y, pc->position.z},
							{s_hogties[i].lastPos.x, s_hogties[i].lastPos.y, s_hogties[i].lastPos.z})
						<= 900.0f)
						CornerMessage("A hogtied captive is working their ropes loose!");
				}
				if (s_hogties[i].struggleTime >= s_hogties[i].struggleLimit) {
					Captive released = s_hogties[i];
					NiVector3 freedPos = s_hogties[i].lastPos;
					if (stored) {
						bool escaped = BootAccess::Escape(released.bootRefID, released.refID);
						if (gen != s_generation || s_hogties[i].refID != released.refID
							|| s_hogties[i].bootRefID != released.bootRefID || s_hogties[i].mode != released.mode) return;
						if (!escaped) continue;
					}
					bool provokes = ReleaseProvokes(s_hogties[i].priorLife);
					UntieIndex(i, false);
					if (gen != s_generation || FindHogtieIndex(released.refID) >= 0) return;
					if (!local) continue;
					CowboyLassoVisuals::PlayCue(freedPos, CowboyLassoVisuals::AudioCue::Snap, 0.85f);
					if (Dist3({pc->position.x, pc->position.y, pc->position.z},
							{freedPos.x, freedPos.y, freedPos.z})
						<= 900.0f)
						CornerMessage("A hogtied captive broke free!");
					if (Actor* freed = provokes ? CaptiveActor(released) : nullptr) {
						if (Local(pc, freed)) Provoke(freed, pc);
					}
					if (gen != s_generation) return;
					continue;
				}
			}

			if (!local) {
				s_carry[i].Release(npc);
				if (dt > 0 && s_hogties[i].mode == HogtieMode::Carried) {
					if (!npc->GetDisabled() && pc->parentCell->IsAttached() && HorseWhistleSameSpace(pc, npc)) {
						float& wait = s_hogties[i].followWait;
						bool first = wait == 0;
						wait += dt;
						if (first && npc->parentCell != pc->parentCell) MoveToRef(npc, pc, 0, 0, 0);
						if (gen != s_generation || s_hogties[i].refID != ids[i]
							|| s_hogties[i].mode != HogtieMode::Carried) return;
						npc = CaptiveActor(s_hogties[i]);
						if (npc && !npc->GetDisabled() && npc->parentCell == pc->parentCell && s_hogties[i].followWait < 1.5f) continue;
					}
					DropHogtieToFloor(pc, i, false, false);
					if (gen != s_generation) return;
				} else if (s_action.targetRefID == ids[i]) ClearPlayerAction();
				continue;
			}
			if (!allowDead) {
				s_hogties[i].holdTimer -= dt;
				if (s_hogties[i].holdTimer <= 0) {
					s_hogties[i].holdTimer = kHoldInterval;
					if (IsRagdollState(npc)) {
						WakeActor(npc);
						if (gen != s_generation || s_hogties[i].refID != ids[i]) return;
						npc = CaptiveActor(s_hogties[i]);
						if (!Local(pc, npc) || npc->GetDead()) continue;
					}
					if (npc->lifeState == Actor::kLifeState_Alive) {
						ThisCall<void>(kAddr_SetLifeState, npc, Actor::kLifeState_Restrained);
						if (gen != s_generation || s_hogties[i].refID != ids[i]) return;
						npc = CaptiveActor(s_hogties[i]);
						if (!Local(pc, npc) || npc->GetDead()) continue;
					}
				}
				if (dt > 0.0f && npc->typeID == kFormType_Character && !npc->GetDead()
					&& s_hogties[i].mode != HogtieMode::InDumpster
					&& s_action.kind == PlayerActionKind::None) {
					s_hogties[i].shoutTimer -= dt;
					if (s_hogties[i].shoutTimer <= 0.0f) {
						DWORD jitter = (npc->refID + (GetTickCount() >> 4));
						s_hogties[i].shoutTimer = s_hogties[i].warnedBreakFree
							? (3.0f + (float)(jitter % 3u))
							: (6.5f + (float)(jitter % 5u));
						UInt32 id = npc->refID;
						PlayCaptiveHitShout(npc, pc);
						if (gen != s_generation || s_hogties[i].refID != id) return;
						npc = CaptiveActor(s_hogties[i]);
						if (!Local(pc, npc)) continue;
					}
				}
			}

			if (s_hogties[i].mode == HogtieMode::Carried) {
				s_hogties[i].followWait = 0;
				if (pc->GetDead() || pc->GetHasKnockedState() || PlayerOnRide()) {
					DropHogtieToFloor(pc, i, true, false);
					continue;
				}
				if (npc->parentCell != pc->parentCell && GetTickCount() - s_hogties[i].lastCellMoveTick >= 1500) {
					UInt32 id = npc->refID;
					s_hogties[i].lastCellMoveTick = GetTickCount();
					MoveToRef(npc, pc, 0, 0, 0);
					if (gen != s_generation || s_hogties[i].refID != id) return;
					npc = CaptiveActor(s_hogties[i]);
					if (!Local(pc, npc)) continue;
				}
				MountProxyPair::BindVehicle(npc, pc, 0);
				//keep position, character controller, and BSFadeNode locked on player so skinned meshes never frustum-cull
				SyncActorPos(npc, pc->position);
				s_carry[i].Hold(npc, false);
				s_hogties[i].lastPos = {pc->position.x, pc->position.y, pc->position.z + 92.0f};
				continue;
			}

			TESObjectREFR* host = nullptr;
			if (s_hogties[i].mode == HogtieMode::OnHorse || s_hogties[i].mode == HogtieMode::InBoot) {
				host = LiveHost(s_hogties[i]);
				if (!host) {
					DropHogtieToFloor(pc, i, false, false);
					continue;
				}
				if (!Local(pc, host)) continue;
			}

			if (s_hogties[i].mode == HogtieMode::OnHorse) {
				Actor* horse = static_cast<Actor*>(host);
				if (npc->parentCell != horse->parentCell && GetTickCount() - s_hogties[i].lastCellMoveTick >= 1500) {
					UInt32 id = npc->refID;
					UInt32 hID = horse->refID;
					s_hogties[i].lastCellMoveTick = GetTickCount();
					MoveToRef(npc, horse, 0, 0, 0);
					if (gen != s_generation || s_hogties[i].refID != id) return;
					npc = CaptiveActor(s_hogties[i]);
					horse = ResolveActor(hID);
					if (!Local(pc, npc) || !Local(pc, horse)) continue;
				}
				MountProxyPair::BindVehicle(npc, horse, 0);
				float hyaw = std::isfinite(horse->rotation.z) ? horse->rotation.z : 0;
				NiVector3 behind = {
					horse->position.x - std::sin(hyaw) * 34.0f,
					horse->position.y - std::cos(hyaw) * 34.0f,
					horse->position.z};
				SyncActorPos(npc, behind);
				s_carry[i].Hold(npc, false);
				s_hogties[i].lastPos = {behind.x, behind.y, horse->position.z + 96.0f};
				continue;
			}

			if (s_hogties[i].mode == HogtieMode::InBoot) {
				TESObjectREFR* vehicle = host;
				BootBed::Frame boot;
				if (!BootBed::Find(vehicle, boot)) continue;
				if (npc->parentCell != vehicle->parentCell && GetTickCount() - s_hogties[i].lastCellMoveTick >= 1500) {
					UInt32 id = npc->refID;
					UInt32 vID = vehicle->refID;
					s_hogties[i].lastCellMoveTick = GetTickCount();
					MoveToRef(npc, vehicle, 0, 0, 0);
					if (gen != s_generation || s_hogties[i].refID != id) return;
					npc = CaptiveActor(s_hogties[i]);
					vehicle = ResolveBoot(vID);
					if (!Local(pc, npc) || !Local(pc, vehicle) || !BootBed::Find(vehicle, boot)) continue;
				}
				MountProxyPair::BindVehicle(npc, vehicle, 0);
				SyncActorPos(npc, boot.bed);
				s_carry[i].Hold(npc, false);
				s_hogties[i].lastPos = boot.bed;
				s_hogties[i].exitPos = BootBed::Offset(boot, -BootBed::kTail, 0, 0);
				s_hogties[i].haveExit = true;
				continue;
			}

			if (s_hogties[i].mode == HogtieMode::InDumpster) {
				TESObjectREFR* dumpster = DumpsterHide::ResolveDumpster(s_hogties[i].bootRefID);
				if (!dumpster) {
					if (s_hogties[i].isCorpse) ClearHogtieSlot(i, true);
					else DropHogtieToFloor(pc, i, false, false);
					continue;
				}
				if (!Local(pc, dumpster)) continue;
				NiVector3 inside = DumpsterHide::InteriorPos(dumpster);
				if (Dist3({npc->position.x, npc->position.y, npc->position.z}, {inside.x, inside.y, inside.z}) > 4.0f)
					SyncActorPos(npc, inside);
				s_carry[i].Hold(npc, true);
				s_hogties[i].lastPos = inside;
				continue;
			}

			//Ground mode: raycast true floor Z underneath captive so they always rest flush on terrain/stairs/porches
			s_hogties[i].floorCheckTimer -= dt;
			if (!s_hogties[i].haveFloorZ || s_hogties[i].floorCheckTimer <= 0) {
				s_hogties[i].floorCheckTimer = 0.25f;
				float z = npc->position.z;
				if (ProbeFloorZ(npc, pc, npc->position.x, npc->position.y, npc->position.z, z)) {
					s_hogties[i].floorZ = z;
					s_hogties[i].haveFloorZ = true;
					if (!IsRagdollState(npc) && std::fabs(npc->position.z - z) > 3.0f)
						SyncActorPos(npc, {npc->position.x, npc->position.y, z});
				} else if (!s_hogties[i].haveFloorZ) {
					s_hogties[i].floorZ = npc->position.z;
					s_hogties[i].haveFloorZ = true;
				}
			}
			s_hogties[i].lastPos = {npc->position.x, npc->position.y, s_hogties[i].floorZ + 12.0f};
		}
	}

	void Bind(UInt8 modIndex)
	{
		s_weaponRefID = modIndex != 0xFF ? (((UInt32)modIndex << 24) | kLocalWeaponID) : 0;
		if (s_weaponRefID)
			Log("cowboy lasso: bound weapon %08X", s_weaponRefID);
	}

	UInt32 WeaponRefID() { return s_weaponRefID; }

	bool IsLassoWeapon(UInt32 formID)
	{
		return s_weaponRefID && formID == s_weaponRefID;
	}

	static bool LassoDrawn(PlayerCharacter* pc, bool mounted)
	{
		//mounted melee clips leave IsWeaponOut false even while drawn
		return mounted ? pc->baseProcess->GetWantsWeaponOut() || s_state.mountedActiveTimer > 0 : pc->baseProcess->IsWeaponOut();
	}

	bool EquippedAndDrawn(PlayerCharacter* pc)
	{
		if (!s_weaponRefID || !pc || !pc->baseProcess) return false;
		ContChangesEntry* info = pc->baseProcess->GetWeaponInfo();
		if (!info || !info->type || info->type->refID != s_weaponRefID) return false;
		bool mounted = CowboyLassoPlayerHorseRefID() != 0;
		return LassoDrawn(pc, mounted) || (mounted ? s_state.handoff.restoredMounted : s_state.handoff.keepCatch);
	}

	bool Active() { return s_state.phase != Phase::Idle; }

	bool HorseHasStowedCaptive(UInt32 horseRefID)
	{
		return FindHorseHogtieIndex(horseRefID) >= 0;
	}

	bool Carrying() { return FindCarriedHogtieIndex() >= 0; }

	bool InBoot(UInt32 actorID)
	{
		int idx = FindHogtieIndex(actorID);
		return idx >= 0 && s_hogties[idx].mode == HogtieMode::InBoot;
	}

	UInt32 BootCaptive(UInt32 vehicleRefID)
	{
		int idx = FindBootHogtieIndex(vehicleRefID);
		return idx >= 0 ? s_hogties[idx].refID : 0;
	}

	void Stored(UInt32 vehicle, UInt32 captive, bool disabled, bool addedPersistence)
	{
		int idx = FindBootHogtieIndex(vehicle);
		if (idx < 0 || s_hogties[idx].refID != captive) return;
		s_hogties[idx].legacyBoot = false;
		s_hogties[idx].stored = disabled;
		if (!disabled) s_hogties[idx].lostHost = false;
		s_hogties[idx].addedPersistence = addedPersistence;
	}

	bool BootStored(UInt32 vehicle)
	{
		int idx = FindBootHogtieIndex(vehicle);
		return idx >= 0 && s_hogties[idx].stored;
	}

	bool BootPersistence(UInt32 vehicle)
	{
		int idx = FindBootHogtieIndex(vehicle);
		return idx >= 0 && s_hogties[idx].addedPersistence;
	}

	Actor* BootActor(UInt32 vehicle, bool detach)
	{
		int idx = FindBootHogtieIndex(vehicle);
		if (idx < 0) return nullptr;
		auto* actor = ResolveCaptive(s_hogties[idx]);
		if (!actor || !detach) return actor;
		UInt32 id = actor->refID;
		MountProxyPair::Unbind(id);
		if (BootCaptive(vehicle) != id || CaptiveActor(s_hogties[idx]) != actor) return nullptr;
		s_carry[idx].Release(actor);
		return BootCaptive(vehicle) == id && CaptiveActor(s_hogties[idx]) == actor ? actor : nullptr;
	}

	bool StowCarriedInBoot(TESObjectREFR* vehicle)
	{
		int carried = FindCarriedHogtieIndex();
		return carried >= 0 && StowCarriedInBoot(PlayerCharacter::GetSingleton(), (UInt32)carried, vehicle);
	}

	bool OwnsHorseMovement(UInt32 horseRefID)
	{
		return horseRefID && s_ropedHorse.load(std::memory_order_relaxed) == horseRefID;
	}

	bool ApplyHorseMove(Actor* horse, float dt, NiVector3* delta)
	{
		if (!horse || !delta || !OwnsHorseMovement(horse->refID)) return false;
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.5f) {
			delta->x = delta->y = delta->z = 0;
			return true;
		}
		float wx = s_horseWX.load(std::memory_order_relaxed);
		float wy = s_horseWY.load(std::memory_order_relaxed);
		float ch = std::cos(horse->rotation.z), sh = std::sin(horse->rotation.z);
		delta->x = (wx * ch - wy * sh) * dt;
		delta->y = (wx * sh + wy * ch) * dt;
		return true;
	}

	void LimitPlayerStep(Actor* actor, NiVector3* delta)
	{
		if (!delta || !actor || actor != PlayerCharacter::GetSingleton()) return;
		float cap = s_carryStepCap.load(std::memory_order_relaxed);
		if (cap < 0.0f) return;
		if (cap == 0.0f) {
			delta->x = 0.0f;
			delta->y = 0.0f;
			return;
		}
		float len = std::sqrt(delta->x * delta->x + delta->y * delta->y);
		if (len <= cap || len <= 0.0001f) return;
		float scale = cap / len;
		delta->x *= scale;
		delta->y *= scale;
	}

	static UInt32 FindNearbyInteractTarget(PlayerCharacter* pc)
	{
		if (!pc) return 0;
		//1. Currently lassoed downed humanoid or creature within hogtie reach
		if (s_state.phase == Phase::CaughtRagdoll && s_state.targetRefID
			&& CanHogtieKind(s_state.targetKind)
			&& FindHogtieIndex(s_state.targetRefID) < 0) {
			if (Actor* t = ResolveActor(s_state.targetRefID)) {
				NiVector3 pos;
				if (Local(pc, t) && !t->GetDead() && ActorAnchorWorld(t, s_state.targetKind, pos)
					&& Dist3({pc->position.x, pc->position.y, pc->position.z}, {pos.x, pos.y, pos.z}) <= kHogtieReach + 24.0f)
					return t->refID;
			}
		}
		//2. Closest ground hogtied NPC within reach (skip when sneaking so crouch+E opens native Pickpocket/loot)
		if (FindCarriedHogtieIndex() >= 0 || PlayerSneaking(pc)) return 0;
		NiVector3 camOrigin, camDir;
		bool haveCam = CameraAimRay(camOrigin, camDir);
		UInt32 bestID = 0;
		float bestDist = kHogtieReach + 16.0f;
		for (UInt32 i = 0; i < kMaxHogties; ++i) {
			if (!s_hogties[i].refID || s_hogties[i].mode != HogtieMode::Ground) continue;
			Actor* npc = CaptiveActor(s_hogties[i]);
			NiVector3 pos = s_hogties[i].lastPos;
			if (!Local(pc, npc) || npc->GetDead() || !ValidVec(pos)) continue;
			float d = Dist3({pc->position.x, pc->position.y, pc->position.z}, {pos.x, pos.y, pos.z});
			if (d > bestDist) continue;
			if (haveCam && d > 40.0f) {
				float dx = pos.x - camOrigin.x, dy = pos.y - camOrigin.y, dz = pos.z - camOrigin.z;
				float l = std::sqrt(dx * dx + dy * dy + dz * dz);
				if (l > 1.0f && (dx * camDir.x + dy * camDir.y + dz * camDir.z) / l < 0.45f)
					continue;
			}
			bestDist = d;
			bestID = npc->refID;
		}
		return bestID;
	}

	static UInt32 FindNearbyGrabTarget(PlayerCharacter* pc, InterfaceManager* ui)
	{
		if (!pc) return 0;
		if (FindCarriedHogtieIndex() >= 0) return kGrabDropSentinel;
		//Z while aiming empty-handed at an occupied dumpster pulls the hidden body back out
		if (!pc->grabbedRef && ui && Local(pc, ui->crosshairRef) && DumpsterHide::IsDumpster(ui->crosshairRef)) {
			int dIdx = FindDumpsterHogtieIndex(ui->crosshairRef->refID);
			if (dIdx >= 0 && Local(pc, CaptiveActor(s_hogties[dIdx]))) {
				NiVector3 dPos = DumpsterHide::InteriorPos(ui->crosshairRef);
				if (Dist3({pc->position.x, pc->position.y, pc->position.z}, {dPos.x, dPos.y, dPos.z}) <= DumpsterHide::kReach)
					return s_hogties[dIdx].refID;
			}
		}
		NiVector3 camOrigin, camDir;
		bool haveCam = CameraAimRay(camOrigin, camDir);
		UInt32 bestID = 0;
		float bestDist = 185.0f;
		for (UInt32 i = 0; i < kMaxHogties; ++i) {
			if (!s_hogties[i].refID || s_hogties[i].mode == HogtieMode::InDumpster) continue;
			Actor* npc = CaptiveActor(s_hogties[i]);
			if (!Local(pc, npc) || npc->GetDead()) continue;
			if (s_hogties[i].mode != HogtieMode::Ground && !Local(pc, LiveHost(s_hogties[i]))) continue;
			NiVector3 pos = s_hogties[i].lastPos;
			float maxReach = s_hogties[i].mode == HogtieMode::Ground ? kHogtieReach + 24.0f : 185.0f;
			if (s_hogties[i].mode == HogtieMode::InBoot) {
				//a body under a shut lid is out of reach
				if (!Boots::Reachable(ResolveBoot(s_hogties[i].bootRefID))) continue;
			}
			if (s_hogties[i].mode == HogtieMode::OnHorse) {
				if (Actor* h = ResolveActor(s_hogties[i].horseRefID)) pos = {h->position.x, h->position.y, h->position.z + 64.0f};
			}
			if (!ValidVec(pos)) continue;
			float d = Dist3({pc->position.x, pc->position.y, pc->position.z}, {pos.x, pos.y, pos.z});
			if (d > maxReach || d > bestDist) continue;
			if (haveCam && d > 48.0f) {
				float dx = pos.x - camOrigin.x, dy = pos.y - camOrigin.y, dz = pos.z - camOrigin.z;
				float l = std::sqrt(dx * dx + dy * dy + dz * dz);
				if (l > 1.0f && (dx * camDir.x + dy * camDir.y + dz * camDir.z) / l < 0.35f)
					continue;
			}
			bestDist = d;
			bestID = npc->refID;
		}
		return bestID;
	}

	void InjectInput(OSInputGlobals* input)
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		bool menuBlocked = !input || !pc || !ui || ui->currentMode != 1 || ui->pipBoyMode
			|| ConsoleIsOpen() || ConfigMenu::IsOpen() || HorseCommandMenu::IsOpen();

		//read the sneak binding before suppression for enhanced movement's disablecontrol
		bool caught = !menuBlocked && s_caughtActive.load(std::memory_order_relaxed) != 0;
		bool pull = (caught || s_pullSwallow) ? RideControls::ControlRawDown(input, eCtrlID_Crouch) : false;
		if (caught) {
			if (pull && !s_prevPull)
				s_pullEdge.store(1, std::memory_order_relaxed);
			s_prevPull = pull;
			s_pullHeld.store(pull ? 1u : 0u, std::memory_order_relaxed);
			if (pull) s_pullSwallow = true;
			RideControls::SuppressControlRaw(input, eCtrlID_Crouch);
			SuppressMappedControl(input, eCtrlID_Crouch);
		} else {
			s_pullHeld.store(0, std::memory_order_relaxed);
			s_prevPull = false;
			if (s_pullSwallow) {
				if (pull && !menuBlocked) {
					RideControls::SuppressControlRaw(input, eCtrlID_Crouch);
					SuppressMappedControl(input, eCtrlID_Crouch);
				} else {
					s_pullSwallow = false;
				}
			}
		}

		if (menuBlocked || HorseCareDriving() || HorseCareMounting()) {
			s_footAim.store(0, std::memory_order_relaxed);
			s_footFire.store(0, std::memory_order_relaxed);
			s_footPrevFire = true;
			s_footPrevActivate = true;
			s_footPrevGrab = true;
			return;
		}

		if (s_actionActive.load(std::memory_order_relaxed) != 0) {
			s_footAim.store(0, std::memory_order_relaxed);
			s_footFire.store(0, std::memory_order_relaxed);
			s_footPrevFire = RideControls::ControlRawDown(input, eCtrlID_Attack);
			s_footPrevActivate = RideControls::ControlRawDown(input, eCtrlID_Activate);
			s_swallowActivate = s_footPrevActivate;
			s_footPrevGrab = input->GetControlState(eCtrlID_Grab, kKeyState_Held) != 0;
			SuppressMappedControl(input, eCtrlID_Attack);
			SuppressMappedControl(input, eCtrlID_AimBlock);
			SuppressMappedControl(input, eCtrlID_Activate);
			SuppressMappedControl(input, eCtrlID_Grab);
			SuppressMappedControl(input, eCtrlID_Jump);
			RideControls::SuppressControlRaw(input, eCtrlID_Crouch);
			SuppressMappedControl(input, eCtrlID_Crouch);
			//the legs hold still through a kneel, lift or heave
			for (ControlCode move : {eCtrlID_Forward, eCtrlID_Backward, eCtrlID_Left, eCtrlID_Right})
				SuppressMappedControl(input, move);
			for (UInt32 pad : {kGameControllerCurrent, kGameControllerPrevious})
				((XINPUT_GAMEPAD_EX*)pad)->sThumbLX = ((XINPUT_GAMEPAD_EX*)pad)->sThumbLY = 0;
			return;
		}

		//intercept Grab (Z) on foot to pick up / set down hogtied captives or pull bodies out of horses/dumpsters
		bool grab = input->GetControlState(eCtrlID_Grab, kKeyState_Held) != 0;
		bool grabEdge = grab && !s_footPrevGrab;
		s_footPrevGrab = grab;
		if (grabEdge) {
			if (UInt32 grabID = FindNearbyGrabTarget(pc, ui)) {
				s_footGrabTarget.store(grabID, std::memory_order_relaxed);
				SuppressMappedControl(input, eCtrlID_Grab);
			}
		}

		//intercept Activate (E) on foot near a dumpster while carrying/dragging a body, or near a downed/hogtied NPC
		bool act = RideControls::ControlRawDown(input, eCtrlID_Activate);
		if (s_swallowActivate) {
			if (act) SuppressMappedControl(input, eCtrlID_Activate);
			else s_swallowActivate = false;
		}
		bool actEdge = act && !s_footPrevActivate;
		s_footPrevActivate = act;
		if (actEdge) {
			if (Local(pc, ui->crosshairRef) && DumpsterHide::IsDumpster(ui->crosshairRef)
				&& (FindCarriedHogtieIndex() >= 0 || DumpsterHide::GrabbedCorpse(pc) != nullptr)) {
				NiVector3 dPos = DumpsterHide::InteriorPos(ui->crosshairRef);
				if (Dist3({pc->position.x, pc->position.y, pc->position.z}, {dPos.x, dPos.y, dPos.z}) <= DumpsterHide::kReach) {
					s_footDumpsterTarget.store(ui->crosshairRef->refID, std::memory_order_relaxed);
					SuppressMappedControl(input, eCtrlID_Activate);
				}
			} else if (UInt32 interactID = FindNearbyInteractTarget(pc)) {
				s_footActivateTarget.store(interactID, std::memory_order_relaxed);
				SuppressMappedControl(input, eCtrlID_Activate);
			}
		}

		//suppress attack/block and sprint toggles while carrying a hogtied captive on shoulder
		if (FindCarriedHogtieIndex() >= 0) {
			s_footAim.store(0, std::memory_order_relaxed);
			s_footFire.store(0, std::memory_order_relaxed);
			s_footPrevFire = RideControls::ControlRawDown(input, eCtrlID_Attack);
			SuppressMappedControl(input, eCtrlID_Attack);
			SuppressMappedControl(input, eCtrlID_AimBlock);
			SuppressMappedControl(input, eCtrlID_AutoMove);
			SuppressMappedControl(input, eCtrlID_AlwaysRun);
			return;
		}

		if (!EquippedAndDrawn(pc)) {
			s_footAim.store(0, std::memory_order_relaxed);
			s_footFire.store(0, std::memory_order_relaxed);
			s_footPrevFire = RideControls::ControlRawDown(input, eCtrlID_Attack);
			return;
		}

		bool aim = RideControls::ControlRawDown(input, eCtrlID_AimBlock);
		bool fire = RideControls::ControlRawDown(input, eCtrlID_Attack);
		if (fire && !s_footPrevFire)
			s_footFireEdge.store(1, std::memory_order_relaxed);
		s_footPrevFire = fire;
		s_footAim.store(aim ? 1u : 0u, std::memory_order_relaxed);
		s_footFire.store(fire ? 1u : 0u, std::memory_order_relaxed);

		//suppress vanilla knife swing & block while the cowboy lasso is drawn
		SuppressMappedControl(input, eCtrlID_Attack);
		SuppressMappedControl(input, eCtrlID_AimBlock);
	}

	void UpdateMounted(PlayerCharacter* pc, bool aimHeld, bool fireHeld,
		bool firePressed, float dt, bool suppressAim)
	{
		(void)pc;
		(void)dt;
		s_state.mountedInput = true;
		s_state.mountedActiveTimer = 0.25f;
		if (suppressAim) {
			s_state.aimHeld = false;
			s_state.fireHeld = false;
			s_state.firePressed = false;
			return;
		}
		s_state.aimHeld = aimHeld;
		s_state.fireHeld = fireHeld;
		if (firePressed) s_state.firePressed = true;
	}

	void Update(float dt, InterfaceManager* ui)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (dt > 0.1f) dt = 0.1f;
		s_state.lastDt = dt > 0.001f ? dt : 0.016f;
		s_state.gameDt = dt;

		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		bool able = pc && !pc->GetDead() && !pc->GetHasKnockedState();
		bool gameplay = able && ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& !ConsoleIsOpen() && !ConfigMenu::IsOpen() && !HorseCommandMenu::IsOpen();

		s_posePending = dt > 0;
		unsigned world = s_generation;
		if (gameplay && dt > 0) RetryRelease();
		if (world != s_generation) return;
		UpdateHogtiePool(pc, gameplay ? dt : 0);
		if (world != s_generation) return;
		bool mounted = CowboyLassoPlayerHorseRefID() != 0;
		if (!mounted) {
			s_inventoryTimer = 0;
			s_ownsLasso = false;
		} else if (gameplay) {
			s_inventoryTimer -= dt;
			if (s_inventoryTimer <= 0) {
				s_ownsLasso = PlayerOwnsLasso(pc);
				s_inventoryTimer = 0.25f;
			}
		}
		if (s_action.kind != PlayerActionKind::None) {
			if (!gameplay || mounted) {
				ClearPlayerAction();
			} else {
				s_action.elapsed += dt;
				if (s_action.kind != PlayerActionKind::SetDown && ValidVec(s_action.targetPos)
					&& ValidVec(pc->position) && std::isfinite(pc->rotation.z)) {
					float dx = s_action.targetPos.x - pc->position.x;
					float dy = s_action.targetPos.y - pc->position.y;
					if (dx * dx + dy * dy > 16.0f) {
						float wantYaw = std::atan2(dx, dy);
						float diff = WrapAngle(wantYaw - pc->rotation.z);
						float stepYaw = Clamp(diff, -dt * 8.0f, dt * 8.0f);
						pc->rotation.z = WrapAngle(pc->rotation.z + stepYaw);
					}
				}
				float midAt = 0.32f;
				if (s_action.kind == PlayerActionKind::Hogtie) midAt = 0.44f;
				else if (s_action.kind == PlayerActionKind::Stow) midAt = 0.14f;
				if (!s_action.midCuePlayed && s_action.elapsed >= midAt) {
					s_action.midCuePlayed = true;
					if (s_action.kind != PlayerActionKind::Hogtie)
						CowboyLassoVisuals::PlayCue(s_action.targetPos, CowboyLassoVisuals::AudioCue::Heave, 0.85f);
					unsigned actGen = s_generation;
					if (Actor* actNpc = ResolveActor(s_action.targetRefID)) {
						PlayCaptiveHitShout(actNpc, pc);
						if (actGen != s_generation) return;
					}
				}
				if (s_action.elapsed >= s_action.duration)
					ClearPlayerAction();
			}
		}
		bool actionLock = gameplay && s_action.kind != PlayerActionKind::None && !mounted;
		bool carrying = gameplay && FindCarriedHogtieIndex() >= 0 && !mounted;
		float stepCap = actionLock ? 0.0f : ((carrying && dt > 0.0f) ? (kCarrySpeedCap * dt) : -1.0f);
		s_carryStepCap.store(stepCap, std::memory_order_relaxed);

		if (UInt32 grabID = s_footGrabTarget.exchange(0, std::memory_order_relaxed)) {
			if (gameplay && !mounted && s_action.kind == PlayerActionKind::None) {
				if (grabID == kGrabDropSentinel) {
					int carried = FindCarriedHogtieIndex();
					if (carried >= 0) DropHogtieToFloor(pc, (UInt32)carried, true, true, true);
				} else {
					int idx = FindHogtieIndex(grabID);
					if (idx >= 0 && FindNearbyGrabTarget(pc, ui) == grabID) {
						if (s_hogties[idx].mode == HogtieMode::InDumpster)
							PullOutOfDumpster(pc, (UInt32)idx);
						else
							PickUpHogtie(pc, (UInt32)idx);
					}
				}
			}
		}

		if (UInt32 dumpID = s_footDumpsterTarget.exchange(0, std::memory_order_relaxed)) {
			if (gameplay && !mounted && s_action.kind == PlayerActionKind::None) {
				TESObjectREFR* dumpster = DumpsterHide::ResolveDumpster(dumpID);
				if (Local(pc, dumpster) && ui->crosshairRef == dumpster
					&& HorseWhistleDistance(pc, dumpster) <= DumpsterHide::kReach + 26.0f) {
					int carried = FindCarriedHogtieIndex();
					if (carried >= 0)
						StowCarriedInDumpster(pc, (UInt32)carried, dumpster);
					else if (Actor* corpse = DumpsterHide::GrabbedCorpse(pc))
						StowGrabbedCorpseInDumpster(pc, corpse, dumpster);
				}
			}
		}

		if (UInt32 actID = s_footActivateTarget.exchange(0, std::memory_order_relaxed)) {
			if (gameplay && !mounted && s_action.kind == PlayerActionKind::None && FindNearbyInteractTarget(pc) == actID) {
				if (Actor* npc = ResolveActor(actID)) TryActivateNpc(npc);
			}
		}

		if (!gameplay && able
			&& (s_state.phase == Phase::CaughtRagdoll || s_state.phase == Phase::CaughtHorse)) {
			ReleaseSpring();
			s_state.haveTargetPos = false;
			s_state.targetSpeed = 0;
			s_state.firePressed = s_state.pullPressed = s_state.pullHeld = false;
			s_footFireEdge.store(0, std::memory_order_relaxed);
			s_pullEdge.store(0, std::memory_order_relaxed);
			s_horseWX.store(0, std::memory_order_relaxed);
			s_horseWY.store(0, std::memory_order_relaxed);
			return;
		}
		if (s_state.mountedActiveTimer > 0) s_state.mountedActiveTimer -= dt;
		bool caught = s_state.phase == Phase::CaughtHorse || s_state.phase == Phase::CaughtRagdoll;
		if (gameplay && caught && s_state.restoreWait > 0) {
			if (Local(pc, ResolveActor(s_state.targetRefID)) && pc->baseProcess && pc->baseProcess->GetWeaponInfo())
				s_state.restoreWait = 0;
			else {
				s_state.restoreWait -= dt;
				s_footFireEdge.store(0, std::memory_order_relaxed);
				s_pullEdge.store(0, std::memory_order_relaxed);
				return;
			}
		}
		bool dismounting = caught && CowboyLassoDismounting();
		s_state.handoff.Step(caught, mounted, dismounting, caught && pc && pc->baseProcess && LassoDrawn(pc, mounted));
		bool drawn = gameplay && (dismounting || EquippedAndDrawn(pc));
		if (drawn) CowboyLassoVisuals::PrepareRope();
		if (world != s_generation) return;

		if (!mounted) {
			s_state.mountedInput = false;
			s_state.aimHeld = s_footAim.load(std::memory_order_relaxed) != 0;
			s_state.fireHeld = s_footFire.load(std::memory_order_relaxed) != 0;
			if (s_footFireEdge.exchange(0, std::memory_order_relaxed))
				s_state.firePressed = true;
		}

		if (!drawn) {
			if (s_state.phase != Phase::Idle)
				ReleaseActive("holstered", s_state.phase >= Phase::CaughtRagdoll);
			s_state.aimHeld = false;
			s_state.fireHeld = false;
			s_state.firePressed = false;
			s_state.pullHeld = false;
			s_state.pullPressed = false;
			s_state.pullActivePrev = false;
			s_state.tapKickPending = false;
			s_caughtActive.store(0, std::memory_order_relaxed);
			return;
		}

		bool caughtNow = (s_state.phase == Phase::CaughtRagdoll || s_state.phase == Phase::CaughtHorse);
		s_caughtActive.store(caughtNow ? 1u : 0u, std::memory_order_relaxed);
		if (caughtNow) {
			s_state.pullHeld = s_pullHeld.load(std::memory_order_relaxed) != 0;
			if (s_pullEdge.exchange(0, std::memory_order_relaxed) != 0)
				s_state.pullPressed = true;
		} else {
			s_pullEdge.store(0, std::memory_order_relaxed);
			s_state.pullHeld = false;
			s_state.pullPressed = false;
			s_state.pullActivePrev = false;
			s_state.tapKickPending = false;
		}

		bool firePressed = s_state.firePressed;
		s_state.firePressed = false;
		if (s_action.kind != PlayerActionKind::None) return;
		s_state.lastDt = dt > 0.001f ? dt : 0.016f;

		NiVector3 hand;
		if (!PlayerHandAnchor(pc, mounted, hand)) return;

		switch (s_state.phase) {
			case Phase::Idle:
				if (s_state.aimHeld || firePressed) {
					s_state.phase = Phase::Charging;
					s_state.chargeTime = s_state.aimHeld ? 0 : kQuickThrowCharge * kChargeFullSeconds;
					s_state.throwWind = s_state.aimHeld ? -1.0f : 0.0f;
					s_state.spinAngle = 0;
					s_state.whirlSoundTimer = 0.05f;
					s_state.ropeSim.initialized = false;
				}
				break;

			case Phase::Charging: {
				if (s_state.throwWind >= 0) {
					float committed = Clamp(s_state.chargeTime / kChargeFullSeconds, 0.0f, 1.0f);
					if (!StepThrowWind(s_state.throwWind, s_state.spinAngle, committed, dt)) break;
					s_state.throwWind = -1.0f;
					StartThrow(pc, mounted, committed);
					if (s_state.phase != Phase::Flying) {
						s_state.phase = Phase::Idle;
						s_state.chargeTime = 0;
						s_state.ropeSim.initialized = false;
						CowboyLassoVisuals::HideActive();
					}
					break;
				}
				float frac = StepCharge(s_state.chargeTime, s_state.spinAngle, dt);
				s_state.whirlSoundTimer -= dt;
				if (s_state.whirlSoundTimer <= 0) {
					s_state.whirlSoundTimer = 0.44f - 0.14f * frac;
					CowboyLassoVisuals::PlayCue(hand, CowboyLassoVisuals::AudioCue::Whirl, 0.65f);
				}
				if (firePressed) {
					s_state.throwWind = 0;
				} else if (!s_state.aimHeld) {
					s_state.phase = Phase::Idle;
					s_state.chargeTime = 0;
					s_state.ropeSim.initialized = false;
					CowboyLassoVisuals::HideActive();
				}
				break;
			}

			case Phase::Flying:
				StepFlightSweep(pc, hand, dt);
				break;

			case Phase::Retracting:
				if (!StepRetract(s_state.flyPos, {hand.x, hand.y, hand.z},
						s_state.retractFloorZ, s_state.retractElapsed, dt)) {
					ReleaseActive("retracted", false);
				}
				break;

			case Phase::CaughtRagdoll:
				if (firePressed) {
					ReleaseActive("manual", true);
					return;
				}
				StepCaughtRagdoll(pc, hand, mounted, dt);
				break;

			case Phase::CaughtHorse:
				if (firePressed) {
					ReleaseActive("manual", true);
					return;
				}
				StepCaughtHorse(pc, hand, mounted, dt);
				break;

			case Phase::CaughtHeavy:
				s_state.heavyTimer += dt;
				if (firePressed || s_state.heavyTimer >= kHeavySnapSeconds) {
					ReleaseActive("heavy-snap", false, ResistMessage(s_state.heavyReason));
				}
				break;
		}
		bool caughtAfter = (s_state.phase == Phase::CaughtRagdoll || s_state.phase == Phase::CaughtHorse);
		s_caughtActive.store(caughtAfter ? 1u : 0u, std::memory_order_relaxed);
	}

	void ApplyPoseAndVisuals(PlayerCharacter* pc)
	{
		if (!s_posePending) return;
		s_posePending = false;
		if (!pc || !pc->parentCell) {
			CowboyLassoVisuals::UpdateHogties(nullptr, nullptr, 0);
			CowboyLassoVisuals::UpdateSaddleCoil(nullptr, false);
			CowboyLassoVisuals::SetHeldWeaponHidden(nullptr, false);
			CowboyLassoVisuals::HideActive();
			return;
		}
		bool mounted = CowboyLassoPlayerHorseRefID() != 0;
		Actor* playerHorse = mounted ? ResolveActor(CowboyLassoPlayerHorseRefID()) : nullptr;

		//holstered coiled lasso on the player's horse saddle pommel when carried and stowed
		bool showSaddleCoil = playerHorse && s_ownsLasso && !EquippedAndDrawn(pc);
		CowboyLassoVisuals::UpdateSaddleCoil(playerHorse, showSaddleCoil);
		bool idle = s_state.phase == Phase::Idle && s_action.kind == PlayerActionKind::None && !CowboyLassoVisuals::Blending();
		if (idle) {
			bool hasCaptive = false;
			for (const auto& entry : s_hogties)
				if (entry.refID && entry.mode != HogtieMode::InDumpster) {
					hasCaptive = true;
					break;
				}
			if (!hasCaptive) {
				CowboyLassoVisuals::UpdateHogties(nullptr, nullptr, 0);
				CowboyLassoVisuals::SetHeldWeaponHidden(pc, false);
				CowboyLassoVisuals::HideActive();
				return;
			}
		}

		//lock every hogtied captive into a bound pose (floor, player shoulder, or horse rump) and render wraps
		CowboyLassoVisuals::HogtieVisual hogtieVis[kMaxHogties * 5];
		UInt32 hogtieCount = 0;
		float simDt = s_state.lastDt > 0.001f ? s_state.lastDt : 0.016f;
		float squirmDt = s_state.gameDt;
		s_state.gameDt = 0;
		NiVector3 camOriginCarry = {}, camFwdCarry = {}, camRightCarry = {}, camUpCarry = {};
		bool haveCamCarry = !pc->IsThirdPerson() && FindCarriedHogtieIndex() >= 0
			&& ComputeCameraBasis(camOriginCarry, camFwdCarry, camRightCarry, camUpCarry);
		bool carryingAny = false;
		NiVector3 actionTarget = s_action.targetPos;
		for (UInt32 i = 0; i < kMaxHogties; ++i) {
			if (!s_hogties[i].refID || s_hogties[i].mode == HogtieMode::InDumpster) {
				s_hogties[i].bones = CowboyLassoVisuals::HogtieBones();
				continue;
			}
			Actor* npc = CaptiveActor(s_hogties[i]);
			if (!Local(pc, npc)) continue;
			if ((s_hogties[i].mode == HogtieMode::InBoot || s_hogties[i].mode == HogtieMode::OnHorse)
				&& !Local(pc, LiveHost(s_hogties[i]))) continue;
			CowboyLassoVisuals::BindHogtieBones(npc, s_hogties[i].bones);
			NiVector3 anchor;
			if (!npc || !HogtieAnchor(npc, s_hogties[i].bones, anchor)) continue;

			bool isCreature = npc->typeID != kFormType_Character;
			float floorBase = s_hogties[i].haveFloorZ ? s_hogties[i].floorZ : npc->position.z;
			NiVector3 poseAnchor = {npc->position.x, npc->position.y, floorBase + (isCreature ? 10.0f : 12.0f)};
			float poseYaw = s_hogties[i].yaw;
			if (s_hogties[i].mode == HogtieMode::Carried) {
				carryingAny = true;
				float pyaw = std::isfinite(pc->rotation.z) ? pc->rotation.z : 0;
				poseYaw = pyaw;
				if (pc->IsThirdPerson()) {
					NiVector3 sh = {pc->position.x, pc->position.y, pc->position.z + 104.0f};
					if (!ActorBoneWorld(pc, "Bip01 L UpperArm", sh)
						&& !ActorBoneWorld(pc, "Bip01 L Clavicle", sh))
						ActorBoneWorld(pc, "Bip01 Spine2", sh);
					float fx = std::sin(pyaw), fy = std::cos(pyaw);
					float rx = std::cos(pyaw), ry = -std::sin(pyaw);
					//seat hips snugly onto outer left shoulder so draped torso & legs hang naturally front/back
					poseAnchor = {
						sh.x - rx * 4.5f - fx * 6.0f,
						sh.y - ry * 4.5f - fy * 6.0f,
						sh.z + 7.5f};
				} else if (haveCamCarry) {
					//keep 1st-person shoulder drape clear of camera near-clip plane
					poseAnchor = {
						camOriginCarry.x - camFwdCarry.x * 4.0f - camRightCarry.x * 30.0f - camUpCarry.x * 20.0f,
						camOriginCarry.y - camFwdCarry.y * 4.0f - camRightCarry.y * 30.0f - camUpCarry.y * 20.0f,
						camOriginCarry.z - camFwdCarry.z * 4.0f - camRightCarry.z * 30.0f - camUpCarry.z * 20.0f};
				}
			} else if (s_hogties[i].mode == HogtieMode::OnHorse) {
				if (Actor* horse = ResolveActor(s_hogties[i].horseRefID)) {
					float hyaw = std::isfinite(horse->rotation.z) ? horse->rotation.z : 0;
					NiVector3 hFwd = {std::sin(hyaw), std::cos(hyaw), 0};
					NiVector3 hRight = {std::cos(hyaw), -std::sin(hyaw), 0};
					NiVector3 hUp = {0, 0, 1.0f};
					//horse.nif: Pelvis (-30.8, 0, 94.9) is the hindquarters rump behind the saddle; Spine1 (-2.7, 0, 86.8) is saddle center
					NiVector3 pelvis = {
						horse->position.x - hFwd.x * 32.0f,
						horse->position.y - hFwd.y * 32.0f,
						horse->position.z + 94.0f};
					bool havePelvis = ActorBoneWorld(horse, "Pelvis", pelvis)
						|| ActorBoneWorld(horse, "Bip01 Pelvis", pelvis)
						|| ActorBoneWorld(horse, "Spine", pelvis)
						|| ActorBoneWorld(horse, "Bip01 Spine", pelvis);
					NiVector3 saddle = {};
					if (havePelvis
						&& (ActorBoneWorld(horse, "Spine1", saddle) || ActorBoneWorld(horse, "Bip01 Spine1", saddle)
							|| ActorBoneWorld(horse, "Spine2", saddle) || ActorBoneWorld(horse, "Bip01 Spine2", saddle))) {
						float fx = saddle.x - pelvis.x, fy = saddle.y - pelvis.y, fz = saddle.z - pelvis.z;
						float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
						if (fl > 4.0f) {
							hFwd = {fx / fl, fy / fl, fz / fl};
							float rl = std::sqrt(hFwd.y * hFwd.y + hFwd.x * hFwd.x);
							if (rl > 0.01f) hRight = {hFwd.y / rl, -hFwd.x / rl, 0};
							//hUp = hRight x hFwd follows hill/rearing slope cleanly
							NiVector3 upRaw = {
								hRight.y * hFwd.z - hRight.z * hFwd.y,
								hRight.z * hFwd.x - hRight.x * hFwd.z,
								hRight.x * hFwd.y - hRight.y * hFwd.x};
							float ul = std::sqrt(upRaw.x * upRaw.x + upRaw.y * upRaw.y + upRaw.z * upRaw.z);
							if (ul > 0.01f) hUp = {upRaw.x / ul, upRaw.y / ul, upRaw.z / ul};
						}
					}
					//drape crosswise across the hindquarters behind the cantle, the profile says how far back and how high its rump sits
					const Config* mount = ProfileForVehicle(horse);
					float back = mount ? mount->mountStowBack : Config::kMountStowBack;
					float up = mount ? mount->mountStowUp : Config::kMountStowUp;
					poseAnchor = {
						pelvis.x - hFwd.x * back + hUp.x * up,
						pelvis.y - hFwd.y * back + hUp.y * up,
						pelvis.z - hFwd.z * back + hUp.z * up};
					poseYaw = std::atan2(hRight.x, hRight.y);
				}
			} else if (s_hogties[i].mode == HogtieMode::InBoot) {
				BootBed::Frame boot;
				if (BootBed::Find(ResolveBoot(s_hogties[i].bootRefID), boot)) {
					poseAnchor = boot.bed;
					poseYaw = std::atan2(boot.side.x, boot.side.y);
				}
			}

			//smooth hoist/set-down arc between ground, shoulder, horse, and boot instead of 1-frame snap
			float postureMix = 1.0f;
			if (s_hogties[i].transActive) {
				s_hogties[i].transElapsed += simDt;
				if (s_hogties[i].transElapsed < s_hogties[i].transDelay) {
					poseAnchor = s_hogties[i].transFrom;
					poseYaw = s_hogties[i].transFromYaw;
					postureMix = 0.0f;
				} else {
					float u = Clamp((s_hogties[i].transElapsed - s_hogties[i].transDelay) / s_hogties[i].transDuration, 0.0f, 1.0f);
					float ease = u * u * (3.0f - 2.0f * u);
					postureMix = ease;
					float dyaw = WrapAngle(poseYaw - s_hogties[i].transFromYaw);
					bool toShoulder = s_hogties[i].mode == HogtieMode::Carried;
					bool hoist = pc->IsThirdPerson()
						&& (toShoulder ? s_hogties[i].transFromPosture == CowboyLassoVisuals::HogtiePosture::Ground
									   : s_hogties[i].mode == HogtieMode::Ground
									&& s_hogties[i].transFromPosture == CowboyLassoVisuals::HogtiePosture::OnShoulder);
					NiVector3 shoulder;
					if (hoist && ActorBoneWorld(pc, "Bip01 L UpperArm", shoulder)) {
						float pyaw = std::isfinite(pc->rotation.z) ? pc->rotation.z : 0;
						float fx = std::sin(pyaw), fy = std::cos(pyaw);
						CowboyLassoPolicy::Vec3 via = {
							shoulder.x + fy * kHoistViaSide + fx * kHoistViaForward,
							shoulder.y - fx * kHoistViaSide + fy * kHoistViaForward,
							shoulder.z + kHoistViaUp};
						const NiVector3& from = s_hogties[i].transFrom;
						auto at = HoistPoint({from.x, from.y, from.z}, via, {poseAnchor.x, poseAnchor.y, poseAnchor.z}, ease);
						poseAnchor = {at.x, at.y, at.z};
						float turned = HoistTurn(toShoulder ? ease : 1.0f - ease);
						poseYaw = s_hogties[i].transFromYaw + dyaw * (toShoulder ? turned : 1.0f - turned);
					} else {
						float arc = 4.0f * u * (1.0f - u) * s_hogties[i].transArcZ;
						poseAnchor = {
							s_hogties[i].transFrom.x + (poseAnchor.x - s_hogties[i].transFrom.x) * ease,
							s_hogties[i].transFrom.y + (poseAnchor.y - s_hogties[i].transFrom.y) * ease,
							s_hogties[i].transFrom.z + (poseAnchor.z - s_hogties[i].transFrom.z) * ease + arc};
						poseYaw = s_hogties[i].transFromYaw + dyaw * ease;
					}
					if (u >= 1.0f) s_hogties[i].transActive = false;
				}
			}
			s_hogties[i].lastPoseAnchor = poseAnchor;
			s_hogties[i].lastPoseYaw = poseYaw;
			s_hogties[i].havePoseAnchor = true;
			if (s_action.kind != PlayerActionKind::None && s_action.targetRefID == npc->refID)
				actionTarget = poseAnchor;

			CowboyLassoVisuals::HogtiePoseResult pose;
			bool activelyDragged = (s_state.phase == Phase::CaughtRagdoll && s_state.targetRefID == npc->refID);
			CowboyLassoVisuals::HogtiePosture posture = CowboyLassoVisuals::HogtiePosture::Ground;
			if (s_hogties[i].mode == HogtieMode::Carried) posture = CowboyLassoVisuals::HogtiePosture::OnShoulder;
			else if (s_hogties[i].mode == HogtieMode::OnHorse) posture = CowboyLassoVisuals::HogtiePosture::OnHorse;
			else if (s_hogties[i].mode == HogtieMode::InBoot) posture = CowboyLassoVisuals::HogtiePosture::InBoot;
			s_hogties[i].lastPosture = posture;
			//every squirm rate is a multiple of a twentieth, so forty pi is a whole number of each cycle
			s_hogties[i].squirmPhase += squirmDt * (s_hogties[i].warnedBreakFree ? 7.2f : 2.4f);
			if (s_hogties[i].squirmPhase > 125.663706f) s_hogties[i].squirmPhase -= 125.663706f;
			float bindFrac = 1.0f;
			if (s_action.kind == PlayerActionKind::Hogtie && s_action.targetRefID == npc->refID && s_action.duration > 0.01f) {
				float actU = Clamp(s_action.elapsed / s_action.duration, 0.0f, 1.0f);
				bindFrac = Clamp((actU - 0.14f) / 0.64f, 0.0f, 1.0f);
			}
			CowboyLassoVisuals::ApplyHogtiePose(npc, s_hogties[i].bones, IsRagdollState(npc) || activelyDragged,
				poseAnchor, poseYaw, s_hogties[i].squirmPhase + (float)i * 1.7f, posture, pose, bindFrac,
				s_hogties[i].transFromPosture, postureMix);
			if (pose.posed && pose.isCreature) {
				//creatures (dogs, coyotes, geckos): snug oval chest wrap + hind-leg/pelvis wrap
				if (bindFrac >= 0.25f)
					hogtieVis[hogtieCount++] = {pose.chestPos, pose.spineAxis, pose.bodyRight, 0.78f, CowboyLassoVisuals::HogtieVisualKind::Cuff};
				if (bindFrac >= 0.65f)
					hogtieVis[hogtieCount++] = {pose.anklesPos, pose.anklesAxis, pose.bodyRight, 0.62f, CowboyLassoVisuals::HogtieVisualKind::Cuff};
			} else if (pose.posed) {
				//1. Snug 3-turn chest/upper-arm binding cuff
				if (bindFrac >= 0.20f)
					hogtieVis[hogtieCount++] = {pose.chestPos, pose.spineAxis, pose.bodyRight, 1.04f, CowboyLassoVisuals::HogtieVisualKind::Cuff};
				//2. Snug wrist cuff behind the lower back
				if (bindFrac >= 0.45f)
					hogtieVis[hogtieCount++] = {pose.wristsPos, pose.wristsAxis, pose.bodyRight, 0.50f, CowboyLassoVisuals::HogtieVisualKind::Cuff};
				//3. Snug ankle cuff on the folded-back feet + truss connecting wrists to ankles
				if (bindFrac >= 0.75f) {
					hogtieVis[hogtieCount++] = {pose.anklesPos, pose.anklesAxis, pose.bodyRight, 0.56f, CowboyLassoVisuals::HogtieVisualKind::Cuff};
					NiVector3 trussDir = {
						pose.anklesPos.x - pose.wristsPos.x,
						pose.anklesPos.y - pose.wristsPos.y,
						pose.anklesPos.z - pose.wristsPos.z};
					float trussDist = std::sqrt(trussDir.x * trussDir.x + trussDir.y * trussDir.y + trussDir.z * trussDir.z);
					if (std::isfinite(trussDist) && trussDist > 2.0f) {
						if (trussDist <= 18.0f) {
							NiVector3 mid = {
								(pose.wristsPos.x + pose.anklesPos.x) * 0.5f,
								(pose.wristsPos.y + pose.anklesPos.y) * 0.5f,
								(pose.wristsPos.z + pose.anklesPos.z) * 0.5f};
							float s = Clamp(trussDist / 15.0f, 0.35f, 1.15f);
							hogtieVis[hogtieCount++] = {mid, trussDir, {}, s, CowboyLassoVisuals::HogtieVisualKind::TrussRope};
						} else {
							NiVector3 p1 = {
								pose.wristsPos.x + trussDir.x * 0.28f,
								pose.wristsPos.y + trussDir.y * 0.28f,
								pose.wristsPos.z + trussDir.z * 0.28f};
							NiVector3 p2 = {
								pose.wristsPos.x + trussDir.x * 0.72f,
								pose.wristsPos.y + trussDir.y * 0.72f,
								pose.wristsPos.z + trussDir.z * 0.72f};
							float s = Clamp((trussDist * 0.55f) / 15.0f, 0.55f, 1.15f);
							hogtieVis[hogtieCount++] = {p1, trussDir, {}, s, CowboyLassoVisuals::HogtieVisualKind::TrussRope};
							hogtieVis[hogtieCount++] = {p2, trussDir, {}, s, CowboyLassoVisuals::HogtieVisualKind::TrussRope};
						}
					}
				}
			} else if (bindFrac >= 0.35f) {
				NiVector3 spineAxis = ActorSpineAxis(npc);
				hogtieVis[hogtieCount++] = {anchor, spineAxis, {}, npc->typeID == kFormType_Character ? 1.0f : 0.75f, CowboyLassoVisuals::HogtieVisualKind::Cuff};
			}
		}
		CowboyLassoVisuals::UpdateHogties(pc->parentCell, hogtieVis, hogtieCount);
		if (!carryingAny && idle) {
			CowboyLassoVisuals::SetHeldWeaponHidden(pc, false);
			CowboyLassoVisuals::HideActive();
			return;
		}

		NiVector3 camOrigin = {}, camFwd = {}, camRight = {}, camUp = {};
		bool haveCam = ComputeCameraBasis(camOrigin, camFwd, camRight, camUp);
		float chargeFrac = Clamp(s_state.chargeTime / kChargeFullSeconds, 0.0f, 1.0f);

		if (s_action.kind != PlayerActionKind::None && s_action.duration > 0.01f) {
			float actU = Clamp(s_action.elapsed / s_action.duration, 0.0f, 1.0f);
			//the lasso and carry arms fade out under the action, the carry arm fades in over a pick up's end
			bool shouldering = s_action.kind == PlayerActionKind::PickUp && carryingAny && actU >= 0.76f;
			if (!shouldering) CowboyLassoVisuals::ApplyCarryArmIK(pc, false, simDt);
			CowboyLassoVisuals::ApplyArmIK(pc, Phase::Idle, s_state.spinAngle, chargeFrac,
				-1.0f, false, false, {}, mounted, simDt,
				haveCam, camOrigin, camFwd, camRight, camUp);
			CowboyLassoVisuals::ApplyPlayerActionPose(pc, s_action.kind, actU, actionTarget,
				haveCam, camOrigin, camFwd, camRight, camUp);
			if (shouldering) CowboyLassoVisuals::ApplyCarryArmIK(pc, true, simDt);
			CowboyLassoVisuals::SetHeldWeaponHidden(pc, true);
			CowboyLassoVisuals::HideActive();
			return;
		}
		CowboyLassoVisuals::ApplyCarryArmIK(pc, carryingAny, simDt);

		if (s_state.phase == Phase::Idle) {
			s_state.reelTapVisual = false;
			CowboyLassoVisuals::ApplyArmIK(pc, Phase::Idle, s_state.spinAngle, chargeFrac,
				-1.0f, false, false, {}, mounted, simDt,
				haveCam, camOrigin, camFwd, camRight, camUp);
			CowboyLassoVisuals::SetHeldWeaponHidden(pc, false);
			CowboyLassoVisuals::HideActive();
			return;
		}

		//hide the static handheld coil while actively twirling, throwing, retracting, or dragging
		CowboyLassoVisuals::SetHeldWeaponHidden(pc, true);

		//pose 3rd-person or 1st-person arms first so hand world position is up to date for the rope start
		NiVector3 pullTarget = {s_state.flyPos.x, s_state.flyPos.y, s_state.flyPos.z};
		Actor* caughtTarget = nullptr;
		if (s_state.phase >= Phase::CaughtRagdoll && s_state.phase != Phase::Retracting) {
			caughtTarget = ResolveActor(s_state.targetRefID);
			if (!Local(pc, caughtTarget)) {
				CowboyLassoVisuals::HideActive();
				return;
			}
			ActorAnchorWorld(caughtTarget, s_state.targetKind, pullTarget);
		}
		bool isFirstPerson = !pc->IsThirdPerson() && haveCam;
		bool pullVisual = s_state.pullHeld || s_state.pullImpulseTimer > 0.0f;
		bool reelTap = s_state.reelTapVisual;
		s_state.reelTapVisual = false;
		CowboyLassoVisuals::ApplyArmIK(pc, s_state.phase, s_state.spinAngle, chargeFrac,
			s_state.throwWind, pullVisual, reelTap, pullTarget, mounted, simDt,
			haveCam, camOrigin, camFwd, camRight, camUp);

		NiVector3 hand;
		if (!PlayerHandAnchor(pc, mounted, hand)) {
			CowboyLassoVisuals::HideActive();
			return;
		}

		float groundFloor = pc->position.z + 2.5f;

		//render-only copy so near-plane projection NEVER injects velocity into Verlet ropeSim
		auto makeRenderBones = [&](const Vec3 src[kRopeBoneCount], Vec3 dst[kRopeBoneCount]) {
			for (unsigned i = 0; i < kRopeBoneCount; ++i) dst[i] = src[i];
			if (!isFirstPerson) return;
			for (unsigned i = 1; i < kRopeBoneCount; ++i) {
				float dx = dst[i].x - camOrigin.x;
				float dy = dst[i].y - camOrigin.y;
				float dz = dst[i].z - camOrigin.z;
				float depth = dx * camFwd.x + dy * camFwd.y + dz * camFwd.z;
				if (depth < 14.0f) {
					float push = 14.0f - depth;
					dst[i].x += camFwd.x * push + camRight.x * 2.5f - camUp.x * 2.5f;
					dst[i].y += camFwd.y * push + camRight.y * 2.5f - camUp.y * 2.5f;
					dst[i].z += camFwd.z * push + camRight.z * 2.5f - camUp.z * 2.5f;
				}
			}
		};

		Vec3 renderBones[kRopeBoneCount];
		if (s_state.phase == Phase::Charging) {
			float sx = std::sin(s_state.spinAngle);
			float sy = std::cos(s_state.spinAngle);
			Vec3 knot = {};
			NiVector3 loopCenter = {};
			float loopScale = 0.88f + 0.28f * chargeFrac;
			float loopPitch = 0.10f;
			float loopRoll = 0.06f;
			if (!isFirstPerson) {
				float loopRad = 16.0f * loopScale;
				float spoke = 11.0f;
				knot = {hand.x + sx * spoke, hand.y + sy * spoke, hand.z + 8.0f};
				loopCenter = {knot.x + sx * loopRad, knot.y + sy * loopRad, knot.z + 1.5f};
				StepRopeSim(s_state.ropeSim, {hand.x, hand.y, hand.z}, knot,
					Dist3({hand.x, hand.y, hand.z}, knot) + 3.0f, groundFloor, 240.0f, 0.90f, simDt);
				makeRenderBones(s_state.ropeSim.pos, renderBones);
			} else {
				//1st person: full-size spinning loop anchored directly above the visible raised right hand
				loopScale = 0.84f + 0.18f * chargeFrac;
				float loopRad = 16.0f * loopScale;
				float orbitX = sx * 3.5f;
				float orbitY = sy * 3.0f;
				loopCenter = {
					hand.x + camFwd.x * (20.0f + orbitY) + camRight.x * (2.5f + orbitX) + camUp.x * 11.0f,
					hand.y + camFwd.y * (20.0f + orbitY) + camRight.y * (2.5f + orbitX) + camUp.y * 11.0f,
					hand.z + camFwd.z * (20.0f + orbitY) + camRight.z * (2.5f + orbitX) + camUp.z * 11.0f};
				knot = {
					loopCenter.x - (camRight.x * sx + camFwd.x * sy) * loopRad - camUp.x * 1.2f,
					loopCenter.y - (camRight.y * sx + camFwd.y * sy) * loopRad - camUp.y * 1.2f,
					loopCenter.z - (camRight.z * sx + camFwd.z * sy) * loopRad - camUp.z * 1.2f};
				for (unsigned i = 0; i < kRopeBoneCount; ++i) {
					float t = (float)i / (float)(kRopeBoneCount - 1);
					float bow = std::sin(t * 3.14159265f) * 2.2f;
					renderBones[i] = {
						hand.x + (knot.x - hand.x) * t + camRight.x * (sx * bow) - camUp.x * (bow * 0.4f),
						hand.y + (knot.y - hand.y) * t + camRight.y * (sx * bow) - camUp.y * (bow * 0.4f),
						hand.z + (knot.z - hand.z) * t + camRight.z * (sx * bow) - camUp.z * (bow * 0.4f)};
				}
				InitRopeSim(s_state.ropeSim, {hand.x, hand.y, hand.z}, knot);
				loopPitch = 0.28f;
				loopRoll = -0.18f;
			}
			CowboyLassoVisuals::UpdateActive(pc->parentCell, true, renderBones, true,
				loopCenter, s_state.spinAngle, loopPitch, loopRoll, loopScale);
			return;
		}

		if (s_state.phase == Phase::Flying) {
			float curDist = Dist3({hand.x, hand.y, hand.z}, s_state.flyPos);
			StepRopeSim(s_state.ropeSim, {hand.x, hand.y, hand.z}, s_state.flyPos,
				curDist + 34.0f, groundFloor, 560.0f, 0.965f, simDt);
			makeRenderBones(s_state.ropeSim.pos, renderBones);
			float openT = Clamp(s_state.flyElapsed / 0.16f, 0.0f, 1.0f);
			float flyScale = 0.84f + 0.22f * openT;
			CowboyLassoVisuals::UpdateActive(pc->parentCell, true, renderBones, true,
				{s_state.flyPos.x, s_state.flyPos.y, s_state.flyPos.z},
				s_state.spinAngle, 0.08f, 0.05f, flyScale);
			return;
		}

		if (s_state.phase == Phase::Retracting) {
			float curDist = Dist3({hand.x, hand.y, hand.z}, s_state.flyPos);
			float retractFloor = std::fmin(groundFloor, s_state.retractFloorZ + 2.0f);
			StepRopeSim(s_state.ropeSim, {hand.x, hand.y, hand.z}, s_state.flyPos,
				curDist + 24.0f, retractFloor, 640.0f, 0.92f, simDt);
			makeRenderBones(s_state.ropeSim.pos, renderBones);
			float yaw = std::atan2(hand.x - s_state.flyPos.x, hand.y - s_state.flyPos.y);
			CowboyLassoVisuals::UpdateActive(pc->parentCell, true, renderBones, true,
				{s_state.flyPos.x, s_state.flyPos.y, s_state.flyPos.z},
				yaw, 0.05f, 0.0f, 0.72f);
			return;
		}

		//caught phases: Verlet rope anchored to loop rim + dynamic cinch tightening on catch
		bool isHorseTarget = (s_state.targetKind == TargetKind::WildHorse || s_state.targetKind == TargetKind::OwnedHorse);
		float cinchU = Clamp(s_state.catchElapsed / 0.22f, 0.0f, 1.0f);
		float cinchEase = cinchU * cinchU * (3.0f - 2.0f * cinchU);
		float loopScale = isHorseTarget ? (1.02f - 0.36f * cinchEase) : (1.04f - 0.42f * cinchEase);
		Vec3 ropeEnd = {pullTarget.x, pullTarget.y, pullTarget.z};
		float toHandX = hand.x - pullTarget.x;
		float toHandY = hand.y - pullTarget.y;
		float toHandZ = hand.z - pullTarget.z;
		float toHandLen = std::sqrt(toHandX * toHandX + toHandY * toHandY + toHandZ * toHandZ);
		if (std::isfinite(toHandLen) && toHandLen > 18.0f) {
			float rimOffset = 15.2f * loopScale;
			ropeEnd = {
				pullTarget.x + (toHandX / toHandLen) * rimOffset,
				pullTarget.y + (toHandY / toHandLen) * rimOffset,
				pullTarget.z + (toHandZ / toHandLen) * rimOffset};
		}
		float caughtFloor = std::fmin(groundFloor, pullTarget.z + 2.0f);
		float ropeGrav = pullVisual ? 220.0f : 420.0f;
		StepRopeSim(s_state.ropeSim, {hand.x, hand.y, hand.z}, ropeEnd,
			s_state.ropeLength, caughtFloor, ropeGrav, 0.96f, simDt);
		makeRenderBones(s_state.ropeSim.pos, renderBones);
		float yaw = std::atan2(hand.x - pullTarget.x, hand.y - pullTarget.y);
		NiVector3 spineAxis = {};
		const NiVector3* axisPtr = nullptr;
		if (!isHorseTarget && caughtTarget) {
			spineAxis = ActorSpineAxis(caughtTarget);
			axisPtr = &spineAxis;
		}
		CowboyLassoVisuals::UpdateActive(pc->parentCell, true, renderBones, true,
			pullTarget, yaw, 0.25f, 0.0f, loopScale, axisPtr);
	}

	bool TryActivateNpc(Actor* npc)
	{
		if (!npc) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!Local(pc, npc) || Child(npc) || CowboyLassoPlayerHorseRefID()) return false;
		//consume any queued on-foot E press so NpcActivateHook and Update never double-fire on one press
		s_footActivateTarget.store(0, std::memory_order_relaxed);
		if (s_action.kind != PlayerActionKind::None) return true;

		//1. Already hogtied NPC: take off horse onto shoulder, or untie if on the ground
		int hogIdx = FindHogtieIndex(npc->refID);
		if (hogIdx >= 0) {
			if (CaptiveActor(s_hogties[hogIdx]) != npc) return false;
			if (s_hogties[hogIdx].mode != HogtieMode::Ground && s_hogties[hogIdx].mode != HogtieMode::Carried
				&& !Local(pc, LiveHost(s_hogties[hogIdx]))) return false;
			if (GetTickCount() - s_hogties[hogIdx].tiedAtTick < 500)
				return true;
			if (s_hogties[hogIdx].mode == HogtieMode::Carried)
				return true;
			if (s_hogties[hogIdx].mode == HogtieMode::OnHorse || s_hogties[hogIdx].mode == HogtieMode::InBoot) {
				PickUpHogtie(pc, (UInt32)hogIdx);
				return true;
			}
			//crouch + E on a ground hogtied captive opens native Pickpocket/loot without untying them
			if (PlayerSneaking(pc)) return false;
			if (s_state.phase == Phase::CaughtRagdoll && s_state.targetRefID == npc->refID)
				ReleaseActive("untied", false);
			UntieIndex((UInt32)hogIdx, true);
			return true;
		}

		//2. Hogtie the currently lassoed downed humanoid or creature when within reach
		if (s_state.phase == Phase::CaughtRagdoll && s_state.targetRefID == npc->refID
			&& CanHogtieKind(s_state.targetKind)
			&& !npc->GetDead()) {
			NiVector3 pos;
			if (!ActorAnchorWorld(npc, s_state.targetKind, pos)) return false;
			if (Dist3({pc->position.x, pc->position.y, pc->position.z}, {pos.x, pos.y, pos.z}) > kHogtieReach + 24.0f)
				return false;

			UInt32 targetID = npc->refID;
			UInt32 baseID = npc->baseForm ? npc->baseForm->refID : 0;
			float yaw = std::isfinite(npc->rotation.z) ? npc->rotation.z : 0;
			UInt8 priorLife = CapturedLifeState(npc->lifeState);
			unsigned before = s_generation;
			UInt32 slot = TakeHogtieSlot();
			if (before != s_generation || slot >= kMaxHogties || FindHogtieIndex(targetID) >= 0) return true;
			if (ResolveActor(targetID) != npc || !Local(pc, npc) || !npc->baseForm || npc->baseForm->refID != baseID) return true;
			ReleaseActive("hogtied", false);
			if (s_generation != before + 1 || s_hogties[slot].refID || ResolveActor(targetID) != npc
				|| !npc->baseForm || npc->baseForm->refID != baseID || npc->GetDead() || !Local(pc, npc)) return true;

			s_hogties[slot] = HogtieEntry();
			s_hogties[slot].refID = targetID;
			s_hogties[slot].Remember(npc);
			s_hogties[slot].priorLife = priorLife;
			s_hogties[slot].mode = HogtieMode::Ground;
			s_hogties[slot].holdTimer = 0.25f;
			s_hogties[slot].floorCheckTimer = 0;
			s_hogties[slot].lastPos = pos;
			s_hogties[slot].yaw = yaw;
			s_hogties[slot].tiedAtTick = GetTickCount();
			s_hogties[slot].shoutTimer = 6.0f + (float)(targetID % 5u);

			NiVector3 hogtieAnimTarget = pos;
			if (Actor* bound = ResolveActor(targetID)) {
				float z = bound->position.z;
				ProbeFloorZ(bound, pc, bound->position.x, bound->position.y, bound->position.z, z);
				s_hogties[slot].floorZ = z;
				s_hogties[slot].haveFloorZ = true;
				hogtieAnimTarget = {bound->position.x, bound->position.y, z + 12.0f};
				unsigned gen = s_generation;
				EnterHogtieRestraint(bound);
				if (gen != s_generation || s_hogties[slot].refID != targetID) return true;
			}

			BeginPlayerAction(PlayerActionKind::Hogtie, targetID, kHogtieAnimDuration, hogtieAnimTarget);
			CowboyLassoVisuals::PlayCue(pos, CowboyLassoVisuals::AudioCue::Hogtie, 0.9f);
			CornerMessage("Hogtied!");
			Log("cowboy lasso: hogtied %08X in slot %u", targetID, slot);
			return true;
		}
		return false;
	}

	bool TryActivateHorse(Actor* horse)
	{
		if (!horse) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!Local(pc, horse) || CowboyLassoPlayerHorseRefID()) return false;
		if (s_action.kind != PlayerActionKind::None) return true;

		int carriedIdx = FindCarriedHogtieIndex();
		if (carriedIdx >= 0 && !horse->IsDeleted() && !horse->GetDead() && !WildHorses::Untamed(horse->refID)) {
			if (Dist3({pc->position.x, pc->position.y, pc->position.z},
					{horse->position.x, horse->position.y, horse->position.z})
				<= 210.0f) {
				if (!AvailableMount(horse)) {
					MountMessage(horse, "This {mount} is already carrying someone.");
					return true;
				}
				if (FindHorseHogtieIndex(horse->refID) >= 0) {
					MountMessage(horse, "This {mount} is already carrying a captive.");
					return true;
				}
				StowCarriedOnHorse(pc, (UInt32)carriedIdx, horse);
				return true;
			}
		}

		if (s_state.phase != Phase::CaughtHorse || s_state.targetRefID != horse->refID)
			return false;
		if (s_state.targetKind != TargetKind::WildHorse) return false;
		if (Dist3({pc->position.x, pc->position.y, pc->position.z},
				{horse->position.x, horse->position.y, horse->position.z})
			> 210.0f)
			return false;

		if (s_state.wildCalm < 1.0f) {
			MountMessage(horse, "Keep reeling the lasso to calm this wild {mount} first.");
			return true;
		}
		UInt32 refID = horse->refID;
		if (!WildHorses::CanTame(refID)) {
			//fall back to WildHorses::Activate so the player sees the exact Survival requirement
			ReleaseActive("wild-requirement", false);
			if (Actor* h = ResolveActor(refID)) WildHorses::Activate(h);
			return true;
		}
		ReleaseActive("wild-tamed", true);
		WildHorses::FinishTaming(refID, true);
		return true;
	}

	void UpdateCrosshairPrompt(TESObjectREFR* xref)
	{
		if (!xref || CowboyLassoPlayerHorseRefID()) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!Local(pc, xref)) return;
		if (DumpsterHide::IsDumpster(xref)) {
			NiVector3 dPos = DumpsterHide::InteriorPos(xref);
			if (Dist3({pc->position.x, pc->position.y, pc->position.z}, {dPos.x, dPos.y, dPos.z}) <= DumpsterHide::kReach) {
				bool occupied = FindDumpsterHogtieIndex(xref->refID) >= 0;
				const char* name = xref->GetName();
				if (!name || !name[0]) name = "Dumpster";
				if (FindCarriedHogtieIndex() >= 0) {
					CowboyLassoShowPrompt(xref, occupied ? "Dumpster Full" : "Hide Captive in", name);
					DumpsterHide::SyncJamPrompt(true, nullptr);
					return;
				}
				if (DumpsterHide::GrabbedCorpse(pc)) {
					CowboyLassoShowPrompt(xref, occupied ? "Dumpster Full" : "Hide Body in", name);
					DumpsterHide::SyncJamPrompt(true, nullptr);
					return;
				}
				if (occupied && !pc->grabbedRef) {
					char grab[48], verb[80], jlmTitle[128];
					Hints::ControlLabel(eCtrlID_Grab, grab, RideControls::PadUsedLast());
					std::snprintf(verb, sizeof(verb), "Search (%s to pull body out)", grab);
					std::snprintf(jlmTitle, sizeof(jlmTitle), "%.56s [%s to pull body out]", name, grab);
					CowboyLassoShowPrompt(xref, verb, name);
					DumpsterHide::SyncJamPrompt(false, jlmTitle);
					return;
				}
			}
			return;
		}
		if (!xref->IsActor()) return;
		Actor* actor = static_cast<Actor*>(xref);

		int hogIdx = FindHogtieIndex(actor->refID);
		if (hogIdx >= 0) {
			if (s_hogties[hogIdx].mode == HogtieMode::Ground) {
				if (PlayerSneaking(pc)) return; //let native Pickpocket prompt show
				char grab[48], sneak[48], verb[128];
				bool pad = RideControls::PadUsedLast();
				Hints::ControlLabel(eCtrlID_Grab, grab, pad);
				Hints::ControlLabel(eCtrlID_Crouch, sneak, pad);
				std::snprintf(verb, sizeof(verb), "Untie (%.24s to carry, %.24s to sneak and loot)", grab, sneak);
				CowboyLassoShowPrompt(xref, verb, actor->GetName());
			} else if (s_hogties[hogIdx].mode == HogtieMode::OnHorse || s_hogties[hogIdx].mode == HogtieMode::InBoot) {
				CowboyLassoShowPrompt(xref, "Take Captive", actor->GetName());
			}
			return;
		}
		if (CowboyLassoIsHorse(actor) && !WildHorses::Untamed(actor->refID) && !actor->GetDead()) {
			bool loaded = HorseHasStowedCaptive(actor->refID);
			if (Carrying()) {
				if (!AvailableMount(actor)) return;
				CowboyLassoShowPrompt(xref, loaded ? "Already Carrying a Captive" : "Stow Captive", actor->GetName());
				return;
			}
			if (loaded && !pc->grabbedRef) {
				char grab[48], verb[112];
				Hints::ControlLabel(eCtrlID_Grab, grab, RideControls::PadUsedLast());
				std::snprintf(verb, sizeof(verb), "%s (%s to take captive)", HorseOwnership::MountPrompt(actor, "Ride"), grab);
				CowboyLassoShowPrompt(xref, verb, HorseOwnership::DisplayName(actor));
				return;
			}
		}
		if (s_state.phase == Phase::CaughtRagdoll && s_state.targetRefID == actor->refID
			&& CanHogtieKind(s_state.targetKind)
			&& !actor->GetDead()) {
			NiVector3 pos;
			if (ActorAnchorWorld(actor, s_state.targetKind, pos)
				&& Dist3({pc->position.x, pc->position.y, pc->position.z}, {pos.x, pos.y, pos.z}) <= kHogtieReach)
				CowboyLassoShowPrompt(xref, "Hogtie", actor->GetName());
			return;
		}
		if (s_state.phase == Phase::CaughtHorse && s_state.targetRefID == actor->refID
			&& s_state.targetKind == TargetKind::WildHorse) {
			if (Dist3({pc->position.x, pc->position.y, pc->position.z},
					{actor->position.x, actor->position.y, actor->position.z})
				<= 210.0f) {
				const char* verb = s_state.wildCalm >= 1.0f ? "Tame" : "Calm";
				CowboyLassoShowPrompt(xref, verb, WildHorses::Name(actor->refID));
			}
		}
	}

	void Forget(UInt32 refID)
	{
		if (!refID) return;
		if (s_action.targetRefID == refID) ClearPlayerAction();
		if (s_state.targetRefID == refID) ReleaseActive("forgotten", false);
		int idx = FindHogtieIndex(refID);
		if (idx >= 0) ClearHogtieSlot((UInt32)idx, true);
		int hIdx = FindHorseHogtieIndex(refID);
		if (hIdx >= 0) DropHogtieToFloor(PlayerCharacter::GetSingleton(), (UInt32)hIdx, false, false);
		int bIdx = FindBootHogtieIndex(refID);
		if (bIdx >= 0 && !BootAccess::Scrapping(refID)) {
			if (s_hogties[bIdx].stored) s_hogties[bIdx].lostHost = true;
			else DropHogtieToFloor(PlayerCharacter::GetSingleton(), (UInt32)bIdx, false, false);
		}
		int dIdx = FindDumpsterHogtieIndex(refID);
		if (dIdx >= 0) {
			if (s_hogties[dIdx].isCorpse) ClearHogtieSlot((UInt32)dIdx, true);
			else DropHogtieToFloor(PlayerCharacter::GetSingleton(), (UInt32)dIdx, false, false);
		}
	}

	void OnVehicleDestroyed(UInt32 vehicleRefID, bool explosive)
	{
		if (!vehicleRefID) return;
		unsigned gen = s_generation;
		for (UInt32 i = 0; i < kMaxHogties; ++i) {
			if (gen != s_generation) return;
			if (!s_hogties[i].refID || s_hogties[i].mode != HogtieMode::InBoot
				|| s_hogties[i].bootRefID != vehicleRefID)
				continue;
			if (!explosive) {
				DropHogtieToFloor(PlayerCharacter::GetSingleton(), i, false, false);
				continue;
			}
			Captive entry = s_hogties[i];
			UInt32 npcID = entry.refID;
			auto original = (std::uintptr_t)CaptiveActor(entry);
			if (s_state.targetRefID == npcID) {
				ReleaseActive("boot-exploded", false);
				if (s_hogties[i].refID != npcID || s_hogties[i].bootRefID != vehicleRefID) return;
				gen = s_generation;
			}
			ClearHogtieSlot(i, true);
			if (gen != s_generation) return;
			Actor* npc = CaptiveActor(entry);
			if (!npc || (std::uintptr_t)npc != original || npc->GetDead() || npc->GetDisabled() || FindHogtieIndex(npcID) >= 0)
				continue;
			auto current = [&]() {
				return gen == s_generation && CaptiveActor(entry) == npc && !npc->GetDisabled() && !npc->GetDead()
					&& FindHogtieIndex(npcID) < 0;
			};
			auto* pc = PlayerCharacter::GetSingleton();
			auto* vehicle = ResolveBoot(vehicleRefID);
			BootBed::Frame boot;
			if (Local(pc, npc) && Local(pc, vehicle) && BootBed::Find(vehicle, boot))
				SyncActorPos(npc, BootBed::Offset(boot, 0, 0, 24.0f));
			if (!current()) return;
			if (npc->lifeState == Actor::kLifeState_Restrained)
				ThisCall<void>(kAddr_SetLifeState, npc, Actor::kLifeState_Alive);
			if (!current()) return;
			WakeActor(npc);
			if (gen != s_generation) return;
			Log("cowboy lasso: released captive %08X before blast of %08X", npcID, vehicleRefID);
		}
	}

	static SavedCatch CaptureCatch()
	{
		if (s_state.phase != Phase::CaughtRagdoll && s_state.phase != Phase::CaughtHorse) return {};
		Actor* live = ResolveActor(s_state.targetRefID);
		if (!live || !live->baseForm || live->baseForm->refID != s_state.targetBaseID) return {};
		return {s_state.targetRefID, CaptiveIdentity::Base(live), s_state.ropeLength, s_state.wildCalm,
			s_state.targetKind, (UInt8)s_state.wildRestrained, {}};
	}

	static void RestoreCatch(SavedCatch saved)
	{
		if (!saved.id) return;
		Captive identity;
		identity.refID = saved.id;
		identity.baseID = saved.base;
		Actor* target = CaptiveActor(identity);
		if (!target && saved.Horse() && saved.restrained && !LookupForm(saved.id)) OweHorse(saved.id, saved.base, false);
		if (!target || target == PlayerCharacter::GetSingleton() || saved.Horse() != CowboyLassoIsHorse(target)) return;
		bool claimed = saved.Horse() && Claimed(saved.id);
		if (claimed || s_state.phase != Phase::Idle || target->GetDisabled() || !target->parentCell || Child(target) || target->isTeammate
			|| CowboyLassoIsNonHorseVehicle(target) || IsCombatSurrogate(saved.id)
			|| (saved.Horse() && (target->GetDead() || AnySessionDriving(saved.id)))) {
			if (!claimed && saved.Horse() && saved.restrained && !target->GetDead()
				&& target->lifeState == Actor::kLifeState_Restrained)
				ThisCall<void>(kAddr_SetLifeState, target, Actor::kLifeState_Alive);
			return;
		}
		s_state.phase = saved.Horse() ? Phase::CaughtHorse : Phase::CaughtRagdoll;
		s_state.targetKind = saved.kind;
		s_state.targetRefID = saved.id;
		s_state.targetBaseID = target->baseForm->refID;
		s_state.targetRoot = (std::uintptr_t)target->GetRefNiNode();
		s_state.ropeLength = saved.length;
		s_state.wildCalm = saved.calm;
		s_caughtActive.store(1, std::memory_order_relaxed);
		s_state.handoff.keepCatch = true;
		s_state.handoff.restoredMounted = true;
		s_state.mountedActiveTimer = 0;
		s_state.restoreWait = 1.5f;
		if (saved.Horse()) {
			s_state.horseHeading = std::isfinite(target->rotation.z) ? target->rotation.z : 0;
			s_state.wildRestrained = saved.restrained != 0;
			s_ropedHorse.store(saved.id, std::memory_order_relaxed);
			if (s_state.wildRestrained && target->lifeState == Actor::kLifeState_Alive)
				ThisCall<void>(kAddr_SetLifeState, target, Actor::kLifeState_Restrained);
		}
	}

	void BeginLoad()
	{
		if (s_loading) return;
		s_beforeCatch = CaptureCatch();
		s_beforeOwed = s_owed;
		s_loadedCatch = {};
		for (UInt32 i = 0; i < kMaxHogties; ++i) s_beforeLoad[i] = s_hogties[i];
		s_loading = true;
	}

	void OnPostLoad(bool succeeded)
	{
		if (!s_loading) return;
		s_loading = false;
		if (!succeeded) s_owed = s_beforeOwed;
		s_beforeOwed = {};
		UInt32 restored = 0;
		for (UInt32 i = 0; i < kMaxHogties; ++i) {
			if (!succeeded) {
				s_hogties[i] = HogtieEntry();
				static_cast<Captive&>(s_hogties[i]) = s_beforeLoad[i];
				s_hogties[i].holdTimer = 0;
				s_hogties[i].haveFloorZ = false;
			} else if (s_hogties[i].refID) {
				Actor* actor = CaptiveActor(s_hogties[i]);
				if (s_hogties[i].mode == HogtieMode::InBoot && VehicleGarage::IsStored(s_hogties[i].bootRefID))
					s_hogties[i].stored = true;
				if (actor) {
					if ((s_hogties[i].stored || (s_hogties[i].legacyBoot && actor->GetDisabled()))
						&& !VehicleGarage::TracksCargo(s_hogties[i].bootRefID)) s_hogties[i].lostHost = true;
					s_hogties[i].legacyBoot = false;
					s_hogties[i].Remember(actor);
					++restored;
				} else if (LookupForm(s_hogties[i].refID)) {
					auto& entry = s_hogties[i];
					if (!entry.isCorpse) s_owed.Reject(entry.refID, entry.priorLife,
						entry.stored || entry.lostHost || entry.legacyBoot, entry.addedPersistence);
					Log("cowboy lasso: rejected captive identity %08X", entry.refID);
					s_hogties[i] = HogtieEntry();
				}
			}
			s_beforeLoad[i] = Captive();
		}
		if (succeeded) Log("cowboy lasso: restored %u persisted hogties", restored);
		SavedCatch saved = succeeded ? s_loadedCatch : s_beforeCatch;
		s_loadedCatch = s_beforeCatch = {};
		RestoreCatch(saved);
	}

	void OnWorldReset()
	{
		s_owed = {};
		s_posePending = false;
		s_inventoryTimer = 0;
		s_ownsLasso = false;
		ClearPlayerAction();
		std::memset(s_shoutCooldowns, 0, sizeof(s_shoutCooldowns));
		s_shoutNextSlot = 0;
		ReleaseActive("world-reset", false);
		for (UInt32 i = 0; i < kMaxHogties; ++i) ClearHogtieSlot(i, false);
		s_dumpsterCloseTimer = 0;
		s_carryStepCap.store(-1.0f, std::memory_order_relaxed);
		s_footAim.store(0, std::memory_order_relaxed);
		s_footFire.store(0, std::memory_order_relaxed);
		s_footFireEdge.store(0, std::memory_order_relaxed);
		s_pullHeld.store(0, std::memory_order_relaxed);
		s_pullEdge.store(0, std::memory_order_relaxed);
		s_caughtActive.store(0, std::memory_order_relaxed);
		s_footActivateTarget.store(0, std::memory_order_relaxed);
		s_footGrabTarget.store(0, std::memory_order_relaxed);
		s_footDumpsterTarget.store(0, std::memory_order_relaxed);
		s_footPrevFire = false;
		s_prevPull = false;
		s_pullSwallow = false;
		s_footPrevActivate = false;
		s_swallowActivate = false;
		s_footPrevGrab = false;
		CowboyLassoVisuals::Reset();
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser) return;
		SavedCatch saved = CaptureCatch();
		if (saved.id && ser->OpenRecord('DLRC', 1)) ser->WriteRecordData(&saved, sizeof(saved));
		if (s_owed.count && ser->OpenRecord('DLOR', 2)) {
			ser->WriteRecord32(s_owed.count);
			ser->WriteRecordData(s_owed.entries, s_owed.count * sizeof(OwedRelease));
		}
		SavedHogtieV2 recs[kMaxHogties];
		UInt32 count = 0;
		for (const auto& entry : s_hogties)
			if (entry.refID) recs[count++] = Pack(entry);
		if (!count || !ser->OpenRecord('DLHT', 2)) return;
		ser->WriteRecord32(count);
		ser->WriteRecordData(recs, count * sizeof(SavedHogtieV2));
	}

	void LoadReleases(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (s_loading) s_owed.Load(ser, version, length);
	}

	void LoadCatch(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		SavedCatch saved;
		if (!ser || !s_loading || s_loadedCatch.id || version != 1 || length != sizeof(saved)
			|| ser->ReadRecordData(&saved, sizeof(saved)) != sizeof(saved)) return;
		if (saved.kind <= TargetKind::None || saved.kind > TargetKind::HeavyBeast || saved.restrained > 1
			|| !std::isfinite(saved.length) || saved.length < kMinRopeLength || saved.length > kMaxRopeLength
			|| !std::isfinite(saved.calm) || saved.calm < 0 || saved.calm > 1) return;
		UInt32 id = 0, base = 0;
		if (!CaptiveIdentity::Resolve(ser, saved.id, saved.base, id, base)) return;
		saved.id = id;
		saved.base = base;
		s_loadedCatch = saved;
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!ser || !s_loading || (version != 1 && version != 2) || length < sizeof(UInt32)) return;
		UInt32 bytes = version == 1 ? sizeof(SavedHogtieRecord) : sizeof(SavedHogtieV2);
		UInt32 count = ser->ReadRecord32();
		if (count > kMaxHogties || length != sizeof(UInt32) + count * bytes) return;
		for (UInt32 i = 0; i < count; ++i) {
			SavedHogtieV2 r = {};
			if (ser->ReadRecordData(&r, bytes) != bytes) break;
			if (r.record.mode > (UInt8)HogtieMode::InDumpster) continue;
			Captive entry = Unpack(ser, r);
			if (!entry.refID) {
				UInt32 id = 0;
				if (!r.record.pad[0] && CaptiveIdentity::ResolveReference(ser, r.record.refID, id)) {
					bool boot = r.record.mode == (UInt8)HogtieMode::InBoot;
					s_owed.Reject(id, CapturedLifeState(r.record.pad[1]), boot && (version == 1 || r.stored == 1), boot && r.persistence == 1);
				}
				continue;
			}
			if (FindHogtieIndex(entry.refID) >= 0) continue;
			if (version == 1 && r.record.mode == (UInt8)HogtieMode::InBoot) {
				entry.legacyBoot = true;
				entry.stored = VehicleGarage::IsStored(entry.bootRefID);
				entry.lostHost = !entry.bootRefID;
			}
			entry.tiedAtTick = GetTickCount();
			if (entry.mode == HogtieMode::Carried && FindCarriedHogtieIndex() >= 0) entry.mode = HogtieMode::Ground;
			for (auto& slot : s_hogties) {
				if (slot.refID) continue;
				slot = HogtieEntry();
				static_cast<Captive&>(slot) = entry;
				break;
			}
		}
		Log("cowboy lasso: read %u saved hogtie records", count);
	}
}
