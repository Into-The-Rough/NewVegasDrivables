#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "internal/RagdollSpring.h"
#include "dynamics/ContactFilter.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneApi.h"
#include "drivables/SeatedCorpse.h"
#include "drivables/Log.h"
#include <atomic>
#include <cmath>
#include <cstdint>

namespace Drivables::SeatedCorpse {
	using namespace SeatFirePolicy;

	constexpr unsigned kCapacity = 24;

	enum Bone : unsigned {
		kPelvis,
		kChest,
		kLeftShin,
		kRightShin,
		kBones
	};

	static const char* const kBoneNames[kBones] = {"Bip01 Pelvis", "Bip01 Spine2", "Bip01 L Calf", "Bip01 R Calf"};

	struct alignas(16) Hold {
		hkVector4 local[kBones]; //each target in the hull body's frame, havok units
		bhkSerializable* springs[kBones] = {};
		UInt32 actorID = 0, vehicleID = 0;
		std::uintptr_t root = 0;
		float seconds = 0;
		bool held = false;
	};

	static Hold s_holds[kCapacity];
	static unsigned s_generation = 0;
	//main-thread publication of hull and body pairs, the physics step only reads them
	static std::atomic<std::uint64_t> s_pairs[kCapacity]{};
	static std::atomic<bool> s_active{false};

	static bool Finite(const hkVector4& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

	static hkpRigidBody* BoneBody(Actor* actor, const char* bone)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		auto node = root ? CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, bone) : nullptr;
		auto collision = node ? node->m_collisionObject : nullptr;
		auto wrapper = collision ? collision->worldObj : nullptr;
		auto body = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
		return body && body->collisionType == 1 ? body : nullptr;
	}

	//a bone the ragdoll owns: on the dead biped layer, colliding, with mass, neither fixed nor keyframed
	static bool Limp(hkpRigidBody* body)
	{
		return body && body->pWorld && (body->layerType & 0x7F) == ContactFilter::kLayerDeadBiped
			&& !(body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)
			&& std::isfinite(body->motion.bodyMassInv) && body->motion.bodyMassInv > 0
			&& body->motion.type != hkpMotion::kMotionType_FixedRigid
			&& body->motion.type != hkpMotion::kMotionType_KeyframedRigid;
	}

	static void Publish(UInt32 hull, UInt32 body)
	{
		auto value = (std::uint64_t(hull) << 32) | body;
		for (auto& entry : s_pairs) {
			std::uint64_t empty = 0;
			if (entry.load() == value || entry.compare_exchange_strong(empty, value)) {
				s_active.store(true);
				return;
			}
		}
	}

	static void Withdraw(UInt32 body)
	{
		bool any = false;
		for (auto& entry : s_pairs) {
			auto pair = entry.load();
			if (pair && static_cast<UInt32>(pair) == body) entry.store(0);
			else any |= pair != 0;
		}
		s_active.store(any);
	}

	static void Free(Hold& h)
	{
		bhkSerializable* springs[kBones];
		for (unsigned b = 0; b < kBones; b++) {
			springs[b] = h.springs[b];
			h.springs[b] = nullptr;
		}
		if (h.actorID) Withdraw(h.actorID);
		h = Hold();
		for (bhkSerializable* spring : springs) RagdollSpring::Release(spring);
	}

	static Hold* Find(UInt32 actorID)
	{
		for (Hold& h : s_holds)
			if (actorID && h.actorID == actorID) return &h;
		return nullptr;
	}

	static Hold* Claim(UInt32 actorID)
	{
		if (Hold* h = Find(actorID)) return h;
		for (Hold& h : s_holds)
			if (!h.actorID) {
				h = Hold();
				h.actorID = actorID;
				return &h;
			}
		return nullptr;
	}

	static NiAVObject* RideFrame(TESObjectREFR* vehicle)
	{
		UInt8* root = GetVehicleNode(vehicle);
		return root ? CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, "RotControl") : nullptr;
	}

	//the springs follow the hull's motion through the coming step, a target pinned where the hull was trails it
	static bool Carry(Hold& h, Actor* body, hkpRigidBody* hull, float dt)
	{
		for (unsigned b = 0; b < kBones; b++) {
			if (!h.springs[b]) continue;
			hkpRigidBody* bone = RagdollSpring::Body(h.springs[b]);
			if (bone != BoneBody(body, kBoneNames[b]) || !Limp(bone) || bone->pWorld != hull->pWorld) {
				if (b == kPelvis || b == kChest) return false;
				bhkSerializable* spring = h.springs[b];
				h.springs[b] = nullptr;
				RagdollSpring::Release(spring);
				continue;
			}
			hkVector4 target, velocity;
			RagdollSpring::ToWorld(target, hull, h.local[b]);
			RagdollSpring::PointVelocity(velocity, hull, target);
			if (Finite(velocity)) {
				target.x += velocity.x * dt;
				target.y += velocity.y * dt;
				target.z += velocity.z * dt;
			}
			if (Finite(target)) RagdollSpring::Move(h.springs[b], target);
		}
		return true;
	}

	static bool Attach(Hold& h, Actor* body, hkpRigidBody* hull, TESObjectREFR* vehicle, float seatYaw)
	{
		NiAVObject* frame = RideFrame(vehicle);
		if (!frame) return false;
		const NiMatrix33& r = frame->m_transformWorld.rotate;
		Vec f = Facing(seatYaw);
		Vec facing = {r.cr[0][0] * f.x + r.cr[0][1] * f.y, r.cr[1][0] * f.x + r.cr[1][1] * f.y, r.cr[2][0] * f.x + r.cr[2][1] * f.y};
		Vec up = {r.cr[0][2], r.cr[1][2], r.cr[2][2]};
		Vec slump = Slump(facing, up);
		unsigned generation = s_generation;
		unsigned held = 0;
		for (unsigned b = 0; b < kBones; b++) {
			hkpRigidBody* bone = BoneBody(body, kBoneNames[b]);
			if (!Limp(bone) || bone->pWorld != hull->pWorld) continue;
			hkVector4 origin{0, 0, 0, 0}, world;
			RagdollSpring::ToWorld(world, bone, origin);
			if (b == kChest) {
				world.x += slump.x / kGameUnitsPerHavok;
				world.y += slump.y / kGameUnitsPerHavok;
				world.z += slump.z / kGameUnitsPerHavok;
			}
			RagdollSpring::ToLocal(h.local[b], hull, world);
			if (!Finite(world) || !Finite(h.local[b])) continue;
			bhkSerializable* spring = RagdollSpring::Create(bone, origin, world, kHoldAcceleration);
			if (generation != s_generation) {
				RagdollSpring::Release(spring);
				return false;
			}
			h.springs[b] = spring;
			held += spring != nullptr;
		}
		if (!h.springs[kPelvis] || !h.springs[kChest]) return false;
		h.held = true;
		Publish(h.vehicleID, h.actorID);
		Log("seat corpse: %08X held in its seat of %08X on %u springs, %.2f s after it died", h.actorID, h.vehicleID, held,
			h.seconds);
		return true;
	}

	Corpse Step(Actor* body, TESObjectREFR* vehicle, float seatYaw, float dt)
	{
		if (!body || !vehicle || !body->GetRefNiNode()) return Corpse::Leave;
		Hold* h = Claim(body->refID);
		if (!h) return Corpse::Leave;
		auto root = (std::uintptr_t)body->GetRefNiNode();
		if ((h->vehicleID && h->vehicleID != vehicle->refID) || (h->root && h->root != root)) {
			UInt32 id = h->actorID;
			Free(*h);
			h->actorID = id;
		}
		h->vehicleID = vehicle->refID;
		h->root = root;
		//a ragdoll going limp inside a closed hull would be thrown out through the roof by the hull's contacts
		Publish(h->vehicleID, h->actorID);
		if (std::isfinite(dt) && dt > 0) h->seconds += dt;
		UInt8* worldObj = nullptr;
		NiAVObject* hullRoot = nullptr;
		auto* hull = (hkpRigidBody*)HkResolveBodyByID(vehicle->refID, &worldObj, &hullRoot);
		if (h->held) {
			if (hull && Carry(*h, body, hull, dt)) return Corpse::Hold;
			Log("seat corpse: %08X lost its hold in %08X after %.1f s, %s", h->actorID, h->vehicleID, h->seconds,
				hull ? "a held bone left the ragdoll" : "the hull has no body");
			Free(*h);
			return Corpse::Leave;
		}
		hkpRigidBody* pelvis = BoneBody(body, kBoneNames[kPelvis]);
		hkpRigidBody* chest = BoneBody(body, kBoneNames[kChest]);
		bool limp = Limp(pelvis) && Limp(chest);
		bool holdable = hull && RagdollSpring::WritableWorld(pelvis) && pelvis->pWorld == hull->pWorld;
		Corpse step = CorpseStep(false, limp, holdable, h->seconds);
		if (step == Corpse::Hold && Attach(*h, body, hull, vehicle, seatYaw)) return Corpse::Hold;
		if (step == Corpse::Wait) return step;
		Log("seat corpse: %08X cannot be held in %08X after %.2f s, %s", h->actorID, h->vehicleID, h->seconds,
			!limp ? "its ragdoll never went limp" : !holdable ? "its ragdoll and the hull are not in one writable world"
															  : "a spring would not take");
		Free(*h);
		return Corpse::Leave;
	}

	Corpse Lay(Actor* body, TESObjectREFR* vehicle, const NiVector3* points, float dt)
	{
		if (!body || !vehicle || !points || !body->GetRefNiNode()) return Corpse::Leave;
		Hold* h = Claim(body->refID);
		if (!h) return Corpse::Leave;
		auto root = (std::uintptr_t)body->GetRefNiNode();
		if ((h->vehicleID && h->vehicleID != vehicle->refID) || (h->root && h->root != root)) {
			UInt32 id = h->actorID;
			Free(*h);
			h->actorID = id;
		}
		h->vehicleID = vehicle->refID;
		h->root = root;
		Publish(h->vehicleID, h->actorID);
		if (std::isfinite(dt) && dt > 0) h->seconds += dt;
		UInt8* worldObj = nullptr;
		NiAVObject* hullRoot = nullptr;
		auto* hull = (hkpRigidBody*)HkResolveBodyByID(vehicle->refID, &worldObj, &hullRoot);
		hkpRigidBody* pelvis = BoneBody(body, kBoneNames[kPelvis]);
		if (!hull || !RagdollSpring::WritableWorld(pelvis) || pelvis->pWorld != hull->pWorld) return Corpse::Wait;
		unsigned generation = s_generation;
		for (unsigned b = 0; b < kBones; b++) {
			hkVector4 world{points[b].x / kGameUnitsPerHavok, points[b].y / kGameUnitsPerHavok, points[b].z / kGameUnitsPerHavok, 0};
			RagdollSpring::ToLocal(h->local[b], hull, world);
			if (!Finite(h->local[b])) return Corpse::Wait;
			if (h->springs[b]) continue;
			hkpRigidBody* bone = BoneBody(body, kBoneNames[b]);
			if (!Limp(bone) || bone->pWorld != hull->pWorld) continue;
			hkVector4 origin{0, 0, 0, 0};
			bhkSerializable* spring = RagdollSpring::Create(bone, origin, world, kHoldAcceleration);
			if (generation != s_generation) {
				RagdollSpring::Release(spring);
				return Corpse::Leave;
			}
			h->springs[b] = spring;
		}
		if (!h->springs[kPelvis] || !h->springs[kChest]) return Corpse::Wait;
		if (!h->held) {
			h->held = true;
			Log("seat corpse: %08X laid on %08X, %.2f s after it was put there", h->actorID, h->vehicleID, h->seconds);
		}
		if (Carry(*h, body, hull, dt)) return Corpse::Hold;
		Log("seat corpse: %08X lost its hold on %08X after %.1f s", h->actorID, h->vehicleID, h->seconds);
		Free(*h);
		return Corpse::Leave;
	}

	bool Holding(unsigned actorID)
	{
		Hold* h = Find(actorID);
		return h && h->held;
	}

	void Release(unsigned actorID, const char* why)
	{
		Hold* h = Find(actorID);
		if (!h) return;
		if (h->held)
			Log("seat corpse: %08X let go of %08X after %.1f s, %s", h->actorID, h->vehicleID, h->seconds, why ? why : "released");
		Free(*h);
	}

	void Reset()
	{
		++s_generation;
		for (Hold& h : s_holds) Free(h);
		for (auto& entry : s_pairs) entry.store(0);
		s_active.store(false);
	}

	bool IgnorePair(const hkCdBody* first, const hkCdBody* second)
	{
		if (!s_active.load() || !first || !second) return false;
		auto* a = static_cast<const hkpCollidableHeader*>(first->GetRoot());
		auto* b = static_cast<const hkpCollidableHeader*>(second->GetRoot());
		bool deadA = (a->filterInfo & 0x7F) == LAYER_DEADBIP, deadB = (b->filterInfo & 0x7F) == LAYER_DEADBIP;
		if (deadA == deadB) return false;
		TESObjectREFR* hull = (deadA ? b : a)->GetParentRef();
		TESObjectREFR* body = (deadA ? a : b)->GetParentRef();
		if (!hull || !body) return false;
		auto value = (std::uint64_t(hull->refID) << 32) | body->refID;
		for (const auto& entry : s_pairs)
			if (entry.load() == value) return true;
		return false;
	}
}
