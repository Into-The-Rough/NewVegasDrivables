#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "internal/netimmerse.h"
#include "internal/class_vtbls.h"
#include "internal/utility.h"
#include "RaceActorPreload.h"
#include "SceneApi.h"
#include "Log.h"
#include <Windows.h>
#include <cstdio>
#include <cstring>

namespace Drivables::RaceActorPreload {
	constexpr unsigned kMaxTextures = 96, kMaxBases = 8, kMaxDepth = 12;
	constexpr UInt32 kUnloadFile = 0x445300;

	static NiTexture* s_textures[kMaxTextures];
	static unsigned s_textureCount = 0;
	static unsigned s_bases[kMaxBases];
	static unsigned s_baseCount = 0;

	//takes the one count the engine handed over with the texture
	static void Keep(NiTexture* texture)
	{
		if (!texture) return;
		bool held = s_textureCount == kMaxTextures;
		for (unsigned i = 0; !held && i < s_textureCount; i++) held = s_textures[i] == texture;
		if (held) {
			NiReleaseObject(texture);
			return;
		}
		//a source texture made with the engine's preload switch off has no device copy until it is first drawn
		if (*(UInt32*)texture == kVtbl_NiSourceTexture && !texture->textureData) ((NiSourceTexture*)texture)->CreateRendererData();
		s_textures[s_textureCount++] = texture;
	}

	//0xB55840 BSShaderManager::GetTexture(path, load, NiPointer&, needs mips, cube map) reads the texture cache first
	static void Texture(const char* path)
	{
		if (!path || !*path) return;
		NiTexture* texture = nullptr;
		CdeclCall<void>(0xB55840, path, true, &texture, true, false);
		Keep(texture);
	}

	static void Walk(NiAVObject* object, unsigned depth)
	{
		if (!object || depth > kMaxDepth) return;
		if (NiNode* node = object->GetNiNode()) {
			if (node->m_children.Size() && !node->m_children.data) return;
			for (unsigned i = 0; i < node->m_children.Size(); i++) Walk(node->m_children[i], depth + 1);
			return;
		}
		if (!object->GetNiGeometry()) return;
		BSShaderProperty* property = ((NiGeometry*)object)->shaderProp;
		if (!property || property->shaderType != BSShaderProperty::kType_PPLighting) return;
		BSShaderTextureSet* set = ((BSShaderPPLightingProperty*)property)->textureSet;
		if (!set || *(UInt32*)set != kVtbl_BSShaderTextureSet) return;
		for (unsigned slot = 0; slot < 6; slot++) {
			NiTexture* texture = nullptr;
			set->GetTexture(slot, &texture);
			Keep(texture);
		}
	}

	//the model is only read for its texture sets, the engine loads its own when the actor is met
	static void Model(const char* path)
	{
		ModelLoader* loader = ModelLoader::GetSingleton();
		if (!loader || !path || !*path) return;
		char full[MAX_PATH];
		snprintf(full, sizeof full, "meshes\\%s", path);
		Walk(loader->LoadModel(full, 0, true, false, false), 0);
		((void(__thiscall*)(void*, const char*, UInt8, int))kUnloadFile)(loader, full, 1, 1);
	}

	//what QueuedCharacter::QueueModels 0x441560 asks for: the race's skin and head, and what is worn
	static void Npc(TESNPC* npc)
	{
		bool female = npc->baseData.IsFemale();
		char path[MAX_PATH], twin[MAX_PATH];
		if (TESRace* race = npc->race.race) {
			//0x614640 TESRace::GetBodyTextureFileName, parts 2 to 4 are the upper body and the hands
			for (int part = 2; part <= 4; part++) {
				if (!ThisCall<bool>(0x614640, race, npc, part, path)) continue;
				Texture(path);
				twin[0] = 0;
				//0xB4F5E0 BSShaderManager::GetModifiedTextureFilename, as BipedAnim::QueueSkinTexture 0x4AC130 names the normal map
				CdeclCall<void>(0xB4F5E0, twin, path, "_n", true);
				Texture(twin);
			}
			//head, ears, mouth, teeth and tongue, as BSFaceGenManager::QueueHeadParts 0x657150 names them
			for (unsigned part = 0; part < 6; part++) {
				const char* model = race->faceModels[female][part].nifPath.m_data;
				const char* texture = race->faceTextures[female][part].ddsPath.m_data;
				if (!model || !*model || !texture || !*texture) continue;
				snprintf(path, sizeof path, "Textures\\%s", texture);
				Texture(path);
				CdeclCall<void>(0x48E660, path, twin);
				Texture(twin);
			}
		}
		for (auto item = npc->container.formCountList.Begin(); item; ++item) {
			TESForm* form = item.Get() ? item->form : nullptr;
			if (!form) continue;
			if (form->typeID == kFormType_TESObjectARMO) {
				TESModelTextureSwap* worn = ((TESObjectARMO*)form)->bipedModel.bipedModel;
				const char* fitted = worn[female].nifPath.m_data;
				Model(fitted && *fitted ? fitted : worn[0].nifPath.m_data);
			} else if (form->typeID == kFormType_TESObjectWEAP)
				Model(((TESObjectWEAP*)form)->textureSwap.nifPath.m_data);
		}
	}

	void Release()
	{
		for (unsigned i = 0; i < s_textureCount; i++) NiReleaseObject(s_textures[i]);
		s_textureCount = s_baseCount = 0;
	}

	void Hold(const unsigned* bases, unsigned count)
	{
		if (count > kMaxBases) count = kMaxBases;
		if (count == s_baseCount && (!count || !memcmp(bases, s_bases, count * sizeof *bases))) return;
		Release();
		DWORD start = GetTickCount();
		unsigned actors = 0;
		for (unsigned i = 0; i < count; i++) {
			s_bases[i] = bases[i];
			TESForm* form = LookupForm(bases[i]);
			if (!form || form->typeID != kFormType_TESNPC) continue;
			Npc((TESNPC*)form);
			actors++;
		}
		s_baseCount = count;
		if (actors) Log("race actors: %u kinds, %u textures held, %lu ms", actors, s_textureCount, GetTickCount() - start);
	}
}
