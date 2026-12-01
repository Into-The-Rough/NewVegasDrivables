#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "WetRoads.h"
#include "RoadWetness.h"
#include "RoadSurfaceModel.h"
#include "SceneApi.h"
#include "Log.h"
#include "internal/netimmerse.h"
#include <cstdio>
#include <cstring>

namespace Drivables::WetRoads {
	constexpr unsigned kMaxGrid = 11, kMaxVisits = 32768, kCapacity = 1024, kMaxDepth = 8;
	//texture reads are synchronous the first time, a pass turns over this many shapes at most
	constexpr unsigned kSwapsPerPass = 16;
	constexpr float kScanSeconds = 1.0f;
	//the look turns over half soaked and holds until well dried, so a drying road does not flicker
	constexpr float kWetAt = 0.5f, kDryAt = 0.3f;
	//a texture set record hands a property a set of another class, laid out differently
	constexpr UInt32 kVtbl_BSShaderTextureSet = 0x102C04C;

	//paths under Data\Textures
	struct Twin {
		const char* dry;
		const char* dryNormal;
		const char* wet;
		const char* wetNormal;
	};

	static const Twin kTwins[] = {
		{"landscape\\roads\\roadwastelandstrip01.dds", "landscape\\roads\\roadwasteland01_n.dds",
			"drivables\\wet\\roadwastelandstrip01.dds", "drivables\\wet\\roadwasteland01_n.dds"},
		{"drivables\\repconn_arena\\asphalt.dds", "drivables\\repconn_arena\\asphalt_n.dds",
			"drivables\\wet\\repconn_asphalt.dds", "drivables\\wet\\repconn_asphalt_n.dds"},
	};

	static UInt32 s_ids[kCapacity];
	static unsigned s_count = 0;
	static float s_wait = 0;
	static bool s_wet = false, s_everWet = false, s_busy = false;

	//road pieces and the mod's own statics, the texture twin decides which shapes turn over
	static bool Candidate(TESObjectREFR* ref)
	{
		if (!ref || !ref->baseForm || ref->IsDeleted()) return false;
		TESForm* base = ref->baseForm;
		if (base->typeID != kFormType_TESObjectSTAT && base->typeID != kFormType_BGSStaticCollection) return false;
		const char* model = base->GetModelPath();
		return model && (RoadSurfaceModel(model) || !_strnicmp(model, "drivables\\", 10));
	}

	static void Collect(TESObjectCELL* cell, unsigned& visits)
	{
		if (!cell || !cell->IsAttached()) return;
		cell->RefLockEnter();
		for (auto it = cell->objectList.Begin(); it && visits < kMaxVisits && s_count < kCapacity; ++it, ++visits) {
			TESObjectREFR* ref = it.Get();
			if (Candidate(ref) && ref->GetRefNiNode()) s_ids[s_count++] = ref->refID;
		}
		cell->RefLockLeave();
	}

	static const char* Tail(const char* path)
	{
		if (!path) return "";
		if (!_strnicmp(path, "data\\", 5)) path += 5;
		if (!_strnicmp(path, "textures\\", 9)) path += 9;
		return path;
	}

	//0x592D20 builds a record's set the same way: a fresh set, slot paths under Data\Textures through
	//vtable +0x94, installed on the property at +0xA4, then the property rereads its six textures
	static bool Retexture(BSShaderPPLightingProperty* shader, const char* diffuse, const char* normal)
	{
		BSShaderTextureSet* old = shader->textureSet;
		//0xB66AD0 walks all six of the property's texture slots without a check
		for (NiTexture** slot : shader->srcTextures)
			if (!slot) return false;
		BSShaderTextureSet* fresh = old ? BSShaderTextureSet::Create() : nullptr;
		if (!fresh) return false;
		auto setPath = (void(__thiscall*)(BSShaderTextureSet*, UInt32, const char*))(*(UInt32**)fresh)[37];
		char path[MAX_PATH];
		for (UInt32 slot = 0; slot < 6; ++slot) {
			const char* swapped = slot == 0 ? diffuse : slot == 1 ? normal
																  : nullptr;
			const char* kept = old->textures[slot].m_data;
			if (swapped) {
				sprintf_s(path, "Data\\Textures\\%s", swapped);
				setPath(fresh, slot, path);
			} else if (kept && *kept) setPath(fresh, slot, kept);
		}
		ThisCall<void>(0x48B2F0, shader, fresh);
		ThisCall<void>(0xB66AD0, shader, 0, 0);
		((void(__thiscall*)(void*))(*(UInt32**)shader)[66])(shader);
		shader->lastRenderPassState = 0;
		return true;
	}

	static unsigned Walk(NiAVObject* object, bool wet, unsigned room, unsigned depth)
	{
		if (!object || !room || depth > kMaxDepth) return 0;
		if (NiNode* node = object->GetNiNode()) {
			if (node->m_children.Size() && !node->m_children.data) return 0;
			unsigned swapped = 0;
			for (unsigned i = 0; i < node->m_children.Size() && swapped < room; i++)
				swapped += Walk(node->m_children[i], wet, room - swapped, depth + 1);
			return swapped;
		}
		if (!object->GetNiGeometry()) return 0;
		BSShaderProperty* property = ((NiGeometry*)object)->shaderProp;
		if (!property || property->shaderType != BSShaderProperty::kType_PPLighting) return 0;
		auto* shader = (BSShaderPPLightingProperty*)property;
		if (!shader->textureSet || *(UInt32*)shader->textureSet != kVtbl_BSShaderTextureSet) return 0;
		const char* diffuse = Tail(shader->textureSet->textures[0].m_data);
		const char* normal = Tail(shader->textureSet->textures[1].m_data);
		for (const Twin& twin : kTwins) {
			const char* from = wet ? twin.dry : twin.wet;
			const char* fromNormal = wet ? twin.dryNormal : twin.wetNormal;
			if (_stricmp(diffuse, from) || _stricmp(normal, fromNormal)) continue;
			return Retexture(shader, wet ? twin.wet : twin.dry, wet ? twin.wetNormal : twin.dryNormal) ? 1 : 0;
		}
		return 0;
	}

	static void Scan()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectCELL* parent = pc ? pc->parentCell : nullptr;
		if (!parent || parent->IsInterior()) return;
		s_count = 0;
		unsigned visits = 0;
		Collect(parent, visits);
		TESWorldSpace* world = parent->worldSpace;
		TES* tes = TES::GetSingleton();
		GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
		if (world && grid && grid->gridCells && grid->gridSize <= kMaxGrid)
			for (UInt32 i = 0; i < grid->gridSize * grid->gridSize; ++i) {
				TESObjectCELL* cell = grid->gridCells[i];
				if (cell && cell != parent && cell->worldSpace == world) Collect(cell, visits);
			}
		//the cell locks are released, each piece is found again by id before its shapes are touched
		unsigned swapped = 0;
		for (unsigned i = 0; i < s_count && swapped < kSwapsPerPass; ++i) {
			TESForm* form = LookupForm(s_ids[i]);
			if (!form || !form->GetIsReference()) continue;
			TESObjectREFR* ref = (TESObjectREFR*)form;
			if (!Candidate(ref) || !ref->parentCell || !ref->parentCell->IsAttached()) continue;
			swapped += Walk(ref->GetRefNiNode(), s_wet, kSwapsPerPass - swapped, 0);
		}
		if (swapped) Log("wet roads: %u shapes turned %s, %u pieces in view", swapped, s_wet ? "wet" : "dry", s_count);
	}

	void Update(float dt)
	{
		float amount = RoadWetness::g_amount;
		bool wet = s_wet ? amount > kDryAt : amount > kWetAt;
		if (wet != s_wet) {
			s_wet = wet;
			s_wait = 0;
		}
		s_everWet |= wet;
		//a session that never sees rain never scans
		if (!s_everWet || s_busy || !(dt > 0)) return;
		s_wait -= dt;
		if (s_wait > 0) return;
		s_wait = kScanSeconds;
		s_busy = true;
		Scan();
		s_busy = false;
	}

	void Reset()
	{
		s_count = 0;
		s_wait = 0;
	}
}
