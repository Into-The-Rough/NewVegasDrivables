#include "dynamics/VehiclePresentation.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "DoorDamageRuntime.h"
#include "DoorDamageAccess.h"
#include "DoorDamage.h"
#include "DoorCrash.h"
#include "VehicleAddonParts.h"
#include "VehicleProfiles.h"
#include "BumperContacts.h"
#include "BonnetDebris.h"
#include "GlassDamageRuntime.h"
#include "VehicleGlass.h"
#include "OneBody.h"
#include "Config.h"
#include "SceneApi.h"
#include "HavokBodyApi.h"
#include "dynamics/HavokBody.h"
#include "Log.h"
#include <map>
#include <vector>
#include <cmath>
#include "drivables/VehicleDirt.h"
#include "drivables/LiveryParts.h"

namespace Drivables
{
	constexpr UInt32 kDoorDamageRecordVersion = 2;
	constexpr UInt32 kDoorDamageRecordEntrySize = sizeof(UInt32) + sizeof(UInt8)
		+ sizeof(float) * DoorDamage::kCount;
	static_assert(kDoorDamageRecordEntrySize == 21);

	static std::map<UInt32, DoorDamage::State> s_doorDamageMap;

	struct DetachedDoorProp
	{
		UInt32 refID = 0;
		NiVector3 launchVelocity = {};
		DoorDamage::DebrisLifecycle lifecycle;
		bool initFailureLogged = false;
		const char* shatteredGlass = nullptr;
	};

	constexpr UInt32 kDetachedDoorPropCount = 24;
	static DetachedDoorProp s_detachedDoorProps[kDetachedDoorPropCount];

	UInt32 DoorProfileID(TESObjectREFR* veh)
	{
		if (!veh || !veh->baseForm) return 0;
		UInt32 profile = OneBody::ProfileFormForRef(veh);
		return profile ? profile : veh->baseForm->refID;
	}

	static const GeneratedDoorProfiles::Profile* DoorProfile(TESObjectREFR* veh)
	{
		return VehicleAddonParts::FindDoorProfile(DoorProfileID(veh));
	}

	UInt8 MissingDoorMask(UInt32 refID)
	{
		auto found = s_doorDamageMap.find(refID);
		return found != s_doorDamageMap.end() ? found->second.missingMask : 0;
	}

	static void PoseDoors(TESObjectREFR* veh, bool resetRotation)
	{
		if (!veh || !veh->baseForm) return;
		const UInt32 id = veh->refID, base = veh->baseForm->refID;
		for (unsigned side = 0; side < DoorDamage::kCount; ++side) {
			TESForm* form = LookupForm(id);
			if (form != veh || form->typeID != kFormType_TESObjectREFR) return;
			veh = (TESObjectREFR*)form;
			if (!veh->baseForm || veh->baseForm->refID != base) return;
			auto root = (NiAVObject*)GetVehicleNode(veh);
			const char* name = VehicleAddonParts::DoorNode(DoorProfileID(veh), side);
			if (!root || !name) continue;
			NiFixedString key = NiFixedString::Intern(name);
			auto door = root->GetObjectByName(&key);
			if (!door) continue;
			door->m_transformLocal.scale = MissingDoorMask(id) & DoorDamage::SideBit(side) ? 0.001f : 1.0f;
			if (resetRotation) {
				const float identity[9] = {1,0,0,0,1,0,0,0,1};
				memcpy(door->LocalRotate().cr, identity, sizeof(identity));
			}
			UpdateSceneObject((UInt8*)door);
		}
	}

	void ApplyDoorDamageState(TESObjectREFR* veh) { PoseDoors(veh, false); }

	void RestoreDoorDamageState(TESObjectREFR* veh)
	{
		if (!veh) return;
		s_doorDamageMap.erase(veh->refID);
		PoseDoors(veh, true);
	}

	static bool InitializeDetachedDoorProp(DetachedDoorProp& prop,
		TESObjectREFR* ref)
	{
		if (!ref || prop.lifecycle.physicsInitialized) return false;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody(ref, &worldObj, &root);
		if (!body || !worldObj) return false;
		hkpRigidBody* rigid = (hkpRigidBody*)body;
		if (rigid->motion.bodyMassInv <= 0 && root && root->m_collisionObject)
			root->m_collisionObject->SetMotionType(hkpMotion::kMotionType_Dynamic,
				(bhkRigidBody*)worldObj, true);
		if (rigid->motion.bodyMassInv <= 0) return false;
		rigid->filterFlags |= hkpWorldObject::kFilterFlag_NoCollision;
		rigid->filterFlags &= ~hkpWorldObject::kFilterFlag_Linked;
		bool worldAdded = false;
		if (!rigid->pWorld) {
			bhkWorldM* world = bhkWorldM::GetSingleton();
			if (!world) return false;
			worldAdded = ((bhkWorldObject*)worldObj)->ForceAdd(world);
			if (!rigid->pWorld) return false;
		}
		if (root && prop.shatteredGlass) {
			NiFixedString key = NiFixedString::Intern(prop.shatteredGlass);
			NiAVObject* pane = root->GetObjectByName(&key);
			if (pane) pane->SetHidden(true);
		}
		BonnetDebris::ShowImmediately(root);
		((bhkWorldObject*)worldObj)->UpdateCollisionFilter();
		ThisCall<void>(kFunc_ActivateEntity, body);
		float inverseMass = rigid->motion.bodyMassInv;
		float mass = inverseMass > 0 ? 1.0f / inverseMass : 45.0f;
		float scale = mass * 0.0699219f * s_hkImpScale;
		__declspec(align(16)) float impulse[4] = {
			prop.launchVelocity.x * scale, prop.launchVelocity.y * scale,
			prop.launchVelocity.z * scale, 0
		};
		ThisCall<void>(kFunc_ApplyLinearImpulse, worldObj, &impulse);
		DoorDamage::MarkPhysicsInitialized(prop.lifecycle);
		Log("door: prop %08X physics initialized after %.3fs world add %u",
			ref->refID, prop.lifecycle.age, worldAdded ? 1u : 0u);
		return true;
	}

	static void LogDetachedDoorInitFailure(DetachedDoorProp& prop,
		TESObjectREFR* ref)
	{
		if (prop.initFailureLogged || prop.lifecycle.age < 0.5f) return;
		prop.initFailureLogged = true;
		NiAVObject* root = ref ? ref->GetRefNiNode() : nullptr;
		bhkNiCollisionObject* collision = root ? root->m_collisionObject : nullptr;
		bhkWorldObject* worldObj = collision ? collision->worldObj : nullptr;
		hkpWorldObject* body = worldObj
			? (hkpWorldObject*)worldObj->refObject : nullptr;
		hkpRigidBody* rigid = body && body->collisionType == 1
			? (hkpRigidBody*)body : nullptr;
		Log("door: prop %08X init blocked root %u collision %u wrapper %u body %u type %u world %p motion %u layer %u massInv %g",
			ref ? ref->refID : prop.refID, root ? 1u : 0u, collision ? 1u : 0u,
			worldObj ? 1u : 0u, body ? 1u : 0u,
			body ? body->collisionType : 0u, body ? body->pWorld : nullptr,
			rigid ? rigid->motion.type : 0u, body ? body->layerType & 0x7F : 0u,
			rigid ? rigid->motion.bodyMassInv : 0.0f);
	}

	static DetachedDoorProp* TrackDetachedDoorProp(TESObjectREFR* ref,
		const NiVector3& launchVelocity)
	{
		if (!ref) return nullptr;
		for (UInt32 i = 0; i < kDetachedDoorPropCount; i++)
			if (!s_detachedDoorProps[i].refID) {
				s_detachedDoorProps[i].refID = ref->refID;
				s_detachedDoorProps[i].launchVelocity = launchVelocity;
				s_detachedDoorProps[i].lifecycle = DoorDamage::DebrisLifecycle();
				s_detachedDoorProps[i].shatteredGlass = nullptr;
				return &s_detachedDoorProps[i];
			}
		TESForm* oldest = LookupForm(s_detachedDoorProps[0].refID);
		if (oldest && oldest->typeID == kFormType_TESObjectREFR)
			DeleteTemporaryReference((TESObjectREFR*)oldest);
		memmove(s_detachedDoorProps, s_detachedDoorProps + 1,
			sizeof(DetachedDoorProp) * (kDetachedDoorPropCount - 1));
		s_detachedDoorProps[kDetachedDoorPropCount - 1].refID = ref->refID;
		s_detachedDoorProps[kDetachedDoorPropCount - 1].launchVelocity = launchVelocity;
		s_detachedDoorProps[kDetachedDoorPropCount - 1].lifecycle =
			DoorDamage::DebrisLifecycle();
		s_detachedDoorProps[kDetachedDoorPropCount - 1].shatteredGlass = nullptr;
		return &s_detachedDoorProps[kDetachedDoorPropCount - 1];
	}

	void UpdateDetachedDoorProps(float dt)
	{
		for (UInt32 i = 0; i < kDetachedDoorPropCount; i++) {
			DetachedDoorProp& prop = s_detachedDoorProps[i];
			if (!prop.refID) continue;
			DoorDamage::AdvanceDebris(prop.lifecycle, dt);
			TESForm* form = LookupForm(prop.refID);
			TESObjectREFR* ref = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (ref && !prop.lifecycle.physicsInitialized) {
				if (!InitializeDetachedDoorProp(prop, ref))
					LogDetachedDoorInitFailure(prop, ref);
			}
			if (ref && DoorDamage::ShouldArmCollision(prop.lifecycle, 0.15f)) {
				UInt8* worldObj = nullptr;
				NiAVObject* root = nullptr;
				UInt8* body = HkResolveBody(ref, &worldObj, &root);
				if (body && worldObj) {
					hkpWorldObject* hkBody = (hkpWorldObject*)body;
					hkBody->filterFlags &= ~(hkpWorldObject::kFilterFlag_Linked
						| hkpWorldObject::kFilterFlag_NoCollision);
					((bhkWorldObject*)worldObj)->UpdateCollisionFilter();
					prop.lifecycle.collisionArmed = true;
				}
			}
			if (ref && !DoorDamage::Expired(prop.lifecycle, 30.0f)) continue;
			if (ref) DeleteTemporaryReference(ref);
			prop = DetachedDoorProp();
		}
	}

	void ClearDetachedDoorProps()
	{
		for (UInt32 i = 0; i < kDetachedDoorPropCount; i++) {
			TESForm* form = s_detachedDoorProps[i].refID
				? LookupForm(s_detachedDoorProps[i].refID) : nullptr;
			if (form && form->typeID == kFormType_TESObjectREFR)
				DeleteTemporaryReference((TESObjectREFR*)form);
			s_detachedDoorProps[i] = DetachedDoorProp();
		}
	}

	static NiVector3 DoorPropWorldPosition(NiAVObject* door,
		const GeneratedDoorProfiles::Region& region, UInt32 side)
	{
		float outward = (side & 1) ? -22.0f : 22.0f;
		NiVector3 local = { region.centerOffset[0],
			region.centerOffset[1] + outward, region.centerOffset[2] + 4.0f };
		const NiMatrix33& m = door->m_transformWorld.rotate;
		float scale = door->m_transformWorld.scale;
		NiVector3 world = door->m_transformWorld.translate;
		world.x += (m.cr[0][0] * local.x + m.cr[0][1] * local.y
			+ m.cr[0][2] * local.z) * scale;
		world.y += (m.cr[1][0] * local.x + m.cr[1][1] * local.y
			+ m.cr[1][2] * local.z) * scale;
		world.z += (m.cr[2][0] * local.x + m.cr[2][1] * local.y
			+ m.cr[2][2] * local.z) * scale;
		return world;
	}

	static const char* DetachedPane(unsigned profile, unsigned side, UInt8 damage)
	{
		if (!damage || side >= DoorDamage::kCount) return nullptr;
		const char* pane = nullptr;
		if (side >= 2) {
			if (profile != VehicleGlass::kDesotoProfile) return nullptr;
			pane = side == 2 ? "DeSotoGlass_RearLeft_DoorRL" : "DeSotoGlass_RearRight_DoorRR";
		} else {
			switch (profile) {
			case VehicleGlass::kInterceptorProfile:
				pane = side ? "InterceptorGlassDoorFR" : "InterceptorGlassDoorFL";
				break;
			case CorvegaBonnet::kProfileLow:
				pane = side ? "CorvegaBodyGlass_DoorFR_DoorFR" : "CorvegaBodyGlass_DoorFL_DoorFL";
				break;
			case VehicleGlass::kDesotoProfile:
				pane = side ? "DeSotoGlass_DoorFR_DoorFR" : "DeSotoGlass_DoorFL_DoorFL";
				break;
			case HighwaymanBonnet::kProfileLow:
				pane = side ? "HighwaymanGlassRight_DoorFR" : "HighwaymanGlassLeft_DoorFL";
				break;
			case VehicleGlass::kOldRustyProfile:
			case VehicleGlass::kPatrolProfile:
			case DeathCarBonnet::kProfileLow:
			case TruckBonnet::kProfileLow:
			case TruckArmyBonnet::kProfileLow:
			case TruckFireBonnet::kProfileLow:
				pane = side ? "KitGlass_Right_DoorFR" : "KitGlass_Left_DoorFL";
				break;
			default:
				return nullptr;
			}
		}
		//detached shapes use the original pane name with an optional door suffix
		for (const auto& shape : VehicleGlass::kShapes) {
			size_t n = std::strlen(shape.name);
			if (!std::strncmp(pane, shape.name, n) && (!pane[n] || !std::strncmp(pane + n, "_Door", 5)))
				return damage & shape.bit ? pane : nullptr;
		}
		return nullptr;
	}

	static bool LaunchDoor(TESObjectREFR* veh, NiAVObject* door,
		const GeneratedDoorProfiles::Region& region, unsigned side, unsigned prop, const char* shatteredGlass)
	{
		NiTransform pose = door->m_transformWorld;
		pose.scale = door->m_transformWorld.scale;
		pose.translate = DoorPropWorldPosition(door, region, side);
		NiVector3 velocity(0,0,0), angular(0,0,0);
		UInt8* wrapper = nullptr; NiAVObject* physicsRoot = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(veh, &wrapper, &physicsRoot);
		if (body) {
			velocity = {body->motion.linVelocity.x, body->motion.linVelocity.y, body->motion.linVelocity.z};
			angular = {body->motion.angVelocity.x, body->motion.angVelocity.y, body->motion.angVelocity.z};
		}
		float sign = (side & 1) ? -1.0f : 1.0f;
		float units = HavokBody::kVelScale * s_hkImpScale;
		for (unsigned a = 0; a < 3; ++a) {
			(&velocity.x)[a] += pose.rotate.cr[a][1] * sign * 180.0f * units;
			(&angular.x)[a] += pose.rotate.cr[a][0] * sign * 2.0f;
		}
		velocity.z += 180.0f * units;
		return BonnetDebris::Spawn(veh, prop, pose, velocity, angular, shatteredGlass);
	}

	static bool SpawnDetachedDoor(TESObjectREFR* veh, const Config& config,
		const GeneratedDoorProfiles::Profile& profile, UInt32 side)
	{
		UInt8* root = GetVehicleNode(veh);
		const char* name = VehicleAddonParts::DoorNode(DoorProfileID(veh), side);
		NiFixedString key = NiFixedString::Intern(name);
		NiAVObject* door = root && name ? ((NiAVObject*)root)->GetObjectByName(&key) : nullptr;
		if (!door) {
			Log("door: node missing for %08X side %u", veh->refID, side);
			return false;
		}
		const UInt32 vehicleID = veh->refID;
		const char* shatteredGlass = config.qualifiedForms ? nullptr : DetachedPane(profile.formLow, side, VehicleGlassState(vehicleID));
		if (config.qualifiedForms || side >= 2)
			return LaunchDoor(veh, door, profile.side[side], side, VehicleAddonParts::DoorProp(DoorProfileID(veh), side), shatteredGlass);
		NiVector3 position = DoorPropWorldPosition(door, profile.side[side], side);
		NiVector3 angles = SceneWorldAngles(door->m_transformWorld.rotate);
		const NiMatrix33 m(door->m_transformWorld.rotate);
		UInt32 lowID = side ? config.doorRightLow : config.doorLeftLow;
		const UInt32 propID = SiblingFormID(veh, lowID);
		TESForm* prop = LookupForm(propID);
		if (prop && prop->typeID == kFormType_BGSMovableStatic) LiveryParts::Prepare(prop);
		TESObjectREFR* ref = prop && prop->typeID == kFormType_BGSMovableStatic
			? ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32,
				UInt32, float))kAddr_PlaceAtMe)(veh, prop, 1, 0, 0, 0) : nullptr;
		if (!ref) {
			Log("door: prop form missing for %08X side %u (%08X)", vehicleID, side, propID);
			return false;
		}
		const UInt32 refID = ref->refID;
		TESForm* current = LookupForm(vehicleID);
		if (current != veh || current->typeID != kFormType_TESObjectREFR) {
			if (LookupForm(refID) == ref) DeleteTemporaryReference(ref);
			return false;
		}
		MoveToRefRaw(ref, veh, position.x - veh->position.x,
			position.y - veh->position.y, position.z - veh->position.z);
		if (LookupForm(refID) != ref) return false;
		SetAngleZ(ref, angles.x, angles.y, angles.z);
		if (LookupForm(refID) != ref) return false;
		VehicleDirt::Inherit(refID, vehicleID);
		if (LookupForm(vehicleID) == veh) LiveryParts::Apply(ref, veh);
		float sign = (side & 1) ? -1.0f : 1.0f;
		float inheritedX = 0, inheritedY = 0;
		DoorLaunchVelocity(vehicleID, inheritedX, inheritedY);
		NiVector3 launchVelocity = {
			inheritedX + m.cr[0][1] * sign * 180.0f,
			inheritedY + m.cr[1][1] * sign * 180.0f,
			180.0f + m.cr[2][1] * sign * 80.0f
		};
		DetachedDoorProp* tracked = TrackDetachedDoorProp(ref, launchVelocity);
		if (tracked) {
			tracked->shatteredGlass = shatteredGlass;
			InitializeDetachedDoorProp(*tracked, ref);
		}
		Log("door: prop %08X detached from %08X side %u", refID,
			vehicleID, side);
		return true;
	}

	void DoorCrash::Apply(const BumperContact::Binding& binding, unsigned side, float damage)
	{
		auto veh = BumperContacts::ResolveCurrent(binding);
		if (!DoorDamageEnabled() || !veh || side > 1 || !std::isfinite(damage) || damage <= 0
			|| !veh->baseForm || veh->IsDeleted() || veh->GetDisabled()
			|| !OneBody::IsHull(veh->refID) || OneBody::Health(veh->refID) <= 0) return;
		const Config* config = ProfileForForm(DoorProfileID(veh));
		const auto* profile = DoorProfile(veh);
		if (!config || !profile || !config->doorDamage || !config->animatedDoors || !std::isfinite(config->doorHealth)
			|| config->doorHealth <= 0 || !(profile->presentMask & (1u << side))) return;
		const unsigned prop = config->qualifiedForms ? VehicleAddonParts::DoorProp(DoorProfileID(veh), side) : kProps[side];
		if (!prop || (!config->qualifiedForms && (VehiclePresentation::BaseLow(BuiltinVehicleLow(DoorProfileID(veh))) != kHighwayman || (side ? config->doorRightLow : config->doorLeftLow) != kProps[side]))) return;
		UInt32 id = veh->refID;
		if (MissingDoorMask(id) & DoorDamage::SideBit(side)) return;
		auto root = veh->GetRefNiNode();
		const char* name = VehicleAddonParts::DoorNode(DoorProfileID(veh), side);
		if (!name) return;
		NiFixedString key = NiFixedString::Intern(name);
		auto door = root ? root->GetObjectByName(&key) : nullptr;
		if (!door) return;
		DoorDamage::State prior = s_doorDamageMap[id];
		bool detached = DoorDamage::ApplyHit(s_doorDamageMap[id], side, damage, config->doorHealth);
		Log("door: contact %08X side %u dmg %.1f total %.1f/%.1f%s", id, side, damage,
			s_doorDamageMap[id].damage[side], config->doorHealth, detached ? " detached" : "");
		NoteSeenVehicle(id);
		if (!detached) return;
		const char* shatteredGlass = config->qualifiedForms ? nullptr : DetachedPane(profile->formLow, side, VehicleGlassState(id));
		bool spawned = LaunchDoor(veh, door, profile->side[side], side, prop, shatteredGlass);
		veh = BumperContacts::ResolveCurrent(binding);
		if (!veh) return;
		if (!spawned) {
			auto state = s_doorDamageMap.find(id);
			if (state != s_doorDamageMap.end() && (state->second.missingMask & DoorDamage::SideBit(side)))
				state->second = prior;
			Log("door: contact detach deferred %08X side %u", id, side);
			return;
		}
		ApplyDoorDamageState(veh);
	}

	bool DoorHitCheck(TESObjectREFR* veh, const NiVector3& hit,
		Projectile* projectile)
	{
		if (!DoorDamageEnabled() || !veh || !projectile) return false;
		Config* config = ProfileForForm(DoorProfileID(veh));
		const GeneratedDoorProfiles::Profile* profile = DoorProfile(veh);
		if (!config || !profile || !config->doorDamage || !config->animatedDoors
			|| !std::isfinite(config->doorHealth) || config->doorHealth <= 0)
			return false;
		if (projectile->sourceRef == (TESObjectREFR*)PlayerCharacter::GetSingleton()
			&& DoorDamagePlayerDriving(veh->refID))
			return false;
		NiAVObject* root = (NiAVObject*)GetVehicleNode(veh);
		if (!root) return false;
		NiVector3 delta = { hit.x - root->m_transformWorld.translate.x,
			hit.y - root->m_transformWorld.translate.y,
			hit.z - root->m_transformWorld.translate.z };
		NiVector3 local = WorldDeltaToLocal(root, delta);
		int side = DoorDamage::HitSide(profile, local.x, local.y, local.z);
		if (side < 0) return false;
		if (!((config->qualifiedForms || side >= 2) ? VehicleAddonParts::DoorProp(DoorProfileID(veh), side)
			: side ? config->doorRightLow : config->doorLeftLow)) return false;
		DoorDamage::State& state = s_doorDamageMap[veh->refID];
		if (state.missingMask & DoorDamage::SideBit(side)) return true;
		float damage = projectile->hitDamage;
		if (!std::isfinite(damage) || damage <= 0) return true;
		const DoorDamage::State prior = state;
		bool detached = DoorDamage::ApplyHit(state, side, damage, config->doorHealth);
		NoteSeenVehicle(veh->refID);
		Log("door: hit %08X side %d dmg %.1f total %.1f/%.1f%s", veh->refID,
			side, damage, state.damage[side], config->doorHealth,
			detached ? " detached" : "");
		if (!detached) return true;
		const UInt32 id = veh->refID;
		char sound[96];
		strcpy_s(sound, config->sndDoorTear);
		bool spawned = SpawnDetachedDoor(veh, *config, *profile, side);
		TESForm* current = LookupForm(id);
		if (current != veh || current->typeID != kFormType_TESObjectREFR) return true;
		if (!spawned) {
			auto found = s_doorDamageMap.find(id);
			if (found != s_doorDamageMap.end()) found->second = prior;
		}
		ApplyDoorDamageState(veh);
		if (spawned) PlayVehicleSound(sound, 1.0f);
		return true;
	}

	void ForgetDoorDamage(UInt32 refID) { s_doorDamageMap.erase(refID); }
	void TransferDoorDamage(UInt32 source, UInt32 destination)
	{
		auto found = s_doorDamageMap.find(source);
		if (found == s_doorDamageMap.end()) return;
		s_doorDamageMap[destination] = found->second;
		s_doorDamageMap.erase(found);
	}
	UInt32 ClearDoorDamage(UInt32* refs, UInt32 capacity)
	{
		UInt32 count = 0;
		for (auto& entry : s_doorDamageMap)
			if (DoorDamage::HasDamage(entry.second) && count < capacity)
				refs[count++] = entry.first;
		s_doorDamageMap.clear();
		return count;
	}
	void SaveDoorDamage(NVSESerializationInterface* ser)
	{
		if (ser->OpenRecord('DRVD', kDoorDamageRecordVersion)) {
			UInt32 count = 0;
			for (auto& kv : s_doorDamageMap)
				if (DoorDamage::HasDamage(kv.second)) count++;
			ser->WriteRecord32(count);
			for (auto& kv : s_doorDamageMap) {
				if (!DoorDamage::HasDamage(kv.second)) continue;
				ser->WriteRecord32(kv.first);
				ser->WriteRecord8(kv.second.missingMask & DoorDamage::kAll);
				ser->WriteRecordData(&kv.second.damage[0], sizeof(kv.second.damage));
			}
		}
	}
	void LoadDoorDamage(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if ((version != 1 && version != kDoorDamageRecordVersion) || length < sizeof(UInt32)) return;
		const UInt32 doors = version == 1 ? 2 : DoorDamage::kCount;
		const UInt32 entrySize = sizeof(UInt32) + sizeof(UInt8) + sizeof(float) * doors;
		UInt32 count = ser->ReadRecord32();
		UInt32 available = (length - sizeof(UInt32)) / entrySize;
		if (count > available || count > 4096) {
			Log("door: rejected malformed state record count %u length %u",
				count, length);
			return;
		}
		UInt32 loaded = 0;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 refID = ser->ReadRecord32();
			DoorDamage::State state;
			state.missingMask = ser->ReadRecord8() & (version == 1 ? DoorDamage::kBoth : DoorDamage::kAll);
			ser->ReadRecordData(&state.damage[0], sizeof(float) * doors);
			for (float& damage : state.damage)
				if (!_finite(damage) || damage < 0) damage = 0;
			UInt32 resolved;
			if (!ser->ResolveRefID(refID, &resolved)) continue;
			if (UInt32 hullID = OneBody::MigratedHullFor(resolved))
				resolved = hullID;
			if (!DoorDamage::HasDamage(state)) continue;
			s_doorDamageMap[resolved] = state;
			NoteSeenVehicle(resolved);
			loaded++;
		}
		Log("door: loaded %u/%u damage states", loaded, count);
	}
	void ApplyLoadedDoorDamage()
	{
		std::vector<UInt32> ids;
		ids.reserve(s_doorDamageMap.size());
		for (const auto& entry : s_doorDamageMap) ids.push_back(entry.first);
		for (UInt32 id : ids) {
			TESForm* form = LookupForm(id);
			if (form && form->typeID == kFormType_TESObjectREFR)
				ApplyDoorDamageState((TESObjectREFR*)form);
		}
	}
}
