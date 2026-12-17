#ifndef BUMPER_CONTACTS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/Log.h"
#include "internal/HavokContactEvent.h"
#endif
#include "dynamics/VehiclePresentation.h"
#include "dynamics/BumperContact.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/RoadsideContact.h"
#include "dynamics/HullStrike.h"
#include "BumperContacts.h"
#include "BodyDeformation.h"
#include "PlaneDamage.h"
#include "Plane.h"
#include "RoadsideFx.h"
#include "RoadsideSigns.h"
#include "Bumpers.h"
#include "BumperDamage.h"
#include "DoorCrash.h"
#include "Boots.h"
#include "BootDamage.h"
#include "RearLights.h"
#include "RearLightDamage.h"
#include "VehicleAddonParts.h"
#ifndef BUMPER_CONTACTS_TEST
#include "VehicleProfiles.h"
#endif

namespace Drivables::BumperContacts
{
	static BumperContact::Mailbox s_mail;
	static RoadsideContact::Queue s_props;
	static HullStrike::Queue s_strikes, s_foreign;
	static unsigned s_propReportTick = 0;
	static BumperContact::Episodes s_episodes;
	static BumperContact::Episodes s_doorEpisodes;
	static BumperContact::Episodes s_bootEpisodes;
	static BumperContact::ImpactReports s_impactReports;
	static bool s_live = false, s_updating = false;
	static unsigned s_reports = 0;
	constexpr UInt8 kEntityCollision = 1;
	static bool HasContactParts(unsigned profile) {
		return VehicleAddonParts::FindBumperProfile(profile) || VehicleAddonParts::FindRearLightProfile(profile)
			|| VehicleAddonParts::FindBootProfile(profile) || VehicleAddonParts::FindDoorProfile(profile);
	}
	static bool HasContactDamage(unsigned profile) {
		return HasContactParts(profile) || BodyDeformation::Supports(profile);
	}

	void Bind(TESObjectREFR* vehicle)
	{
		if (!s_live || !vehicle || !OneBody::IsHull(vehicle->refID)) return;
		RoadsideFx::Warm();
		BumperContact::Binding b;
		b.refID = vehicle->refID;
		UInt8* wrapper = nullptr; NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(vehicle, &wrapper, &root);
		if (body && body->pWorld && root && vehicle->baseForm && vehicle->parentCell
			&& !vehicle->IsDeleted() && !vehicle->GetDisabled()) {
			b.body = (std::uintptr_t)body; b.world = (std::uintptr_t)body->pWorld;
			b.root = (std::uintptr_t)root; b.baseID = vehicle->baseForm->refID;
			b.profile = OneBody::ProfileFormForRef(vehicle);
			b.scale = root->m_transformWorld.scale;
			if (!std::isfinite(b.scale) || b.scale < .01f || b.scale > 100) b.body = 0;
			b.shape = (std::uintptr_t)body->cdBody.shape;
			if (b.body && b.shape) {
				hkTransform identity;
				std::memset(&identity, 0, sizeof(identity));
				for (unsigned i = 0; i < 3; ++i) identity.rotation.cr[i][i] = 1;
				hkDiagonal bounds;
				body->cdBody.shape->GetSpaceDiagonal(&identity, 0, &bounds);
				b.height[0] = bounds.pt0.z * kGameUnitsPerHavok / b.scale;
				b.height[1] = bounds.pt1.z * kGameUnitsPerHavok / b.scale;
				b.length[0] = bounds.pt0.x * kGameUnitsPerHavok / b.scale;
				b.length[1] = bounds.pt1.x * kGameUnitsPerHavok / b.scale;
			}
		}
		if (!s_mail.Bind(b) && ++s_reports <= 16) Log("bumper contact: body registry full %08X", b.refID);
		if (b.body && BodyDeformation::Supports(b.profile)) BodyDeformation::Rebind(vehicle);
		if (b.body && PlaneDamagePolicy::Supports(BuiltinVehicleLow(b.profile))) PlaneDamage::Track(b.refID);
	}

	void Forget(unsigned id) { s_mail.Forget(id); s_impactReports.Forget(id); }
	HullStrike::Queue& Strikes() { return s_strikes; }
	HullStrike::Queue& ForeignHits() { return s_foreign; }
	void Reset()
	{
		s_mail.Reset();
		s_props.Reset();
		s_strikes.Reset();
		s_foreign.Reset();
		s_episodes.Reset();
		s_doorEpisodes.Reset();
		s_bootEpisodes.Reset();
		s_impactReports.Reset();
	}

	static void CaptureOwners(float separatingVelocity, hkpRigidBody* a, hkpRigidBody* b,
		TESObjectREFR* ownerA, TESObjectREFR* ownerB)
	{
		constexpr float minimum = BumperContact::kImpactReportMinSpeed * HavokBody::kVelScale * 70.0f * 1.5f;
		if (!s_live || !std::isfinite(separatingVelocity) || std::fabs(separatingVelocity) < minimum
			|| !a || !b || a == b || !a->pWorld || a->pWorld != b->pWorld
			|| ((a->layerType & 0x7F) != ContactFilter::kLayerDeadBiped
				&& (b->layerType & 0x7F) != ContactFilter::kLayerDeadBiped)) return;
		BumperContact::Owners owners;
		owners.body[0] = (std::uintptr_t)a; owners.body[1] = (std::uintptr_t)b;
		if (!s_mail.Snapshot(owners.body[0], owners.body[1], owners.vehicle)) return;
		hkpRigidBody* bodies[] = {a, b};
		TESObjectREFR* refs[] = {ownerA, ownerB};
		for (unsigned side = 0; side < 2; ++side) {
			if (owners.vehicle[side].refID
				&& owners.vehicle[side].world != (std::uintptr_t)bodies[side]->pWorld) return;
			owners.layer[side] = bodies[side]->layerType & 0x7F;
			owners.group[side] = bodies[side]->group;
			if (!refs[side]) continue;
			//fnv resolved these references for its own callback; retain only values before chaining it
			owners.refID[side] = refs[side]->refID;
			owners.baseID[side] = refs[side]->baseForm ? refs[side]->baseForm->refID : 0;
			owners.formType[side] = refs[side]->typeID;
			owners.flags[side] = refs[side]->flags;
			for (unsigned axis = 0; axis < 3; ++axis)
				owners.position[side][axis] = (&refs[side]->position.x)[axis];
		}
		owners.separatingVelocity = separatingVelocity;
		owners.tick = GetTickCount();
		s_mail.PushOwners(owners);
	}

	static void Capture(const HavokContact::Event* event)
	{
		if (!s_live || !event || !event->point || !event->properties || !event->separatingVelocity
			|| (event->properties->flags & HavokContact::Properties::kDisabled)
			|| event->type > HavokContact::Event::kManifold) return;
		float closing = -*event->separatingVelocity;
		//the main-thread publication uses this same velocity unit, with a calibrated 1.5..2.5 multiplier
		constexpr float minimum = BumperDamage::kSafeCrashSpeed * HavokBody::kVelScale * 70.0f * 1.5f;
		constexpr float propMinimum = RoadsideContact::kMinSpeed * HavokBody::kVelScale * 70.0f * 1.5f;
		if (!std::isfinite(closing) || closing <= propMinimum) return;
		auto a = event->body[0], b = event->body[1];
		if (!a || !b || a == b || !a->pWorld || a->pWorld != b->pWorld
			|| a->collisionType != kEntityCollision || b->collisionType != kEntityCollision
			|| (a->layerType & 0x7F) == LAYER_BIPED || (b->layerType & 0x7F) == LAYER_BIPED) return;
		if (closing <= minimum && std::fabs(event->point->normal[2]) > .85f) return;
		BumperContact::Contact c;
		c.body[0] = (std::uintptr_t)a; c.body[1] = (std::uintptr_t)b;
		if (!s_mail.Snapshot(c.body[0], c.body[1], c.vehicle)) return;
		const auto& point = *event->point;
		for (unsigned i = 0; i < 3; ++i)
			if (!std::isfinite(point.position[i]) || !std::isfinite(point.normal[i])) return;
		float normalLength = point.normal[0]*point.normal[0] + point.normal[1]*point.normal[1] + point.normal[2]*point.normal[2];
		if (normalLength < .9f || normalLength > 1.1f || !std::isfinite(point.normal[3])
			|| std::fabs(point.normal[3]) > 20) return;
		for (unsigned i = 0; i < 3; ++i) c.world[i] = point.position[i] * kGameUnitsPerHavok;
		std::memcpy(c.normal, point.normal, sizeof(c.normal));
		c.separation = point.normal[3] * kGameUnitsPerHavok;
		for (unsigned side = 0; side < 2; ++side) {
			auto body = event->body[side];
			c.layer[side] = body->layerType & 0x7F;
			c.group[side] = body->group;
			c.motion[side] = body->motion.type;
			c.inverseMass[side] = body->motion.bodyMassInv;
			for (unsigned i = 0; i < 3; ++i) {
				c.linear[side][i] = (&body->motion.linVelocity.x)[i];
				c.angular[side][i] = (&body->motion.angVelocity.x)[i];
				c.inverseInertia[side][i] = (&body->motion.inertia.x)[i];
				c.position[side][i] = (&body->motion.motionState.transform.translation.x)[i] * kGameUnitsPerHavok;
			}
			const auto& binding = c.vehicle[side];
			if (!binding.refID) continue;
			if ((std::uintptr_t)body->pWorld != binding.world) return;
			const auto& transform = body->motion.motionState.transform;
			hkVector4 delta(point.position[0] - transform.translation.x,
				point.position[1] - transform.translation.y, point.position[2] - transform.translation.z, 0);
			hkVector4 normal(point.normal[0], point.normal[1], point.normal[2], 0), local;
			//havok stores columns; the sdk's MultiplyVector takes their dot products
			local.SetPS(transform.rotation.MultiplyVector(delta.PS()));
			normal.SetPS(transform.rotation.MultiplyVector(normal.PS()));
			for (unsigned i = 0; i < 3; ++i) {
				c.local[side][i] = (&local.x)[i] * kGameUnitsPerHavok / binding.scale;
				c.outward[side][i] = (&normal.x)[i] * (side ? 1 : -1);
			}
			auto other = event->body[1-side];
			//only the bounded fleet hulls use expanded crash zones; arbitrary world shapes keep point admission
			if (HasContactParts(binding.profile) && HasContactParts(c.vehicle[1-side].profile)
				&& other->cdBody.shape && (std::uintptr_t)other->cdBody.shape == c.vehicle[1-side].shape) {
				const auto& otherTransform = other->motion.motionState.transform;
				hkTransform relative;
				for (unsigned i = 0; i < 3; ++i) {
					hkVector4 column(otherTransform.rotation.cr[i][0], otherTransform.rotation.cr[i][1],
						otherTransform.rotation.cr[i][2], 0);
					column.SetPS(transform.rotation.MultiplyVector(column.PS()));
					std::memcpy(relative.rotation.cr[i], &column, sizeof(column));
				}
				hkVector4 offset(otherTransform.translation.x - transform.translation.x,
					otherTransform.translation.y - transform.translation.y,
					otherTransform.translation.z - transform.translation.z, 0);
				relative.translation.SetPS(transform.rotation.MultiplyVector(offset.PS()));
				hkDiagonal bounds;
				other->cdBody.shape->GetSpaceDiagonal(&relative, 0, &bounds);
				auto& overlap = c.overlap[side];
				for (unsigned i = 0; i < 3; ++i) {
					overlap.minimum[i] = (&bounds.pt0.x)[i] * kGameUnitsPerHavok / binding.scale;
					overlap.maximum[i] = (&bounds.pt1.x)[i] * kGameUnitsPerHavok / binding.scale;
				}
				overlap.height[0] = binding.height[0]; overlap.height[1] = binding.height[1];
				overlap.valid = true;
			}
		}
		c.closing = closing; c.tick = GetTickCount(); c.type = event->type;
		for (unsigned side = 0; side < 2; ++side) {
			if (c.vehicle[1-side].refID || !RoadsideContact::EndContact(
				c.vehicle[side], c.local[side], c.outward[side])) continue;
			auto other = event->body[1-side];
			if (!other->cdBody.shape) continue;
			RoadsideContact::Hit hit;
			hit.vehicle = c.vehicle[side]; hit.other = c.body[1-side];
			hit.shape = (std::uintptr_t)other->cdBody.shape; hit.group = other->group;
			hit.tick = c.tick;
			hit.closing = closing;
			hit.inverseMass = c.inverseMass[side];
			for (unsigned i = 0; i < 3; ++i) {
				hit.point[i] = c.world[i];
				hit.outward[i] = point.normal[i] * (side ? 1 : -1);
				hit.linear[i] = c.linear[side][i];
			}
			s_props.Push(hit);
		}
		for (unsigned side = 0; side < 2; ++side) {
			if (!c.vehicle[side].refID) continue;
			HullStrike::Strike strike;
			strike.vehicle = c.vehicle[side];
			strike.tick = c.tick;
			strike.closing = closing;
			//a prop or hull that can move takes its share through the solver, outside a wall's allowance
			if (c.vehicle[1 - side].refID || c.motion[1 - side] != hkpMotion::kMotionType_FixedRigid) {
				if (closing > minimum) s_foreign.Push(strike);
				continue;
			}
			const auto& rotation = event->body[side]->motion.motionState.transform.rotation;
			float up[3] = {rotation.cr[2][0], rotation.cr[2][1], rotation.cr[2][2]};
			if (!HullStrike::Upright(up)) continue;
			for (unsigned i = 0; i < 3; ++i) strike.angular[i] = c.angular[side][i];
			strike.rise = c.linear[side][2];
			s_strikes.Push(strike);
		}
		//gentle plant hits have their own bounded queue; do not crowd out fleet damage
		if (closing > minimum
			&& (HasContactDamage(c.vehicle[0].profile) || HasContactDamage(c.vehicle[1].profile))) s_mail.Push(c);
	}

#ifndef BUMPER_CONTACTS_TEST
	using Dispatch = void(__cdecl*)(hkpRigidBody*, HavokContact::Event*);
	using OwnerDispatch = void(__thiscall*)(void*, float, hkpRigidBody*, hkpRigidBody*, TESObjectREFR*, TESObjectREFR*);
	static CallDetour s_dispatch[5];
	static Dispatch s_original[4] = {};
	static OwnerDispatch s_ownerOriginal = nullptr;

	static void __fastcall OwnersHook(void* listener, void*, float velocity,
		hkpRigidBody* a, hkpRigidBody* b, TESObjectREFR* ownerA, TESObjectREFR* ownerB)
	{
		CaptureOwners(velocity, a, b, ownerA, ownerB);
		s_ownerOriginal(listener, velocity, a, b, ownerA, ownerB);
	}

	template<unsigned Site> static void __cdecl DispatchHook(hkpRigidBody* body, HavokContact::Event* event)
	{
		s_original[Site](body, event);
		if (!event || event->source != (Site & 1)) return;
		//the engine dispatches a then b; observe only after the last entity's listeners
		if (!(Site & 1) && event->body[1]
			&& ((HavokContact::EntityListeners*)event->body[1])->count) return;
		Capture(event);
	}

	void InitHooks()
	{
		if (s_live) return;
		const UInt32 sites[] = {0xD92A7A, 0xD92A9E, 0xCFCDF8, 0xCFCE1A, 0x623FF1};
		const UInt32 hooks[] = {(UInt32)DispatchHook<0>, (UInt32)DispatchHook<1>,
			(UInt32)DispatchHook<2>, (UInt32)DispatchHook<3>, (UInt32)OwnersHook};
		for (unsigned i = 0; i < 5; ++i) if (*(UInt8*)sites[i] != 0xE8) {
			Log("bumper contact: site %08X is not a call, hooks disabled", sites[i]); return;
		}
		for (unsigned i = 0; i < 5; ++i) {
			if (!s_dispatch[i].ReplaceCall(sites[i], (UInt32)hooks[i])) {
				//startup is single-threaded; restore only the calls installed by this attempt
				for (unsigned j = 0; j < i; ++j) WriteRelCall(sites[j], s_dispatch[j].GetOverwrittenAddr());
				Log("bumper contact: install failed at %08X", sites[i]); return;
			}
			if (i < 4) s_original[i] = (Dispatch)s_dispatch[i].GetOverwrittenAddr();
			else s_ownerOriginal = (OwnerDispatch)s_dispatch[i].GetOverwrittenAddr();
		}
		s_live = true;
		Log("bumper contact: native manifold/toi and resolved-owner observers ready");
	}
#endif

	static TESObjectREFR* Resolve(const BumperContact::Binding& binding)
	{
		TESForm* form = binding.refID ? LookupForm(binding.refID) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		if (!ref->baseForm || ref->baseForm->refID != binding.baseID || !ref->parentCell
			|| ref->IsDeleted() || ref->GetDisabled() || !OneBody::IsHull(binding.refID)
			|| OneBody::ProfileFormForRef(ref) != binding.profile) return nullptr;
		UInt8* wrapper = nullptr; NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(ref, &wrapper, &root);
		return body && (std::uintptr_t)body == binding.body && (std::uintptr_t)root == binding.root
			&& (std::uintptr_t)body->cdBody.shape == binding.shape
			&& (std::uintptr_t)body->pWorld == binding.world && root->m_transformWorld.scale == binding.scale ? ref : nullptr;
	}

	TESObjectREFR* ResolveCurrent(const BumperContact::Binding& binding)
	{
		BumperContact::Contact check;
		check.vehicle[0] = binding;
		return s_mail.Valid(check) ? Resolve(binding) : nullptr;
	}

	static void ReportOwners(unsigned now)
	{
		BumperContact::Owners pending[BumperContact::kPending];
		unsigned count = s_mail.DrainOwners(pending);
		for (unsigned i = 0; i < count; ++i) {
			const auto& owners = pending[i];
			if (now - owners.tick > BumperContact::kMaxAgeMs || !s_mail.Valid(owners)) continue;
			Log("hk contact owners: tick %u fleet %08X/%08X body %p/%p separating hk %.3f",
				owners.tick,owners.vehicle[0].refID,owners.vehicle[1].refID,
				(void*)owners.body[0],(void*)owners.body[1],owners.separatingVelocity);
			for (unsigned side = 0; side < 2; ++side)
				Log("hk contact owner: tick %u side %u body %p layer %u group %04X ref %08X base %08X type %u flags %08X pos %.1f/%.1f/%.1f",
					owners.tick,side,(void*)owners.body[side],owners.layer[side],owners.group[side],
					owners.refID[side],owners.baseID[side],owners.formType[side],owners.flags[side],
					owners.position[side][0],owners.position[side][1],owners.position[side][2]);
		}
	}

	//the solver already stopped the hull, a prop that gave way hands back the closing speed its work did not take
	static float KeepPropSpeed(const RoadsideContact::Hit& hit, float energy, float workKJ, float units)
	{
		auto vehicle = ResolveCurrent(hit.vehicle);
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = vehicle ? (hkpRigidBody*)HkResolveBody(vehicle, &wrapper, &root) : nullptr;
		if (!body || (std::uintptr_t)body != hit.vehicle.body) return 0;
		float before = 0, current = 0;
		for (unsigned i = 0; i < 3; ++i) {
			before += hit.linear[i] * hit.outward[i];
			current += (&body->motion.linVelocity.x)[i] * hit.outward[i];
		}
		if (before > hit.closing) before = hit.closing;
		float change = RoadsideContact::GiveBack(before, current, RoadsideContact::Retain(energy, workKJ)) / units;
		if (!(change > 0)) return 0;
		HkApplySpeedChange(wrapper, hit.inverseMass, hit.outward[0] * change, hit.outward[1] * change, hit.outward[2] * change);
		return change;
	}

	static void BreakContactProps(unsigned now, float units)
	{
		RoadsideContact::Hit pending[RoadsideContact::kPending];
		unsigned count = s_props.Drain(pending);
		for (unsigned i = 0; i < count; ++i) {
			const auto& hit = pending[i];
			if (now - hit.tick > RoadsideContact::kMaxAgeMs) continue;
			auto vehicle = ResolveCurrent(hit.vehicle);
			auto config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
			if (!config || !std::isfinite(config->mass) || config->mass <= 0) continue;
			float speed = hit.closing / units;
			float energy = .0005f * config->mass * speed * speed;
			if (!std::isfinite(energy) || speed < RoadsideContact::kMinSpeed) continue;
			UInt32 filter = VehicleFilterInfo(vehicle, 37);
			const char* reason = "query-miss";
			UInt32 refID = 0, recoveredBase = 0;
			float need = -1, work = 0, back = 0;
			bool accepted = false;
			for (unsigned reverse = 0; reverse < 2; ++reverse) {
				float from[3], to[3];
				for (unsigned axis = 0; axis < 3; ++axis) {
					float reach = hit.outward[axis] * RoadsideContact::kQueryHalfLength * (reverse ? -1 : 1);
					from[axis] = hit.point[axis] - reach;
					to[axis] = hit.point[axis] + reach;
				}
				float fraction = 1;
				UInt32 actor = 0;
				TESObjectREFR* owner = nullptr;
				UInt8* queried = nullptr;
				if (!ProbeRay(from[0],from[1],from[2],to[0],to[1],to[2],filter,
					&fraction,&actor,&owner,nullptr,&queried,nullptr,false)) continue;
				if ((std::uintptr_t)queried != hit.other) { reason = "different-body"; continue; }
				//only dereference the live query result, never the queued body's address
				auto body = (hkpRigidBody*)queried;
				if ((std::uintptr_t)body->pWorld != hit.vehicle.world
					|| (std::uintptr_t)body->cdBody.shape != hit.shape || body->group != hit.group
					|| actor || !owner || owner->typeID != kFormType_TESObjectREFR
					|| owner->refID == hit.vehicle.refID || !owner->parentCell
					|| owner->IsDeleted() || owner->GetDisabled()) { reason = "invalid-owner-or-body"; break; }
				refID = owner->refID;
				RoadsideFx::Impact impact{{hit.point[0],hit.point[1],hit.point[2]},
					{hit.outward[0],hit.outward[1],hit.outward[2]},speed};
				auto result = DestroyRoadsideProp(owner, energy, &impact);
				accepted = result.accepted;
				work = result.workKJ;
				need = result.spec ? result.spec->breakEnergyKJ : -1;
				if (result.broke) reason = "broke";
				else if (accepted) reason = "accepted-pending";
				else if (!result.spec) reason = "unlisted-or-pending";
				else reason = energy < need ? "below-threshold" : "rejected";
				break;
			}
			if (!refID) {
				//thin sign plates can generate a skin contact which neither surface ray intersects.
				auto owner = RoadsideSigns::ResolveContact(hit.other, hit.shape, hit.vehicle.world,
					hit.group, hit.point);
				if (owner) {
					refID = owner->refID;
					recoveredBase = owner->baseForm ? owner->baseForm->refID : 0;
					RoadsideFx::Impact impact{{hit.point[0],hit.point[1],hit.point[2]},
						{hit.outward[0],hit.outward[1],hit.outward[2]},speed};
					auto result = DestroyRoadsideProp(owner, energy, &impact);
					accepted = result.accepted;
					work = result.workKJ;
					need = result.spec ? result.spec->breakEnergyKJ : -1;
					if (result.broke) reason = "body-match-broke";
					else if (accepted) reason = "body-match-accepted";
					else reason = need > energy ? "body-match-low-energy" : "body-match-pending-or-rejected";
				}
			}
			if (accepted) back = KeepPropSpeed(hit, energy, work, units);
			if (accepted || now - s_propReportTick >= 500) {
				s_propReportTick = now;
				if (recoveredBase) Log("prop body recovery: ref %08X base %08X %s energy %.3f need %.3f",
					refID,recoveredBase,reason,energy,need);
				Log("prop contact: veh %08X ref %08X %s closing %.3f energy %.3f need %.3f back %.3f age %u point %.1f/%.1f/%.1f",
					hit.vehicle.refID, refID, reason, speed, energy, need, back, now - hit.tick, hit.point[0], hit.point[1], hit.point[2]);
			}
		}
	}

	void Update()
	{
		if (!s_live || s_updating) return;
		s_updating = true;
		struct Guard { ~Guard() { s_updating = false; } } guard;
		BumperContact::Contact pending[BumperContact::kPending];
		unsigned count = s_mail.Drain(pending), now = GetTickCount();
		ReportOwners(now);
		float units = HavokBody::kVelScale * 70.0f * s_hkImpScale;
		if (!std::isfinite(units) || units <= 0) return;
		BreakContactProps(now, units);
		for (unsigned i = 0; i < count; ++i) {
			const auto& c = pending[i];
			if (now - c.tick > BumperContact::kMaxAgeMs || !s_mail.Valid(c)) continue;
			TESObjectREFR* refs[2] = {Resolve(c.vehicle[0]), Resolve(c.vehicle[1])};
			if ((c.vehicle[0].refID && !refs[0]) || (c.vehicle[1].refID && !refs[1])) continue;
			float speed = c.closing / units;
			if (s_impactReports.Admit(c, speed)) {
				Log("hk impact: tick %u pair %08X/%08X body %p/%p type %u closing %.2f point %.1f/%.1f/%.1f normal %.3f/%.3f/%.3f separation gu %.3f",
					c.tick,c.vehicle[0].refID,c.vehicle[1].refID,(void*)c.body[0],(void*)c.body[1],c.type,speed,
					c.world[0],c.world[1],c.world[2],c.normal[0],c.normal[1],c.normal[2],c.separation);
				for (unsigned side = 0; side < 2; ++side) {
					Log("hk impact body: tick %u side %u body %p layer %u group %04X motion %u pos %.1f/%.1f/%.1f linear hk %.3f/%.3f/%.3f angular %.3f/%.3f/%.3f",
						c.tick,side,(void*)c.body[side],c.layer[side],c.group[side],c.motion[side],
						c.position[side][0],c.position[side][1],c.position[side][2],
						c.linear[side][0],c.linear[side][1],c.linear[side][2],
						c.angular[side][0],c.angular[side][1],c.angular[side][2]);
					Log("hk impact mass: tick %u side %u body %p inverseMass %.9g inverseInertia %.9g/%.9g/%.9g",
						c.tick,side,(void*)c.body[side],c.inverseMass[side],
						c.inverseInertia[side][0],c.inverseInertia[side][1],c.inverseInertia[side][2]);
				}
			}
			Bumpers::Shot hits[2];
			RearLights::Shot rearLamps[2];
			int doors[2];
			float doorDamage[2] = {};
			float bootDamage[2] = {};
			for (unsigned side = 0; side < 2; ++side) {
				BodyDeformation::QueueContact(c,side,speed);
				if (BuiltinVehicleLow(c.vehicle[side].profile)) PlaneDamage::QueueContact(c,side,speed);
				if (PlaneDamagePolicy::Supports(BuiltinVehicleLow(c.vehicle[side].profile)))
					Plane::ReportContact(c.vehicle[side].refID,c.body[side],speed);
				rearLamps[side] = RearLights::CaptureCrash(refs[side],RearLightDamage::CrashMask(
					VehicleAddonParts::FindRearLightProfile(c.vehicle[side].profile),c.local[side],c.outward[side],speed,&c.overlap[side]));
				hits[side] = Bumpers::CaptureCrash(refs[side], c.local[side], c.outward[side], speed, &c.overlap[side]);
				if (hits[side].refID) hits[side].damage = s_episodes.Delta(c, side, hits[side].side, hits[side].damage);
				const unsigned form = c.vehicle[side].profile;
				const auto* doorProfile = VehiclePresentation::BaseLow(BuiltinVehicleLow(form)) == DoorCrash::kHighwayman
						|| VehicleAddonParts::DoorProp(form, 0) || VehicleAddonParts::DoorProp(form, 1)
					? VehicleAddonParts::FindDoorProfile(form)
					: nullptr;
				doors[side] = DoorCrash::Side(doorProfile, c.local[side], c.outward[side], &c.overlap[side]);
				if (doors[side] >= 0) doorDamage[side] = s_doorEpisodes.Delta(c, side,
					doors[side], BumperDamage::CrashDamage(speed));
				bootDamage[side] = s_bootEpisodes.Delta(c,side,0,
					BootDamage::CrashDamage(VehicleAddonParts::FindBootProfile(form),VehicleAddonParts::FindBumperProfile(form),
						c.local[side],c.outward[side],speed,&c.overlap[side]));
			}
			if (++s_reports <= 80 || s_reports % 100 == 0)
				Log("bumper contact: pair %08X/%08X type %u closing %.2f world %.1f/%.1f/%.1f localA %.1f/%.1f/%.1f localB %.1f/%.1f/%.1f part %u/%u damage %.1f/%.1f zone %u/%u otherZ %.1f..%.1f/%.1f..%.1f",
					c.vehicle[0].refID, c.vehicle[1].refID, c.type, speed, c.world[0], c.world[1], c.world[2],
					c.local[0][0], c.local[0][1], c.local[0][2], c.local[1][0], c.local[1][1], c.local[1][2],
					hits[0].refID ? hits[0].side : 2, hits[1].refID ? hits[1].side : 2, hits[0].damage, hits[1].damage,
					c.overlap[0].valid, c.overlap[1].valid, c.overlap[0].minimum[2], c.overlap[0].maximum[2],
					c.overlap[1].minimum[2], c.overlap[1].maximum[2]);
			//both sides are captured before the first detach can publish or reenter
			for (unsigned side = 0; side < 2; ++side)
				if (hits[side].refID && hits[side].damage > 0 && s_mail.Valid(c) && Resolve(c.vehicle[side]))
					Bumpers::ApplyContact(hits[side]);
			for (unsigned side = 0; side < 2; ++side)
				if (doors[side] >= 0 && doorDamage[side] > 0 && s_mail.Valid(c))
					DoorCrash::Apply(c.vehicle[side], doors[side], doorDamage[side]);
			for (unsigned side = 0; side < 2; ++side)
				if (bootDamage[side] > 0 && s_mail.Valid(c)) Boots::Hit(c.vehicle[side],bootDamage[side]);
			for (unsigned side = 0; side < 2; ++side)
				if (rearLamps[side].refID && s_mail.Valid(c) && Resolve(c.vehicle[side]))
					RearLights::ApplyShot(rearLamps[side],"rear contact");
		}
		unsigned dropped = s_mail.TakeDropped();
		if (dropped && ++s_reports <= 80) Log("bumper contact: dropped %u busy/full observations", dropped);
	}
}
