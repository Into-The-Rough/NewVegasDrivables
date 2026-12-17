#ifndef BOOTS_TEST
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
#include "drivables/OneBody.h"
#include "drivables/SceneApi.h"
#include "drivables/HavokPhysics.h"
#include "drivables/BonnetDebris.h"
#endif
#include "Boots.h"
#include "BootDamage.h"
#include "BumperContacts.h"
#include "BonnetDamage.h"
#include "BonnetFlight.h"
#include "VehicleAddonParts.h"
#include "VehiclePartRefs.h"
#include <cstring>

namespace Drivables::Boots
{
	constexpr unsigned kCapacity = 256;
	struct State {
		unsigned id = 0;
		float damage = 0, angle = 0, hinge = 0, openAge = 0, phase = 0, wind = 0, retry = 0;
		bool gone = false, open = false;
		float lastSpeed = 0, lastLift = 0;
	};
	static State s_states[kCapacity];
	static unsigned s_restore[kCapacity], s_generation = 0, s_slammed = 0;
	static bool s_busy = false;
	static unsigned s_shotLogs = 0;
	struct Guard {
		bool active = !s_busy;
		Guard() { if (active) s_busy = true; }
		~Guard() { if (active) s_busy = false; }
	};

	static State* Find(unsigned id, bool create = false)
	{
		State* empty = nullptr;
		for (auto& state : s_states) {
			if (state.id == id) return &state;
			if (!state.id && !empty) empty = &state;
		}
		if (!create || !empty) return nullptr;
		empty->id = id;
		return empty;
	}

	static const BootProfiles::Profile* Profile(TESObjectREFR* vehicle)
	{
		return vehicle && vehicle->baseForm && !vehicle->IsDeleted() && !vehicle->GetDisabled()
			&& OneBody::IsHull(vehicle->refID)
			? VehicleAddonParts::FindBootProfile(OneBody::ProfileFormForRef(vehicle)) : nullptr;
	}

	static TESObjectREFR* Resolve(unsigned id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		auto ref = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		return Profile(ref) ? ref : nullptr;
	}

	static unsigned CopyRefs(UInt32 (&ids)[kCapacity])
	{
		return SnapshotPartRefs(ids, kCapacity, [](UInt32 id) { return Resolve(id) != nullptr; });
	}

	static NiAVObject* Node(TESObjectREFR* vehicle)
	{
		auto root = vehicle ? vehicle->GetRefNiNode() : nullptr;
		auto profile = Profile(vehicle);
		if (!root || !profile) return nullptr;
		NiFixedString key = NiFixedString::Intern(profile->node);
		auto node = root->GetObjectByName(&key);
		return node && node->GetNiNode() ? node : nullptr;
	}

	static bool Enabled(TESObjectREFR* vehicle)
	{
		const Config* config = Profile(vehicle) ? ProfileForVehicle(vehicle) : nullptr;
		return config && config->hoodDamage && OneBody::Health(vehicle->refID) > 0;
	}

	static Shot Pick(TESObjectREFR* vehicle, const NiVector3& contact,
		const BonnetDamage::ShotRay& ray, bool exposed, float damage)
	{
		if (!Enabled(vehicle)) return {};
		auto state = Find(vehicle->refID);
		if (state && state->gone) return {};
		auto root = vehicle->GetRefNiNode();
		auto node = Node(vehicle);
		if (!root || !node) return {};
		if (!exposed) {
			NiVector3 local = WorldDeltaToLocal(root,{contact.x-root->WorldTranslate().x,
				contact.y-root->WorldTranslate().y,contact.z-root->WorldTranslate().z});
			//the rear shell may precede the lid; never extend a shot through the cabin
			if (!std::isfinite(local.x) || local.x > Profile(vehicle)->contactFront) return {};
		}
		NiPick pick(node);
		pick.pickType = NiPick::PICK_FIRST; pick.sortType = NiPick::SORT_YES;
		pick.intersectType = NiPick::INTERSECT_TRIANGLE; pick.coordType = NiPick::COORDS_WORLD;
		pick.bFrontOnly = false; pick.observeCull = true;
		NiVector3 origin(ray.origin[0],ray.origin[1],ray.origin[2]);
		NiVector3 direction(ray.direction[0],ray.direction[1],ray.direction[2]);
		bool picked = pick.Pick(origin,direction);
		auto hit = picked && pick.numResults && pick.results.Size() ? pick.results[0] : nullptr;
		bool admitted = hit && hit->result && BonnetDamage::PanelInReach(hit->distance,ray);
		if (++s_shotLogs <= 30 || s_shotLogs % 100 == 0)
			Log("boot: pick %08X exposed %u hit %u distance %.1f limit %.1f",vehicle->refID,
				exposed ? 1u : 0u,admitted ? 1u : 0u,hit ? hit->distance : -1,ray.limit);
		return admitted ? Shot{vehicle->refID,vehicle->baseForm->refID,s_generation,
			(std::uintptr_t)root,damage,hit->distance} : Shot{};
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
		if (Profile(vehicle)) return Pick(vehicle,contact,ray,false,projectile->hitDamage);
		if (vehicle && OneBody::IsHull(vehicle->refID)) return {};
		float dx = contact.x-projectile->position.x, dy = contact.y-projectile->position.y,
			dz = contact.z-projectile->position.z;
		ray.limit = std::sqrt(dx*dx+dy*dy+dz*dz);
		if (!std::isfinite(ray.limit) || ray.limit <= .01f) return {};
		memcpy(ray.origin,&projectile->position.x,sizeof(ray.origin));
		UInt32 ids[kCapacity];
		unsigned count = CopyRefs(ids);
		Shot nearest;
		for (unsigned i = 0; i < count; ++i) {
			auto hit = Pick(Resolve(ids[i]),contact,ray,true,projectile->hitDamage);
			if (hit.refID) { nearest = hit; ray.limit = hit.distance; }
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
			ray.origin[i] = (&origin.x)[i]; ray.direction[i] = (&end.x)[i]-ray.origin[i];
			lengthSq += ray.direction[i]*ray.direction[i];
		}
		ray.limit = std::sqrt(lengthSq);
		if (!std::isfinite(ray.limit) || ray.limit <= .01f || ray.limit > 4097) return {};
		for (float& value : ray.direction) value /= ray.limit;
		bool direct = Profile(obstruction);
		if (direct) ray.limit += 16;
		UInt32 ids[kCapacity];
		unsigned count = direct ? 1 : CopyRefs(ids);
		if (direct) ids[0] = obstruction->refID;
		Shot nearest;
		for (unsigned i = 0; i < count; ++i) {
			auto hit = Pick(Resolve(ids[i]),end,ray,!direct,0);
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

	static void Pose(TESObjectREFR* vehicle, const State* state)
	{
		if (!Profile(vehicle)) return;
		auto node = Node(vehicle);
		if (!node) return;
		const Config* config = ProfileForVehicle(vehicle);
		bool damaged = config && config->hoodDamage;
		float angle = state ? state->angle : 0;
		bool gone = state && damaged && state->gone;
		float c = std::cos(angle), s = std::sin(angle);
		//the authored rear hinge is identity at rest; positive y lifts its negative-x free edge
		const float rotation[9] = {c,0,s, 0,1,0, -s,0,c};
		if (!memcmp(node->LocalRotate().cr,rotation,sizeof(rotation)) && bool(node->m_flags & 1) == gone) return;
		memcpy(node->LocalRotate().cr,rotation,sizeof(rotation));
		node->SetHidden(gone);
		UpdateSceneObject((UInt8*)node);
	}

	void Apply(TESObjectREFR* vehicle) {
		Guard guard;
		if (guard.active && vehicle) Pose(vehicle,Find(vehicle->refID));
	}

	unsigned DamageState(unsigned id) { auto state = Find(id); return !state ? 0 : state->gone ? 2 : state->damage >= BootDamage::kLatchHealth ? 1 : 0; }

	Lid LidState(TESObjectREFR* vehicle)
	{
		if (!Node(vehicle)) return Lid::None;
		auto state = Find(vehicle->refID);
		const Config* config = ProfileForVehicle(vehicle);
		if (state && config && config->hoodDamage && state->damage >= BootDamage::kLatchHealth)
			return state->gone ? Lid::Gone : Lid::Hanging;
		return state && state->open ? Lid::Open : Lid::Shut;
	}

	bool SetOpen(TESObjectREFR* vehicle, bool open)
	{
		Lid lid = LidState(vehicle);
		if (lid != Lid::Shut && lid != Lid::Open) return false;
		auto state = Find(vehicle->refID, open);
		if (!state) return !open;
		state->open = open;
		state->wind = 0;
		state->lastSpeed = 0;
		state->lastLift = 0;
		Log("boot: %08X lid %s by hand", state->id, open ? "lifted" : "shut");
		return true;
	}

	bool Reachable(TESObjectREFR* vehicle)
	{
		Lid lid = LidState(vehicle);
		if (lid == Lid::Hanging || lid == Lid::Gone) return true;
		auto state = lid == Lid::Open ? Find(vehicle->refID) : nullptr;
		return state && state->angle >= BootDamage::kOpenAngle * .6f;
	}

	NiAVObject* LidNode(TESObjectREFR* vehicle, const BootProfiles::Profile** profile)
	{
		auto node = Node(vehicle);
		if (node && profile) *profile = Profile(vehicle);
		return node;
	}

	unsigned TakeSlam()
	{
		unsigned id = s_slammed;
		s_slammed = 0;
		return id;
	}

	unsigned Opened(unsigned* ids, unsigned capacity)
	{
		unsigned count = 0;
		for (const auto& state : s_states)
			if (state.id && count < capacity && (state.open || state.damage >= BootDamage::kLatchHealth)) ids[count++] = state.id;
		return count;
	}

	static void Damage(TESObjectREFR* vehicle, float damage, const char* source)
	{
		if (!Enabled(vehicle) || !std::isfinite(damage) || damage <= 0 || !Node(vehicle)) return;
		auto state = Find(vehicle->refID,true);
		if (!state || state->gone) return;
		if (state->damage < BootDamage::kLatchHealth)
			state->damage = BumperDamage::Add(state->damage,damage,BootDamage::kLatchHealth);
		else {
			if (state->openAge < BootDamage::kLatchGrace) return;
			state->hinge = BumperDamage::Add(state->hinge,damage,BootDamage::kHingeHealth);
		}
		NoteSeenVehicle(state->id);
		Log("boot: %s %08X latch %.1f/%.1f hinge %.1f/%.1f",source,state->id,state->damage,
			BootDamage::kLatchHealth,state->hinge,BootDamage::kHingeHealth);
	}

	void Hit(const BumperContact::Binding& binding, float damage)
	{
		Guard guard;
		if (guard.active) Damage(BumperContacts::ResolveCurrent(binding),damage,"rear contact");
	}

	void ApplyShot(const Shot& shot, bool melee)
	{
		Guard guard;
		if (!guard.active || shot.generation != s_generation) return;
		auto vehicle = Resolve(shot.refID);
		if (vehicle && vehicle->baseForm->refID == shot.baseID
			&& (std::uintptr_t)vehicle->GetRefNiNode() == shot.root) Damage(vehicle,shot.damage,melee ? "melee" : "shot");
	}

	static float Motion(TESObjectREFR* vehicle, NiVector3& velocity, NiVector3& angular)
	{
		UInt8* wrapper = nullptr; NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(vehicle,&wrapper,&root);
		if (!body || !body->pWorld || !root || body->motion.type == hkpMotion::kMotionType_FixedRigid
			|| body->motion.type == hkpMotion::kMotionType_KeyframedRigid) return 0;
		const auto& v = body->motion.linVelocity; const auto& a = body->motion.angVelocity;
		velocity = {v.x,v.y,v.z}; angular = {a.x,a.y,a.z};
		const auto& axes = root->WorldRotate();
		float units = HavokBody::kVelScale*s_hkImpScale;
		return units > 0 && std::isfinite(units)
			? (v.x*axes.cr[0][0]+v.y*axes.cr[1][0]+v.z*axes.cr[2][0])/units : 0;
	}

	static void Tear(TESObjectREFR* vehicle, State& state)
	{
		auto node = Node(vehicle); auto root = vehicle->GetRefNiNode();
		auto profile = Profile(vehicle);
		if (!node || !root || !profile) return;
		unsigned id = state.id, generation = s_generation, base = vehicle->baseForm->refID;
		NiTransform pose = node->m_transformWorld;
		pose.scale = node->m_transformWorld.scale;
		const auto* offset = profile->offset;
		for (unsigned i = 0; i < 3; ++i)
			(&pose.translate.x)[i] += pose.scale*(pose.rotate.cr[i][0]*offset[0]
				+pose.rotate.cr[i][1]*offset[1]+pose.rotate.cr[i][2]*offset[2]);
		NiVector3 velocity(0,0,0), angular(0,0,0);
		float forward = Motion(vehicle,velocity,angular);
		NiMatrix33 axes(root->WorldRotate());
		auto launch = BonnetFlight::ForSpeed(std::fabs(forward));
		//a rear lid must clear behind the tail, even when it breaks off while standing
		launch.forward = -std::fabs(launch.forward);
		float units = HavokBody::kVelScale*s_hkImpScale;
		for (unsigned i = 0; i < 3; ++i) {
			(&velocity.x)[i] += axes.cr[i][0]*launch.forward*units;
			(&angular.x)[i] += axes.cr[i][1]*-launch.tumble+axes.cr[i][0]*BonnetFlight::kRoll;
		}
		velocity.z += launch.up*.7f*units;
		State prior = state;
		state.gone = true;
		Pose(vehicle,&state);
		if (generation != s_generation) return;
		vehicle = Resolve(id);
		if (!vehicle || vehicle->baseForm->refID != base || vehicle->GetRefNiNode() != root) {
			state = prior; state.retry = 2; state.wind = 0;
			Pose(vehicle,&state);
			return;
		}
		bool spawned = BonnetDebris::Spawn(vehicle,profile->propLow,pose,velocity,angular);
		if (generation != s_generation) return;
		if (!spawned) {
			state = prior; state.retry = 2; state.wind = 0;
			Pose(Resolve(id),&state);
		}
		Log("boot: tear %08X %s",id,spawned ? "physical debris" : "deferred");
	}

	void Update(float dt)
	{
		Guard guard;
		if (!guard.active || !std::isfinite(dt) || dt <= 0) return;
		if (dt > .1f) dt = .1f;
		unsigned generation = s_generation;
		for (auto& id : s_restore) {
			unsigned saved = id; id = 0;
			if (saved) Pose(Resolve(saved),Find(saved));
			if (generation != s_generation) return;
		}
		for (auto& state : s_states) {
			if (!state.id) continue;
			bool broken = state.damage >= BootDamage::kLatchHealth;
			if (!broken && !state.open && state.angle == 0) continue;
			auto vehicle = Resolve(state.id);
			if (!vehicle) continue;
			const Config* config = broken ? ProfileForVehicle(vehicle) : nullptr;
			if (!broken || !config || !config->hoodDamage) {
				if (!state.open && state.angle == 0) continue;
				NiVector3 velocity(0, 0, 0), angular(0, 0, 0);
				float speed = std::fabs(Motion(vehicle, velocity, angular)) / 70;
				float units = HavokBody::kVelScale * s_hkImpScale;
				float lift = units > 0 && std::isfinite(units) ? velocity.z / units / 70 : 0;
				if (!std::isfinite(speed)) speed = 0;
				if (!std::isfinite(lift)) lift = 0;
				state.wind = state.open ? BootDamage::Wind(state.wind, speed, dt) : 0;
				bool slams = state.open && (BootDamage::Slams(state.lastSpeed, speed, state.lastLift, lift, dt) || state.wind >= BootDamage::kSlamWind);
				if (slams) {
					state.open = false;
					state.wind = 0;
					s_slammed = state.id;
					Log("boot: %08X lid slams shut, speed %.1f from %.1f, lift %.2f from %.2f", state.id, speed,
						state.lastSpeed, lift, state.lastLift);
				}
				state.lastSpeed = speed;
				state.lastLift = lift;
				state.phase = std::fmod(state.phase + dt * (6 + std::fmin(speed, 80.f) * .8f), 6.28318531f);
				float next = state.open ? BootDamage::Advance(state.angle, BootDamage::kLatchHealth, dt, speed, state.phase)
										: BootDamage::Shut(state.angle, dt);
				bool shut = !state.open && next == 0;
				if (next != state.angle) {
					state.angle = next;
					Pose(vehicle, &state);
					if (generation != s_generation) return;
				}
				if (shut && state.damage <= 0) state = {};
				continue;
			}
			if (state.gone || !Enabled(vehicle)) continue;
			state.openAge = std::fmin(state.openAge+dt,BootDamage::kLatchGrace);
			state.retry = std::fmax(0,state.retry-dt);
			NiVector3 velocity(0,0,0), angular(0,0,0);
			float speed = std::fabs(Motion(vehicle,velocity,angular))/70;
			if (!std::isfinite(speed)) speed = 0;
			state.phase = std::fmod(state.phase+dt*(6+std::fmin(speed,80.f)*.8f),6.28318531f);
			state.wind = BootDamage::Wind(state.wind,speed,dt);
			if (state.retry == 0 && (state.hinge >= BootDamage::kHingeHealth || state.wind >= BootDamage::kWindDuration)) {
				Tear(vehicle,state);
				if (generation != s_generation) return;
				continue;
			}
			float next = BootDamage::Advance(state.angle,state.damage,dt,speed,state.phase);
			if (next == state.angle) continue;
			state.angle = next;
			Pose(vehicle,&state);
			if (generation != s_generation) return;
		}
	}

	void Forget(unsigned id)
	{
		++s_generation;
		if (auto state = Find(id)) *state = {};
		for (auto& saved : s_restore) if (saved == id) saved = 0;
	}

	void Repair(TESObjectREFR* vehicle)
	{
		if (!vehicle) return;
		Forget(vehicle->refID);
		Apply(vehicle);
	}

	void Reset()
	{
		++s_generation;
		for (unsigned i = 0; i < kCapacity; ++i) {
			if (s_states[i].id) s_restore[i] = s_states[i].id;
			s_states[i] = {};
		}
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('DRVK',2)) return;
		unsigned count = 0;
		for (const auto& state : s_states) if (state.id) ++count;
		ser->WriteRecord32(count);
		for (const auto& state : s_states) if (state.id) {
			ser->WriteRecord32(state.id);ser->WriteRecordData(&state.damage,sizeof(float));
			ser->WriteRecordData(&state.hinge,sizeof(float));ser->WriteRecord32(state.gone ? 1 : 0);
		}
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if ((version != 1 && version != 2) || length < sizeof(UInt32)) return;
		unsigned count = ser->ReadRecord32();
		unsigned size = version == 1 ? 8 : 16;
		if (count > kCapacity || length != sizeof(UInt32) + count*size) return;
		for (unsigned i = 0; i < count; ++i) {
			unsigned saved = ser->ReadRecord32(); UInt32 id = 0; float damage = 0;
			if (ser->ReadRecordData(&damage,sizeof(damage)) != sizeof(damage)) return;
			float hinge = 0; unsigned gone = 0;
			if (version == 2) {
				if (ser->ReadRecordData(&hinge,sizeof(hinge)) != sizeof(hinge)) return;
				gone = ser->ReadRecord32();
			}
			if (!std::isfinite(hinge) || hinge < 0 || gone > 1 || (gone && damage < BootDamage::kLatchHealth)) continue;
			if (!ser->ResolveRefID(saved,&id) || !id || !std::isfinite(damage) || damage <= 0) continue;
			if (unsigned migrated = OneBody::MigratedHullFor(id)) id = migrated;
			auto state = Find(id,true);
			if (!state) continue;
			*state = {}; state->id = id;
			state->damage = BumperDamage::Add(0,damage,BootDamage::kLatchHealth);
			state->hinge = state->damage >= BootDamage::kLatchHealth ? BumperDamage::Add(0,hinge,BootDamage::kHingeHealth) : 0;
			state->gone = gone != 0;
			state->openAge = BootDamage::kLatchGrace;
			state->angle = state->damage >= BootDamage::kLatchHealth ? BootDamage::kOpenAngle : 0;
			NoteSeenVehicle(id);
		}
	}
}
