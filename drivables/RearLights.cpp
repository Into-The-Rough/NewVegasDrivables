#ifndef REAR_LIGHTS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/SceneApi.h"
#include "drivables/OneBody.h"
#include "drivables/Log.h"
#endif
#include "RearLights.h"
#include "RearLightProfiles.h"
#include "VehicleAddonParts.h"
#include "VehiclePartRefs.h"
#include "RearLampPolicy.h"
#include "BonnetDamage.h"
#include <cmath>
#include <cstring>

namespace Drivables::RearLights
{
	constexpr unsigned kCapacity = 256;
	struct State { unsigned id = 0, mask = 0; };
	static State s_states[kCapacity];
	static unsigned s_restore[kCapacity], s_restoreCount = 0, s_generation = 0;
	static bool s_busy = false;
	static unsigned s_pickLogs = 0;
	struct Guard {
		bool active = !s_busy;
		Guard() { if (active) s_busy = true; }
		~Guard() { if (active) s_busy = false; }
	};
	static State* Find(unsigned id, bool create = false)
	{
		if (!id) return nullptr;
		State* empty = nullptr;
		for (auto& state : s_states) {
			if (state.id == id) return &state;
			if (!state.id && !empty) empty = &state;
		}
		if (!create || !empty) return nullptr;
		empty->id = id; return empty;
	}
	unsigned Mask(unsigned id) { auto state = Find(id); return state ? state->mask : 0; }
	static const RearLightProfiles::Profile* Profile(TESObjectREFR* vehicle)
	{
		return vehicle && vehicle->baseForm && !vehicle->IsDeleted() && !vehicle->GetDisabled()
			&& OneBody::IsHull(vehicle->refID) ? VehicleAddonParts::FindRearLightProfile(OneBody::ProfileFormForRef(vehicle)) : nullptr;
	}
	static TESObjectREFR* Resolve(unsigned id)
	{
		auto form = id ? LookupForm(id) : nullptr;
		auto ref = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		return Profile(ref) ? ref : nullptr;
	}
	static bool Enabled(TESObjectREFR* vehicle)
	{
		auto config = Profile(vehicle) ? ProfileForVehicle(vehicle) : nullptr;
		return config && config->glassShatter && OneBody::Health(vehicle->refID) > 0;
	}
	static NiAVObject* Node(NiAVObject* root, const char* name)
	{
		if (!name) return nullptr;
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}
	static bool Current(const Shot& shot, TESObjectREFR*& vehicle)
	{
		if (shot.generation != s_generation) return false;
		vehicle = Resolve(shot.refID);
		return vehicle && vehicle->baseForm->refID == shot.baseID
			&& (std::uintptr_t)vehicle->GetRefNiNode() == shot.root;
	}
	static Shot Identity(TESObjectREFR* vehicle, unsigned mask, float damage = 1, float distance = 0)
	{
		return {vehicle->refID,vehicle->baseForm->refID,s_generation,mask,
			(std::uintptr_t)vehicle->GetRefNiNode(),damage,distance};
	}
	static void Present(TESObjectREFR* vehicle)
	{
		auto profile = Profile(vehicle);
		if (!profile || !vehicle->GetRefNiNode()) return;
		auto config = ProfileForVehicle(vehicle);
		unsigned mask = config && config->glassShatter ? Mask(vehicle->refID) : 0;
		Shot token = Identity(vehicle,mask);
		for (unsigned side = 0; side < profile->count; ++side)
			for (unsigned kind = 0; kind < 2; ++kind)
				for (unsigned broken = 0; broken < 2; ++broken) {
					if (!Current(token,vehicle)) return;
					auto node = Node(vehicle->GetRefNiNode(),VehicleAddonParts::RearLampNode(OneBody::ProfileFormForRef(vehicle),side,kind,broken != 0));
					if (!node) continue;
					bool hidden = broken ? !(mask & (1u << side)) : (mask & (1u << side)) != 0;
					if (bool(node->m_flags & 1) == hidden) continue;
					node->SetHidden(hidden);
					UpdateSceneObject((UInt8*)node);
				}
		if (profile->intactLayers) for (unsigned side = 0; side < profile->count; ++side)
			for (unsigned kind = 0; kind < 2; ++kind) {
				if (!Current(token,vehicle)) return;
				auto node = Node(vehicle->GetRefNiNode(),VehicleAddonParts::RearLampNode(OneBody::ProfileFormForRef(vehicle),side,kind,false,true));
				//the original emissive shells stay off; brake/reverse parents own the fitted glow
				bool hidden = kind == 1 || (mask & (1u << side)) != 0;
				if (node && bool(node->m_flags & 1) != hidden) {
					node->SetHidden(hidden);
					UpdateSceneObject((UInt8*)node);
				}
			}
	}
	void Apply(TESObjectREFR* vehicle) { Guard guard; if (guard.active) Present(vehicle); }
	bool SetLampState(TESObjectREFR* vehicle, unsigned state)
	{
		Guard guard;
		if (!guard.active || !vehicle || !vehicle->baseForm || !vehicle->GetRefNiNode()
			|| vehicle->IsDeleted() || vehicle->GetDisabled()) return false;
		const auto* profile = Profile(vehicle);
		if (!profile) return true;
		const Shot token = Identity(vehicle, Mask(vehicle->refID));
		const unsigned masks[] = { RearLampPolicy::kBrake, RearLampPolicy::kReverse };
		for (unsigned side = 0; side < profile->count; ++side) {
			for (unsigned layer = 0; layer < 2; ++layer) {
				if (!Current(token, vehicle)) return false;
				const char* name = VehicleAddonParts::RearLampParent(OneBody::ProfileFormForRef(vehicle), side, layer);
				auto parent = Node(vehicle->GetRefNiNode(), name);
				if (!parent) continue;
				const bool hidden = (state & masks[layer]) == 0;
				if (bool(parent->m_flags & 1) == hidden) continue;
				parent->SetHidden(hidden);
				UpdateSceneObject((UInt8*)parent);
			}
		}
		if (!Current(token, vehicle)) return false;
		Present(vehicle);
		return Current(token, vehicle);
	}
	static unsigned CopyRefs(UInt32 (&ids)[kCapacity])
	{
		return SnapshotPartRefs(ids, kCapacity, [](UInt32 id) { return Resolve(id) != nullptr; });
	}
	static Shot Pick(TESObjectREFR* vehicle, const NiVector3& contact,
		const BonnetDamage::ShotRay& ray, bool direct, float damage)
	{
		if (!Enabled(vehicle)) return {};
		auto root = vehicle->GetRefNiNode(); auto profile = Profile(vehicle);
		if (!root || !profile) return {};
		unsigned dead = Mask(vehicle->refID); Shot nearest;
		float scale = root->m_transformWorld.scale;
		if (!std::isfinite(scale) || scale < .01f || scale > 100) return {};
		NiVector3 local = WorldDeltaToLocal(root,{contact.x-root->WorldTranslate().x,
			contact.y-root->WorldTranslate().y,contact.z-root->WorldTranslate().z});
		for (unsigned side = 0; side < profile->count; ++side) {
			if (dead & (1u << side)) continue;
			const auto& part = profile->parts[side];
			bool nearPanel = true;
			for (unsigned a = 0; a < 3; ++a)
				if (!std::isfinite((&local.x)[a]) || (&local.x)[a] < part.minimum[a]-24
					|| (&local.x)[a] > part.maximum[a]+24) nearPanel = false;
			if (direct && !nearPanel) continue;
			for (unsigned kind = 0; kind < 2; ++kind) {
				auto node = Node(root,VehicleAddonParts::RearLampNode(OneBody::ProfileFormForRef(vehicle),side,kind,false));
				if (!node || !node->GetNiGeometry()) continue;
				NiPick pick(node);
				pick.pickType = NiPick::PICK_FIRST; pick.sortType = NiPick::SORT_YES;
				pick.intersectType = NiPick::INTERSECT_TRIANGLE; pick.coordType = NiPick::COORDS_WORLD;
				//the fitted glow remains valid hit geometry while its brake/reverse parent is off
				pick.bFrontOnly = false; pick.observeCull = false;
				NiVector3 origin(ray.origin[0],ray.origin[1],ray.origin[2]);
				NiVector3 direction(ray.direction[0],ray.direction[1],ray.direction[2]);
				bool picked = pick.Pick(origin,direction);
				auto hit = picked && pick.numResults && pick.results.Size() ? pick.results[0] : nullptr;
				if (hit && hit->result && BonnetDamage::PanelInReach(hit->distance,ray)
					&& (!nearest.refID || hit->distance < nearest.distance))
					nearest = Identity(vehicle,1u << side,damage,hit->distance);
			}
		}
		if (++s_pickLogs <= 24 || s_pickLogs % 200 == 0)
			Log("rear lamp: pick %08X direct %u mask %X distance %.1f limit %.1f",vehicle->refID,
				direct ? 1u : 0u,nearest.mask,nearest.distance,ray.limit);
		return nearest;
	}
	Shot CaptureShot(Projectile* projectile, TESObjectREFR* vehicle, const NiVector3& contact)
	{
		Guard guard;
		if (!guard.active || !projectile || !projectile->sourceRef || !projectile->sourceWeap
			|| projectile->hasImpacted || !projectile->impactDataList.Empty()
			|| (projectile->projFlags & Projectile::kProjFlag_Bit0FUnk)
			|| !std::isfinite(projectile->hitDamage) || projectile->hitDamage <= 0) return {};
		BonnetDamage::ShotRay ray;
		if (!BonnetDamage::MakeShotRay(&projectile->position.x,&contact.x,&projectile->vector104.x,ray)) return {};
		if (Profile(vehicle)) return Pick(vehicle,contact,ray,true,projectile->hitDamage);
		if (vehicle && OneBody::IsHull(vehicle->refID)) return {};
		float distanceSq = 0;
		for (unsigned a = 0; a < 3; ++a) {
			float d = (&contact.x)[a]-(&projectile->position.x)[a]; distanceSq += d*d;
			ray.origin[a] = (&projectile->position.x)[a];
		}
		ray.limit = std::sqrt(distanceSq);
		if (!std::isfinite(ray.limit) || ray.limit <= .01f) return {};
		UInt32 ids[kCapacity]; unsigned count = CopyRefs(ids); Shot nearest;
		for (unsigned i = 0; i < count; ++i) {
			auto hit = Pick(Resolve(ids[i]),contact,ray,false,projectile->hitDamage);
			if (hit.refID) { nearest = hit; ray.limit = hit.distance; }
		}
		return nearest;
	}
	Shot CaptureMelee(TESObjectREFR* obstruction, const NiVector3& origin,
		const NiVector3& end, const NiVector3& attacker, float reach, NiVector3& contact)
	{
		Guard guard;
		if (!guard.active || !std::isfinite(reach) || reach <= 0 || reach > 4160) return {};
		BonnetDamage::ShotRay ray; float lengthSq = 0;
		for (unsigned a = 0; a < 3; ++a) {
			if (!std::isfinite((&origin.x)[a]) || !std::isfinite((&end.x)[a]) || !std::isfinite((&attacker.x)[a])) return {};
			ray.origin[a] = (&origin.x)[a]; ray.direction[a] = (&end.x)[a]-ray.origin[a];
			lengthSq += ray.direction[a]*ray.direction[a];
		}
		ray.limit = std::sqrt(lengthSq);
		if (!std::isfinite(ray.limit) || ray.limit <= .01f || ray.limit > 4097) return {};
		for (float& value : ray.direction) value /= ray.limit;
		bool direct = Profile(obstruction);
		if (direct) ray.limit += 16;
		UInt32 ids[kCapacity]; unsigned count = direct ? 1 : CopyRefs(ids);
		if (direct) ids[0] = obstruction->refID;
		Shot nearest;
		for (unsigned i = 0; i < count; ++i) {
			auto hit = Pick(Resolve(ids[i]),end,ray,direct,0);
			if (!hit.refID) continue;
			NiVector3 point; float distanceSq = 0;
			for (unsigned a = 0; a < 3; ++a) {
				(&point.x)[a] = ray.origin[a]+ray.direction[a]*hit.distance;
				float d = (&point.x)[a]-(&attacker.x)[a]; distanceSq += d*d;
			}
			if (!std::isfinite(distanceSq) || distanceSq > reach*reach) continue;
			nearest = hit; contact = point; ray.limit = hit.distance;
		}
		return nearest;
	}
	Shot CaptureCrash(TESObjectREFR* vehicle, unsigned mask)
	{
		Guard guard;
		if (!guard.active || !Enabled(vehicle)) return {};
		mask &= (1u << Profile(vehicle)->count)-1; mask &= ~Mask(vehicle->refID);
		if (!mask) return {};
		for (unsigned side = 0; side < 2; ++side)
			if (!Node(vehicle->GetRefNiNode(),VehicleAddonParts::RearLampNode(OneBody::ProfileFormForRef(vehicle),side,0,false))
				&& !Node(vehicle->GetRefNiNode(),VehicleAddonParts::RearLampNode(OneBody::ProfileFormForRef(vehicle),side,1,false))) mask &= ~(1u << side);
		return mask ? Identity(vehicle,mask) : Shot{};
	}
	void ApplyShot(const Shot& shot, const char* why)
	{
		Guard guard; TESObjectREFR* vehicle = nullptr;
		if (!guard.active || !Current(shot,vehicle) || !Enabled(vehicle)
			|| !std::isfinite(shot.damage) || shot.damage <= 0) return;
		unsigned added = shot.mask & ((1u << Profile(vehicle)->count)-1) & ~Mask(shot.refID);
		if (!added) return;
		auto state = Find(shot.refID,true); if (!state) return;
		state->mask |= added;
		NoteSeenVehicle(shot.refID);
		Log("rear lamp: %s %08X added %X mask %X",why,shot.refID,added,state->mask);
		Present(vehicle);
		if (!Current(shot,vehicle)) return;
		auto config = ProfileForVehicle(vehicle);
		if (config) PlayVehicleSound(config->sndHeadlamp);
	}
	void Forget(unsigned id) { ++s_generation; if (auto state = Find(id)) *state = {}; }
	static void QueueRestore(unsigned id)
	{
		if (!id) return;
		for (unsigned i = 0; i < s_restoreCount; ++i) if (s_restore[i] == id) return;
		if (s_restoreCount < kCapacity) s_restore[s_restoreCount++] = id;
	}
	void Repair(TESObjectREFR* vehicle)
	{
		if (!vehicle) return;
		unsigned id = vehicle->refID;
		Forget(id);
		if (s_busy) QueueRestore(id); else Apply(vehicle);
	}
	void Transfer(unsigned source, unsigned destination)
	{
		if (!source || !destination || source == destination) return;
		unsigned mask = Mask(source); Forget(source);
		if (mask) if (auto state = Find(destination,true)) state->mask |= mask;
	}
	void Reset()
	{
		++s_generation;
		for (auto& state : s_states) {
			QueueRestore(state.id);
			state = {};
		}
	}
	void Update()
	{
		Guard guard; if (!guard.active || !s_restoreCount) return;
		unsigned ids[kCapacity], count = s_restoreCount, generation = s_generation;
		std::memcpy(ids,s_restore,count*sizeof(unsigned)); s_restoreCount = 0;
		for (unsigned i = 0; i < count; ++i) {
			Present(Resolve(ids[i])); if (generation != s_generation) return;
		}
	}
	void Save(NVSESerializationInterface* ser)
	{
		if (!ser || !ser->OpenRecord('DRVE',1)) return;
		unsigned count = 0; for (const auto& state : s_states) if (state.id && state.mask) ++count;
		ser->WriteRecord32(count);
		for (const auto& state : s_states) if (state.id && state.mask) {
			ser->WriteRecord32(state.id); ser->WriteRecord32(state.mask);
		}
	}
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!ser || version != 1 || length < 4) return;
		unsigned count = ser->ReadRecord32();
		if (count > kCapacity || length != 4+count*8) return;
		for (unsigned i = 0; i < count; ++i) {
			unsigned saved = ser->ReadRecord32(), mask = ser->ReadRecord32(); UInt32 id = 0;
			if (!mask || mask > 3 || !ser->ResolveRefID(saved,&id) || !id) continue;
			if (unsigned migrated = OneBody::MigratedHullFor(id)) id = migrated;
			if (auto state = Find(id,true)) { state->mask |= mask; NoteSeenVehicle(id); }
		}
	}
}
