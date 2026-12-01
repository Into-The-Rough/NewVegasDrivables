#ifndef BUMPERS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/BonnetDebris.h"
#endif
#include <cstring>
#include "Bumpers.h"
#include "BumperDamage.h"
#include "BonnetDamage.h"
#include "BumperContacts.h"
#include "VehicleAddonParts.h"
#include "VehiclePartRefs.h"

namespace Drivables::Bumpers
{
	constexpr unsigned kCapacity = 256;
	constexpr unsigned kCrashCapacity = 16;
	constexpr unsigned kDeathCarProfile = 0x000B17;
	constexpr float kTraceDistance = 512.0f;
	constexpr unsigned kRecordEntrySize = sizeof(UInt32) * 2 + sizeof(float) * 2;
	struct State {
		unsigned refID = 0, profile = 0;
		float damage[2] = {};
		unsigned crashTick[2] = {};
		bool crashed[2] = {};
	};
	static State s_states[kCapacity];
	static Shot s_crashes[kCrashCapacity];
	static unsigned s_crashCount = 0, s_generation = 0;
	static unsigned s_shotLogs = 0;
	static unsigned s_restore[kCapacity];
	static bool s_busy = false, s_restorePending = false;
	struct Guard {
		bool active = !s_busy;
		Guard() { if (active) s_busy = true; }
		~Guard() { if (active) s_busy = false; }
	};

	static TESObjectREFR* Resolve(unsigned id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->baseForm && !ref->IsDeleted() && !ref->GetDisabled()
			&& OneBody::IsHull(id) ? ref : nullptr;
	}

	static const BumperProfiles::Profile* Profile(TESObjectREFR* vehicle)
	{
		if (!vehicle || !vehicle->baseForm || !OneBody::IsHull(vehicle->refID)) return nullptr;
		return VehicleAddonParts::FindBumperProfile(OneBody::ProfileFormForRef(vehicle));
	}

	static unsigned CopyRefs(UInt32 (&ids)[kCapacity])
	{
		return SnapshotPartRefs(ids, kCapacity, [](UInt32 id) { return Profile(Resolve(id)) != nullptr; });
	}

	static bool Enabled(TESObjectREFR* vehicle)
	{
		Config* config = ProfileForVehicle(vehicle);
		return config && config->bumperDamage;
	}

	static State* Find(unsigned id, unsigned profile, bool create = false)
	{
		State* empty = nullptr;
		for (auto& state : s_states) {
			if (state.refID == id) return state.profile == profile ? &state : nullptr;
			if (!state.refID && !empty) empty = &state;
		}
		if (!create || !empty) return nullptr;
		empty->refID = id; empty->profile = profile;
		return empty;
	}

	static NiAVObject* Node(TESObjectREFR* vehicle, const char* name)
	{
		auto root = vehicle->GetRefNiNode();
		if (!root) return nullptr;
		NiFixedString key = NiFixedString::Intern(name);
		NiAVObject* node = root->GetObjectByName(&key);
		return node && node->GetNiNode() ? node : nullptr;
	}

	static void ApplyState(unsigned id)
	{
		TESObjectREFR* vehicle = Resolve(id);
		const auto* profile = Profile(vehicle);
		if (!profile) return;
		unsigned generation = s_generation;
		for (unsigned side = 0; side < profile->count; ++side) {
			vehicle = Resolve(id);
			if (generation != s_generation || Profile(vehicle) != profile) return;
			const auto& part = profile->parts[side];
			State* state = Find(id, OneBody::ProfileFormForRef(vehicle));
			unsigned stage = state && Enabled(vehicle) ? BumperDamage::Stage(state->damage[side], part.health) : 0;
			auto node = Node(vehicle, part.node);
			if (!node) continue;
			constexpr float identity[9] = {1,0,0,0,1,0,0,0,1};
			if (part.fixedTrim) {
				if (bool(node->m_flags & 1) != (stage == 2)) {
					node->SetHidden(stage == 2);
					UpdateSceneObject((UInt8*)node);
				}
				continue;
			}
			const float* rotation = stage ? part.looseRotation : identity;
			if (!memcmp(node->LocalRotate().cr, rotation, sizeof(identity))
				&& !memcmp(&node->LocalTranslate().x, part.pivot, sizeof(part.pivot))
				&& node->m_transformLocal.scale == 1 && bool(node->m_flags & 1) == (stage == 2)) continue;
			memcpy(node->LocalRotate().cr, rotation, sizeof(identity));
			memcpy(&node->LocalTranslate().x, part.pivot, sizeof(part.pivot));
			node->m_transformLocal.scale = 1;
			node->SetHidden(stage == 2);
			UpdateSceneObject((UInt8*)node);
		}
	}

	void Apply(TESObjectREFR* vehicle)
	{
		Guard guard;
		if (guard.active && vehicle) { BumperContacts::Bind(vehicle); ApplyState(vehicle->refID); }
	}

	static Shot PickShot(unsigned sourceID, float damage, TESObjectREFR* vehicle, const NiVector3& contact,
		const BonnetDamage::ShotRay& ray, bool outsideHull, float& distance)
	{
		const auto* profile = Profile(vehicle);
		if (!profile || !Enabled(vehicle) || OneBody::Health(vehicle->refID) <= 0) return {};
		auto root = vehicle->GetRefNiNode();
		if (!root) return {};
		NiVector3 local = WorldDeltaToLocal(root, NiVector3(contact.x - root->WorldTranslate().x,
			contact.y - root->WorldTranslate().y, contact.z - root->WorldTranslate().z));
		bool trace = profile->profileLow == kDeathCarProfile
			&& local.x*local.x + local.y*local.y + local.z*local.z <= kTraceDistance*kTraceDistance
			&& (++s_shotLogs <= 80 || s_shotLogs % 100 == 0);
		auto report = [&](const char* part, const char* result, float picked, NiAVObject* node) {
			if (!trace) return;
			NiVector3 start = WorldDeltaToLocal(root, {ray.origin[0] - root->WorldTranslate().x,
				ray.origin[1] - root->WorldTranslate().y, ray.origin[2] - root->WorldTranslate().z});
			NiVector3 direction = WorldDeltaToLocal(root, {ray.direction[0], ray.direction[1], ray.direction[2]});
			NiVector3 pivot = node ? WorldDeltaToLocal(root, {node->WorldTranslate().x - root->WorldTranslate().x,
				node->WorldTranslate().y - root->WorldTranslate().y, node->WorldTranslate().z - root->WorldTranslate().z}) : NiVector3(0,0,0);
			Log("bumper: trace3 proj %08X veh %08X via %s part %s contact %.2f/%.2f/%.2f origin %.2f/%.2f/%.2f dir %.4f/%.4f/%.4f limit %.2f result %s distance %.2f pivot %.2f/%.2f/%.2f scale %.3f",
				sourceID, vehicle->refID, outsideHull ? "exposed" : "hull", part,
				local.x, local.y, local.z, start.x, start.y, start.z, direction.x, direction.y, direction.z,
				ray.limit, result, picked, pivot.x, pivot.y, pivot.z, root->m_transformWorld.scale);
		};
		State* state = Find(vehicle->refID, OneBody::ProfileFormForRef(vehicle));
		Shot nearest;
		distance = ray.limit;
		for (unsigned side = 0; side < profile->count; ++side) {
			const auto& part = profile->parts[side];
			if (state && state->damage[side] >= part.health) continue;
			if (!outsideHull && !BumperDamage::NearContact(part, &local.x, side)) {
				report(part.node, "contact", -1, nullptr); continue;
			}
			auto node = Node(vehicle, part.node);
			if (!node) { report(part.node, "no-node", -1, nullptr); continue; }
			NiPick pick(node);
			pick.pickType = NiPick::PICK_FIRST;
			pick.sortType = NiPick::SORT_YES;
			pick.intersectType = NiPick::INTERSECT_TRIANGLE;
			pick.coordType = NiPick::COORDS_WORLD;
			pick.bFrontOnly = false; pick.observeCull = true;
			NiVector3 origin(ray.origin[0], ray.origin[1], ray.origin[2]);
			NiVector3 direction(ray.direction[0], ray.direction[1], ray.direction[2]);
			if (!pick.Pick(origin, direction) || !pick.numResults || !pick.results.Size()) {
				report(part.node, "miss", -1, node); continue;
			}
			auto hit = pick.results[0];
			bool admitted = hit && hit->result && BonnetDamage::PanelInReach(hit->distance, ray);
			report(part.node, admitted ? "hit" : "beyond-contact", hit ? hit->distance : -1, node);
			if (admitted && hit->distance <= distance) {
				distance = hit->distance;
				nearest = {vehicle->refID, vehicle->baseForm->refID, OneBody::ProfileFormForRef(vehicle), s_generation, side, damage, hit->distance};
			}
		}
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
		if (!BonnetDamage::MakeShotRay(&projectile->position.x, &contact.x, &projectile->vector104.x, ray)) return {};
		float distance = 0;
		if (Profile(vehicle)) return PickShot(projectile->refID, projectile->hitDamage, vehicle, contact, ray, false, distance);
		if (vehicle && OneBody::IsHull(vehicle->refID)) return {};
		//exposed bumper steel may precede the native terrain hit without a hull ref
		float dx = contact.x - projectile->position.x, dy = contact.y - projectile->position.y,
			dz = contact.z - projectile->position.z;
		ray.limit = std::sqrt(dx*dx + dy*dy + dz*dz);
		if (!std::isfinite(ray.limit) || ray.limit <= .01f) return {};
		memcpy(ray.origin, &projectile->position.x, sizeof(ray.origin));
		//use the whole incoming segment, and never extend beyond the first native obstruction
		UInt32 refs[kCapacity];
		Shot nearest;
		const unsigned count = CopyRefs(refs);
		for (unsigned i = 0; i < count; ++i) {
			auto candidate = Resolve(refs[i]);
			auto shot = PickShot(projectile->refID, projectile->hitDamage, candidate, contact, ray, true, distance);
			if (shot.refID) { nearest = shot; ray.limit = distance; }
		}
		return nearest;
	}

	Shot CaptureMelee(TESObjectREFR* obstruction, const NiVector3& origin,
		const NiVector3& end, const NiVector3& attacker, float reach, NiVector3& contact)
	{
		Guard guard;
		if (!guard.active || !std::isfinite(reach) || reach <= 0 || reach > 4160) return {};
		BonnetDamage::ShotRay ray;
		float lengthSq = 0;
		for (unsigned i = 0; i < 3; ++i) {
			if (!std::isfinite((&origin.x)[i]) || !std::isfinite((&end.x)[i])
				|| !std::isfinite((&attacker.x)[i])) return {};
			ray.origin[i] = (&origin.x)[i];
			ray.direction[i] = (&end.x)[i] - ray.origin[i];
			lengthSq += ray.direction[i]*ray.direction[i];
		}
		ray.limit = std::sqrt(lengthSq);
		if (!std::isfinite(ray.limit) || ray.limit <= .01f || ray.limit > 4097) return {};
		for (float& v : ray.direction) v /= ray.limit;
		const auto* blockingProfile = Profile(obstruction);
		NiVector3 nativeEnd = end;
		float distance = 0;
		Shot nearest;
		auto test = [&](TESObjectREFR* vehicle, bool exposed) {
			auto hit = PickShot(0, 0, vehicle, nativeEnd, ray, exposed, distance);
			if (!hit.refID) return;
			NiVector3 point;
			float d2 = 0;
			for (unsigned i = 0; i < 3; ++i) {
				(&point.x)[i] = ray.origin[i] + ray.direction[i]*distance;
				float d = (&point.x)[i] - (&attacker.x)[i];
				d2 += d*d;
			}
			if (!std::isfinite(d2) || d2 > reach*reach) return;
			nearest = hit; contact = point; ray.limit = distance;
		};
		if (blockingProfile) {
			//the calibrated chassis can stand slightly ahead of the visible steel
			ray.limit += 16;
			test(obstruction, false);
			return nearest;
		}
		if (obstruction && OneBody::IsHull(obstruction->refID)) return {};
		UInt32 refs[kCapacity];
		const unsigned count = CopyRefs(refs);
		for (unsigned i = 0; i < count; ++i) test(Resolve(refs[i]), true);
		return nearest;
	}

	static void Hit(const Shot& shot, bool crash, bool melee = false, bool contact = false)
	{
		Guard guard;
		if (!guard.active || !shot.refID || shot.generation != s_generation) return;
		TESObjectREFR* vehicle = Resolve(shot.refID);
		const auto* profile = Profile(vehicle);
		if (!profile || OneBody::ProfileFormForRef(vehicle) != shot.profile || shot.side >= profile->count
			|| vehicle->baseForm->refID != shot.baseID || !Enabled(vehicle) || OneBody::Health(shot.refID) <= 0) return;
		const auto& part = profile->parts[shot.side];
		State* state = Find(shot.refID, shot.profile, true);
		auto node = Node(vehicle, part.node);
		if (!state || !node || state->damage[shot.side] >= part.health) return;
		unsigned now = GetTickCount();
		if (crash && state->crashed[shot.side] && now - state->crashTick[shot.side] < BumperDamage::kCrashCooldownMs) return;
		float prior = state->damage[shot.side];
		float damage = BumperDamage::Add(prior, shot.damage, part.health);
		if (damage == prior) return;
		if (crash) { state->crashed[shot.side] = true; state->crashTick[shot.side] = now; }
		state->damage[shot.side] = damage;
		unsigned stage = BumperDamage::Stage(damage, part.health);
		Log("bumper: %s %08X %s damage %.1f/%.1f stage %u", contact ? "contact" : crash ? "impact" : (melee ? "melee" : "shot"),
			shot.refID, part.node, damage, part.health, stage);
		NoteSeenVehicle(shot.refID);
		if (stage != 2) { ApplyState(shot.refID); return; }
		if (part.fixedTrim && fabsf(node->m_transformWorld.scale - part.debrisScale) > .001f) {
			state->damage[shot.side] = prior;
			return;
		}
		NiTransform pose = node->m_transformWorld;
		pose.scale = node->m_transformWorld.scale;
		const auto& m = pose.rotate;
		for (unsigned a = 0; a < 3; ++a)
			(&pose.translate.x)[a] += pose.scale * (m.cr[a][0]*part.offset[0] + m.cr[a][1]*part.offset[1] + m.cr[a][2]*part.offset[2]);
		if (part.fixedTrim) pose.scale = 1;
		NiVector3 velocity(0,0,0), angular(0,0,0);
		UInt8* wrapper = nullptr; NiAVObject* physicsRoot = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(vehicle, &wrapper, &physicsRoot);
		if (body) {
			velocity = NiVector3(body->motion.linVelocity.x, body->motion.linVelocity.y, body->motion.linVelocity.z);
			angular = NiVector3(body->motion.angVelocity.x, body->motion.angVelocity.y, body->motion.angVelocity.z);
		}
		auto car = vehicle->GetRefNiNode();
		if (!car) { state->damage[shot.side] = prior; return; }
		const auto& axes = car->WorldRotate();
		float sign = shot.side ? -1.0f : 1.0f;
		float units = HavokBody::kVelScale * s_hkImpScale;
		for (unsigned a = 0; a < 3; ++a) {
			(&velocity.x)[a] += axes.cr[a][0] * sign * BumperDamage::kSeparationSpeed * units;
			(&angular.x)[a] += axes.cr[a][1] * sign * BumperDamage::kTumbleSpeed + axes.cr[a][0] * BumperDamage::kRollSpeed;
		}
		velocity.z += BumperDamage::kLiftSpeed * units;
		//snapshot everything before hiding/spawning; both can publish scene changes
		ApplyState(shot.refID);
		vehicle = Resolve(shot.refID);
		if (shot.generation != s_generation || Profile(vehicle) != profile || vehicle->baseForm->refID != shot.baseID) return;
		if (!BonnetDebris::Spawn(vehicle, part.propLow, pose, velocity, angular)
			&& shot.generation == s_generation) {
			state = Find(shot.refID, shot.profile);
			if (state) state->damage[shot.side] = prior;
			ApplyState(shot.refID);
			Log("bumper: detach deferred %08X %s", shot.refID, part.node);
		}
	}

	void ApplyShot(const Shot& shot) { Hit(shot, false); }
	void ApplyMelee(const Shot& hit) { Hit(hit, false, true); }
	void ApplyContact(const Shot& hit) { Hit(hit, false, false, true); }

	Shot CaptureCrash(TESObjectREFR* vehicle, const float* local, const float* outward, float speed,
		const BumperContact::Overlap* overlap)
	{
		Guard guard;
		const auto* profile = Profile(vehicle);
		float damage = BumperDamage::CrashDamage(speed);
		if (!guard.active || !profile || !Enabled(vehicle) || damage <= 0
			|| OneBody::Health(vehicle->refID) <= 0 || !local || !outward) return {};
		State* state = Find(vehicle->refID, OneBody::ProfileFormForRef(vehicle));
		for (unsigned side = 0; side < profile->count; ++side) {
			const auto& part = profile->parts[side];
			if (state && state->damage[side] >= part.health) continue;
			if (BumperDamage::CrashContact(part, local, outward, side, overlap) && Node(vehicle, part.node))
				return {vehicle->refID, vehicle->baseForm->refID, OneBody::ProfileFormForRef(vehicle), s_generation, side, damage};
		}
		return {};
	}

	void QueueCrash(TESObjectREFR* vehicle, unsigned side, float speed)
	{
		const auto* profile = Profile(vehicle);
		float damage = BumperDamage::CrashDamage(speed);
		if (s_busy || !profile || side >= profile->count || damage <= 0 || !Enabled(vehicle)) return;
		Shot shot = {vehicle->refID, vehicle->baseForm->refID, OneBody::ProfileFormForRef(vehicle), s_generation, side, damage};
		for (unsigned i = 0; i < s_crashCount; ++i) {
			if (s_crashes[i].refID != shot.refID || s_crashes[i].side != side) continue;
			if (s_crashes[i].damage < damage) s_crashes[i] = shot;
			return;
		}
		if (s_crashCount < kCrashCapacity) s_crashes[s_crashCount++] = shot;
	}

	void Update()
	{
		if (s_busy) return;
		unsigned generation = s_generation;
		//reset queues only ids for the next live-world pass, never old scene pointers
		if (s_restorePending) for (auto& id : s_restore) {
			unsigned saved = id; id = 0;
			if (saved) Apply(Resolve(saved));
			if (generation != s_generation) return;
		}
		s_restorePending = false;
		Shot pending[kCrashCapacity];
		unsigned count = s_crashCount; s_crashCount = 0;
		memcpy(pending, s_crashes, count * sizeof(Shot));
		for (unsigned i = 0; i < count && generation == s_generation; ++i) Hit(pending[i], true);
	}

	void Forget(unsigned refID)
	{
		BumperContacts::Forget(refID);
		++s_generation;
		for (auto& state : s_states) if (state.refID == refID) state = {};
		for (auto& id : s_restore) if (id == refID) id = 0;
	}

	void Repair(TESObjectREFR* vehicle)
	{
		if (!vehicle) return;
		unsigned id = vehicle->refID;
		Forget(id); NoteSeenVehicle(id); Apply(Resolve(id));
	}

	void Reset()
	{
		BumperContacts::Reset();
		++s_generation; s_crashCount = 0; s_restorePending = true;
		for (unsigned i = 0; i < kCapacity; ++i) {
			if (s_states[i].refID) s_restore[i] = s_states[i].refID;
			s_states[i] = {};
		}
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('DRVB', 2)) return;
		unsigned count = 0;
		for (const auto& state : s_states) if (state.refID) ++count;
		ser->WriteRecord32(count);
		for (const auto& state : s_states) {
			if (!state.refID) continue;
			ser->WriteRecord32(state.refID); ser->WriteRecord32(state.profile);
			ser->WriteRecordData(state.damage, sizeof(state.damage));
		}
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if ((version != 1 && version != 2) || length < 4) return;
		unsigned count = ser->ReadRecord32();
		if (count > kCapacity || length != sizeof(UInt32) + count * kRecordEntrySize) { Log("bumper: rejected state record"); return; }
		for (unsigned i = 0; i < count; ++i) {
			unsigned saved = ser->ReadRecord32(), savedProfile = ser->ReadRecord32();
			UInt32 id = 0;
			float damage[2] = {};
			if (ser->ReadRecordData(damage, sizeof(damage)) != sizeof(damage)) return;
			UInt32 profileForm = 0;
			if (version == 1) {
				if (savedProfile > 0xFFFFFF) continue;
				profileForm = SharedVehicleForm(savedProfile);
			} else if (!ser->ResolveRefID(savedProfile, &profileForm)) continue;
			const auto* profile = VehicleAddonParts::FindBumperProfile(profileForm);
			if (!profile || !ser->ResolveRefID(saved, &id) || !id) continue;
			if (unsigned migrated = OneBody::MigratedHullFor(id)) id = migrated;
			State* state = Find(id, profileForm, true);
			if (!state) continue;
			for (unsigned side = 0; side < profile->count; ++side)
				state->damage[side] = BumperDamage::Add(0, damage[side], profile->parts[side].health);
			NoteSeenVehicle(id);
		}
		Log("bumper: loaded %u records", count);
	}
}
