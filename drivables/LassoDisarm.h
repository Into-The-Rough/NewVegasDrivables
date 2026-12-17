#pragma once

#include "nvse/GameForms.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/netimmerse.h"
#include "internal/havok.h"
#include "internal/RagdollSpring.h"
#include "CowboyLassoPolicy.h"
#include "SceneApi.h"
#include <cmath>

namespace Drivables::LassoDisarm {
	constexpr UInt32 kVtbl_DropItem = 0x3CC; //Actor::DropItem (0x8929A0), returns TESObjectREFR*
	constexpr UInt32 kAddr_SetDroppedRef = 0x56ACB0; //links dropped weapon ref & owner
	constexpr UInt32 kAddr_NotifyDisarmed = 0x8D5CB0; //combat AI disarmed reaction (arg2 = 8)
	constexpr UInt32 kAddr_GetInventoryChanges = 0x4BF220;
	constexpr UInt32 kFormFlag_QuestItem = 0x400;

	inline TESObjectWEAP* DroppableEquippedWeapon(Actor* target, ContChangesEntry*& outInfo)
	{
		outInfo = nullptr;
		if (!target || target->IsDeleted() || target->GetDisabled() || target->GetDead()) return nullptr;
		if (target->typeID != kFormType_Character || !target->baseProcess || target->baseProcess->processLevel != 0)
			return nullptr;
		if (!target->baseProcess->IsWeaponOut()) return nullptr;
		ContChangesEntry* info = target->baseProcess->GetWeaponInfo();
		if (!info || !info->type || info->type->typeID != kFormType_TESObjectWEAP) return nullptr;
		auto* weap = static_cast<TESObjectWEAP*>(info->type);
		if (weap->eWeaponType == TESObjectWEAP::kWeapType_HandToHandMelee) return nullptr;
		if (weap->weaponFlags1 & (TESObjectWEAP::eFlag_CantDrop | TESObjectWEAP::eFlag_EmbeddedWeapon | TESObjectWEAP::eflag_NonPlayable))
			return nullptr;
		if (weap->flags & kFormFlag_QuestItem) return nullptr;
		outInfo = info;
		return weap;
	}

	inline bool CanDisarm(Actor* target)
	{
		ContChangesEntry* info = nullptr;
		return DroppableEquippedWeapon(target, info) != nullptr;
	}

	inline bool FindWeaponWorldPos(Actor* target, NiVector3& out)
	{
		if (!target || !target->baseProcess) return false;
		NiAVObject* node = nullptr;
		if (BipedAnim* biped = target->GetBipedAnim())
			node = target->baseProcess->GetWeaponNode(biped);
		if (!node) {
			if (NiNode* root = target->GetRefNiNode()) {
				node = CdeclCall<NiAVObject*>(kAddr_GetObjectByName, (UInt8*)root, "Weapon");
				if (!node) node = CdeclCall<NiAVObject*>(kAddr_GetObjectByName, (UInt8*)root, "Bip01 R Hand");
			}
		}
		if (!node) return false;
		out = node->m_transformWorld.translate;
		return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
	}

	inline hkpRigidBody* FindFirstDynamicBody(NiAVObject* obj, int depth = 0)
	{
		if (!obj || depth > 8) return nullptr;
		if (bhkNiCollisionObject* col = obj->m_collisionObject) {
			if (bhkWorldObject* wrap = col->worldObj) {
				auto* body = (hkpRigidBody*)wrap->refObject;
				if (body && body->collisionType == 1 && body->pWorld
					&& std::isfinite(body->motion.bodyMassInv) && body->motion.bodyMassInv > 0.0f
					&& body->motion.type != hkpMotion::kMotionType_FixedRigid
					&& body->motion.type != hkpMotion::kMotionType_KeyframedRigid)
					return body;
			}
		}
		if (NiNode* node = obj->GetNiNode()) {
			UInt16 n = node->m_children.Size();
			for (UInt16 i = 0; i < n; ++i) {
				if (NiAVObject* child = node->m_children[i]) {
					if (hkpRigidBody* found = FindFirstDynamicBody(child, depth + 1))
						return found;
				}
			}
		}
		return nullptr;
	}

	//the plugin links the SDK HasType implementation but not GetEquippedExtra
	inline ExtraDataList* WornStack(ContChangesEntry* entry)
	{
		if (!entry || !entry->extendData) return nullptr;
		for (auto* node = entry->extendData->Head(); node; node = node->next)
			if (node->data && node->data->HasType(kXData_ExtraWorn)) return node->data;
		return nullptr;
	}

	inline bool DisarmAndYank(Actor* target, const NiVector3& handPos, NiVector3& outDropPos, char* outNameBuf, size_t outNameCap)
	{
		if (outNameBuf && outNameCap) outNameBuf[0] = '\0';
		ContChangesEntry* info = nullptr;
		TESObjectWEAP* weap = DroppableEquippedWeapon(target, info);
		if (!weap || !info) return false;

		UInt32 targetID = target->refID;
		if (!FindWeaponWorldPos(target, outDropPos))
			outDropPos = {target->position.x, target->position.y, target->position.z + 84.0f};
		NiVector3 dropRot = {0.0f, 0.0f, std::isfinite(target->rotation.z) ? target->rotation.z : 0.0f};
		ExtraDataList* xData = WornStack(info);
		if (!xData) return false;
		if (outNameBuf && outNameCap) {
			const char* nm = weap->fullName.name.m_data;
			if (nm && nm[0]) {
				size_t i = 0;
				for (; i + 1 < outNameCap && nm[i]; ++i) outNameBuf[i] = nm[i];
				outNameBuf[i] = '\0';
			}
		}

		UInt32 vfn = *(UInt32*)(*(UInt32*)target + kVtbl_DropItem);
		TESObjectREFR* dropped = ThisCall<TESObjectREFR*>(vfn, target, (TESForm*)weap, (BaseExtraList*)xData, 1u, &outDropPos, &dropRot);
		if (!dropped) return false;
		UInt32 droppedID = dropped->refID;

		//re-resolve both refs after Actor::DropItem in case OnDrop scripts ran
		TESForm* tf = LookupForm(targetID);
		Actor* liveTarget = (tf && tf->IsActor()) ? static_cast<Actor*>(tf) : nullptr;
		TESForm* df = LookupForm(droppedID);
		TESObjectREFR* liveDropped = (df && df->typeID == kFormType_TESObjectREFR) ? static_cast<TESObjectREFR*>(df) : nullptr;
		if (liveTarget && !liveTarget->IsDeleted() && liveDropped && !liveDropped->IsDeleted())
			CdeclCall<void>(kAddr_SetDroppedRef, (TESObjectREFR*)liveTarget, liveDropped);
		auto current = [&]() {
			return LookupForm(targetID) == target && !target->IsDeleted() && !target->GetDead()
				&& !target->GetDisabled() && target->baseProcess && target->baseProcess->processLevel == 0;
		};
		if (current()) CdeclCall<int>(kAddr_NotifyDisarmed, target, 8);
		if (current()) target->baseProcess->SetWantsWeaponOut(false);
		for (auto group : {AnimData::kSequence_Weapon, AnimData::kSequence_LeftArm}) {
			if (!current()) break;
			if (AnimData* anim = target->GetAnimData()) anim->BlendSequence(group);
		}

		df = LookupForm(droppedID);
		liveDropped = (df && df->typeID == kFormType_TESObjectREFR) ? static_cast<TESObjectREFR*>(df) : nullptr;
		if (liveDropped && !liveDropped->IsDeleted()) {
			if (NiNode* dRoot = liveDropped->GetRefNiNode()) {
				hkpRigidBody* body = FindFirstDynamicBody(dRoot);
				if (body && RagdollSpring::WritableWorld(body)) {
					CowboyLassoPolicy::Vec3 v = CowboyLassoPolicy::ComputeDisarmYankVel(
						{outDropPos.x, outDropPos.y, outDropPos.z}, {handPos.x, handPos.y, handPos.z});
					hkVector4 lv = {v.x, v.y, v.z, 0.0f};
					hkVector4 av = {4.5f, -3.2f, 5.0f, 0.0f};
					body->motion.SetLinearVelocity(&lv);
					body->motion.SetAngularVelocity(&av);
				}
			}
		}
		return true;
	}

	inline TESObjectARMO* DroppableEquippedHat(Actor* target)
	{
		if (!target || target->IsDeleted() || target->GetDisabled() || target->GetDead()) return nullptr;
		if (target->typeID != kFormType_Character || !target->baseProcess || target->baseProcess->processLevel != 0)
			return nullptr;
		BipedAnim* biped = target->GetBipedAnim();
		if (!biped) return nullptr;
		static constexpr UInt32 kHatSlots[] = {
			BipedAnim::kSlot_Hat,
			BipedAnim::kSlot_Headband,
			BipedAnim::kSlot_Hair,
			BipedAnim::kSlot_Head,
		};
		for (UInt32 slot : kHatSlots) {
			TESForm* item = biped->slotData[slot].item;
			if (!item || item->typeID != kFormType_TESObjectARMO) continue;
			auto* armo = static_cast<TESObjectARMO*>(item);
			if (!armo->bipedModel.IsPlayable()) continue;
			if (armo->flags & kFormFlag_QuestItem) continue;
			if (armo->bipedModel.partMask & TESBipedModelForm::eSlot_UpperBody) continue;
			return armo;
		}
		return nullptr;
	}

	inline bool CanKnockHat(Actor* target) { return DroppableEquippedHat(target) != nullptr; }

	inline bool FindHatWorldPos(Actor* target, NiVector3& out)
	{
		if (!target) return false;
		NiNode* root = target->GetRefNiNode();
		if (!root) return false;
		NiAVObject* head = CdeclCall<NiAVObject*>(kAddr_GetObjectByName, (UInt8*)root, "Bip01 Head");
		if (!head) head = CdeclCall<NiAVObject*>(kAddr_GetObjectByName, (UInt8*)root, "Head");
		if (!head) return false;
		out = {head->m_transformWorld.translate.x, head->m_transformWorld.translate.y,
			head->m_transformWorld.translate.z + 10.0f};
		return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
	}

	inline ExtraDataList* FindWornExtraForItem(Actor* target, TESForm* item)
	{
		if (!target || !item) return nullptr;
		auto* inv = CdeclCall<ExtraContainerChanges::Data*>(kAddr_GetInventoryChanges, (TESObjectREFR*)target);
		if (!inv || !inv->objList) return nullptr;
		for (auto* node = inv->objList->Head(); node; node = node->next) {
			ContChangesEntry* entry = node->data;
			if (!entry || entry->type != item || !entry->extendData) continue;
			return WornStack(entry);
		}
		return nullptr;
	}

	inline bool KnockHatOff(Actor* target, const NiVector3& handPos, NiVector3& outDropPos,
		char* outNameBuf, size_t outNameCap)
	{
		if (outNameBuf && outNameCap) outNameBuf[0] = '\0';
		TESObjectARMO* hat = DroppableEquippedHat(target);
		if (!hat) return false;

		UInt32 targetID = target->refID;
		if (!FindHatWorldPos(target, outDropPos))
			outDropPos = {target->position.x, target->position.y, target->position.z + 122.0f};
		NiVector3 dropRot = {0.0f, 0.0f, std::isfinite(target->rotation.z) ? target->rotation.z : 0.0f};
		ExtraDataList* xData = FindWornExtraForItem(target, hat);
		if (!xData) return false;
		if (outNameBuf && outNameCap) {
			const char* nm = hat->fullName.name.m_data;
			if (nm && nm[0]) {
				size_t i = 0;
				for (; i + 1 < outNameCap && nm[i]; ++i) outNameBuf[i] = nm[i];
				outNameBuf[i] = '\0';
			}
		}

		UInt32 vfn = *(UInt32*)(*(UInt32*)target + kVtbl_DropItem);
		TESObjectREFR* dropped = ThisCall<TESObjectREFR*>(
			vfn, target, (TESForm*)hat, (BaseExtraList*)xData, 1u, &outDropPos, &dropRot);
		if (!dropped) return false;
		UInt32 droppedID = dropped->refID;

		//re-resolve both refs after Actor::DropItem in case OnDrop/OnUnequip scripts ran
		TESForm* tf = LookupForm(targetID);
		Actor* liveTarget = (tf && tf->IsActor()) ? static_cast<Actor*>(tf) : nullptr;
		TESForm* df = LookupForm(droppedID);
		TESObjectREFR* liveDropped = (df && df->typeID == kFormType_TESObjectREFR)
			? static_cast<TESObjectREFR*>(df)
			: nullptr;
		if (liveTarget && !liveTarget->IsDeleted() && liveDropped && !liveDropped->IsDeleted())
			CdeclCall<void>(kAddr_SetDroppedRef, (TESObjectREFR*)liveTarget, liveDropped);

		df = LookupForm(droppedID);
		liveDropped = (df && df->typeID == kFormType_TESObjectREFR) ? static_cast<TESObjectREFR*>(df) : nullptr;
		if (liveDropped && !liveDropped->IsDeleted()) {
			if (NiNode* dRoot = liveDropped->GetRefNiNode()) {
				hkpRigidBody* body = FindFirstDynamicBody(dRoot);
				if (body && RagdollSpring::WritableWorld(body)) {
					CowboyLassoPolicy::Vec3 v = CowboyLassoPolicy::ComputeDisarmYankVel(
						{outDropPos.x, outDropPos.y, outDropPos.z}, {handPos.x, handPos.y, handPos.z});
					hkVector4 lv = {v.x, v.y, v.z + 0.6f, 0.0f};
					hkVector4 av = {2.0f, 2.5f, 9.0f, 0.0f};
					body->motion.SetLinearVelocity(&lv);
					body->motion.SetAngularVelocity(&av);
				}
			}
		}
		return true;
	}
}
