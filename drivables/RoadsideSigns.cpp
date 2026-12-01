#ifndef ROADSIDE_SIGNS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/RoadsideSafety.h"
#include "drivables/SpawnRetirement.h"
#include "dynamics/HavokBody.h"
#endif
#include "RoadsideSigns.h"
#include "RoadsideRemains.h"
#include "RoadsideSignProfiles.h"
#include "RoadsideContactRefs.h"
#include "RoadsideStreetPlacements.h"
#include <cmath>
#include <cstring>

namespace Drivables::RoadsideSigns
{
	constexpr unsigned kCapacity = 24;
	constexpr float kLoadTimeout = 1.0f;
	constexpr float kCleanupAge = 60.0f;
	constexpr float kImpactSlack = 256.0f;
	constexpr unsigned kPointToHavok = 0x4A3E00;
	constexpr unsigned kRigidBodyCollision = 1;
	struct Pending
	{
		unsigned sourceID = 0, sourceBase = 0, propID = 0, propBase = 0;
		const Profile* profile = nullptr;
		NiTransform pose;
		RoadsideFx::Impact impact{};
		float age = 0;
		std::size_t sourceBody = 0;
		bool committed = false;
	};
	static Pending s_pending[kCapacity];
	static unsigned s_generation = 0;
	static unsigned char s_modIndex = 0xFF;
	static bool s_busy = false, s_warmed = false;
	static bool s_saveCleanupReady = false;
	static bool s_ready[sizeof(profiles) / sizeof(profiles[0])] = {};
	static float s_logTimer = 0;

	static const Profile* Find(unsigned baseID)
	{
		for (const auto& profile : profiles)
			if (profile.baseID == baseID) return &profile;
		return nullptr;
	}

	//the prop spawns at unit scale, so a scaled source needs the variant built at its scale
	static const Profile* Find(unsigned baseID, float scale)
	{
		if (!std::isfinite(scale)) return nullptr;
		for (const auto& profile : profiles)
			if (profile.baseID == baseID && std::fabs(profile.scale - scale) <= .001f) return &profile;
		return nullptr;
	}

	bool Supports(unsigned baseID) { return Find(baseID) != nullptr; }

	//an empty box takes a strike anywhere, otherwise the point must land on the loose piece
	static bool InStrikeBox(const Profile& profile, const NiTransform& pose, const RoadsideFx::Point& point)
	{
		const float* box = profile.strikeBox;
		if (!box[0] && !box[1] && !box[2] && !box[3] && !box[4] && !box[5]) return true;
		const auto& m = pose.rotate.cr;
		float dx = point.x - pose.translate.x, dy = point.y - pose.translate.y, dz = point.z - pose.translate.z;
		float local[3];
		for (unsigned axis = 0; axis < 3; ++axis)
			local[axis] = (m[0][axis] * dx + m[1][axis] * dy + m[2][axis] * dz) / pose.scale;
		for (unsigned axis = 0; axis < 3; ++axis)
			if (!std::isfinite(local[axis]) || local[axis] < box[axis] || local[axis] > box[axis + 3]) return false;
		return true;
	}

	static unsigned AlternateStreetBase(unsigned baseID)
	{
		for (const auto& pair : streetVariants) {
			if (pair.original == baseID) return pair.animated;
			if (pair.animated == baseID) return pair.original;
		}
		return 0;
	}

	static bool ApprovedStreetPlacement(unsigned refID, unsigned baseID)
	{
		if (!baseID) return false;
		unsigned first = 0, last = sizeof(streetPlacements) / sizeof(streetPlacements[0]);
		while (first < last) {
			unsigned middle = first + (last - first) / 2;
			const auto& placement = streetPlacements[middle];
			if (refID < placement.refID) last = middle;
			else if (refID > placement.refID) first = middle + 1;
			else return placement.baseID == baseID || AlternateStreetBase(placement.baseID) == baseID;
		}
		return false;
	}

	void Bind(unsigned char modIndex) { s_modIndex = modIndex; }
	void SetSaveCleanupReady(bool ready) { s_saveCleanupReady = ready; }

	static void Reject(unsigned id, const char* reason)
	{
		if (s_logTimer > 0) return;
		s_logTimer = 0.5f;
		Log("sign: kept %08X reason %s", id, reason);
	}

	static TESObjectREFR* Resolve(unsigned id, unsigned baseID, bool streetVariant = false)
	{
		auto form = id ? LookupForm(id) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		unsigned alternate = streetVariant ? AlternateStreetBase(baseID) : 0;
		return !ref->IsDeleted() && ref->baseForm
			&& (ref->baseForm->refID == baseID || (alternate && ref->baseForm->refID == alternate))
			? ref : nullptr;
	}

	//the root's body, or the profile's collision child when the root carries none
	static hkpRigidBody* SourceBody(TESObjectREFR* ref, UInt8** worldObject)
	{
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(ref, worldObject, &root);
		if (body) return body;
		const auto profile = Find(ref->baseForm->refID);
		auto model = ref->GetRefNiNode();
		if (!profile || !*profile->sourceCollisionNode || !model) return nullptr;
		NiFixedString key = NiFixedString::Intern(profile->sourceCollisionNode);
		auto node = model->GetObjectByName(&key);
		auto collision = node ? node->m_collisionObject : nullptr;
		auto object = collision ? collision->worldObj : nullptr;
		//getrigidbody omits the refobject null check while a model is still loading.
		auto live = object ? (hkpWorldObject*)object->refObject : nullptr;
		if (!live || live->collisionType != kRigidBodyCollision) return nullptr;
		*worldObject = (UInt8*)object;
		return (hkpRigidBody*)live;
	}

	TESObjectREFR* ResolveContact(std::uintptr_t expected, std::uintptr_t shape,
		std::uintptr_t world, unsigned group, const float* point)
	{
		if (!expected || !shape || !world || !point) return nullptr;
		auto recover = [&](const auto& list, bool streetVariant) -> TESObjectREFR* {
			for (const auto& placement : list) {
				auto ref = Resolve(placement.refID, placement.baseID, streetVariant);
				if (!ref || ref->GetDisabled() || !ref->parentCell) continue;
				float dx = ref->position.x - point[0], dy = ref->position.y - point[1], dz = ref->position.z - point[2];
				float distance = dx*dx + dy*dy + dz*dz;
				if (!std::isfinite(distance) || distance > 512.0f*512.0f) continue;
				//resolve through a live reference; never dereference a body address retained by the solver queue.
				UInt8* wrapper = nullptr;
				auto body = SourceBody(ref, &wrapper);
				if (!body || (std::uintptr_t)body != expected || (std::uintptr_t)body->pWorld != world
					|| (std::uintptr_t)body->cdBody.shape != shape || body->group != group) continue;
				return ref;
			}
			return nullptr;
		};
		if (auto ref = recover(placements, false)) return ref;
		return recover(streetPlacements, true);
	}

	static TESObjectREFR* Source(const Pending& pending)
	{
		auto ref = Resolve(pending.sourceID, pending.sourceBase);
		if (!ref || RoadsideSafety::Rejection(ref) || !ref->parentCell) return nullptr;
		if (pending.profile->placedOnly && !ApprovedStreetPlacement(pending.sourceID, pending.sourceBase)) return nullptr;
		auto root = ref->GetRefNiNode();
		if (!root || !root->GetName() || std::strcmp(root->GetName(), pending.profile->sourceMarker)) return nullptr;
		const auto& pose = root->m_transformWorld;
		if (!std::isfinite(pose.scale) || std::fabs(pose.scale - pending.profile->scale) > 0.001f) return nullptr;
		for (unsigned axis = 0; axis < 3; ++axis) {
			if (!std::isfinite((&pose.translate.x)[axis])
				|| std::fabs((&pose.translate.x)[axis] - (&pending.pose.translate.x)[axis]) > 0.1f) return nullptr;
			for (unsigned col = 0; col < 3; ++col)
				if (!std::isfinite(pose.rotate.cr[axis][col])
					|| std::fabs(pose.rotate.cr[axis][col] - pending.pose.rotate.cr[axis][col]) > .001f) return nullptr;
		}
		const char* path = ((TESObjectSTAT*)ref->baseForm)->model.GetModelPath();
		return path && !_stricmp(path, pending.profile->sourcePath) ? ref : nullptr;
	}

	static TESObjectREFR* Prop(const Pending& pending)
	{
		auto ref = Resolve(pending.propID, pending.propBase);
		return ref && (ref->refID >> 24) == 0xFF && ref->baseForm->typeID == kFormType_BGSMovableStatic
			? ref : nullptr;
	}

	//the waiting source stops colliding, so nothing meets it as a wall before the replacement takes over
	static bool SuppressSource(Pending& slot, TESObjectREFR* source)
	{
		UInt8* worldObject = nullptr;
		auto body = SourceBody(source, &worldObject);
		if (!body || (body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)) return true;
		if (!worldObject) return false;
		slot.sourceBody = (std::size_t)body;
		body->filterFlags |= hkpWorldObject::kFilterFlag_NoCollision;
		((bhkWorldObject*)worldObject)->UpdateCollisionFilter();
		return true;
	}

	static void RestoreSource(const Pending& pending)
	{
		if (!pending.sourceBody || pending.committed || SaveLoadWindowOpen()) return;
		auto source = Resolve(pending.sourceID, pending.sourceBase);
		if (!source) return;
		UInt8* worldObject = nullptr;
		auto body = SourceBody(source, &worldObject);
		//only undo our bit on the same live body, never copy stale filters or retain a body pointer.
		if (body && worldObject && (std::size_t)body == pending.sourceBody
			&& (body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)) {
			body->filterFlags &= ~hkpWorldObject::kFilterFlag_NoCollision;
			((bhkWorldObject*)worldObject)->UpdateCollisionFilter();
		}
	}

	static void Discard(Pending& slot, const char* reason)
	{
		const auto pending = slot;
		slot = Pending();
		auto prop = Prop(pending);
		if (prop) DeleteTemporaryReference(prop);
		RestoreSource(pending);
		Log("sign: debris %08X released source %08X reason %s", pending.propID, pending.sourceID, reason);
	}

	static bool Initialize(Pending& slot)
	{
		const auto pending = slot;
		const unsigned generation = s_generation;
		auto cancel = [&]() {
			if (generation == s_generation) Discard(slot, "handoff-cancelled");
			return false;
		};
		auto source = Source(pending);
		auto prop = Prop(pending);
		if (!source || !prop || prop->GetDisabled() || !prop->parentCell
			|| prop->parentCell != source->parentCell) return false;
		UInt8* worldObject = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(prop, &worldObject, &root);
		if (!body || !root->m_parent || !root->GetName() || std::strcmp(root->GetName(), pending.profile->marker)
			|| !std::isfinite(body->motion.bodyMassInv) || body->motion.bodyMassInv <= 0
			|| body->motion.type == hkpMotion::kMotionType_FixedRigid
			|| body->motion.type == hkpMotion::kMotionType_KeyframedRigid) return false;
		const float units = HavokBody::kMetresToGame * HavokBody::kVelScale * s_hkImpScale;
		float mass = 1.0f / body->motion.bodyMassInv;
		if (!std::isfinite(units) || units <= 0 || !std::isfinite(mass)
			|| std::fabs(mass - pending.profile->mass) > .5f) return cancel();
		//the asset is app-culled and non-colliding while it loads; never let a waiting copy simulate visibly.
		root->SetHidden(true);
		auto wrapper = (bhkRigidBody*)worldObject;
		if (!body->pWorld) {
			auto world = bhkWorldM::GetSingleton();
			if (!world) return false;
			wrapper->ForceAdd(world);
			if (generation != s_generation) return false;
			source = Source(pending); prop = Prop(pending);
			body = (hkpRigidBody*)HkResolveBody(prop, &worldObject, &root);
			if (!source || !prop || !body || !body->pWorld || !root->m_parent) return cancel();
			wrapper = (bhkRigidBody*)worldObject;
		}
		auto dynamic = ThisCall<NiNode*>(0x5497A0, prop->parentCell);
		if (!dynamic) return false;
		if (root->m_parent != dynamic) dynamic->AddObject(root, true);
		if (generation != s_generation) return false;
		source = Source(pending); prop = Prop(pending);
		body = (hkpRigidBody*)HkResolveBody(prop, &worldObject, &root);
		if (!source || !prop || !body || !body->pWorld || !root->m_parent) return cancel();
		wrapper = (bhkRigidBody*)worldObject;
		NiVector3 gamePosition = pending.pose.translate;
		hkVector4 position;
		CdeclCall<hkVector4*>(kPointToHavok, &position, &gamePosition);
		NiQuaternion gameRotation;
		gameRotation.FromRotationMatrix(pending.pose.rotate);
		hkQuaternion rotation;
		rotation = gameRotation;
		wrapper->SetPositionAndRotation(&position, &rotation);
		hkVector4 zero(0,0,0,0);
		body->motion.SetLinearVelocity(&zero);
		body->motion.SetAngularVelocity(&zero);
		//a point impulse lets the native inertia tensor determine the tumble, not a canned spin.
		float speed = pending.impact.speed * pending.profile->speedFraction;
		float cap = pending.profile->speedCap;
		if (speed > cap) speed = cap;
		hkVector4 impulse(pending.impact.direction.x * speed * units * mass,
			pending.impact.direction.y * speed * units * mass, 0, 0);
		NiVector3 gameHit(pending.impact.point.x, pending.impact.point.y, pending.impact.point.z);
		hkVector4 hit;
		CdeclCall<hkVector4*>(kPointToHavok, &hit, &gameHit);
		body->motion.ApplyPointImpulse(&impulse, &hit);
		body->UpdateMotion();
		root->m_collisionObject->CollisionObjTransformToTargetNode();
		if (generation != s_generation) return false;
		source = Source(pending); prop = Prop(pending);
		body = (hkpRigidBody*)HkResolveBody(prop, &worldObject, &root);
		if (!source || !prop || !body || !body->pWorld || !root->m_parent) return cancel();
		//terrain collision is active for the first launched frame; there is no bonnet-style flight grace period.
		body->filterFlags &= ~(hkpWorldObject::kFilterFlag_NoCollision | hkpWorldObject::kFilterFlag_Linked);
		((bhkWorldObject*)worldObject)->UpdateCollisionFilter();
		if (generation != s_generation) return false;
		source = Source(pending); prop = Prop(pending);
		if (!source || !prop) return cancel();
		//the kept remainder goes down before the source leaves, so nothing it held up falls
		if (pending.profile->keptLow) {
			if (!RoadsideRemains::Place(source, *pending.profile, s_modIndex)) return cancel();
			if (generation != s_generation) return false;
			source = Source(pending); prop = Prop(pending);
			if (!source || !prop) return cancel();
		}
		slot.committed = true;
		((void(__thiscall*)(TESObjectREFR*))kAddr_RefrDisable)(source);
		if (generation != s_generation) return false;
		prop = Prop(pending);
		if (!prop || prop->GetDisabled()) return cancel();
		root = prop->GetRefNiNode();
		if (!root || !root->GetName() || std::strcmp(root->GetName(), pending.profile->marker)) return cancel();
		root->SetHidden(false);
		Log("sign: toppled source %08X base %08X prop %08X mass %.1f speed %.2f kick %.2f at %.1f/%.1f/%.1f",
			pending.sourceID, pending.sourceBase, pending.propID, mass, pending.impact.speed, speed,
			gameHit.x, gameHit.y, gameHit.z);
		if (VehicleImpact::Enabled())
			PlayRandomFromFolder(pending.profile->wood ? "Data\\Sound\\fx\\fx\\melee\\sledge\\wood\\"
				: "Data\\Sound\\fx\\fx\\melee\\sledge\\metal\\", .85f, &gameHit);
		return generation == s_generation;
	}

	bool Strike(TESObjectREFR* source, const RoadsideFx::Impact& impact, bool* accepted)
	{
		if (accepted) *accepted = false;
		if (s_busy || !source || RoadsideSafety::Rejection(source)) return false;
		auto sourceRoot = source->GetRefNiNode();
		if (!sourceRoot) return false;
		const auto* profile = Find(source->baseForm->refID, sourceRoot->m_transformWorld.scale);
		if (!profile) {
			if (Find(source->baseForm->refID)) Reject(source->refID, "no-prop-at-scale");
			return false;
		}
		if (profile->placedOnly && !ApprovedStreetPlacement(source->refID, source->baseForm->refID)) {
			Reject(source->refID, "unaudited-street-placement-or-independent-light");
			return false;
		}
		if (!InStrikeBox(*profile, sourceRoot->m_transformWorld, impact.point)) {
			Reject(source->refID, "outside-strike-box");
			return false;
		}
		for (const auto& pending : s_pending)
			if (pending.sourceID == source->refID) return false;
		if (!s_saveCleanupReady || s_modIndex == 0xFF || !s_ready[profile - profiles]
			|| (profile->keptLow && !RoadsideRemains::Ready(*profile, s_modIndex))) {
			Reject(source->refID, "replacement-unavailable");
			return false;
		}
		unsigned slot = 0;
		while (slot < kCapacity && s_pending[slot].sourceID) ++slot;
		if (slot == kCapacity) { Reject(source->refID, "capacity"); return false; }
		auto root = source->GetRefNiNode();
		if (!root || !source->parentCell) return false;
		Pending pending;
		pending.sourceID = source->refID; pending.sourceBase = source->baseForm->refID;
		pending.profile = profile; pending.pose = root->m_transformWorld; pending.impact = impact;
		pending.pose.scale = root->m_transformWorld.scale;
		float direction = std::hypot(impact.direction.x, impact.direction.y);
		float dx = impact.point.x - pending.pose.translate.x, dy = impact.point.y - pending.pose.translate.y;
		float dz = impact.point.z - pending.pose.translate.z;
		const float reach = profile->extent + kImpactSlack;
		if (!std::isfinite(direction) || direction < .001f || !std::isfinite(impact.speed)
			|| impact.speed <= 0 || !std::isfinite(dx*dx + dy*dy + dz*dz)
			|| dx*dx + dy*dy + dz*dz > reach*reach || !Source(pending)) {
			Reject(source->refID, "pose-scale-model-or-impact");
			return false;
		}
		pending.impact.direction.x /= direction; pending.impact.direction.y /= direction;
		pending.propBase = ((unsigned)s_modIndex << 24) | profile->propLow;
		auto base = LookupForm(pending.propBase);
		if (!base || base->typeID != kFormType_BGSMovableStatic || !base->GetEditorID()
			|| std::strcmp(base->GetEditorID(), profile->marker)) {
			Reject(source->refID, "replacement-form");
			return false;
		}
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		const unsigned generation = s_generation;
		s_pending[slot] = pending;
		auto prop = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, source, base, 1, 0, 0, 0.0f);
		if (generation != s_generation) {
			if (prop) {
				pending.propID = prop->refID;
				Discard(pending, "reset-during-placement");
			}
			return false;
		}
		if (!prop || prop->typeID != kFormType_TESObjectREFR || !prop->baseForm
			|| prop->baseForm->refID != pending.propBase || (prop->refID >> 24) != 0xFF) {
			s_pending[slot] = Pending();
			Reject(pending.sourceID, "placement-failed");
			return false;
		}
		unsigned propID = prop->refID;
		s_pending[slot].propID = propID;
		auto live = Source(s_pending[slot]);
		bool clear = live && SuppressSource(s_pending[slot], live);
		if (generation != s_generation || !s_pending[slot].sourceID) return false;
		bool committed = Initialize(s_pending[slot]);
		bool waiting = generation == s_generation && !committed && s_pending[slot].sourceID;
		if (accepted) *accepted = committed || (waiting && clear);
		if (waiting)
			Log("sign: preparing source %08X base %08X prop %08X, original kept %s", pending.sourceID, pending.sourceBase, propID,
				clear ? "without collision" : "colliding");
		return committed;
	}

	void Update(float dt)
	{
		if (s_busy || !std::isfinite(dt) || dt <= 0) return;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		const unsigned generation = s_generation;
		if (!s_warmed) {
			auto loader = ModelLoader::GetSingleton();
			if (loader) {
				s_warmed = true;
				for (unsigned i = 0; i < sizeof(profiles) / sizeof(profiles[0]); ++i) {
					s_ready[i] = loader->LoadModel(profiles[i].path, 0, true, false, false) != nullptr;
					Log("sign: preload %s %s", profiles[i].path, s_ready[i] ? "ready" : "failed");
					if (*profiles[i].keptPath) {
						bool kept = loader->LoadModel(profiles[i].keptPath, 0, true, false, false) != nullptr;
						s_ready[i] = s_ready[i] && kept;
						Log("sign: preload %s %s", profiles[i].keptPath, kept ? "ready" : "failed");
					}
				}
			}
		}
		if (generation != s_generation) return;
		if (s_logTimer > 0) s_logTimer -= dt;
		for (auto& pending : s_pending) {
			if (!pending.sourceID) continue;
			pending.age += dt;
			auto prop = Prop(pending);
			if (!prop || (!pending.committed && (!Source(pending) || pending.age >= kLoadTimeout))) {
				Discard(pending, "missing-protected-or-timeout");
				if (generation != s_generation) break;
				continue;
			}
			if (!pending.committed) {
				Initialize(pending);
				if (generation != s_generation) break;
				continue;
			}
			if (pending.age >= kCleanupAge) {
				auto player = PlayerCharacter::GetSingleton();
				if (player) {
					float dx = prop->position.x-player->position.x, dy = prop->position.y-player->position.y;
					if (dx*dx+dy*dy > 4096.0f*4096.0f) Discard(pending, "distant");
					if (generation != s_generation) break;
				}
			}
		}
		if (generation == s_generation) RoadsideRemains::Update(dt, s_modIndex);
	}

	void Reset()
	{
		Pending removed[kCapacity];
		for (unsigned i = 0; i < kCapacity; ++i) {
			removed[i] = s_pending[i]; s_pending[i] = Pending();
		}
		const unsigned generation = ++s_generation;
		RoadsideRemains::Reset();
		if (SaveLoadWindowOpen()) return;
		bool wasBusy = s_busy; s_busy = true;
		for (auto& pending : removed) {
			if (!pending.sourceID) continue;
			Discard(pending, "save-or-world-reset");
			if (generation != s_generation) break;
		}
		s_busy = wasBusy;
	}
}
