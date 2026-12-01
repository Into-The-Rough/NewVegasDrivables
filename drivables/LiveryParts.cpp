#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "drivables/LiveryParts.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "internal/netimmerse.h"
#include <cstring>
#include <cmath>

namespace Drivables::LiveryParts
{
	constexpr unsigned kMaxSwaps = 48;
	constexpr unsigned kMaxDepth = 16;
	struct Swap { const char* shape; BGSTextureSet* set; };
	struct Pending { UInt32 part = 0; TESForm* base = nullptr; float age = 0; };
	constexpr unsigned kMaxPending = 8;
	constexpr float kPendingLife = 3.0f;
	static Pending s_pending[kMaxPending];

	//the engine's own swap path: a shader texture set built from the record, cloned onto the
	//property at +0xA4, then the property's texture refresh
	struct Pin { TESForm* base = nullptr; NiNode* node = nullptr; };
	constexpr unsigned kMaxPins = 16;
	static Pin s_pins[kMaxPins];

	static void Release(NiRefObject* object)
	{
		if (!InterlockedDecrement((volatile LONG*)&object->m_uiRefCount)) object->Free();
	}

	//Clone3D hands the first ref of a model the cached template itself while only the loader holds it, a
	//second reference on the template makes every part a clone, so paint never reaches the cache
	static NiNode* Template(TESForm* base)
	{
		if (!base) return nullptr;
		Pin* slot = nullptr;
		for (Pin& pin : s_pins)
			if (pin.base == base) { slot = &pin; break; }
		if (!slot)
			for (Pin& pin : s_pins)
				if (!pin.base) { slot = &pin; break; }
		if (!slot) return nullptr;
		const char* path = base->GetModelPath();
		ModelLoader* loader = ModelLoader::GetSingleton();
		NiNode* node = path && path[0] && loader ? loader->LoadModel(path, 0, true, false, false) : nullptr;
		if (node != slot->node) {
			if (slot->node) Release(slot->node);
			if (node) InterlockedIncrement((volatile LONG*)&node->m_uiRefCount);
			slot->node = node;
		}
		slot->base = base;
		return node;
	}

	static bool Owned(NiAVObject* root, TESForm* base, UInt32 partID)
	{
		if (root != Template(base)) return true;
		Log("livery: part %08X uses the cached model itself, not painted", partID);
		return false;
	}

	static bool Retexture(NiGeometry* shape, BGSTextureSet* set)
	{
		BSShaderPPLightingProperty* shader = (BSShaderPPLightingProperty*)shape->shaderProp;
		if (!shader || !set) return false;
		//only the lighting shader family carries a texture set, the engine's own swap skips the rest
		if (shader->shaderType < 8 || shader->shaderType > 12) return false;
		void* textures = ThisCall<void*>(0x592D20, set);
		if (!textures) return false;
		ThisCall<void>(0x48B2F0, shader, textures);
		//releases the six resolved textures and reads them back from the new set, a cached model keeps its old sheets otherwise
		ThisCall<void>(0xB66AD0, shader, 0, 0);
		((void(__thiscall*)(void*))(*(UInt32**)shader)[66])(shader);
		shader->lastRenderPassState = 0;
		return true;
	}

	static unsigned Walk(NiAVObject* object, const Swap* swaps, unsigned count, unsigned depth)
	{
		if (!object || depth > kMaxDepth) return 0;
		unsigned applied = 0;
		if (NiNode* node = object->GetNiNode()) {
			if (node->m_children.Size() && !node->m_children.data) return 0;
			for (unsigned i = 0; i < node->m_children.Size(); i++)
				applied += Walk(node->m_children[i], swaps, count, depth + 1);
			return applied;
		}
		if (!object->GetNiGeometry()) return 0;
		const char* name = object->GetName();
		if (!name) return 0;
		for (unsigned i = 0; i < count; i++)
			if (!strcmp(name, swaps[i].shape)) {
				if (Retexture((NiGeometry*)object, swaps[i].set)) applied++;
				break;
			}
		return applied;
	}

	unsigned ApplyModel(TESForm* vehicleBase, NiAVObject* root, const char* why)
	{
		if (!vehicleBase || !root) return 0;
		if (vehicleBase->typeID != kFormType_TESObjectCONT) {
			Log("livery: %s base %08X is type %u, no swaps", why, vehicleBase->refID, vehicleBase->typeID);
			return 0;
		}
		TESModelTextureSwap& model = ((TESObjectCONT*)vehicleBase)->model;
		Swap swaps[kMaxSwaps];
		unsigned count = 0;
		unsigned entries = 0;
		for (auto* entry = model.textureList.Head(); entry && count < kMaxSwaps; entry = entry->next) {
			TESModelTextureSwap::Texture* texture = entry->data;
			if (!texture || !texture->textureName[0]) continue;
			entries++;
			//the engine resolves the record's form id to the texture set itself on load, the field holds that pointer
			TESForm* form = (TESForm*)texture->textureID;
			if (!form || form->typeID != kFormType_BGSTextureSet) continue;
			swaps[count++] = { texture->textureName, (BGSTextureSet*)form };
		}
		if (!count) {
			if (entries) Log("livery: %s base %08X has %u swap entries but no texture sets", why, vehicleBase->refID, entries);
			return 0;
		}
		unsigned applied = Walk(root, swaps, count, 0);
		Log("livery: %s base %08X took %u of %u swaps", why, vehicleBase->refID, applied, count);
		return applied;
	}

	void Prepare(TESForm* partBase)
	{
		Template(partBase);
	}

	void Apply(TESObjectREFR* part, TESObjectREFR* vehicle)
	{
		if (!part || !vehicle || !vehicle->baseForm) return;
		if (NiAVObject* root = (NiAVObject*)part->GetRefNiNode()) {
			if (!Owned(root, part->baseForm, part->refID)) return;
			ApplyModel(vehicle->baseForm, root, "part");
			return;
		}
		for (Pending& pending : s_pending)
			if (!pending.part) { pending = { part->refID, vehicle->baseForm, 0 }; return; }
	}

	void Update(float dt)
	{
		for (Pending& pending : s_pending) {
			if (!pending.part) continue;
			TESForm* form = LookupForm(pending.part);
			TESObjectREFR* ref = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
			NiAVObject* root = ref ? (NiAVObject*)ref->GetRefNiNode() : nullptr;
			if (root && Owned(root, ref->baseForm, pending.part)) {
				ApplyModel(pending.base, root, "part late");
			}
			pending.age += std::isfinite(dt) && dt > 0 ? dt : 0;
			if (root || !ref || pending.age > kPendingLife) pending = Pending();
		}
	}
}
