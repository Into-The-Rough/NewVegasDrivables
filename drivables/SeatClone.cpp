#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/SceneApi.h"
#include "drivables/DriverSeatScale.h"
#include "drivables/Log.h"
#include "drivables/SeatClone.h"
#include <cfloat>
#include <cmath>
#include <cstring>

namespace Drivables {
	UInt32 DrivablesFrame();
}

namespace Drivables::SeatClone {
	static void ReleaseNiObject(NiRefObject* object)
	{
		if (object && InterlockedDecrement((LONG*)&object->m_uiRefCount) <= 0)
			object->Free();
	}

	static NiAVObject* ClonePassengerTree(NiAVObject* source, NiAVObject* weaponModel)
	{
		if (!source) return nullptr;
		//the minimal build does not link jip's sdk object; keep its createcopy contract here
		NiObjectCopyInfo copyInfo(0x97);
		NiObject* object = source->Clone(&copyInfo);
		if (object)
			source->ProcessClone(&copyInfo);
		NiAVObject* clone = object ? (NiAVObject*)object : nullptr;
		if (clone)
			InterlockedIncrement((LONG*)&clone->m_uiRefCount);
		if (clone && weaponModel && copyInfo.map00) {
			//skinned fist weapons can sit outside the weapon bone; use the equipped model's clone
			NiObject* weaponCopy = copyInfo.map00->Lookup(weaponModel);
			if (weaponCopy && weaponCopy != weaponModel && weaponCopy != clone) {
				((NiAVObject*)weaponCopy)->SetHidden(true);
				Log("passenger: weapon model %p hidden in seat clone %p", weaponModel, weaponCopy);
			}
		}
		ThisCall<void>(0x4AD1D0, &copyInfo); //nicloningprocess::~nicloningprocess
		if (clone) {
			clone->SetHidden(false);
			clone->m_flags &= ~NiAVObject::kNiFlag_Culled;
			((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(
				&clone->m_transformLocal.rotate, 0);
			clone->m_transformLocal.translate = {0, 0, 0};
			clone->m_transformLocal.scale = 1.0f;
		}
		return clone;
	}

	static void StripPassengerCollision(NiAVObject* object)
	{
		if (!object) return;
		//the engine has no recursive strip; this mirrors jip's ninode::removecollision
		bhkNiCollisionObject* collision = object->m_collisionObject;
		if (collision) {
			object->m_collisionObject = nullptr;
			ReleaseNiObject(collision);
		}
		NiNode* node = object->GetNiNode();
		if (!node) return;
		for (auto iter = node->m_children.Begin(); iter; ++iter)
			StripPassengerCollision(*iter);
	}

	static NiControllerManager* PassengerCloneManager(NiNode* clone)
	{
		for (NiTimeController* controller = clone ? clone->m_controller : nullptr;
			controller; controller = controller->nextCtrl) {
			NiControllerManager* manager = controller->GetControllerManager();
			if (manager) return manager;
		}
		return nullptr;
	}

	static bool PlayPassengerCloneSequence(NiControllerSequence* sequence)
	{
		if (!sequence || !sequence->Activate(100, true, 1.0f, 0.0f))
			return false;
		sequence->offset = -FLT_MAX;
		if (sequence->manager)
			sequence->manager->flags |= NiTimeController::kCtrlFlag_Active_Mask;
		return true;
	}

	static UInt32 RestartPassengerCloneControllers(NiControllerSequence* sequence,
		UInt32& inactiveCount)
	{
		inactiveCount = 0;
		if (!sequence || !sequence->controlledBlocks) return 0;
		UInt32 targetCount = 0;
		for (UInt32 i = 0; i < sequence->numControlledBlocks; i++) {
			NiControllerSequence::ControlledBlock* block =
				&sequence->controlledBlocks[i];
			NiInterpController* controller = block->controller;
			if (!controller) continue;
			bool seen = false;
			for (UInt32 j = 0; j < i; j++) {
				NiControllerSequence::ControlledBlock* prior =
					&sequence->controlledBlocks[j];
				if (prior->controller == controller) {
					seen = true;
					break;
				}
			}
			if (seen) continue;
			if (!(controller->flags & NiTimeController::kCtrlFlag_Active_Mask))
				inactiveCount++;
			controller->Start(0);
			targetCount++;
		}
		return targetCount;
	}

	static bool StartPassengerCloneIdle(NiNode* clone, const char* sequenceName,
		NiControllerSequence*& playingSequence)
	{
		playingSequence = nullptr;
		if (!clone || !sequenceName) return false;
		NiControllerManager* manager = PassengerCloneManager(clone);
		NiControllerSequence* idle = manager ? manager->GetSequenceByName(sequenceName) : nullptr;
		if (!idle) return false;
		for (auto iter = manager->sequences.Begin(); iter; ++iter) {
			NiControllerSequence* sequence = *iter;
			if (sequence && sequence->state != NiControllerSequence::kState_Inactive)
				sequence->Deactivate(0, false);
		}
		if (!PlayPassengerCloneSequence(idle)) return false;
		UInt32 inactiveTargets = 0;
		UInt32 targetCount = RestartPassengerCloneControllers(idle, inactiveTargets);
		if (!targetCount) return false;
		playingSequence = idle;
		Log("passenger: cloned sequence '%s' playing %.3f..%.3f cycle %u, targets %u reset (%u inactive)",
			sequenceName, idle->beginKeyTime, idle->endKeyTime, idle->cycleType,
			targetCount, inactiveTargets);
		return true;
	}

	static void RefreshPassengerCloneSelectiveUpdate(NiNode* clone)
	{
		UInt8 selectiveUpdate = 0;
		UInt8 rigid = 1;
		clone->SetSelectiveUpdateFlags(&selectiveUpdate, false, &rigid);
	}

	static bool PassengerCloneOwns(NiNode* clone, NiAVObject* object)
	{
		for (UInt32 depth = 0; object && depth < 256; depth++) {
			if (object == clone) return true;
			object = object->m_parent;
		}
		return false;
	}

	static void LogPassengerPoseNode(const char* phase, NiNode* clone,
		const char* name)
	{
		NiAVObject* object = clone ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)clone, name) : nullptr;
		if (!object) {
			Log("passenger binding %s: %s missing", phase, name);
			return;
		}
		const NiMatrix33& r = object->m_transformLocal.rotate;
		Log("passenger binding %s: %s %p flags %08X local %.2f/%.2f/%.2f rot %.3f/%.3f/%.3f %.3f/%.3f/%.3f %.3f/%.3f/%.3f",
			phase, name, object, object->m_flags,
			object->m_transformLocal.translate.x,
			object->m_transformLocal.translate.y,
			object->m_transformLocal.translate.z,
			r.cr[0][0], r.cr[0][1], r.cr[0][2],
			r.cr[1][0], r.cr[1][1], r.cr[1][2],
			r.cr[2][0], r.cr[2][1], r.cr[2][2]);
	}

	static void LogPassengerCloneBindings(const char* phase, NiNode* clone,
		NiControllerSequence* sequence)
	{
		NiControllerManager* manager = sequence ? sequence->manager : nullptr;
		Log("passenger binding %s: clone %p seq %p blocks %u state %u time %.3f offset %.3f manager %p flags %04X active %u",
			phase, clone, sequence, sequence ? sequence->numControlledBlocks : 0,
			sequence ? sequence->state : 0xFFFFFFFF,
			sequence ? sequence->lastScaledTime : 0,
			sequence ? sequence->offset : 0, manager,
			manager ? manager->flags : 0,
			manager ? manager->seqArray44.numItems : 0);
		if (!clone || !sequence || !sequence->controlledBlocks) return;
		UInt32 missingControllers = 0;
		UInt32 inactiveControllers = 0;
		UInt32 emptyBlends = 0;
		UInt32 invalidBlendIndices = 0;
		UInt32 uniqueControllers = 0;
		for (UInt32 i = 0; i < sequence->numControlledBlocks; i++) {
			NiControllerSequence::ControlledBlock& block =
				sequence->controlledBlocks[i];
			if (!block.controller)
				missingControllers++;
			else if (!(block.controller->flags
						 & NiTimeController::kCtrlFlag_Active_Mask))
				inactiveControllers++;
			if (!block.blendInterpolator || !block.blendInterpolator->interpCount)
				emptyBlends++;
			if (block.blendIdx == 0xFF)
				invalidBlendIndices++;
			bool seen = false;
			for (UInt32 j = 0; j < i; j++) {
				if (sequence->controlledBlocks[j].controller
					== block.controller) {
					seen = true;
					break;
				}
			}
			if (seen || !block.controller) continue;
			NiInterpController* controller = block.controller;
			UInt32 vtbl = *(UInt32*)controller;
			if (vtbl != kVtbl_NiMultiTargetTransformController) {
				Log("passenger binding %s: controller %u %p vtbl %08X flags %04X owner %p",
					phase, uniqueControllers++, controller, vtbl,
					controller->flags, controller->target);
				continue;
			}
			NiMultiTargetTransformController* target =
				(NiMultiTargetTransformController*)controller;
			UInt32 populated = 0;
			UInt32 owned = 0;
			UInt32 culled = 0;
			NiAVObject* first = nullptr;
			if (target->targets && target->numInterps <= 512) {
				for (UInt32 j = 0; j < target->numInterps; j++) {
					NiAVObject* object = target->targets[j];
					if (!object) continue;
					if (!first) first = object;
					populated++;
					if (PassengerCloneOwns(clone, object)) owned++;
					if (object->m_flags & NiAVObject::kNiFlag_Culled) culled++;
				}
			}
			Log("passenger binding %s: controller %u %p vtbl %08X flags %04X owner %p interps %u populated %u clone %u culled %u first %p '%s'",
				phase, uniqueControllers++, target, vtbl, target->flags, target->target,
				target->numInterps, populated, owned, culled, first,
				first && first->GetName() ? first->GetName() : "");
		}
		Log("passenger binding %s: missing-controller %u inactive %u empty-blend %u invalid-index %u unique %u",
			phase, missingControllers, inactiveControllers, emptyBlends,
			invalidBlendIndices, uniqueControllers);
		for (UInt32 i = 0; i < sequence->numControlledBlocks && i < 4; i++) {
			NiControllerSequence::ControlledBlock& block =
				sequence->controlledBlocks[i];
			NiBlendInterpolator* blend = block.blendInterpolator;
			Log("passenger binding %s: block %u interp %p controller %p blend %p idx %u pri %u count %u single %u time %.3f",
				phase, i, block.interpolator, block.controller, blend,
				block.blendIdx, block.priority, blend ? blend->interpCount : 0,
				blend ? blend->singleIdx : 0xFF, blend ? blend->singleTime : 0);
		}
		LogPassengerPoseNode(phase, clone, "Bip01 Pelvis");
		LogPassengerPoseNode(phase, clone, "Bip01 Spine");
		LogPassengerPoseNode(phase, clone, "Bip01 L Thigh");
		LogPassengerPoseNode(phase, clone, "Bip01 R Thigh");
	}

	static NiNode* PassengerSeatClone(NiNode* seat)
	{
		if (!seat) return nullptr;
		for (auto iter = seat->m_children.Begin(); iter; ++iter) {
			NiAVObject* child = *iter;
			if (child && child->GetNiNode()) return child->GetNiNode();
		}
		return nullptr;
	}

	static bool NormalisePassengerClone(NiNode* clone)
	{
		if (!clone) return false;
		auto find = (UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName;
		NiNode* pivot = (NiNode*)find((UInt8*)clone, "##DrvPassengerBody");
		if (!pivot && !find((UInt8*)clone, "Bip01 NonAccum")) {
			//a rig without the accumulation node keeps its authored offset above the seat
			UpdateSceneObject((UInt8*)clone);
			Log("passenger: clone %p has no Bip01 NonAccum, seated at its root", clone);
			return true;
		}
		if (!pivot)
			pivot = (NiNode*)SpliceNode((UInt8*)clone,
				"Bip01 NonAccum", "##DrvPassengerBody");
		if (!pivot || !pivot->m_parent) return false;
		UpdateSceneObject((UInt8*)clone);
		NiAVObject* parent = pivot->m_parent;
		NiVector3 delta = {
			-parent->m_transformWorld.translate.x,
			-parent->m_transformWorld.translate.y,
			-parent->m_transformWorld.translate.z};
		pivot->m_transformLocal.translate = WorldDeltaToLocal(parent, delta);
		const NiMatrix33& rotation = parent->m_transformWorld.rotate;
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++)
				pivot->m_transformLocal.rotate.cr[row][col] = rotation.cr[col][row];
		UpdateSceneObject((UInt8*)clone);
		return true;
	}

	static void LogPassengerVisualObject(const char* label, NiAVObject* object)
	{
		if (!object) {
			Log("passenger visual %s: missing", label);
			return;
		}
		NiBound* bound = object->m_kWorldBound;
		Log("passenger visual %s: obj %p parent %p flags %08X local %.1f/%.1f/%.1f world %.1f/%.1f/%.1f bound %u %.1f/%.1f/%.1f r %.1f",
			label, object, object->m_parent, object->m_flags,
			object->m_transformLocal.translate.x, object->m_transformLocal.translate.y,
			object->m_transformLocal.translate.z, object->m_transformWorld.translate.x,
			object->m_transformWorld.translate.y, object->m_transformWorld.translate.z,
			bound ? 1u : 0u, bound ? bound->center.x : 0.0f,
			bound ? bound->center.y : 0.0f, bound ? bound->center.z : 0.0f,
			bound ? bound->radius : 0.0f);
	}

	//temp blend sequences are engine-internal pool objects whose owner and palette
	//linkage does not survive cloning: the cloned manager resolves them against a null
	//palette in 0xA32C70 under ProcessClone. the resolver skips null array slots, so
	//they vanish from the array for the synchronous clone only and the exact pointers
	//come back before anything else runs
	struct TempBlendStash {
		NiControllerSequence* sequence[16];
		UInt16 index[16];
		UInt32 count = 0;
	};

	static void StashTempBlends(Actor* actor, TempBlendStash& stash)
	{
		AnimData* animData = actor && actor->baseProcess
			? actor->baseProcess->GetAnimData()
			: nullptr;
		NiControllerManager* manager = animData ? animData->controllerMngr : nullptr;
		if (!manager) return;
		UInt16 count = manager->sequences.Size();
		NiControllerSequence** data = manager->sequences.Data();
		if (!data) return;
		for (UInt16 i = 0; i < count && stash.count < 16; i++) {
			NiControllerSequence* sequence = data[i];
			if (sequence && sequence->sequenceName
				&& !strcmp(sequence->sequenceName, "__TempBlendSequence__")) {
				stash.sequence[stash.count] = sequence;
				stash.index[stash.count] = i;
				stash.count++;
				data[i] = nullptr;
			}
		}
	}

	static void RestoreTempBlends(Actor* actor, const TempBlendStash& stash)
	{
		if (!stash.count) return;
		AnimData* animData = actor && actor->baseProcess
			? actor->baseProcess->GetAnimData()
			: nullptr;
		NiControllerManager* manager = animData ? animData->controllerMngr : nullptr;
		NiControllerSequence** data = manager ? manager->sequences.Data() : nullptr;
		if (!data) return;
		for (UInt32 i = 0; i < stash.count; i++)
			data[stash.index[i]] = stash.sequence[i];
	}

	static float SeatScale(float worldScale, const NiNode* frame, bool fitShort)
	{
		float parentScale = frame->m_transformWorld.scale;
		if (!(parentScale > 0) || !std::isfinite(parentScale)) return 0;
		float target = FitShortWorldScale(worldScale, fitShort);
		float local = target / parentScale;
		return local > 0 && std::isfinite(local) ? local : 0;
	}

	bool Build(Visual& visual, Actor* actor, NiNode* frame, const char* sequenceName,
		const NiVector3& seatLocal, float seatYawOffset, bool fitShort)
	{
		NiNode* source = actor ? actor->GetRefNiNode() : nullptr;
		if (!source || !frame) return false;
		//GetActorType returns 0 for creatures, 1 for NPCs and 2 for the player
		bool humanoid = actor->GetActorType() != 0;
		float worldScale = source->m_transformWorld.scale;
		float seatScale = SeatScale(worldScale, frame, fitShort && humanoid);
		if (!seatScale) return false;
		BipedAnim* biped = actor->GetBipedAnim();
		NiAVObject* weaponModel = biped ? biped->slotData[BipedAnim::kSlot_Weapon].object : nullptr;
		TempBlendStash stash;
		StashTempBlends(actor, stash);
		NiAVObject* copy = ClonePassengerTree(source, weaponModel);
		RestoreTempBlends(actor, stash);
		if (!copy) return false;
		NiNode* clone = copy->GetNiNode();
		if (!clone) {
			ReleaseNiObject(copy);
			return false;
		}
		StripPassengerCollision(clone);
		if (!NormalisePassengerClone(clone)) {
			ReleaseNiObject(copy);
			return false;
		}
		NiControllerSequence* cloneSequence = nullptr;
		if (!StartPassengerCloneIdle(clone, sequenceName, cloneSequence)) {
			ReleaseNiObject(copy);
			return false;
		}
		RefreshPassengerCloneSelectiveUpdate(clone);
		NiNode* seat = ((NiNode * (__cdecl*)()) kAddr_NiNodeCreate)();
		if (!seat) {
			ReleaseNiObject(copy);
			return false;
		}
		InterlockedIncrement((LONG*)&seat->m_uiRefCount);
		seat->m_transformLocal.translate = seatLocal;
		seat->m_transformLocal.scale = seatScale;
		((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(
			&seat->m_transformLocal.rotate,
			1.5707963268f + seatYawOffset * 0.01745329252f);
		seat->AddObject(clone, true);
		ReleaseNiObject(copy);
		frame->AddObject(seat, true);
		NiUpdateData updateData;
		updateData.updateControllers = true;
		seat->UpdateDownwardPass(updateData, 0);
		LogPassengerCloneBindings("initial", clone, cloneSequence);
		NiAVObject* pivot = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)((UInt8*)clone, "##DrvPassengerBody");
		LogPassengerVisualObject("source", source);
		LogPassengerVisualObject("frame", frame);
		LogPassengerVisualObject("seat", seat);
		LogPassengerVisualObject("clone", clone);
		LogPassengerVisualObject("pivot", pivot);
		visual.seatRoot = seat;
		visual.worldScale = worldScale;
		visual.sequence = cloneSequence;
		visual.time = 0;
		visual.updateFrame = DrivablesFrame();
		visual.humanoid = humanoid;
		visual.advanceLogged = false;
		Log("passenger: %08X isolated seat visual published, actor scale %.3f seat scale %.3f", actor->refID, worldScale, seatScale);
		return true;
	}

	bool Attach(Visual& visual, NiNode* frame, UInt32 refID, bool fitShort)
	{
		NiNode* seat = visual.seatRoot;
		if (!seat || !frame) return false;
		float scale = SeatScale(visual.worldScale, frame, fitShort && visual.humanoid);
		if (scale) seat->m_transformLocal.scale = scale;
		if (seat->m_parent != frame) {
			if (seat->m_parent)
				seat->m_parent->RemoveObject(seat);
			frame->AddObject(seat, true);
			UpdateSceneObject((UInt8*)seat);
			Log("passenger: %08X seat visual reattached", refID);
		}
		return true;
	}

	void Advance(Visual& visual)
	{
		NiNode* seat = visual.seatRoot;
		if (!seat) return;
		UInt32 frame = DrivablesFrame();
		if (frame == visual.updateFrame) return;
		visual.updateFrame = frame;
		NiUpdateData updateData;
		updateData.timePassed = visual.time;
		updateData.updateControllers = true;
		seat->UpdateDownwardPass(updateData, 0);
		if (!visual.advanceLogged && visual.time >= 0.5f) {
			NiControllerSequence* sequence = visual.sequence;
			Log("passenger: cloned sequence evaluated state %u time %.3f",
				sequence ? sequence->state : 0xFFFFFFFF,
				sequence ? sequence->lastScaledTime : 0);
			LogPassengerCloneBindings("settled", PassengerSeatClone(seat), sequence);
			visual.advanceLogged = true;
		}
	}

	void Release(Visual& visual)
	{
		NiNode* seat = visual.seatRoot;
		visual = {};
		if (!seat) return;
		if (seat->m_parent)
			seat->m_parent->RemoveObject(seat);
		ReleaseNiObject(seat);
	}

	bool Visible(const Visual& visual)
	{
		return visual.seatRoot && visual.seatRoot->m_parent
			&& !(visual.seatRoot->m_flags & NiAVObject::kNiFlag_Hidden);
	}

	//cloning a rig whose controller manager owns a LIVE temp blend sequence walks a
	//partially built sequence inside NiAVObject::ProcessClone and crashes on a null member.
	//finished temp blends linger in the array as inactive leftovers and clone safely, so
	//only an active one defers, or the companion visual never publishes again
	bool ManagerBlending(AnimData* animData)
	{
		NiControllerManager* manager = animData ? animData->controllerMngr : nullptr;
		if (!manager) return false;
		UInt16 count = manager->sequences.Size();
		NiControllerSequence** data = manager->sequences.Data();
		if (!data) return false;
		for (UInt16 i = 0; i < count; i++) {
			NiControllerSequence* sequence = data[i];
			if (sequence && sequence->state != NiControllerSequence::kState_Inactive
				&& sequence->sequenceName
				&& !strcmp(sequence->sequenceName, "__TempBlendSequence__"))
				return true;
		}
		return false;
	}

	//the hover a floating creature is playing right now, so the seat clone keeps its bob
	BSAnimGroupSequence* HoverSequence(AnimData* animData)
	{
		if ((UInt32)animData < 0x10000) return nullptr;
		for (UInt32 slot : {(UInt32)AnimData::kSequence_Idle, (UInt32)AnimData::kSequence_Movement}) {
			BSAnimGroupSequence* sequence = animData->animSequence[slot];
			if (sequence && sequence->state == NiControllerSequence::kState_Animating && sequence->sequenceName)
				return sequence;
		}
		return nullptr;
	}
}
