#include "nvse/GameAPI.h"
#include "drivables/RideContinuation.h"
#include "drivables/IdleCleanup.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/netimmerse.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/SceneApi.h"
#include "drivables/SeatNodeEpoch.h"
#include "drivables/RiderOverlayNodes.h"
#include "drivables/SeatedRootPose.h"
#include "drivables/DriverSeatScale.h"
#include "drivables/SeatedBody.h"
#include "drivables/SeatedBodyPolicy.h"
#include "drivables/SeatFirePolicy.h"
#include "drivables/ArmSequenceTrace.h"
#include "drivables/HorseCareAccess.h"
#include "drivables/OneBody.h"
#include "drivables/PlayerSeat.h"
#include "drivables/SealedCab.h"
#include <cmath>
#include <cstring>

namespace Drivables::SeatedBody {
	using Policy = SeatedBodyPolicy::Transform;

	//cc+0x4f0 velocity and cc+0x54c gravity scale, the ai driver's seat writes
	constexpr UInt32 kControllerVelocity = 0x4F0, kControllerGravity = 0x54C;
	constexpr UInt32 kIdleRequestBudget = 4;
	//s between two attempts to take a settled seat's body out of the engine's combat
	constexpr float kCombatRetry = 1.0f;

	static NiAVObject* FindObject(NiAVObject* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, name) : nullptr;
	}

	static Policy FromWorld(const NiAVObject* object)
	{
		Policy out;
		const NiTransform& world = object->m_transformWorld;
		for (int row = 0; row < 3; row++) {
			out.translate[row] = (&world.translate.x)[row];
			for (int col = 0; col < 3; col++) out.rotate[row][col] = world.rotate.cr[row][col];
		}
		out.scale = world.scale;
		return out;
	}

	static int NonAccumPriority(const NiControllerSequence* sequence)
	{
		constexpr UInt32 kBlockLimit = 256;
		if (!sequence || !sequence->controlledBlocks || !sequence->idTags
			|| sequence->numControlledBlocks > kBlockLimit) return -1;
		for (UInt32 i = 0; i < sequence->numControlledBlocks; i++) {
			const char* name = sequence->idTags[i].m_kAVObjectName.Get();
			if (name && !strcmp(name, "Bip01 NonAccum")) return sequence->controlledBlocks[i].priority;
		}
		return -1;
	}

	void Begin(Pose& pose, Actor* actor, const NiVector3& seatLocal, float yaw, UInt32 idleFormID)
	{
		pose.seatScale.Release();
		pose = Pose();
		if (!actor) return;
		pose.guard.Bind(actor);
		pose.seatLocal = seatLocal;
		pose.yaw = yaw;
		pose.idleFormID = idleFormID;
		if (actor->baseProcess) {
			pose.savedWantsWeapon = actor->baseProcess->GetWantsWeaponOut();
			pose.savedWeaponOut = actor->baseProcess->IsWeaponOut();
			pose.weaponSaved = true;
		}
	}

	static void SetLifeState(Actor* actor, UInt32 state)
	{
		((void(__thiscall*)(Actor*, UInt32))kAddr_SetLifeState)(actor, state);
	}

	//what the body is doing when its gun changes, a bad look on the seat is read from these
	static void LogBody(const Pose& pose, Actor* actor, const char* what)
	{
		BaseProcess* process = actor->baseProcess;
		AnimData* animData = process ? process->GetAnimData() : nullptr;
		AnimIdle* idle = animData ? animData->idleAnim : nullptr;
		BSAnimGroupSequence* sequence = idle ? idle->agSequence : nullptr;
		UInt16 groups[4] = {};
		if (animData) {
			groups[0] = animData->animGroupIDs[AnimData::kSequence_Idle];
			groups[1] = animData->animGroupIDs[AnimData::kSequence_Weapon];
			groups[2] = animData->animGroupIDs[AnimData::kSequence_WeaponUp];
			groups[3] = animData->animGroupIDs[AnimData::kSequence_SpecialIdle];
		}
		Log("npc passenger: %08X %s, %.2f s, life %u sit %u knock %d action %d combat %u wants %u out %u, idle %08X state %u, "
			"groups idle %04X weapon %04X up %04X special %04X",
			actor->refID, what, pose.armsClock, actor->lifeState, actor->sitSleepState,
			process ? process->GetKnockedState() : -1, process ? process->GetCurrentAction() : -1, actor->isInCombat ? 1 : 0,
			process && process->GetWantsWeaponOut() ? 1 : 0, process && process->IsWeaponOut() ? 1 : 0,
			idle && idle->idleForm ? idle->idleForm->refID : 0, sequence ? sequence->state : 0xFFFFFFFF, groups[0], groups[1],
			groups[2], groups[3]);
	}

	//one authority fires: a restrained actor never enters the engine's combat, so a settled seat holds its body there,
	//a draw or holster runs alive because the engine only plays them on a living actor
	static void HoldArms(Pose& pose, Actor* actor, float dt)
	{
		using namespace SeatFirePolicy;
		BaseProcess* process = actor->baseProcess;
		if (!pose.armsManaged || !process) return;
		bool out = process->IsWeaponOut();
		if (pose.armsRetry > 0) {
			pose.armsRetry -= dt;
			pose.armsWanted = out;
		}
		Arms arms = Read(pose.armsWanted, out);
		if ((UInt8)arms != pose.arms) {
			pose.arms = (UInt8)arms;
			LogBody(pose, actor, arms == Arms::Ready ? "weapon out" : arms == Arms::Away ? "weapon away"
																						 : Name(arms));
			if (arms == Arms::Ready) ArmSequenceTrace::Log(actor, "at the end of its draw");
			pose.armsClock = 0;
		} else
			pose.armsClock += dt;
		if (GivesUp(arms, pose.armsClock)) {
			LogBody(pose, actor, arms == Arms::Drawing ? "weapon would not come out" : "weapon would not go away");
			pose.armsWanted = out;
			pose.armsRetry = kNoGunRetry;
			arms = Read(out, out);
			pose.arms = (UInt8)arms;
			pose.armsClock = 0;
		}
		bool settled = Settled(arms);
		auto continuation = RideContinuation::Capture(actor);
		if (settled && actor->lifeState == Actor::kLifeState_Alive) {
			SetLifeState(actor, Actor::kLifeState_Restrained);
			pose.lifeApplied = true;
		} else if (!settled && pose.lifeApplied && actor->lifeState == Actor::kLifeState_Restrained) {
			SetLifeState(actor, Actor::kLifeState_Alive);
			pose.lifeApplied = false;
		}
		if (pose.combatRetry > 0) pose.combatRetry -= dt;
		if (!RideContinuation::Current(continuation) || !settled || !actor->isInCombat || pose.combatRetry > 0) return;
		pose.combatRetry = kCombatRetry;
		Log("npc passenger: %08X combat stopped in its seat, seat fire owns its gun", actor->refID);
		actor->StopCombat(nullptr);
	}

	static void MaintainIdle(Pose& pose, Actor* actor, bool exposedRider, float dt)
	{
		BaseProcess* process = actor->baseProcess;
		if (!process || !pose.idleFormID) return;
		bool wanted = pose.player ? process->GetWantsWeaponOut() : pose.armsManaged && pose.armsWanted;
		if (process->GetWantsWeaponOut() != wanted) {
			auto before = RideContinuation::Capture(actor);
			actor->SetWantsWeaponOut(wanted);
			if (!RideContinuation::Current(before)) return;
		}
		AnimData* animData = process->GetAnimData();
		if (!animData) return;
		auto continuation = RideContinuation::Capture(actor, animData);
		bool gun = process->GetWantsWeaponOut() || process->IsWeaponOut();
		bool changing = process->GetWantsWeaponOut() != wanted || process->IsWeaponOut() != wanted;
		//the seat clip holds the root until the seat part takes the body, then it waits out the gun under it, the
		//player's seat parts hold it alone so no playing idle stands between it and its gun
		if (!exposedRider && (pose.seatPart.laid ? gun || pose.player : changing)) {
			pose.idle.Stop(animData);
			if (!RideContinuation::Current(continuation)) return;
			pose.idleActive = false;
			pose.idleRetry = 0;
			pose.playing = 0;
			return;
		}
		if (!IdleQueue::Live(animData, actor)) return;
		AnimIdle* idle = animData->idleAnim;
		if (pose.idle.Bind(animData)) {
			pose.startTime = 0;
			pose.idleActive = pose.idleEverActive = pose.idleOwned = false;
			pose.idleRequests = 0;
			pose.idleRetry = 0;
		}
		if (IdleQueue::Playing(animData, pose.idleFormID)) {
			pose.startTime = 0;
			pose.idleRetry = 0;
			pose.idleActive = pose.idleEverActive = true;
			BSAnimGroupSequence* sequence = idle->agSequence;
			if (!pose.rootHeld && sequence && sequence->state == NiControllerSequence::kState_Animating) pose.playing += dt;
			return;
		}
		if (pose.idleActive) pose.idleRetry = 0.75f;
		pose.idleActive = false;
		pose.playing = 0;
		pose.idleRetry -= dt;
		if (!pose.idleEverActive) pose.startTime += dt;
		bool exhausted = !pose.idleEverActive && pose.idleRequests >= kIdleRequestBudget;
		if (!pose.idleEverActive && (pose.startTime >= IdleQueue::kPatience || (exhausted && pose.idleRetry <= 0 && !animData->queuedIdleAnim))) {
			if (!pose.refused) {
				pose.refused = true;
				Log("npc passenger: %08X seat idle %08X never played after %u requests", actor->refID,
					pose.idleFormID, pose.idleRequests);
				pose.idle.Withdraw(animData);
			}
			return;
		}
		if (!pose.idle.Observe(animData, dt) || exhausted || pose.idleRetry > 0 || !pose.idle.Ready(animData, actor)) return;
		TESForm* form = LookupForm(pose.idleFormID);
		if (!form || form->typeID != kFormType_TESIdleForm) return;
		if (!pose.idle.Submit(animData, (TESIdleForm*)form)) return;
		if (!RideContinuation::Current(continuation)) return;
		pose.idleOwned = true;
		++pose.idleRequests;
		pose.idleRetry = pose.idleEverActive ? 0.75f : 0.25f;
	}

	static SeatArmedPose::Change KeepPart(Pose& pose, Actor* actor, SeatArmedPose::Layer& layer,
		SeatArmedPose::Part part, bool want, float easeIn, float easeOut, NiControllerSequence* seed,
		NiControllerSequence* follow)
	{
		using namespace SeatArmedPose;
		const char* clip = nullptr;
		Change change = SeatArmedPose::Update(layer, actor, pose.idleFormID, part, want, easeIn, easeOut, seed, follow,
			clip);
		char what[32];
		switch (change) {
			case Change::Laid:
			case Change::Lifted:
				sprintf_s(what, "%s part %s", Name(part), change == Change::Laid ? "laid" : "lifted");
				Log("npc passenger: %08X seat %u %s %s over seat clip %08X", actor->refID, pose.seat, what, clip,
					pose.idleFormID);
				LogBody(pose, actor, what);
				break;
			case Change::NoPair:
				Log("npc passenger: %08X seat %u seat clip %08X has no %s part (%s)", actor->refID, pose.seat,
					pose.idleFormID, Name(part), clip ? clip : "no kf path");
				break;
			default:
				break;
		}
		return change;
	}

	//the seat part holds the body whatever the engine plays, the arms part its arms while the gun is away, on the seat
	//part's clock
	static void KeepSeatParts(Pose& pose, Actor* actor)
	{
		using namespace SeatArmedPose;
		BaseProcess* process = actor->baseProcess;
		if (!process) return;
		AnimData* animData = process->GetAnimData();
		AnimIdle* idle = animData ? animData->idleAnim : nullptr;
		BSAnimGroupSequence* seatClip = idle && idle->idleForm && idle->idleForm->refID == pose.idleFormID
			? idle->agSequence
			: nullptr;
		NiControllerSequence* idleClock = seatClip && seatClip->state == NiControllerSequence::kState_Animating ? seatClip
																												: nullptr;
		bool gun = (pose.armsManaged && pose.armsWanted) || (pose.player && process->GetWantsWeaponOut()) || process->IsWeaponOut();
		Wanted want = Want(pose.rootHeld && !pose.refused, gun);
		bool first = KeepPart(pose, actor, pose.seatPart, Part::Seat, want.seat, 0, kReleaseEase, idleClock, nullptr)
			== Change::Laid;
		NiControllerSequence* clock = Playing(pose.seatPart, actor);
		if (!clock) clock = idleClock;
		KeepPart(pose, actor, pose.armsPart, Part::Arms, want.arms, first ? 0 : kEaseIn, kEaseOut, clock, clock);
	}

	static int ViewOf(const Pose& pose) { return SeatFirePolicy::ViewSide(pose.seatLocal.y, pose.yaw); }

	//the gun and whether it is down its sights, the stance the barrel's correction belongs to
	static UInt32 StanceOf(Actor* actor)
	{
		BaseProcess* process = actor->baseProcess;
		ContChangesEntry* weapon = process ? process->GetWeaponInfo() : nullptr;
		UInt32 id = weapon && weapon->type ? weapon->type->refID : 0;
		return id ^ (process && process->GetIsAiming() ? 0x80000000u : 0);
	}

	//the seat pivot of a skeleton still the one the seat holds, found in this callback
	static NiNode* LivePivot(const Pose& pose, Actor* actor)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		NiAVObject* pivot = root && root == pose.root ? FindObject(root, kRiderPivotName) : nullptr;
		return pivot ? pivot->GetNiNode() : nullptr;
	}

	static void DropParts(Pose& pose, Actor* actor, float ease)
	{
		SeatArmedPose::Drop(pose.armsPart, actor, ease);
		SeatArmedPose::Drop(pose.seatPart, actor, ease);
	}

	//a ghost in a closed hull is hit only through an opening, the sealed driver's rule, a ghost the hull cannot route stays the hull
	static void Seal(Pose& pose, Actor* actor, TESObjectREFR* vehicle, bool ghosted)
	{
		bool owned = pose.guard.GhostApplied(), hull = OneBody::IsHull(vehicle->refID);
		bool sealed = ghosted && owned && hull && SealedCab::SealOccupant(actor, vehicle, pose.seat);
		if (!sealed && pose.sealed) SealedCab::UnsealOccupant(actor->refID, "its cab no longer hides it");
		if (sealed == pose.sealed && pose.sealLogged) return;
		pose.sealed = sealed;
		pose.sealLogged = true;
		const char* how = "shown, hit natively";
		if (sealed) how = "sealed, hit only through an opening";
		else if (ghosted && !owned) how = "unsealed, ghosted by someone else, the hull takes every round";
		else if (ghosted && !hull) how = "unsealed, not a one-body hull, the hull takes every round";
		else if (ghosted) how = "unsealed, the sealed cab is unavailable, the hull takes every round";
		Log("npc passenger: %08X seat %u of %08X in a %s cab, %s", actor->refID, pose.seat, vehicle->refID,
			ghosted ? "closed" : "open", how);
	}

	//the seat point in the world off the ride's RotControl frame, off its heading while it has no frame
	static NiVector3 SeatPoint(const Pose& pose, TESObjectREFR* vehicle, float heading)
	{
		if (NiAVObject* frame = FindObject((NiAVObject*)GetVehicleNode(vehicle), "RotControl")) {
			float seatLocal[3] = {pose.seatLocal.x, pose.seatLocal.y, pose.seatLocal.z};
			float level[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
			Policy seat = SeatedBodyPolicy::SeatTarget(FromWorld(frame), seatLocal, level);
			NiVector3 at = {seat.translate[0], seat.translate[1], seat.translate[2]};
			if (std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z)) return at;
		}
		NiVector3 at = vehicle->position;
		at.x += sinf(heading) * pose.seatLocal.x - cosf(heading) * pose.seatLocal.y;
		at.y += cosf(heading) * pose.seatLocal.x + sinf(heading) * pose.seatLocal.y;
		at.z += pose.seatLocal.z;
		return at;
	}

	//the player's look in the seat pivot's frame is the line its trunk and arms turn onto
	static void LookLine(Pose& pose, Actor* actor)
	{
		NiNode* pivot = Shown(pose) ? LivePivot(pose, actor) : nullptr;
		if (!pivot) return;
		float yaw = actor->rotation.z, pitch = -actor->rotation.x;
		float look[3] = {sinf(yaw) * cosf(pitch), cosf(yaw) * cosf(pitch), sinf(pitch)}, local[3];
		const NiMatrix33& frame = pivot->m_transformWorld.rotate;
		for (int col = 0; col < 3; col++)
			local[col] = frame.cr[0][col] * look[0] + frame.cr[1][col] * look[1] + frame.cr[2][col] * look[2];
		SeatAimPolicy::Angles line = SeatAimPolicy::AnglesOf(ViewOf(pose), local[0], local[1], local[2]);
		if (std::isfinite(line.yaw) && std::isfinite(line.pitch)) SeatAim::Line(pose.aim, &line);
	}

	//the player is never restrained, ghosted or disarmed: carried in its seat, held seated, turned onto its own look
	static void KeepPlayer(Pose& pose, Actor* actor, TESObjectREFR* vehicle, const VehicleSessionState& session,
		const NiVector3& parked, float dt)
	{
		if (!actor->GetRefNiNode()) return;
		PlayerSeat::Timed timed(PlayerSeat::kTimedPose);
		auto continuation = RideContinuation::Capture(actor);
		pose.ground = vehicle->position;
		pose.groundValid = true;
		PlayerSeat::Carry(actor, vehicle, session, SeatPoint(pose, vehicle, session.heading), parked);
		if (!RideContinuation::Current(continuation)) return;
		//behind a machine's rider the player's seat clip stands down for its gun as in a cab
		MaintainIdle(pose, actor, false, dt);
		if (!RideContinuation::Current(continuation)) return;
		KeepSeatParts(pose, actor);
		if (!RideContinuation::Current(continuation)) return;
		BaseProcess* process = actor->baseProcess;
		LookLine(pose, actor);
		SeatAim::Step(pose.aim, Shown(pose) && process && process->GetWantsWeaponOut() && process->IsWeaponOut(),
			ViewOf(pose), StanceOf(actor), dt);
	}

	void Update(Pose& pose, Actor* actor, TESObjectREFR* vehicle, const VehicleSessionState& session,
		const NiVector3& capsule, float capsuleZ, float dt)
	{
		if (!actor || !vehicle) return;
		if (pose.player) {
			KeepPlayer(pose, actor, vehicle, session, capsule, dt);
			return;
		}
		bool ghosted = SeatedBodyPolicy::Ghosted(HasExposedOccupants(session.cfg), HasEnclosedCabin(session.cfg));
		pose.guard.ApplyProtection(actor, ghosted);
		Seal(pose, actor, vehicle, ghosted);
		if (!actor->GetRefNiNode()) return;
		if (s_cfgGlobal.aiDriverSitState) pose.guard.Restrain(actor);
		if (s_cfgGlobal.aiDriverClearHeadTrack && actor->baseProcess)
			actor->baseProcess->ClearAllHeadTrackTargets();
		auto continuation = RideContinuation::Capture(actor);
		TESObjectCELL* own = actor->parentCell;
		TESObjectCELL* ride = vehicle->parentCell;
		if (ride && SeatedBodyPolicy::Stranded(own != nullptr, own == ride, (own && own->IsInterior()) || ride->IsInterior(), own && own->worldSpace && own->worldSpace == ride->worldSpace)) {
			UInt32 frame = DrivablesFrame(), cellID = vehicle->parentCell->refID;
			if (cellID != pose.lastMoveCellID || frame - pose.lastMoveFrame >= 120) {
				UInt32 oldCellID = actor->parentCell ? actor->parentCell->refID : 0;
				MoveToRef(actor, vehicle, 0, 0, capsuleZ);
				if (!RideContinuation::Current(continuation)) return;
				pose.lastMoveFrame = frame;
				pose.lastMoveCellID = cellID;
				Log("npc passenger: %08X cell transfer %08X -> %08X", actor->refID, oldCellID, cellID);
			}
		}
		pose.ground = vehicle->position;
		pose.groundValid = true;
		TeleportActor(actor, capsule);
		SetAngleZ(actor, 0, 0, session.heading);
		if (UInt8* cc = GetCharCtrl(actor)) {
			memset(cc + kControllerVelocity, 0, 12);
			ResetFallTime(actor, cc);
			*(float*)(cc + kControllerGravity) = 0;
		}
		if (!RideContinuation::Current(continuation)) return;
		HoldArms(pose, actor, dt);
		if (!RideContinuation::Current(continuation)) return;
		MaintainIdle(pose, actor, HasExposedRider(session.cfg), dt);
		if (!RideContinuation::Current(continuation)) return;
		KeepSeatParts(pose, actor);
		if (!RideContinuation::Current(continuation)) return;
		bool settled = Shown(pose) && pose.arms == (UInt8)SeatFirePolicy::Arms::Ready
			&& actor->lifeState == Actor::kLifeState_Restrained;
		SeatAim::Step(pose.aim, pose.armsManaged && pose.armsWanted && Shown(pose), ViewOf(pose), StanceOf(actor), dt);
		SeatSights::Keep(pose.sights, actor, settled, pose.arms == (UInt8)SeatFirePolicy::Arms::Away, pose.aim.lined, dt);
	}

	void Present(Pose& pose, Actor* actor, TESObjectREFR* vehicle, bool fitShort)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		UInt8* vehicleRoot = vehicle ? GetVehicleNode(vehicle) : nullptr;
		NiAVObject* frame = FindObject((NiAVObject*)vehicleRoot, "RotControl");
		if (!root || !frame || pose.refused) return;
		PlayerSeat::Timed timed(pose.player ? PlayerSeat::kTimedPresent : PlayerSeat::kTimedParts);
		//the engine hides the player's body in first person and turns its root with the look after the last world pass
		bool firstPerson = pose.player && !((PlayerCharacter*)actor)->IsThirdPerson();
		if (pose.player) UpdateSceneObject((UInt8*)root);
		if (root != pose.root) {
			pose.seatScale.Release();
			pose.root = root;
			pose.pivot = nullptr;
			pose.rootHeld = false;
			pose.rootHidden = false;
		}
		//an unseated pose never shows in the seat, the body appears once its clip holds the root
		if (!pose.rootHeld && !(root->m_flags & NiAVObject::kNiFlag_Hidden)) {
			root->SetHidden(true);
			pose.rootHidden = true;
		}
		if (!pose.pivot || SeatNodeEpoch::Stale(pose.pivotEpoch))
			pose.pivot = (NiNode*)SpliceNode((UInt8*)root, "Bip01 NonAccum", kRiderPivotName);
		NiAVObject* parent = pose.pivot ? pose.pivot->m_parent : nullptr;
		if (!parent) return;
		NiMatrix33 yaw;
		((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(&yaw, 1.5707963268f + pose.yaw * 0.01745329252f);
		float seatYaw[3][3], seatLocal[3] = {pose.seatLocal.x, pose.seatLocal.y, pose.seatLocal.z};
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++) seatYaw[row][col] = yaw.cr[row][col];
		Policy local = SeatedBodyPolicy::PivotLocal(FromWorld(parent),
			SeatedBodyPolicy::SeatTarget(FromWorld(frame), seatLocal, seatYaw));
		NiTransform& pivot = pose.pivot->m_transformLocal;
		pivot.translate = {local.translate[0], local.translate[1], local.translate[2]};
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++) pivot.rotate.cr[row][col] = local.rotate[row][col];
		//GetActorType returns 0 for creatures, 1 for NPCs and 2 for the player
		pose.seatScale.Apply(pose.pivot, fitShort && actor->GetActorType() != 0);
		NiAVObject* nonAccum = FindObject(pose.pivot, "Bip01 NonAccum");
		bool held = false;
		if (nonAccum && pose.rootHeld) {
			nonAccum->m_transformLocal.translate = pose.rootTranslate;
			nonAccum->m_transformLocal.rotate = pose.rootRotate;
		} else if (nonAccum) {
			AnimData* animData = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
			AnimIdle* idle = animData ? animData->idleAnim : nullptr;
			BSAnimGroupSequence* sequence = idle && idle->idleForm && idle->idleForm->refID == pose.idleFormID
				? idle->agSequence
				: nullptr;
			bool playing = sequence && sequence->state == NiControllerSequence::kState_Animating;
			auto decision = SeatedBodyPolicy::RootDecision(playing, NonAccumPriority(sequence),
				playing && SeatedRootPose::Ready(sequence, nonAccum), pose.playing);
			if (decision == SeatedBodyPolicy::Root::Refuse) {
				pose.refused = true;
				Log("npc passenger: %08X seat idle %08X does not hold Bip01 NonAccum (priority %d), seat refused",
					actor->refID, pose.idleFormID, NonAccumPriority(sequence));
				return;
			}
			if (decision == SeatedBodyPolicy::Root::Hold) {
				pose.rootTranslate = nonAccum->m_transformLocal.translate;
				pose.rootRotate = nonAccum->m_transformLocal.rotate;
				pose.rootHeld = held = true;
			}
		}
		if (pose.player) RiderOverlayNodes::Neutralize(pose.pivot);
		UpdateSceneObject((UInt8*)pose.pivot);
		if (pose.rootHeld && pose.rootHidden) {
			root->SetHidden(firstPerson);
			pose.rootHidden = false;
		}
		if (held) {
			//measured in the vehicle's own frame, a rolled or pitched ride reads the same seat height
			NiAVObject* pelvis = FindObject(pose.pivot, "Bip01 Pelvis");
			const NiVector3& at = frame->m_transformWorld.translate;
			pose.heldZ = pelvis ? WorldDeltaToLocal(frame, {pelvis->m_transformWorld.translate.x - at.x, pelvis->m_transformWorld.translate.y - at.y, pelvis->m_transformWorld.translate.z - at.z}).z
								: 0;
		}
	}

	void End(Pose& pose, Actor* actor, bool living, const char* reason)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		SeatAim::Clear(pose.aim, LivePivot(pose, actor));
		pose.seatScale.Release();
		if (root && root == pose.root) {
			if (NiAVObject* pivot = FindObject(root, kRiderPivotName)) {
				pivot->m_transformLocal.translate = {0, 0, 0};
				((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(&pivot->m_transformLocal.rotate, 0);
				UpdateSceneObject((UInt8*)pivot);
			}
			if (pose.rootHidden) root->SetHidden(pose.player && !((PlayerCharacter*)actor)->IsThirdPerson());
		}
		pose.rootHidden = false;
		if (actor && pose.player) PlayerSeat::Free(actor, reason);
		else if (actor)
			if (UInt8* cc = GetCharCtrl(actor)) *(float*)(cc + kControllerGravity) = 1.0f;
		Suspend(pose, living ? actor : nullptr);
		DropParts(pose, actor, living ? SeatArmedPose::kReleaseEase : 0);
		SeatSights::Release(pose.sights, living ? actor : nullptr);
		AnimData* animData = living && actor && actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		bool current = true;
		if (animData && pose.idleOwned) {
			auto continuation = RideContinuation::Capture(actor, animData);
			pose.idle.Stop(animData);
			current = RideContinuation::Current(continuation);
		}
		if (current && living && actor && actor->baseProcess && pose.weaponSaved
			&& (pose.savedWantsWeapon || pose.savedWeaponOut))
			actor->SetWantsWeaponOut(true);
		pose.guard.ReleaseProtection(reason ? reason : "released");
		pose.root = nullptr;
		pose.pivot = nullptr;
		pose.rootHeld = false;
		pose.idleOwned = false;
	}

	void Suspend(Pose& pose, Actor* actor)
	{
		if (pose.sealed) SealedCab::UnsealOccupant(pose.guard.RefID(), "left its seat");
		pose.sealed = false;
		pose.sealLogged = false;
		pose.seatScale.Release();
		if (pose.player && actor) PlayerSeat::Free(actor, "seat-suspended");
		bool restrained = actor && !actor->GetDead() && actor->lifeState == Actor::kLifeState_Restrained;
		if (pose.lifeApplied && restrained) SetLifeState(actor, Actor::kLifeState_Alive);
		pose.lifeApplied = false;
	}

	void Disarm(Pose& pose, Actor* actor)
	{
		pose.seatScale.Release();
		if (pose.seatPart.laid || pose.armsPart.laid)
			Log("npc passenger: %08X seat %u seat parts and aim dropped, the body is down", pose.guard.RefID(), pose.seat);
		DropParts(pose, actor, 0);
		SeatSights::Release(pose.sights, nullptr);
		SeatAim::Clear(pose.aim, LivePivot(pose, actor));
	}

	SeatAimPolicy::Reading Aim(Pose& pose, const SeatAimPolicy::Angles* line)
	{
		SeatAim::Line(pose.aim, line);
		SeatAimPolicy::Reading reading = SeatAim::Read(pose.aim);
		reading.sights = pose.sights.wanted;
		reading.onLine = SeatAimPolicy::OnLine(reading.source != SeatAimPolicy::Barrel::None ? reading.barrel : reading.held,
			reading.wanted);
		return reading;
	}

	//a dead, unconscious, refused or unseen body is never turned
	void ApplyAim(Pose& pose, Actor* actor)
	{
		if (!actor || !Shown(pose) || actor->GetDead() || actor->lifeState == Actor::kLifeState_Unconscious) return;
		BaseProcess* process = actor->baseProcess;
		AnimData* animData = process ? process->GetAnimData() : nullptr;
		bool stance = animData && process->IsWeaponOut() && process->GetCurrentAction() == kAnimAction_None
			&& SeatAimPolicy::AimGroup(animData->animGroupIDs[AnimData::kSequence_Weapon]);
		bool armed = (pose.player || (pose.armsManaged && pose.armsWanted)) && process && process->IsWeaponOut();
		SeatAim::Apply(pose.aim, LivePivot(pose, actor), ViewOf(pose), actor->GetProjectileNode(), stance, armed);
	}

	bool Shown(const Pose& pose)
	{
		return pose.rootHeld && !pose.refused;
	}

	//the pivot and the neck come from one scene update, a ride that has moved since does not skew the answer
	bool NeckInSeat(Actor* actor, NiVector3& out)
	{
		NiAVObject* pivot = FindObject(actor ? actor->GetRefNiNode() : nullptr, kRiderPivotName);
		NiAVObject* neck = FindObject(pivot, "Bip01 Neck1");
		if (!neck) return false;
		const NiTransform& at = pivot->m_transformWorld;
		const NiVector3& world = neck->m_transformWorld.translate;
		float d[3] = {world.x - at.translate.x, world.y - at.translate.y, world.z - at.translate.z};
		float local[3];
		for (int col = 0; col < 3; col++)
			local[col] = at.rotate.cr[0][col] * d[0] + at.rotate.cr[1][col] * d[1] + at.rotate.cr[2][col] * d[2];
		if (!std::isfinite(local[0]) || !std::isfinite(local[1]) || !std::isfinite(local[2])) return false;
		out = {local[0], local[1], local[2]};
		return true;
	}
}
