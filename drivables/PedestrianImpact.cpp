#ifndef PEDESTRIAN_IMPACT_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HoodDamageRuntime.h"
#include "drivables/HavokPhysics.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/VehicleCombat.h"
#include "drivables/RideApi.h"
#include "drivables/OneBody.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "internal/RagdollSpring.h"
#include "src/RideImpact.h"
#include "drivables/HungParts.h"
#endif
#include "dynamics/VehiclePresentation.h"
#include "dynamics/PedestrianContact.h"
#include "dynamics/PedestrianRoll.h"
#include "drivables/PedestrianImpact.h"
#include <cmath>

namespace Drivables::PedestrianImpact
{
	using namespace PedestrianContact;
	constexpr float kWaitForContact = 0.6f;
	constexpr float kSnagAcceleration = 360.0f;
	//a body caught on fitted spikes is held hard and carried until the car stops or it is torn off
	constexpr float kImpaleAcceleration = 1800.0f;
	constexpr float kImpaleStretch = 110.0f;
	constexpr float kImpaleSeconds = 20.0f;
	constexpr float kImpaleShedSpeed = 40.0f;
	constexpr unsigned kMaxReports = 400;
	constexpr unsigned kTraceCount = 3;
	constexpr unsigned kRandomSteps = 10000;
	constexpr float kTraceTimes[kTraceCount] = { 0.25f, 1.0f, 2.0f };
	static const char* const kBoneNames[kBones] = { "Bip01 Spine2", "Bip01 Spine1", "Bip01 Spine", "Bip01 Pelvis",
		"Bip01 L Calf", "Bip01 R Calf", "Bip01 L Forearm", "Bip01 R Forearm" };
	constexpr unsigned kUpperTorsoBones = 3;
	struct Entry
	{
		unsigned ticket = 0, vehicleID = 0, hullID = 0, hullBase = 0, actorID = 0, actorBase = 0;
		std::uintptr_t actorRoot = 0, hullRoot = 0, hullBody = 0, world = 0;
		Binding binding;
		bool contacted = false, observing = false, assisted = false, impaled = false;
		unsigned bone = 0;
		std::uintptr_t boneBody = 0;
		const PedestrianBonnet::Profile* bonnetProfile = nullptr;
		unsigned traceStage = 0;
		float age = 0, elapsed = 0, breakStretch = 0;
		float velocityScale = 0, separation = 0;
		bhkSerializable* spring = nullptr;
		hkVector4 hullPivot = {0, 0, 0, 0}, bodyPivot = {0, 0, 0, 0};
	};
	static Entry s_entries[kCapacity];
	static Mailbox s_mail;
	static unsigned s_ticket = 0, s_reports = 0;
	static bool s_updating = false;
	static float RandomUnit()
	{
		return GetRandomUInt(kRandomSteps) / (float)(kRandomSteps - 1);
	}

	static bool ClosedBonnet(unsigned vehicleID)
	{
		return VehicleHoodState(vehicleID) == 0;
	}

	static const char* Mode(const Entry& e)
	{
		return !e.contacted ? "pending" : e.observing ? (e.assisted ? "bonnet-assist" : "free")
			: e.impaled                               ? "impaled"
													  : "snag";
	}

	static bool Enabled(const Config& cfg)
	{
		return cfg.runOverInteraction && cfg.oneBody && cfg.havokDrive && cfg.nodeWheels
			&& !HasExposedRider(cfg) && !cfg.hopper && !cfg.hoverRigidFlight;
	}

	static const char* ImpaleRelease(float age, float separation, float speed)
	{
		if (!std::isfinite(age) || !std::isfinite(separation) || !std::isfinite(speed)) return "nonfinite";
		if (separation > kImpaleStretch) return "impale-torn";
		if (age >= 1.0f && speed < kImpaleShedSpeed) return "impale-shed";
		if (age >= kImpaleSeconds) return "impale-timeout";
		return nullptr;
	}

	static float Length(const hkVector4& v)
	{
		return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
	}

	static bool Finite(const hkVector4& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	static hkpRigidBody* Bone(NiNode* root, const char* name)
	{
		//tesobjectrefr::getrigidbody is not linked here; use native named lookup and the sdk collision view
		auto node = root ? CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, name) : nullptr;
		auto collision = node ? node->m_collisionObject : nullptr;
		auto wrapper = collision ? collision->worldObj : nullptr;
		auto body = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
		return body && body->collisionType == 1 ? body : nullptr;
	}

	static Actor* ResolveActor(const Entry& e)
	{
		TESForm* form = LookupForm(e.actorID);
		if (!form || !form->IsActor()) return nullptr;
		auto actor = (Actor*)form;
		return !actor->IsDeleted() && !actor->GetDisabled() && actor->baseForm
			&& actor->baseForm->refID == e.actorBase && actor->parentCell
			&& (std::uintptr_t)actor->GetRefNiNode() == e.actorRoot ? actor : nullptr;
	}

	static hkpRigidBody* ResolveHull(const Entry& e)
	{
		TESForm* form = LookupForm(e.hullID);
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		if (ref->IsDeleted() || ref->GetDisabled() || !ref->parentCell || !ref->baseForm
			|| ref->baseForm->refID != e.hullBase) return nullptr;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(ref, &wrapper, &root);
		return body && (std::uintptr_t)body == e.hullBody && (std::uintptr_t)root == e.hullRoot
			&& (std::uintptr_t)body->pWorld == e.world ? body : nullptr;
	}

	static bool Dynamic(hkpRigidBody* body, hkpWorld* world)
	{
		return body && body->pWorld == world
			&& (body->layerType & 0x7F) == ContactFilter::kLayerDeadBiped
			&& !(body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)
			&& std::isfinite(body->motion.bodyMassInv) && body->motion.bodyMassInv > 0
			&& body->motion.type != hkpMotion::kMotionType_FixedRigid
			&& body->motion.type != hkpMotion::kMotionType_KeyframedRigid;
	}

	static void Clear(unsigned slot, const char* reason)
	{
		auto& e = s_entries[slot];
		auto spring = e.spring;
		if (e.ticket && s_reports < kMaxReports) {
			++s_reports;
			Log("pedestrian: end %08X base %08X hull %08X %s %s elapsed %.3f stretch %.1f",
				e.actorID, e.actorBase, e.hullID, Mode(e), reason, e.elapsed, e.separation);
		}
		s_mail.Bind(slot, {});
		e = {};
		RagdollSpring::Release(spring);
	}

	unsigned Prepare(TESObjectREFR* vehicle, Actor* actor)
	{
		if (!vehicle || !actor || !Enabled(s_cfg) || !HkActive() || !s_driving
			|| !std::isfinite(s_cur->planarMotion.speed) || std::fabs(s_cur->planarMotion.speed) < s_cfg.runOverMinSpeed
			|| !std::isfinite(s_hkImpScale) || s_hkImpScale <= 0
			|| !actor->baseForm || actor->IsDeleted() || actor->GetDisabled()
			|| actor == PlayerCharacter::GetSingleton() || actor->GetDead()
			|| IsRegisteredVehicleActor(actor) || IsCombatSurrogate(actor->refID)
			|| SeatOccupancy::IsSeatedOccupant(actor->refID) || RideVehicleForDriver(actor->refID)) return 0;
		NiNode* root = actor->GetRefNiNode();
		if (!root || !Bone(root, kBoneNames[0])) return 0;
		unsigned slot = kCapacity;
		for (unsigned i = 0; i < kCapacity; ++i) {
			if (s_entries[i].actorID == actor->refID) return 0;
			if (!s_entries[i].ticket && slot == kCapacity) slot = i;
		}
		if (slot == kCapacity) return 0;
		TESForm* hullForm = LookupForm(s_hkProxyID ? s_hkProxyID : vehicle->refID);
		if (!hullForm || hullForm->typeID != kFormType_TESObjectREFR) return 0;
		auto hull = (TESObjectREFR*)hullForm;
		UInt8* wrapper = nullptr;
		NiAVObject* hullRoot = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(hull, &wrapper, &hullRoot);
		if (!body || !body->pWorld || !hull->baseForm || !hullRoot) return 0;
		auto& e = s_entries[slot];
		e.ticket = ++s_ticket;
		if (!e.ticket) e.ticket = ++s_ticket;
		e.vehicleID = vehicle->refID;
		e.hullID = hull->refID;
		e.hullBase = hull->baseForm->refID;
		e.actorID = actor->refID;
		e.actorBase = actor->baseForm->refID;
		e.actorRoot = (std::uintptr_t)root;
		e.hullRoot = (std::uintptr_t)hullRoot;
		e.hullBody = (std::uintptr_t)body;
		e.world = (std::uintptr_t)body->pWorld;
		if (s_cur->planarMotion.speed >= 420 && ClosedBonnet(e.vehicleID)) {
			UInt32 profile = OneBody::ProfileFormForRef(vehicle);
			UInt32 base = profile ? profile : e.hullBase;
			UInt32 low = BuiltinVehicleLow(base);
			e.bonnetProfile = PedestrianBonnet::Find(low ? VehiclePresentation::BaseLow(low) : base);
			if (e.bonnetProfile && !FindHoodBone(vehicle)) e.bonnetProfile = nullptr;
		}
		//use the same calibrated velocity units as hkframeprep throughout this episode
		e.velocityScale = kHavokPerGameVel * s_hkImpScale;
		return e.ticket;
	}

	bool Arm(unsigned ticket)
	{
		if (!ticket) return false;
		for (unsigned i = 0; i < kCapacity; ++i) {
			auto& e = s_entries[i];
			if (e.ticket != ticket) continue;
			Actor* actor = ResolveActor(e);
			hkpRigidBody* hull = ResolveHull(e);
			if (!actor || !hull) {
				Clear(i, "lost-before-contact");
				return false;
			}
			Binding binding;
			binding.ticket = ticket;
			binding.hull = e.hullBody;
			bool found = false;
			for (unsigned j = 0; j < kBones; ++j) {
				auto body = Bone(actor->GetRefNiNode(), kBoneNames[j]);
				if (Dynamic(body, hull->pWorld)) { binding.bones[j] = (std::uintptr_t)body; found = true; }
			}
			if (!found) {
				Clear(i, "no-ragdoll");
				return false;
			}
			e.binding = binding;
			s_mail.Bind(i, binding);
			return true;
		}
		return false;
	}

	void Capture(hkpRigidBody* hull, hkpRigidBody* body, const float* point)
	{
		if (!point || !hull || !body) return;
		Contact contact;
		if (!s_mail.Match((std::uintptr_t)hull, (std::uintptr_t)body, contact)) return;
		hkVector4 worldPoint, local;
		worldPoint.SetPS(_mm_loadu_ps(point));
		if (!Finite(worldPoint)) return;
		//capture both local pivots while the solver owns live bodies; no pointer survives for dereferencing
		RagdollSpring::ToLocal(local, hull, worldPoint);
		if (!Finite(local)) return;
		_mm_store_ps(contact.hullPivot, local.PS());
		RagdollSpring::ToLocal(local, body, worldPoint);
		if (!Finite(local)) return;
		_mm_store_ps(contact.bodyPivot, local.PS());
		s_mail.Push(contact);
	}

	void Update(float dt)
	{
		if (s_updating || !std::isfinite(dt) || dt <= 0) return;
		s_updating = true;
		for (unsigned i = 0; i < kCapacity; ++i) {
			auto& e = s_entries[i];
			if (!e.ticket) continue;
			e.age += dt;
			auto session = SessionForVehicle(e.vehicleID);
			Actor* actor = ResolveActor(e);
			hkpRigidBody* hull = ResolveHull(e);
			if (!session || !session->driving || !Enabled(session->cfg) || !actor || !hull
				|| SeatOccupancy::IsSeatedOccupant(e.actorID) || RideVehicleForDriver(e.actorID)
				|| (!actor->GetDead() && (!actor->baseProcess || actor->baseProcess->GetKnockedState() != MiddleHighProcess::kState_Ragdolled))) {
				Clear(i, "state-changed"); continue;
			}
			float speed = Length(hull->motion.linVelocity) / e.velocityScale;
			if (!std::isfinite(speed)) { Clear(i, "nonfinite"); continue; }
			if (!e.contacted) {
				Contact contact = s_mail.Take(i);
				if (contact.ticket != e.ticket || contact.bone >= kBones) {
					if (e.age >= kWaitForContact) Clear(i, "no-contact");
					continue;
				}
				auto body = Bone(actor->GetRefNiNode(), kBoneNames[contact.bone]);
				if (!Dynamic(body, hull->pWorld) || (std::uintptr_t)body != e.binding.bones[contact.bone]) {
					Clear(i, "body-changed"); continue;
				}
				e.hullPivot.SetPS(_mm_load_ps(contact.hullPivot));
				e.bodyPivot.SetPS(_mm_load_ps(contact.bodyPivot));
				hkVector4 target, pivot;
				RagdollSpring::ToWorld(target, hull, e.hullPivot);
				RagdollSpring::ToWorld(pivot, body, e.bodyPivot);
				hkVector4 delta(target.PS() - pivot.PS());
				if (!Finite(target) || !Finite(pivot) || Length(delta) * kGameUnitsPerHavok > 45.0f
					|| !std::isfinite(speed) || speed < 70.0f) { Clear(i, "contact-separated"); continue; }
				PedestrianBonnet::Point hit { e.hullPivot.x * kGameUnitsPerHavok,
					e.hullPivot.y * kGameUnitsPerHavok, e.hullPivot.z * kGameUnitsPerHavok };
				e.contacted = true;
				e.bone = contact.bone;
				e.boneBody = (std::uintptr_t)body;
				if (HungParts::Spiked(e.vehicleID, session->planarMotion.speed >= 0)) {
					if (RideImpact::Protected(actor, e.vehicleID, true)) {
						Clear(i, "protected");
						continue;
					}
					e.impaled = true;
				}
				e.observing = !e.impaled && contact.bone < kTorsoBones;
				float lift = 0, clearance = 0, closing = 0;
				hkVector4 impulse {0, 0, 0, 0};
				if (!e.impaled && e.bonnetProfile && ClosedBonnet(e.vehicleID) && PedestrianBonnet::FrontContact(*e.bonnetProfile, hit)) {
					//front contacts remain free even when the torso already clears the bonnet
					e.observing = true;
					for (unsigned j = 0; j < kUpperTorsoBones; ++j) {
						auto upper = Bone(actor->GetRefNiNode(), kBoneNames[j]);
						if (!Dynamic(upper, hull->pWorld)) continue;
						hkVector4 origin {0, 0, 0, 0}, world, local;
						RagdollSpring::ToWorld(world, upper, origin);
						hkVector4 reach(world.PS() - pivot.PS());
						if (!Finite(world) || Length(reach) * kGameUnitsPerHavok > 160) continue;
						RagdollSpring::ToLocal(local, hull, world);
						if (!Finite(local)) continue;
						hkVector4 hullVelocity, boneVelocity, relative;
						RagdollSpring::PointVelocity(hullVelocity, hull, world);
						RagdollSpring::PointVelocity(boneVelocity, upper, world);
						relative.SetPS(hull->motion.motionState.transform.rotation.MultiplyVector(boneVelocity.PS() - hullVelocity.PS()));
						clearance = e.bonnetProfile->surfaceZ + 12 - local.z * kGameUnitsPerHavok;
						closing = -relative.x / e.velocityScale;
						lift = PedestrianBonnet::LiftSpeed(clearance, closing, relative.z / e.velocityScale, RandomUnit());
						local.z += 1;
						hkVector4 up;
						RagdollSpring::ToWorld(up, hull, local);
						impulse.SetPS((up.PS() - world.PS()) * _mm_set1_ps(lift * e.velocityScale / upper->motion.bodyMassInv));
						if (!Finite(impulse)) { lift = 0; impulse = {0, 0, 0, 0}; }
						body = upper;
						e.bone = j;
						e.boneBody = (std::uintptr_t)body;
						break;
					}
				}
				if (e.observing) {
					e.bodyPivot = {0, 0, 0, 0};
					unsigned ticket = e.ticket;
					//snapshot diagnostics before an impulse can wake the island and notify listeners
					unsigned actorID = e.actorID, actorBase = e.actorBase, hullID = e.hullID, hullBase = e.hullBase;
					const char* boneName = kBoneNames[e.bone];
					bool applied = lift > 0 && RagdollSpring::ApplyImpulse(body, impulse);
					if (e.ticket != ticket) continue;
					e.assisted = applied;
					if (s_reports < kMaxReports) {
						++s_reports;
						Log("pedestrian: contact %08X base %08X hull %08X hullbase %08X %s contact %s observe %s speed %.0f clearance %.1f closing %.0f lift %.1f local %.1f/%.1f/%.1f",
							actorID, actorBase, hullID, hullBase, Mode(e), kBoneNames[contact.bone], boneName,
							speed, clearance, closing, applied ? lift : 0, hit.x, hit.y, hit.z);
					}
					continue;
				}
				if (!e.impaled && Length(delta) * kGameUnitsPerHavok > 12) {
					Clear(i, "contact-separated");
					continue;
				}
				e.breakStretch = e.impaled ? kImpaleStretch : 24.0f + 12.0f * RandomUnit();
				float acceleration = e.impaled ? kImpaleAcceleration : kSnagAcceleration;
				unsigned ticket = e.ticket;
				auto spring = RagdollSpring::Create(body, e.bodyPivot, target, acceleration);
				if (e.ticket != ticket) { RagdollSpring::Release(spring); continue; }
				e.spring = spring;
				if (!e.spring) { Clear(i, "spring-unavailable"); continue; }
				if (s_reports < kMaxReports) {
					++s_reports;
					Log("pedestrian: catch %08X base %08X hull %08X hullbase %08X snag bone %s speed %.0f acceleration %.0f break-stretch %.1f local %.1f/%.1f/%.1f",
						e.actorID, e.actorBase, e.hullID, e.hullBase, kBoneNames[e.bone],
						speed, acceleration, e.breakStretch, hit.x, hit.y, hit.z);
				}
			}
			else {
				e.elapsed += dt;
				if (e.observing && e.traceStage < kTraceCount && e.elapsed < kTraceTimes[e.traceStage]) continue;
				auto body = e.observing ? Bone(actor->GetRefNiNode(), kBoneNames[e.bone]) : RagdollSpring::Body(e.spring);
				if (!Dynamic(body, hull->pWorld) || (e.observing && (std::uintptr_t)body != e.boneBody)) {
					Clear(i, body ? "body-changed" : "body-removed"); continue;
				}
				hkVector4 target, pivot;
				RagdollSpring::ToWorld(pivot, body, e.bodyPivot);
				if (!Finite(pivot)) { Clear(i, "nonfinite"); continue; }
				if (!e.observing) {
					RagdollSpring::ToWorld(target, hull, e.hullPivot);
					hkVector4 delta(target.PS() - pivot.PS());
					e.separation = Length(delta) * kGameUnitsPerHavok;
					if (const char* reason = e.impaled ? ImpaleRelease(e.elapsed, e.separation, speed)
													   : SnagRelease(e.elapsed, e.separation, e.breakStretch)) {
						Clear(i, reason); continue;
					}
				}
				if (e.traceStage < kTraceCount && e.elapsed >= kTraceTimes[e.traceStage]) {
					++e.traceStage;
					if (s_reports < kMaxReports) {
						++s_reports;
						hkVector4 local, hullVelocity, boneVelocity;
						RagdollSpring::ToLocal(local, hull, pivot);
						RagdollSpring::PointVelocity(hullVelocity, hull, pivot);
						RagdollSpring::PointVelocity(boneVelocity, body, pivot);
						hkVector4 relative(boneVelocity.PS() - hullVelocity.PS());
						Log("pedestrian: tracking %08X %s elapsed %.3f spring %d stretch %.1f relative-speed %.0f local %.1f/%.1f/%.1f",
							e.actorID, Mode(e), e.elapsed, e.spring != nullptr, e.separation, Length(relative) / e.velocityScale,
							local.x * kGameUnitsPerHavok, local.y * kGameUnitsPerHavok, local.z * kGameUnitsPerHavok);
					}
				}
				if (e.observing) {
					if (e.traceStage == kTraceCount) Clear(i, "observation-ended");
				}
				else RagdollSpring::Move(e.spring, target);
			}
		}
		s_updating = false;
	}

	void Forget(unsigned vehicleID)
	{
		for (unsigned i = 0; i < kCapacity; ++i)
			if (s_entries[i].vehicleID == vehicleID) Clear(i, "drive-ended");
	}

	void Reset()
	{
		s_mail.Reset();
		for (unsigned i = 0; i < kCapacity; ++i) if (s_entries[i].ticket) Clear(i, "world-reset");
		s_reports = 0;
	}
}
