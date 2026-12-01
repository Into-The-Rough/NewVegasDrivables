#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "drivables/SceneApi.h"
#include "drivables/RideApi.h"
#include "drivables/OneBody.h"
#include "drivables/VehicleDirt.h"
#include "drivables/VehicleDirtPolicy.h"
#include "drivables/HorseCoatWeather.h"
#include "drivables/CarCrush.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Drivables::VehicleDirt
{
	namespace Policy = VehicleDirtPolicy;
	constexpr char kPrefix[] = "DrvDirt";
	constexpr unsigned kMaxShapes = 16;
	constexpr unsigned kMaxNodes = 1024;
	constexpr unsigned kMaxDepth = 24;
	constexpr unsigned kAuditFrames = 15;

	//shared with the session steps under s_mutex
	struct Entry
	{
		float dirt = 0;
		float x = 0, y = 0, z = 0;
		bool placed = false;
		bool borrowed = false;
	};
	//main thread only, so scene writes never run under s_mutex
	struct Look
	{
		float applied = -1;
		UInt32 identity = 0, root = 0;
		UInt32 shapes[kMaxShapes] = {}, materials[kMaxShapes] = {};
	};
	struct Sample { UInt32 id; float dirt; bool borrowed; };
	static std::unordered_map<UInt32, Entry> s_entries;
	static std::unordered_map<UInt32, Look> s_looks;
	static std::mutex s_mutex;
	static std::vector<Sample> s_audit;
	static std::vector<UInt32> s_rained;
	static unsigned s_frames = 0;
	static unsigned s_rush = 0;
	static float s_elapsed = 0;
	static bool s_enabled = true;

	static TESObjectREFR* Resolve(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() ? ref : nullptr;
	}

	static void Collect(NiAVObject* object, NiGeometry** out, unsigned& count, unsigned& budget, unsigned depth)
	{
		if (!object || !budget || depth > kMaxDepth) return;
		--budget;
		if (NiGeometry* geometry = object->GetNiGeometry()) {
			const char* name = object->GetName();
			if (name && !std::strncmp(name, kPrefix, sizeof(kPrefix) - 1) && count < kMaxShapes) out[count++] = geometry;
			return;
		}
		NiNode* node = object->GetNiNode();
		if (!node || (node->m_children.Size() && !node->m_children.data)) return;
		for (unsigned i = 0; i < node->m_children.Size() && budget; ++i)
			Collect(node->m_children[i], out, count, budget, depth + 1);
	}

	static unsigned Collect(NiNode* root, NiGeometry** out)
	{
		unsigned count = 0, budget = kMaxNodes;
		Collect(root, out, count, budget, 0);
		return count;
	}

	static bool Paintable(NiGeometry* shape)
	{
		BSShaderProperty* shader = shape->shaderProp;
		NiMaterialProperty* material = shape->materialProp;
		return shader && shader->shaderType == BSShaderProperty::kType_PPLighting && material && !material->m_controller;
	}

	static void Apply(TESObjectREFR* ref, NiNode* root, Look& look, float amount)
	{
		if ((UInt32)root != look.root || (UInt32)ref != look.identity) {
			std::memset(look.shapes, 0, sizeof(look.shapes));
			std::memset(look.materials, 0, sizeof(look.materials));
			look.root = (UInt32)root;
			look.identity = (UInt32)ref;
		}
		NiGeometry* shapes[kMaxShapes];
		unsigned count = Collect(root, shapes);
		for (unsigned i = 0; i < count; ++i) {
			NiGeometry* shape = shapes[i];
			if (!Paintable(shape)) continue;
			if (amount > 0) {
				unsigned slot = 0;
				while (slot < kMaxShapes && look.shapes[slot] && look.shapes[slot] != (UInt32)shape) ++slot;
				if (slot == kMaxShapes) continue;
				if (look.shapes[slot] != (UInt32)shape || look.materials[slot] != (UInt32)shape->materialProp) {
					//models share materials between references, so each skin's opacity gets its own copy
					CdeclCall(0xB57C60, shape);
					ThisCall(0xA5A040, shape); //niavobject::updateproperties
					look.shapes[slot] = (UInt32)shape;
					look.materials[slot] = (UInt32)shape->materialProp;
				}
				if (!Paintable(shape)) continue;
				NiMaterialProperty* material = shape->materialProp;
				//render setup multiplies this private material alpha by the engine-owned distance fade
				if (material->alpha != amount) {
					material->alpha = amount;
					++material->m_uiRevID;
					shape->shaderProp->lastRenderPassState = 0;
				}
			}
			shape->SetHidden(amount <= 0);
		}
		look.applied = amount;
	}

	static bool Outdoors(TESObjectREFR* ref)
	{
		return ref->parentCell && !ref->parentCell->IsInterior();
	}

	void Drive(UInt32 refID, float x, float y, float z, unsigned dustyWheels, unsigned groundedWheels, float dt)
	{
		if (!refID || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
		std::lock_guard<std::mutex> lock(s_mutex);
		if (!s_enabled) return;
		auto found = s_entries.find(refID);
		if (found == s_entries.end()) {
			if (s_entries.size() >= Policy::kMaxSaved) return;
			found = s_entries.emplace(refID, Entry()).first;
		}
		Entry& entry = found->second;
		if (entry.placed) {
			float dx = x - entry.x, dy = y - entry.y, dz = z - entry.z;
			entry.dirt = Policy::Drive(entry.dirt, std::sqrt(dx * dx + dy * dy + dz * dz), dustyWheels, groundedWheels, dt);
		}
		entry.x = x; entry.y = y; entry.z = z;
		entry.placed = true;
	}

	void Update(float dt, bool enabled)
	{
		if (std::isfinite(dt) && dt > 0 && dt < 1) s_elapsed += dt;
		//a part that just came off is audited every frame until its skins have been set once
		if (s_rush) --s_rush;
		if (++s_frames < kAuditFrames && !s_rush) return;
		s_frames = 0;
		float elapsed = s_elapsed;
		s_elapsed = 0;
		bool raining = enabled && elapsed > 0 && HorseCoatWeather::Raining();
		{
			std::lock_guard<std::mutex> lock(s_mutex);
			s_enabled = enabled;
			s_audit.clear();
			for (const auto& item : s_entries) s_audit.push_back({ item.first, item.second.dirt, item.second.borrowed });
		}
		s_rained.clear();
		static std::vector<UInt32> gone;
		gone.clear();
		for (const Sample& audit : s_audit) {
			TESObjectREFR* ref = Resolve(audit.id);
			NiNode* root = ref ? ref->GetRefNiNode() : nullptr;
			if (!ref && audit.borrowed) gone.push_back(audit.id);
			if (!root) continue;
			float dirt = audit.dirt;
			if (raining && Outdoors(ref)) {
				dirt = Policy::Rain(dirt, elapsed);
				s_rained.push_back(audit.id);
			}
			//the skin follows dents but not a crush, so a crushed body sheds it
			float amount = enabled && !CarCrush::IsBound(audit.id) ? Policy::Opacity(dirt) : 0;
			Look& look = s_looks[audit.id];
			if (amount == look.applied && (UInt32)root == look.root && (UInt32)ref == look.identity) continue;
			float previous = look.applied;
			bool first = previous < 0 || (UInt32)root != look.root;
			Apply(ref, root, look, amount);
			if (first || std::fabs(amount - previous) >= .1f || !amount)
				Log("vehicle dust: ref %08X root %08X amount %.0f%%", audit.id, (UInt32)root, amount * 100);
		}
		if (s_rained.empty() && gone.empty()) return;
		std::lock_guard<std::mutex> lock(s_mutex);
		for (UInt32 id : gone) {
			s_entries.erase(id);
			s_looks.erase(id);
		}
		for (UInt32 id : s_rained) {
			auto found = s_entries.find(id);
			if (found != s_entries.end()) found->second.dirt = Policy::Rain(found->second.dirt, elapsed);
		}
	}

	void Inherit(UInt32 partRefID, UInt32 vehicleRefID)
	{
		if (!partRefID || !vehicleRefID) return;
		std::lock_guard<std::mutex> lock(s_mutex);
		//a clean car's part still needs an entry, so its skins are hidden like the car's own
		auto source = s_entries.find(vehicleRefID);
		if (s_entries.size() >= Policy::kMaxSaved + 64) return;
		Entry& entry = s_entries[partRefID];
		entry.dirt = source == s_entries.end() ? 0 : source->second.dirt;
		entry.borrowed = true;
		s_frames = kAuditFrames;
		s_rush = 60;
	}

	bool Supports(TESObjectREFR* vehicle)
	{
		NiNode* root = vehicle ? vehicle->GetRefNiNode() : nullptr;
		NiGeometry* shapes[kMaxShapes];
		return root && Collect(root, shapes) > 0;
	}

	float Amount(UInt32 refID)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		auto found = s_entries.find(refID);
		return found == s_entries.end() ? 0 : found->second.dirt;
	}

	bool SetForDebug(UInt32 refID, float percent)
	{
		if (!std::isfinite(percent) || percent < 0 || percent > 100) return false;
		TESObjectREFR* ref = Resolve(refID);
		if (!ref || !IsDrivableRef(refID) || !Supports(ref) || CarCrush::IsBound(refID)) return false;
		std::lock_guard<std::mutex> lock(s_mutex);
		auto found = s_entries.find(refID);
		if (found == s_entries.end()) {
			if (s_entries.size() >= Policy::kMaxSaved) return false;
			found = s_entries.emplace(refID, Entry()).first;
		}
		found->second.dirt = percent / 100;
		s_frames = kAuditFrames;
		return true;
	}

	bool Wash(UInt32 refID)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		auto found = s_entries.find(refID);
		if (found == s_entries.end() || !Policy::Washable(found->second.dirt)) return false;
		found->second.dirt = 0;
		s_frames = kAuditFrames;
		Log("vehicle dust: washed %08X", refID);
		return true;
	}

	void Save(NVSESerializationInterface* ser)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		unsigned count = 0;
		for (const auto& item : s_entries) if (!item.second.borrowed && Policy::Save(item.second.dirt)) ++count;
		if (!ser || !ser->OpenRecord('DRDU', 1)) return;
		ser->WriteRecord32(count);
		for (const auto& item : s_entries)
			if (item.second.borrowed) continue;
			else if (UInt32 saved = Policy::Save(item.second.dirt)) {
				ser->WriteRecord32(item.first);
				ser->WriteRecord32(saved);
			}
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!ser || length < 4) return;
		unsigned count = ser->ReadRecord32();
		if (!Policy::RecordShape(version, length, count)) {
			Log("vehicle dust: rejected record version %u length %u count %u", version, length, count);
			return;
		}
		std::lock_guard<std::mutex> lock(s_mutex);
		unsigned loaded = 0;
		for (unsigned i = 0; i < count; ++i) {
			UInt32 saved = ser->ReadRecord32(), dirt = ser->ReadRecord32(), id = 0;
			if (!dirt || dirt > 10000 || !ser->ResolveRefID(saved, &id) || !id) continue;
			if (UInt32 migrated = OneBody::MigratedHullFor(id)) id = migrated;
			if (s_entries.size() >= Policy::kMaxSaved) break;
			s_entries[id].dirt = Policy::Load(dirt);
			++loaded;
		}
		Log("vehicle dust: loaded %u/%u", loaded, count);
	}

	void Reset()
	{
		//world resets and loads rebuild every model, so only the dust state is dropped here
		std::lock_guard<std::mutex> lock(s_mutex);
		s_entries.clear();
		s_looks.clear();
		s_frames = 0;
		s_elapsed = 0;
	}
}
