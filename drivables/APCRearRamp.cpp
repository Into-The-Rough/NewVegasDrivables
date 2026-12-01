#ifndef APC_REAR_RAMP_TEST
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "nvse/PluginAPI.h"
#include "HavokBodyApi.h"
#include "OneBody.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "VehicleInteractionAccess.h"
#include "Log.h"
#include "internal/RagdollSpring.h"
#endif
#include "APCRearRamp.h"
#include <cmath>

namespace Drivables::APCRearRamp
{
	constexpr unsigned kCapacity = 64;
	constexpr UInt32 kMarineAPC = 0xC72;
	constexpr float kSeconds = 1.0f, kHalfPi = 1.5707963268f;
	struct Entry
	{
		UInt32 id = 0, identity = 0, root = 0, body = 0, shape = 0;
		float position = 0;
		bool open = false, appliedOpen = false, blocked = false, restored = false;
	};
	static Entry s_entries[kCapacity];
	static NiNode* s_templates[2];
	static NiFixedString s_rampName, s_markerName;
	static bool s_names, s_attempted, s_busy;
	static unsigned s_generation;

	static Entry* Find(UInt32 id, bool create = false)
	{
		if (!id) return nullptr;
		Entry* empty = nullptr;
		for (Entry& entry : s_entries) {
			if (entry.id == id) return &entry;
			if (!entry.id && !empty) empty = &entry;
		}
		if (!create || !empty) return nullptr;
		empty->id = id;
		return empty;
	}

	static void Names()
	{
		if (s_names) return;
		s_rampName = NiFixedString::Intern("RearRamp");
		s_markerName = NiFixedString::Intern("MarineAPCRampRigv1");
		s_names = true;
	}

	static TESObjectREFR* Resolve(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		auto ref = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() && !ref->GetDisabled() && OneBody::IsHull(id)
			&& BuiltinVehicleLow(OneBody::ProfileFormForRef(ref)) == kMarineAPC ? ref : nullptr;
	}

	bool Supports(TESObjectREFR* vehicle)
	{
		if (!vehicle || Resolve(vehicle->refID) != vehicle) return false;
		Names();
		NiNode* root = vehicle->GetNiNode_v();
		return root && root->GetObjectByName(&s_markerName) && root->GetObjectByName(&s_rampName);
	}

	static bool Parked(UInt32 id)
	{
		if (!OneBody::ReadyForParkedAction(id) || RideVehicleRidden(id) || RideDriverForVehicle(id) || IsUnoccupiedCoasting(id)
			|| OneBody::IsBumped(id) || !(OneBody::Health(id) > 0)) return false;
		float speed = VehicleSpeed(id);
		return std::isfinite(speed) && speed >= 0 && speed <= 0.1f;
	}

	static bool PlayerInside(TESObjectREFR* ref, NiAVObject* root)
	{
		auto player = PlayerCharacter::GetSingleton();
		if (!player || !root) return true;
		//native distance rejects other interiors/worlds; the unlinked sdk distance helper does not
		double distance = ThisCall<double>(0x5723B0, ref, player, false, false);
		if (!std::isfinite(distance)) return true;
		if (distance > 600.0) return false;
		const auto& origin = root->m_transformWorld.translate;
		NiVector3 delta(player->position.x - origin.x, player->position.y - origin.y, player->position.z - origin.z);
		NiVector3 feet = WorldDeltaToLocal(root, delta);
		delta.z += 128.0f;
		NiVector3 top = WorldDeltaToLocal(root, delta);
		float scale = std::fabs(root->m_transformWorld.scale);
		if (!std::isfinite(scale) || scale < .001f || !std::isfinite(feet.x) || !std::isfinite(feet.y)
			|| !std::isfinite(feet.z) || !std::isfinite(top.x) || !std::isfinite(top.y) || !std::isfinite(top.z)) return true;
		//enclose the standing capsule in the tilted hull frame, including clearance around the ramp tip
		float radius = 23.0f / scale;
		return std::fmax(feet.x, top.x) + radius >= -345 && std::fmin(feet.x, top.x) - radius <= 80
			&& std::fmax(feet.y, top.y) + radius >= -115 && std::fmin(feet.y, top.y) - radius <= 115
			&& std::fmax(feet.z, top.z) + radius >= -5 && std::fmin(feet.z, top.z) - radius <= 200;
	}

	static bool Refuse(const char** error, const char* reason)
	{
		if (error) *error = reason;
		return false;
	}

	bool IsOpen(UInt32 id)
	{
		auto entry = Find(id);
		return entry && entry->open;
	}

	bool BlocksMovement(UInt32 id)
	{
		auto entry = Find(id);
		return entry && (entry->open || entry->appliedOpen || entry->position > 0 || entry->blocked);
	}

	bool Toggle(TESObjectREFR* vehicle, const char** error)
	{
		if (error) *error = nullptr;
		if (s_busy) return Refuse(error, "The rear ramp is busy.");
		if (!Supports(vehicle)) return Refuse(error, "This vehicle has no usable rear ramp.");
		UInt32 id = vehicle->refID;
		if (!Parked(id)) return Refuse(error, "Park the APC and leave the driving seat before using the ramp.");
		auto entry = Find(id);
		if (entry && entry->blocked) return Refuse(error, "The rear ramp collision is unavailable.");
		bool open = !entry || !entry->open;
		if (!open && PlayerInside(vehicle, vehicle->GetNiNode_v()))
			return Refuse(error, "Step out of the APC and clear the rear ramp first.");
		entry = Find(id, true);
		if (!entry) return Refuse(error, "Too many APC ramps are open.");
		if (entry->identity && entry->identity != (UInt32)vehicle)
			return Refuse(error, "The APC reference has changed.");
		entry->identity = (UInt32)vehicle;
		entry->open = open;
		return true;
	}

	bool CloseForMount(TESObjectREFR* vehicle, const char** error)
	{
		if (error) *error = nullptr;
		if (!vehicle) return false;
		if (s_busy && Find(vehicle->refID)) return Refuse(error, "The rear ramp is busy.");
		if (!Supports(vehicle)) return !BlocksMovement(vehicle->refID);
		if (PlayerInside(vehicle, vehicle->GetNiNode_v()))
			return Refuse(error, "Step out of the APC and clear the rear ramp before driving.");
		auto entry = Find(vehicle->refID);
		if (!entry) return true;
		if (entry->blocked) return Refuse(error, "The rear ramp collision is unavailable.");
		entry->open = false;
		if (BlocksMovement(vehicle->refID)) return Refuse(error, "The rear ramp is closing. Try again when it is shut.");
		return true;
	}

	static hkpShape* ModelShape(NiNode* root)
	{
		auto collision = root ? root->m_collisionObject : nullptr;
		auto wrapper = collision ? collision->worldObj : nullptr;
		auto body = wrapper ? (hkpWorldObject*)wrapper->refObject : nullptr;
		return body && body->collisionType == 1 ? body->cdBody.shape : nullptr;
	}

	static bool Warm()
	{
		if (!s_attempted) {
			auto loader = ModelLoader::GetSingleton();
			if (!loader) return false;
			s_attempted = true;
			const char* paths[] = { "drivables\\marine-apc\\marine_apc_hull_closed.nif",
				"drivables\\marine-apc\\marine_apc_hull_open.nif" };
			for (unsigned i = 0; i < 2; ++i) if (!s_templates[i]) {
				auto model = loader->LoadModel(paths[i], 0, true, false, false);
				if (ModelShape(model)) NiReplaceObject(&s_templates[i], model);
				//balance native cache usage after retaining the immutable template root
				ThisCall(0x45A5E0, loader, paths[i]);
			}
			Log("apc ramp: collision templates closed %u open %u", s_templates[0] != nullptr, s_templates[1] != nullptr);
		}
		return s_templates[0] && s_templates[1];
	}

	static void Present(NiAVObject* ramp, float position)
	{
		float eased = position * position * (3.0f - 2.0f * position);
		//native euler helper's positive second angle gives the authored rearward/downward hinge rotation
		ThisCall(0xA59540, &ramp->m_transformLocal.rotate, 0.0f, kHalfPi * eased, 0.0f);
		NiUpdateData update;
		ramp->UpdateDownwardPass(update, 0);
	}

	static void Apply(Entry& slot, float dt)
	{
		const UInt32 id = slot.id, identity = slot.identity;
		unsigned generation = s_generation;
		auto ref = Resolve(id);
		if (!ref || (identity && (UInt32)ref != identity) || !Parked(id)) return;
		NiAVObject* root = nullptr;
		UInt8* wrapper = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(ref, &wrapper, &root);
		if (!body || !root || !body->cdBody.shape || !RagdollSpring::WritableWorld(body)
			|| !std::isfinite(root->m_transformWorld.scale) || std::fabs(root->m_transformWorld.scale - 1) > .001f) return;
		bool rebuilt = slot.root != (UInt32)root || slot.body != (UInt32)body;
		if (slot.root == (UInt32)root && slot.body && slot.body != (UInt32)body) {
			if (!slot.blocked) Log("apc ramp: foreign body on %08X, leaving it untouched", id);
			slot.blocked = true;
			return;
		}
		if (rebuilt) {
			if (!root->GetObjectByName(&s_markerName) || !root->GetObjectByName(&s_rampName)) return;
			slot.identity = (UInt32)ref;
			slot.root = (UInt32)root;
			slot.body = (UInt32)body;
			slot.shape = (UInt32)body->cdBody.shape;
			slot.appliedOpen = body->cdBody.shape == ModelShape(s_templates[1]);
			slot.blocked = false;
			if (slot.restored && slot.open) slot.position = 1.0f;
		}
		if (slot.blocked) return;
		if (slot.shape != (UInt32)body->cdBody.shape) {
			slot.blocked = true;
			Log("apc ramp: foreign collision on %08X, leaving it untouched", id);
			return;
		}
		if (!slot.open && PlayerInside(ref, root)) slot.open = true;
		const bool wanted = slot.open;
		auto target = ModelShape(s_templates[wanted ? 1 : 0]);
		if (!target) return;
		bool switched = body->cdBody.shape != target;
		if (switched) body->SetShape(target);
		//setshape dispatches callbacks; reacquire the complete binding before publishing the ramp
		if (generation != s_generation) return;
		ref = Resolve(id);
		auto entry = Find(id);
		NiAVObject* freshRoot = nullptr;
		auto freshBody = (hkpRigidBody*)HkResolveBody(ref, &wrapper, &freshRoot);
		if (!entry || !ref || (UInt32)ref != slot.identity || freshBody != body || freshRoot != root
			|| !freshBody || freshBody->cdBody.shape != target) return;
		entry->shape = (UInt32)target;
		entry->appliedOpen = wanted;
		entry->restored = false;
		float before = entry->position;
		float next = before + (wanted ? dt : -dt) / kSeconds;
		entry->position = next < 0 ? 0 : next > 1 ? 1 : next;
		if (rebuilt || switched || entry->position != before) {
			auto ramp = freshRoot->GetObjectByName(&s_rampName);
			if (ramp) Present(ramp, entry->position);
		}
		if (generation != s_generation) return;
		entry = Find(id);
		if (!entry) return;
		if (switched) Log("apc ramp: %08X %s", id, wanted ? "opening" : "closing");
		if (!entry->open && !entry->appliedOpen && entry->position == 0) *entry = {};
	}

	void Update(float dt)
	{
		if (s_busy || !std::isfinite(dt) || dt < 0) return;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		unsigned generation = s_generation;
		bool pending = false;
		for (const Entry& entry : s_entries) if (entry.id) { pending = true; break; }
		if (!pending) return;
		Names();
		if (!Warm() || generation != s_generation) return;
		if (dt > 0.1f) dt = 0.1f;
		for (Entry& entry : s_entries) if (entry.id) {
			Apply(entry, dt);
			if (generation != s_generation) return;
		}
	}

	void Forget(UInt32 id)
	{
		if (auto entry = Find(id)) {
			++s_generation;
			*entry = {};
		}
	}

	void Reset()
	{
		++s_generation;
		for (Entry& entry : s_entries) entry = {};
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('DAPR', 1)) return;
		unsigned count = 0;
		for (const Entry& entry : s_entries) if (entry.id && entry.open) ++count;
		ser->WriteRecord32(count);
		for (const Entry& entry : s_entries) if (entry.id && entry.open) ser->WriteRecord32(entry.id);
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (version != 1 || length < 4) return;
		UInt32 count = ser->ReadRecord32();
		if (count > kCapacity || length != 4 + count * 4) return;
		for (UInt32 i = 0; i < count; ++i) {
			UInt32 id = ser->ReadRecord32(), resolved = 0;
			if (!id || !ser->ResolveRefID(id, &resolved) || !resolved) continue;
			if (auto entry = Find(resolved, true)) { entry->open = true; entry->restored = true; }
		}
	}
}
