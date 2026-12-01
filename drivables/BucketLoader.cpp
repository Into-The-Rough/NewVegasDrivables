#ifndef BUCKET_LOADER_TEST
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "nvse/PluginAPI.h"
#include "BucketLoader.h"
#include "BucketLoaderProbe.h"
#include "BucketLoaderCollision.h"
#include "BucketLoaderLoads.h"
#include "HavokBodyApi.h"
#include "OneBody.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "Log.h"
#endif
#include "BucketLoader.h"
#include "HorseOwnershipPolicy.h"
#include <cmath>
#include <cstring>

namespace Drivables::BucketLoader
{
	constexpr unsigned kCapacity = 64, kParts = 3;
	constexpr UInt32 kLoader = 0xD42;
	constexpr UInt32 kTransformProduct = 0x62C250;
	struct Entry
	{
		UInt32 id = 0, identity = 0, root = 0, bodies[kParts] = {}, shapes[kParts] = {};
		UInt32 chassis = 0, shape = 0;
		Pose pose;
		bool working = false, blocked = false, bound = false, travel = false;
	};
	struct Rig
	{
		TESObjectREFR* ref = nullptr;
		NiNode* root = nullptr;
		NiAVObject* nodes[kParts] = {};
		bhkRigidBody* wrappers[kParts] = {};
		hkpRigidBody* bodies[kParts] = {};
		hkpRigidBody* chassis = nullptr;
	};
	static Entry s_entries[kCapacity], s_before[kCapacity];
	static HorseOwnershipPolicy::LoadState s_load;
	static bool s_loading, s_invalid, s_beforeInvalid;
	static NiFixedString s_names[kParts], s_marker, s_seat, s_view, s_mount;
	static NiFixedString s_cables[5][3];
	static bool s_named, s_busy, s_powered, s_inputReady;
	static unsigned s_generation;
	static UInt32 s_driver;
	static Input s_input;
	static float s_poll;
	static NiNode* s_templates[2];
	static bool s_attempted;

	static hkpShape* ModelShape(NiNode* root)
	{
		auto collision = root ? root->m_collisionObject : nullptr;
		auto wrapper = collision && collision->worldObj ? collision->worldObj->GetRigidBody() : nullptr;
		auto body = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
		return body && body->collisionType == 1 ? body->cdBody.shape : nullptr;
	}

	static bool Warm()
	{
		if (!s_attempted) {
			auto loader = ModelLoader::GetSingleton();
			if (!loader) return false;
			s_attempted = true;
			const char* paths[] = { "drivables\\bucket_loader\\bucket_loader_hull_work.nif",
				"drivables\\bucket_loader\\bucket_loader_hull_travel.nif" };
			for (unsigned i = 0; i < 2; ++i) {
				auto model = loader->LoadModel(paths[i], 0, true, false, false);
				if (ModelShape(model)) NiReplaceObject(&s_templates[i], model);
				//retain the immutable template before balancing the native model-cache usage
				ThisCall(0x45A5E0, loader, paths[i]);
			}
			Log("loader collision: templates work %u travel %u", s_templates[0] != nullptr, s_templates[1] != nullptr);
		}
		return s_templates[0] && s_templates[1];
	}

	static Entry* Find(UInt32 id, bool create = false)
	{
		if (!id) return nullptr;
		Entry* free = nullptr;
		for (auto& entry : s_entries) {
			if (entry.id == id) return &entry;
			if (!entry.id && !free) free = &entry;
		}
		if (!create || !free) return nullptr;
		free->id = id;
		return free;
	}

	static void Names()
	{
		if (s_named) return;
		const char* names[] = { "LoaderCabinYaw", "LoaderBoomPitch", "LoaderBucketCurl" };
		for (unsigned i = 0; i < kParts; ++i) s_names[i] = NiFixedString::Intern(names[i]);
		s_marker = NiFixedString::Intern("BucketLoaderRigv1");
		s_mount = NiFixedString::Intern("RotControl");
		s_seat = NiFixedString::Intern("DriverSeat");
		s_view = NiFixedString::Intern("DriverView");
		const char* cables[5][3] = {
			{ "LoaderCableLiftL", "LoaderCableLiftLStart", "LoaderCableLiftLEnd" },
			{ "LoaderCableLiftR", "LoaderCableLiftRStart", "LoaderCableLiftREnd" },
			{ "LoaderCableHoistL", "LoaderCableHoistLStart", "LoaderCableHoistLEnd" },
			{ "LoaderCableHoistR", "LoaderCableHoistRStart", "LoaderCableHoistREnd" },
			{ "LoaderCableCrowd", "LoaderCableCrowdStart", "LoaderCableCrowdEnd" }
		};
		for (unsigned i = 0; i < 5; ++i)
			for (unsigned j = 0; j < 3; ++j) s_cables[i][j] = NiFixedString::Intern(cables[i][j]);
		s_named = true;
	}

	static TESObjectREFR* Resolve(UInt32 id)
	{
		auto form = id ? LookupForm(id) : nullptr;
		auto ref = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() && !ref->GetDisabled() && OneBody::IsHull(id)
			&& BuiltinVehicleLow(OneBody::ProfileFormForRef(ref)) == kLoader ? ref : nullptr;
	}

	static bool Finite(const NiTransform& transform)
	{
		const float* values = (const float*)&transform;
		for (unsigned i = 0; i < sizeof(transform) / sizeof(float); ++i)
			if (!std::isfinite(values[i])) return false;
		return std::fabs(transform.scale - 1) <= .001f;
	}

	static bool GetRig(UInt32 id, Rig& rig)
	{
		rig = {};
		rig.ref = Resolve(id);
		if (!rig.ref) return false;
		rig.root = rig.ref->GetNiNode_v();
		if (!rig.root || !Finite(rig.root->m_transformWorld)) return false;
		Names();
		if (!rig.root->GetObjectByName(&s_marker)) return false;
		auto collision = rig.root->m_collisionObject;
		auto wrapper = collision && collision->worldObj ? collision->worldObj->GetRigidBody() : nullptr;
		rig.chassis = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
		if (!rig.chassis || rig.chassis->collisionType != 1 || !rig.chassis->cdBody.shape || !rig.chassis->pWorld
			|| rig.chassis->pWorld->criticalOperationsLockCount) return false;
		for (unsigned i = 0; i < kParts; ++i) {
			auto node = rig.root->GetObjectByName(&s_names[i]);
			if (!node || !node->m_parent || node->m_parent != (i ? rig.nodes[i - 1] : rig.root->GetObjectByName(&s_mount))
				|| !Finite(node->m_transformLocal) || !Finite(node->m_parent->m_transformWorld)) return false;
			auto partCollision = node->m_collisionObject;
			auto partWrapper = partCollision && partCollision->worldObj ? partCollision->worldObj->GetRigidBody() : nullptr;
			auto body = partWrapper ? (hkpRigidBody*)partWrapper->refObject : nullptr;
			if (!body || body->collisionType != 1 || !body->cdBody.shape || body == rig.chassis
				|| body->pWorld != rig.chassis->pWorld || partCollision->linkedNode != node) return false;
			rig.nodes[i] = node;
			rig.wrappers[i] = partWrapper;
			rig.bodies[i] = body;
		}
		return true;
	}

	bool Supports(TESObjectREFR* vehicle)
	{
		if (!vehicle || Resolve(vehicle->refID) != vehicle) return false;
		Names();
		auto root = vehicle->GetNiNode_v();
		return root && root->GetObjectByName(&s_marker);
	}

	void Track(TESObjectREFR* vehicle)
	{
		if (s_loading || s_invalid || !vehicle || Resolve(vehicle->refID) != vehicle) return;
		Find(vehicle->refID, true);
	}

	static bool Stopped(UInt32 id)
	{
		float speed = VehicleSpeed(id);
		return std::isfinite(speed) && std::fabs(speed) <= .1f && OneBody::Health(id) > 0
			&& !OneBody::IsBumped(id);
	}

	static bool Refuse(const char** error, const char* reason)
	{
		if (error) *error = reason;
		return false;
	}

	bool Toggle(TESObjectREFR* vehicle, bool powered, const char** error)
	{
		if (error) *error = nullptr;
		if (s_busy || s_loading || s_invalid) return Refuse(error, "The loader controls are unavailable.");
		if (!Supports(vehicle)) return Refuse(error, "This vehicle has no loader controls.");
		UInt32 id = vehicle->refID;
		if (id != GetPlayerVehicle()) return Refuse(error, "Sit in the loader's driving seat first.");
		if (!powered) return Refuse(error, "Start the reactor before operating the shovel.");
		if (!Stopped(id)) return Refuse(error, "Stop the tracks before operating the shovel.");
		auto entry = Find(id, true);
		if (!entry) return Refuse(error, "Too many loader poses are stored.");
		entry->working = !entry->working;
		s_driver = id;
		s_powered = powered;
		s_input = {};
		s_inputReady = false;
		Log("loader: %08X %s at yaw %.3f lift %.3f curl %.3f", id,
			entry->working ? "working" : "travel", entry->pose.yaw, entry->pose.lift, entry->pose.dump);
		return true;
	}

	void SetInput(UInt32 id, const Input& input, bool powered)
	{
		if (s_busy || s_loading || s_invalid || !id || id != GetPlayerVehicle()) return;
		if (!Find(id)) {
			auto ref = Resolve(id);
			if (!ref) return;
			Track(ref);
		}
		if (!Find(id)) return;
		s_driver = id;
		s_input = { Axis(input.yaw), Axis(input.lift), Axis(input.dump) };
		s_powered = powered;
		s_inputReady = true;
	}

	void Stop(UInt32 id)
	{
		if (auto entry = Find(id)) {
			if (entry->working || s_driver == id) ++s_generation;
			entry->working = false;
		}
		if (s_driver == id) { s_driver = 0; s_input = {}; s_powered = s_inputReady = false; }
	}

	bool Working(UInt32 id) { auto entry = Find(id); return entry && entry->working; }
	bool Stowing(UInt32 id) { auto entry = Find(id); return entry && !entry->working && !entry->travel; }
	bool BlocksDriving(UInt32 id)
	{
		auto entry = Find(id);
		return entry && (entry->working
			|| entry->blocked || !entry->bound || !entry->travel);
	}
	bool Obstructed(UInt32 id) { auto entry = Find(id); return entry && entry->blocked; }
	float CabinYaw(UInt32 id) { auto entry = Find(id); return entry ? entry->pose.yaw : 0; }

	static void Copy(NiTransform& out, const NiTransform& from)
	{
		//sdk assignment omits scale
		memcpy(&out, &from, sizeof(out));
	}

	bool SeatPose(TESObjectREFR* vehicle, NiTransform& world, bool camera)
	{
		if (!Supports(vehicle)) return false;
		auto root = vehicle->GetNiNode_v();
		auto node = root ? root->GetObjectByName(camera ? &s_view : &s_seat) : nullptr;
		if (!node) return false;
		Copy(world, node->m_transformWorld);
		const float* values = (const float*)&world;
		for (unsigned i = 0; i < sizeof(world) / sizeof(float); ++i)
			if (!std::isfinite(values[i])) return false;
		return true;
	}

	static bool Same(const Entry& entry, const Rig& rig)
	{
		if (entry.identity != (UInt32)rig.ref || entry.root != (UInt32)rig.root
			|| entry.chassis != (UInt32)rig.chassis || entry.shape != (UInt32)rig.chassis->cdBody.shape) return false;
		for (unsigned i = 0; i < kParts; ++i)
			if (entry.bodies[i] != (UInt32)rig.bodies[i] || entry.shapes[i] != (UInt32)rig.bodies[i]->cdBody.shape) return false;
		return true;
	}

	static bool Fresh(UInt32 id, unsigned generation, Rig& rig)
	{
		if (generation != s_generation || !GetRig(id, rig)) return false;
		auto entry = Find(id);
		return entry && Same(*entry, rig);
	}

	static void Targets(const Rig& rig, const Pose& pose, NiTransform local[kParts], NiTransform world[kParts]);

	static bool CollisionMode(UInt32 id, unsigned generation, Rig& rig, bool travel)
	{
		auto target = ModelShape(s_templates[travel ? 1 : 0]);
		auto entry = Find(id);
		if (!entry || !target) return false;
		if (travel && entry->travel && entry->bound) return true;
		bhkShape* posed = nullptr;
		if (travel && !Stowed(entry->pose)) {
			NiTransform local[kParts], world[kParts], relative[kParts], inverse;
			Targets(rig, entry->pose, local, world);
			rig.root->m_transformWorld.GetInverse(inverse);
			hkpShape* parts[kParts];
			for (unsigned i = 0; i < kParts; ++i) {
				ThisCall<NiTransform*>(kTransformProduct, &inverse, &relative[i], &world[i]);
				parts[i] = rig.bodies[i]->cdBody.shape;
			}
			posed = BucketLoaderCollision::Build(ModelShape(s_templates[0]), parts, relative);
			if (!posed || !Fresh(id, generation, rig)) { BucketLoaderCollision::Release(posed); return false; }
			target = (hkpShape*)posed->refObject;
		}
		if (rig.chassis->cdBody.shape != target) {
			Entry expected = *entry;
			expected.shape = (UInt32)target;
			bool replaced = BucketLoaderCollision::Replace(rig.chassis, target->shape);
			BucketLoaderCollision::Release(posed);
			if (!replaced) return false;
			if (generation != s_generation || !GetRig(id, rig)) return false;
			entry = Find(id);
			if (!entry) return false;
			if (!Same(expected, rig)) { entry->blocked = true; return false; }
			entry->shape = (UInt32)target;
			Log("loader collision: %08X %s chassis %08X shape %08X", id,
				travel ? "travel" : "work", entry->chassis, entry->shape);
		} else BucketLoaderCollision::Release(posed);
		entry->travel = travel;
		return true;
	}

	static bool Configure(UInt32 id, unsigned generation, Rig& rig, bool travel)
	{
		for (unsigned i = 0; i < kParts; ++i) {
			auto collision = rig.nodes[i]->m_collisionObject;
			if (rig.bodies[i]->motion.type != hkpMotion::kMotionType_KeyframedRigid) {
				collision->SetMotionType(hkpMotion::kMotionType_KeyframedRigid, rig.wrappers[i], true);
				if (!Fresh(id, generation, rig) || rig.bodies[i]->motion.type != hkpMotion::kMotionType_KeyframedRigid) return false;
				collision = rig.nodes[i]->m_collisionObject;
			}
			//0xc65b00 needs usevelocity and selective-rigid for small moves and pure rotation
			collision->flags = (collision->flags | bhkNiCollisionObject::kFlag_Active | bhkNiCollisionObject::kFlag_UseVelocity)
				& ~(bhkNiCollisionObject::kFlag_SetLocal | bhkNiCollisionObject::kFlag_Reset);
			rig.nodes[i]->m_flags |= NiAVObject::kNiFlag_SelUpdRigid;
			UInt16 group = rig.chassis->group;
			if (!group) group = (UInt16)(VehicleFilterInfo(rig.ref, LAYER_CLUTTER) >> 16);
			auto body = rig.bodies[i];
			UInt8 flags = body->filterFlags & ~(hkpWorldObject::kFilterFlag_Linked | hkpWorldObject::kFilterFlag_NoCollision);
			//the dynamic chassis owns the held pose; avoid duplicate keyframed contacts
			if (travel) flags |= hkpWorldObject::kFilterFlag_NoCollision;
			if (body->group != group || body->layerType != LAYER_CLUTTER
				|| body->filterFlags != flags) {
				body->group = group;
				body->layerType = LAYER_CLUTTER;
				body->filterFlags = flags;
				rig.wrappers[i]->UpdateCollisionFilter();
				if (!Fresh(id, generation, rig)) return false;
			}
		}
		return true;
	}

	static void Sync(UInt32 id, unsigned generation, bool reset, float step)
	{
		if (!reset && (!std::isfinite(step) || step <= 0)) return;
		for (unsigned i = 0; i < kParts; ++i) {
			Rig rig;
			if (!Fresh(id, generation, rig)) return;
			auto collision = rig.nodes[i]->m_collisionObject;
			if (reset) collision->flags |= bhkNiCollisionObject::kFlag_Reset;
			//the generic scene pass may skip havok in its current phase; publish through the native target driver
			collision->TargetNodeTransformToCollisionObj();
			if (!Fresh(id, generation, rig)) return;
			rig.nodes[i]->m_collisionObject->flags &= ~bhkNiCollisionObject::kFlag_Reset;
		}
	}

	static void Targets(const Rig& rig, const Pose& pose, NiTransform local[kParts], NiTransform world[kParts])
	{
		for (unsigned i = 0; i < kParts; ++i) {
			Copy(local[i], rig.nodes[i]->m_transformLocal);
			ThisCall<void>(kAddr_MatrixFromEuler, &local[i].rotate, 0.f, i == 1 ? pose.lift : i == 2 ? -pose.dump : 0.f,
				i == 0 ? pose.yaw : 0.f);
			//native product is not exposed by the sdk; also used by niavobject world propagation
			auto parent = i ? &world[i - 1] : &rig.nodes[0]->m_parent->m_transformWorld;
			ThisCall<NiTransform*>(kTransformProduct, parent, &world[i], &local[i]);
		}
	}

	static bool Clear(UInt32 id, unsigned generation, Rig& rig, const Pose& before, const Pose& after, const NiTransform world[kParts])
	{
		float angle = std::fabs(after.yaw - before.yaw) + std::fabs(after.lift - before.lift)
			+ std::fabs(after.dump - before.dump);
		//2048gu bounds every pivot chain; curvature sagitta <= radius * angle^2 / 8
		float margin = (.25f + 256.f * angle * angle) / kGameUnitsPerHavok;
		const hkpRigidBody* own[] = { rig.chassis, rig.bodies[0], rig.bodies[1], rig.bodies[2] };
		BucketLoaderProbe::WakeList wake;
		for (unsigned i = 0; i < kParts; ++i) {
			hkTransform target;
			//0x4b4500 multiplies ni rows; 0xc7f640 multiplies havok columns
			for (unsigned col = 0; col < 3; ++col) {
				for (unsigned row = 0; row < 3; ++row) target.rotation.cr[col][row] = world[i].rotate.cr[row][col];
				target.rotation.cr[col][3] = 0;
			}
			target.translation = hkVector4(world[i].translate.x / kGameUnitsPerHavok,
				world[i].translate.y / kGameUnitsPerHavok, world[i].translate.z / kGameUnitsPerHavok, 0);
			if (!BucketLoaderProbe::Clear(rig.bodies[i], target, margin, own, &wake) || !Fresh(id, generation, rig)) return false;
		}
		for (unsigned i = 0; i < wake.count; ++i)
			if (!BucketLoaderProbe::Wake(wake.targets[i]) || !Fresh(id, generation, rig)) return false;
		return true;
	}

	static void Cables(UInt32 id, unsigned generation)
	{
		for (unsigned i = 0; i < 5; ++i) {
			Rig rig;
			if (!Fresh(id, generation, rig)) return;
			auto cable = rig.root->GetObjectByName(&s_cables[i][0]);
			auto start = rig.root->GetObjectByName(&s_cables[i][1]);
			auto end = rig.root->GetObjectByName(&s_cables[i][2]);
			if (!cable || !start || !end || cable->m_parent != rig.nodes[0]) continue;
			const auto& origin = rig.nodes[0]->m_transformWorld.translate;
			const auto& a = start->m_transformWorld.translate;
			const auto& b = end->m_transformWorld.translate;
			NiVector3 local = WorldDeltaToLocal(rig.nodes[0], { a.x - origin.x, a.y - origin.y, a.z - origin.z });
			NiVector3 direction = WorldDeltaToLocal(rig.nodes[0], { b.x - a.x, b.y - a.y, b.z - a.z });
			float length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
			if (!std::isfinite(length) || length < 1 || length > 2048) continue;
			float pitch = std::atan2(direction.z, direction.x);
			float yaw = std::atan2(-direction.y, std::sqrt(direction.x * direction.x + direction.z * direction.z));
			ThisCall<void>(kAddr_MatrixFromEuler, &cable->m_transformLocal.rotate, 0.f, pitch, yaw);
			cable->m_transformLocal.translate = local;
			cable->m_transformLocal.scale = length;
			NiUpdateData update;
			cable->UpdateDownwardPass(update, 0);
		}
	}
	static bool WakeTravel(UInt32 id, unsigned generation, Rig& rig, float step)
	{
		if (!std::isfinite(step) || step <= 0) return true;
		hkTransform target;
		memcpy(&target, &rig.chassis->motion.motionState.transform, sizeof(target));
		auto velocity = rig.chassis->motion.linVelocity;
		float length = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
		if (!std::isfinite(length)) return true;
		float span = length > 0 ? (std::min)(step, 1.f / length) : 0;
		target.translation.x += velocity.x * span;
		target.translation.y += velocity.y * span;
		target.translation.z += velocity.z * span + .01f;
		const hkpRigidBody* own[] = { rig.chassis, rig.bodies[0], rig.bodies[1], rig.bodies[2] };
		BucketLoaderProbe::WakeList wake;
		BucketLoaderProbe::Clear(rig.chassis, target, .25f / kGameUnitsPerHavok, own, &wake);
		if (!Fresh(id, generation, rig)) return false;
		for (unsigned i = 0; i < wake.count; ++i) {
			BucketLoaderProbe::Wake(wake.targets[i]);
			if (!Fresh(id, generation, rig)) return false;
		}
		return true;
	}

	static void Apply(UInt32 id, float step, bool active)
	{
		auto entry = Find(id);
		if (!entry) return;
		unsigned generation = s_generation;
		Rig rig;
		if (!GetRig(id, rig)) {
			auto ref = Resolve(id);
			if (!ref || !ref->GetNiNode_v()) entry->bound = false;
			return;
		}
		if (entry->bound && entry->root == (UInt32)rig.root && entry->identity && !Same(*entry, rig)) {
			entry->blocked = true;
			return;
		}
		bool rebuilt = !entry->bound || entry->root != (UInt32)rig.root;
		if (rebuilt) {
			entry->bound = entry->travel = false;
			entry->identity = (UInt32)rig.ref;
			entry->root = (UInt32)rig.root;
			entry->chassis = (UInt32)rig.chassis;
			entry->shape = (UInt32)rig.chassis->cdBody.shape;
			for (unsigned i = 0; i < kParts; ++i) {
				entry->bodies[i] = (UInt32)rig.bodies[i];
				entry->shapes[i] = (UInt32)rig.bodies[i]->cdBody.shape;
			}
		}
		bool travel = !entry->working;
		bool switched = entry->travel != travel || rebuilt;
		if (!CollisionMode(id, generation, rig, travel) || !Configure(id, generation, rig, travel)) {
			if (generation == s_generation) if (auto current = Find(id)) current->blocked = true;
			return;
		}
		if (switched && !rebuilt && !travel) {
			Sync(id, generation, true, step);
			if (!Fresh(id, generation, rig)) return;
		}
		entry = Find(id);
		if (!entry || generation != s_generation) return;
		if (travel) entry->blocked = false;
		if (travel && active && s_powered && !WakeTravel(id, generation, rig, step)) return;
		Pose before = entry->pose, next = before;
		if (!rebuilt && active && s_inputReady && s_powered && Stopped(id) && id == GetPlayerVehicle()
			&& entry->working)
			next = Advance(before, s_input, step, false);
		bool changed = before.yaw != next.yaw || before.lift != next.lift || before.dump != next.dump;
		if (!changed && !rebuilt) {
			if (!travel) Sync(id, generation, false, step);
			return;
		}
		NiTransform local[kParts], world[kParts];
		Targets(rig, next, local, world);
		if (changed && !rebuilt && !Clear(id, generation, rig, before, next, world)) {
			if (generation == s_generation) if (auto current = Find(id)) current->blocked = true;
			Sync(id, generation, false, step);
			return;
		}
		if (!Fresh(id, generation, rig)) return;
		entry = Find(id);
		if (!entry) return;
		entry->pose = next;
		entry->blocked = false;
		entry->bound = true;
		for (unsigned i = 0; i < kParts; ++i) {
			Copy(rig.nodes[i]->m_transformLocal, local[i]);
			//initial restoration uses native reset, avoiding a velocity spike across saved poses
			if (rebuilt) rig.nodes[i]->m_collisionObject->flags |= bhkNiCollisionObject::kFlag_Reset;
		}
		NiUpdateData update;
		rig.nodes[0]->UpdateDownwardPass(update, 0);
		Sync(id, generation, rebuilt, step);
		Cables(id, generation);
	}

	void Update(float dt)
	{
		if (s_busy || s_loading || s_invalid || !std::isfinite(dt) || dt < 0) return;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; s_inputReady = false; s_input = {}; } } guard;
		unsigned generation = s_generation;
		bool hasEntries = false;
		for (const auto& entry : s_entries) if (entry.id) { hasEntries = true; break; }
		if (!hasEntries || !Warm() || generation != s_generation) return;
		UInt32 active = GetPlayerVehicle();
		if (s_driver && s_driver != active) Stop(s_driver);
		//native keyframe driver divides by this exact simulation step, including time dilation
		#ifdef BUCKET_LOADER_TEST
		float step = TestSimulationStep();
#else
		float step = *(const float*)0x11AFE64;
#endif
		if (s_driver) Apply(s_driver, step, true);
		if (generation != s_generation) return;
		s_poll -= dt > 1 ? 1 : dt;
		if (s_poll > 0) return;
		s_poll = 1;
		UInt32 pending[kCapacity];
		unsigned count = 0;
		for (const auto& entry : s_entries) if (entry.id && entry.id != s_driver) pending[count++] = entry.id;
		for (unsigned i = 0; i < count; ++i) {
			Apply(pending[i], step, false);
			if (generation != s_generation) return;
		}
	}

	void Forget(UInt32 id)
	{
		Stop(id);
		if (auto entry = Find(id)) { ++s_generation; *entry = {}; }
	}

	static void ResetBindings()
	{
		++s_generation;
		BucketLoaderLoads::Reset();
		for (auto& entry : s_entries) {
			UInt32 id = entry.id;
			Pose pose = entry.pose;
			entry = {};
			entry.id = id;
			entry.pose = pose;
		}
		s_driver = 0;
		s_poll = 0;
		s_input = {};
		s_inputReady = s_powered = false;
	}

	void Reset()
	{
		ResetBindings();
		for (auto& entry : s_entries) entry = {};
		for (auto& entry : s_before) entry = {};
		s_load.Reset();
		s_loading = s_invalid = s_beforeInvalid = false;
	}

	void PrepareLoad()
	{
		ResetBindings();
		s_load.CallbackStarted();
		for (auto& entry : s_entries) entry = {};
		s_invalid = false;
		s_loading = true;
	}

	void OnWorldReset(bool loadingSave)
	{
		ResetBindings();
		s_loading = loadingSave;
		if (loadingSave) {
			memcpy(s_before, s_entries, sizeof(s_before));
			s_beforeInvalid = s_invalid;
			s_load.BeginAttempt();
		} else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) {
			memcpy(s_entries, s_before, sizeof(s_entries));
			s_invalid = s_beforeInvalid;
		} else if (action == HorseOwnershipPolicy::kLoadFinishClear) {
			for (auto& entry : s_entries) entry = {};
			s_invalid = false;
		}
		ResetBindings();
		s_loading = false;
	}

	void ClearPersistent(bool loadingSave)
	{
		ResetBindings();
		for (auto& entry : s_entries) entry = {};
		s_invalid = false;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		for (auto& entry : s_before) entry = {};
		s_beforeInvalid = false;
		s_loading = false;
		s_load.Reset();
	}

	struct SavedPose { UInt32 id; Pose pose; };
#ifndef BUCKET_LOADER_TEST
	static_assert(sizeof(SavedPose) == 16);
#endif

	void Save(NVSESerializationInterface* ser)
	{
		SavedPose records[kCapacity];
		unsigned count = 0;
		for (const auto& entry : s_entries)
			if (entry.id && Valid(entry.pose) && !Stowed(entry.pose)) records[count++] = { entry.id, entry.pose };
		if (!ser->OpenRecord('DBLP', 1)) return;
		ser->WriteRecord32(s_invalid ? kCapacity + 1 : count);
		if (count && !s_invalid) ser->WriteRecordData(records, count * sizeof(SavedPose));
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!s_load.ClaimRecord() || version != 1 || length < 4) { s_invalid = true; return; }
		unsigned count = ser->ReadRecord32();
		if (count > kCapacity || length != 4 + count * sizeof(SavedPose)) { s_invalid = true; return; }
		Entry candidate[kCapacity];
		unsigned accepted = 0;
		for (unsigned i = 0; i < count; ++i) {
			SavedPose saved;
			if (ser->ReadRecordData(&saved, sizeof(saved)) != sizeof(saved) || !saved.id || !Valid(saved.pose)) {
				s_invalid = true;
				return;
			}
			UInt32 resolved = 0;
			if (!ser->ResolveRefID(saved.id, &resolved) || !resolved) continue;
			for (unsigned prior = 0; prior < accepted; ++prior)
				if (candidate[prior].id == resolved) { s_invalid = true; return; }
			candidate[accepted].id = resolved;
			candidate[accepted++].pose = saved.pose;
		}
		memcpy(s_entries, candidate, sizeof(s_entries));
		s_poll = 0;
	}
}
