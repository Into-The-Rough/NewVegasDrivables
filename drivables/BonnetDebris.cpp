#ifndef BONNET_DEBRIS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/BonnetDebris.h"
#endif
#include <cmath>
#include <cstring>
#include "BonnetProfiles.h"
#include "BumperProfiles.h"
#include "DoorCrash.h"
#include "BootProfiles.h"
#include "VehicleAddonParts.h"
#include "dynamics/PlaneDamage.h"
#include "drivables/VehicleDirt.h"
#include "drivables/LiveryParts.h"

#ifndef BONNET_DEBRIS_TEST
//the sdk method is declared, but its full math translation unit is not linked
NiQuaternion& __fastcall NiQuaternion::FromRotationMatrix(const NiMatrix33& matrix)
{
	ThisCall<void>(0xA6DF40, this, &matrix);
	return *this;
}
#endif

namespace Drivables::BonnetDebris
{
	constexpr unsigned kCapacity = 24;
	constexpr float kLoadTimeout = 2.0f;
	constexpr float kCollisionDelay = 0.3f;
	constexpr float kLifetime = 30.0f;
	struct Pending
	{
		UInt32 refID = 0;
		UInt32 baseID = 0;
		const char* marker = nullptr;
		const char* shatteredGlass = nullptr;
		float age = 0;
		float physicsAge = 0;
		bool initialized = false;
		bool armed = false;
		UInt8 flightSamples = 0;
		NiVector3 position = { 0, 0, 0 };
		hkQuaternion rotation = { 0, 0, 0, 1 };
		NiVector3 velocity = { 0, 0, 0 };
		NiVector3 angularVelocity = { 0, 0, 0 };
	};
	static Pending s_pending[kCapacity];
	static UInt32 s_generation = 0;
	static bool s_busy = false;

	void ShowImmediately(NiAVObject* root)
	{
		auto fade = root ? root->GetFadeNode() : nullptr;
		if (!fade) return;
		fade->m_flags |= NiAVObject::kNiFlag_IgnoreFade;
		//same completed-fade state and shader update used by cell attachment
		ThisCall<void>(0x476AB0, fade);
		fade->SetAlphaRecurse(1.0f);
		Log("debris: visible %s flags %08X fade %.2f/%.2f", root->GetName(),
			fade->m_flags, fade->lastFade, fade->currentFade);
	}

	static TESObjectREFR* Resolve(const Pending& pending)
	{
		TESForm* form = pending.refID ? LookupForm(pending.refID) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return !ref->IsDeleted() && !ref->GetDisabled() && ref->baseForm
			&& ref->baseForm->refID == pending.baseID ? ref : nullptr;
	}

	static bool Initialize(Pending& pending, TESObjectREFR* ref)
	{
		UInt8* worldObject = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(ref, &worldObject, &root);
		if (!body || !ref->parentCell || !root->m_parent) return false;
		if (!pending.marker || strcmp(root->GetName(), pending.marker) || body->motion.bodyMassInv <= 0
			|| body->motion.type == hkpMotion::kMotionType_FixedRigid
			|| body->motion.type == hkpMotion::kMotionType_KeyframedRigid) return false;
		auto wrapper = (bhkRigidBody*)worldObject;
		body->filterFlags |= hkpWorldObject::kFilterFlag_NoCollision;
		body->filterFlags &= ~hkpWorldObject::kFilterFlag_Linked;
		if (!body->pWorld) {
			bhkWorldM* world = bhkWorldM::GetSingleton();
			if (!world) return false;
			UInt32 generation = s_generation;
			wrapper->ForceAdd(world);
			if (generation != s_generation) return false;
			ref = Resolve(pending);
			body = (hkpRigidBody*)HkResolveBody(ref, &worldObject, &root);
			if (!body || !body->pWorld || !ref->parentCell || !root->m_parent) return false;
			wrapper = (bhkRigidBody*)worldObject;
		}
		NiNode* dynamic = ThisCall<NiNode*>(0x5497A0, ref->parentCell);
		if (!dynamic) return false;
		if (root->m_parent != dynamic) dynamic->AddObject(root, true);
		if (pending.shatteredGlass) {
			NiFixedString key = NiFixedString::Intern(pending.shatteredGlass);
			if (auto pane = root->GetObjectByName(&key)) pane->SetHidden(true);
		}
		ShowImmediately(root);
		wrapper->UpdateCollisionFilter();
		//use the native point conversion so runtime scale is not rounded to the asset's 1/7
		hkVector4 position;
		CdeclCall<hkVector4*>(0x4A3E00, &position, &pending.position);
		hkQuaternion rotation = pending.rotation;
		hkVector4 linear(pending.velocity.x, pending.velocity.y, pending.velocity.z, 0);
		hkVector4 angular(pending.angularVelocity.x, pending.angularVelocity.y,
			pending.angularVelocity.z, 0);
		wrapper->SetPositionAndRotation(&position, &rotation);
		body->motion.SetLinearVelocity(&linear);
		body->motion.SetAngularVelocity(&angular);
		body->UpdateMotion();
		pending.initialized = true;
		pending.physicsAge = 0;
		UInt32 id = pending.refID;
		Log("bonnet: prop %08X launch mass %.1f motion %u linear %.2f/%.2f/%.2f angular %.2f/%.2f/%.2f",
			id, 1.0f / body->motion.bodyMassInv, (UInt32)body->motion.type,
			linear.x, linear.y, linear.z, angular.x, angular.y, angular.z);
		//this publishes the physics pose and can rebuild 3d or move the ref between cells
		root->m_collisionObject->CollisionObjTransformToTargetNode();
		Log("bonnet: prop %08X physics initialized", id);
		return true;
	}

	bool Spawn(TESObjectREFR* vehicle, unsigned int propLow,
		const NiTransform& pose, const NiVector3& velocity, const NiVector3& angularVelocity,
		const char* shatteredGlass)
	{
		if (s_busy || !vehicle || !vehicle->baseForm || !vehicle->parentCell) {
			Log("bonnet: reject busy/missing vehicle context busy %u", s_busy ? 1u : 0u);
			return false;
		}
		UInt32 vehicleID = vehicle->refID;
		if (!std::isfinite(pose.scale) || fabsf(pose.scale - 1.0f) > 0.001f) {
			Log("bonnet: reject %08X scale %g", vehicleID, pose.scale);
			return false;
		}
		Pending snapshot;
		for (unsigned a = 0; a < 3; a++) {
			if (!std::isfinite(((const float*)&pose.translate)[a])
				|| !std::isfinite(((const float*)&velocity)[a])
				|| !std::isfinite(((const float*)&angularVelocity)[a])) {
				Log("bonnet: reject %08X nonfinite position/velocity/spin axis %u", vehicleID, a);
				return false;
			}
			for (unsigned b = 0; b < 3; b++)
				if (!std::isfinite(pose.rotate.cr[a][b])) {
					Log("bonnet: reject %08X nonfinite rotation %u/%u", vehicleID, a, b);
					return false;
				}
		}
		unsigned slot = 0;
		while (slot < kCapacity && s_pending[slot].refID) slot++;
		if (slot == kCapacity) {
			Log("bonnet: reject %08X debris capacity", vehicleID);
			return false;
		}
		snapshot.baseID = SiblingFormID(vehicle, propLow);
		const auto* profile = VehicleAddonParts::FindBonnetProp(snapshot.baseID);
		const auto* bumper = VehicleAddonParts::FindBumperProp(snapshot.baseID);
		const char* marker = VehicleAddonParts::PropMarker(snapshot.baseID);
		const auto* boot = VehicleAddonParts::FindBootProp(snapshot.baseID);
		TESForm* base = LookupForm(snapshot.baseID);
		//keep the corvega's existing container record and form id for saved references
		if ((!profile && !bumper && !marker && !boot) || !base || base->typeID != (profile && profile->containerProp
			? kFormType_TESObjectCONT : kFormType_BGSMovableStatic)) {
			Log("bonnet: reject %08X prop base %08X type %u", vehicleID,
				snapshot.baseID, base ? base->typeID : 0);
			return false;
		}
		snapshot.marker = profile ? profile->marker : bumper ? bumper->marker : boot ? boot->marker : marker;
		//detached pane names are literals, independent of the source model
		snapshot.shatteredGlass = shatteredGlass;
		snapshot.position = pose.translate;
		snapshot.velocity = velocity;
		snapshot.angularVelocity = angularVelocity;
		NiQuaternion rotation;
		rotation.FromRotationMatrix(pose.rotate);
		snapshot.rotation = rotation;
		UInt32 generation = s_generation;
		s_busy = true;
		//same primitive as jip_core.h::PlaceAtMe; that full plugin-api header is not included here
		LiveryParts::Prepare(base);
		auto ref = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, vehicle, base, 1, 0, 0, 0.0f);
		if (!ref || generation != s_generation) {
			Log("bonnet: reject %08X placement returned %08X reset %u", vehicleID,
				ref ? ref->refID : 0, generation != s_generation ? 1u : 0u);
			if (ref && LookupForm(ref->refID) == ref) DeleteTemporaryReference(ref);
			s_busy = false;
			return false;
		}
		snapshot.refID = ref->refID;
		VehicleDirt::Inherit(ref->refID, vehicleID);
		if (LookupForm(vehicleID) == vehicle) LiveryParts::Apply(ref, vehicle);
		s_pending[slot] = snapshot;
		Initialize(s_pending[slot], ref);
		s_busy = false;
		Log("bonnet: prop %08X from %08X at %.1f/%.1f/%.1f", snapshot.refID,
			vehicleID, snapshot.position.x, snapshot.position.y, snapshot.position.z);
		return true;
	}

	void Update(float dt)
	{
		if (s_busy || !std::isfinite(dt) || dt <= 0) return;
		s_busy = true;
		UInt32 generation = s_generation;
		for (auto& pending : s_pending) {
			if (!pending.refID) continue;
			pending.age += dt;
			if (pending.initialized) pending.physicsAge += dt;
			TESObjectREFR* ref = Resolve(pending);
			if (!ref || pending.age >= kLifetime
				|| (!pending.initialized && pending.age >= kLoadTimeout)) {
				UInt32 id = pending.refID;
				bool failed = !pending.initialized;
				pending = Pending();
				if (ref) DeleteTemporaryReference(ref);
				if (generation != s_generation) break;
				if (failed) Log("bonnet: prop %08X cancelled before physics loaded", id);
				continue;
			}
			if (!pending.initialized) {
				Initialize(pending, ref);
				if (generation != s_generation) break;
				continue;
			}
			if (!pending.armed && pending.physicsAge >= kCollisionDelay) {
				UInt8* worldObject = nullptr;
				NiAVObject* root = nullptr;
				auto body = (hkpRigidBody*)HkResolveBody(ref, &worldObject, &root);
				if (!body) continue;
				body->filterFlags &= ~(hkpWorldObject::kFilterFlag_NoCollision
					| hkpWorldObject::kFilterFlag_Linked);
				pending.armed = true;
				((bhkWorldObject*)worldObject)->UpdateCollisionFilter();
				if (generation != s_generation) break;
				ref = Resolve(pending);
				if (!ref) continue;
			}
			if (pending.flightSamples < 2 && pending.physicsAge >= (pending.flightSamples ? 1.6f : 0.4f)) {
				++pending.flightSamples;
				UInt8* worldObject = nullptr;
				NiAVObject* root = nullptr;
				auto body = (hkpRigidBody*)HkResolveBody(ref, &worldObject, &root);
				if (!body) continue;
				const NiVector3& p = root->WorldTranslate();
				const hkVector4& v = body->motion.linVelocity;
				const hkVector4& w = body->motion.angVelocity;
				Log("bonnet: prop %08X flight %.2f armed %u delta %.1f/%.1f/%.1f linear %.2f/%.2f/%.2f angular %.2f/%.2f/%.2f",
					pending.refID, pending.physicsAge, pending.armed ? 1 : 0,
					p.x - pending.position.x, p.y - pending.position.y, p.z - pending.position.z,
					v.x, v.y, v.z, w.x, w.y, w.z);
			}
		}
		s_busy = false;
	}

	void Reset()
	{
		UInt32 ids[kCapacity];
		unsigned count = 0;
		for (auto& pending : s_pending) {
			if (Resolve(pending)) ids[count++] = pending.refID;
			pending = Pending();
		}
		s_generation++;
		bool wasBusy = s_busy;
		s_busy = true;
		for (unsigned i = 0; i < count; i++) {
			TESForm* form = LookupForm(ids[i]);
			if (form && form->typeID == kFormType_TESObjectREFR)
				DeleteTemporaryReference((TESObjectREFR*)form);
		}
		s_busy = wasBusy;
	}
}
