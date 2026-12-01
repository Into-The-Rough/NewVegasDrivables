#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/SceneApi.h"
#include "drivables/HorseAppearance.h"
#include "drivables/HorseCoatMaterial.h"
#include "drivables/HorseCoatBuildPolicy.h"
#include "drivables/Log.h"
#include "internal/class_vtbls.h"
#include <cstring>
#include <cmath>

namespace Drivables::HorseCoatMaterial
{
	constexpr UInt32 kCapacity = 64;
	constexpr UInt32 kSlots = 6;
	constexpr UInt32 kLayers = 2;
	constexpr UInt32 kShaderSlot = 3;
	constexpr UInt32 kMaterialSlot = 2;
	constexpr UInt32 kGetProperty = 0xA59D30;
	constexpr UInt32 kAttachProperty = 0x439410;
	constexpr UInt32 kRefreshProperties = 0xA5A040;
	constexpr float kWetGloss = 180.0f;
	constexpr float kWetGain = 1.75f;
	constexpr float kWetStep = 0.01f;

	struct Snapshot
	{
		UInt32 shader = 0, set = 0, material = 0, flags1 = 0, flags2 = 0;
		UInt32 arrays[kSlots] = {}, textures[kSlots][kLayers] = {};
		char paths[kSlots][MAX_PATH] = {};
		float specular[3] = {}, gloss = 0, alpha = 0;
	};

	struct Entry
	{
		UInt32 refID = 0, root = 0, body = 0;
		BSShaderPPLightingProperty* original = nullptr;
		BSShaderPPLightingProperty* shader = nullptr;
		NiMaterialProperty* originalMaterial = nullptr;
		NiMaterialProperty* material = nullptr;
		Snapshot clean, applied;
		float wet = 0;
		bool clear = false, blocked = false;
	};

	static Entry s_entries[kCapacity];
	static bool s_busy = false, s_cancel = false, s_reset = false;
	static UInt32 s_active = 0;

	struct Scene
	{
		NiNode* root = nullptr;
		NiGeometry* body = nullptr;
		Scene() = default;
		Scene(const Scene&) = delete;
		~Scene()
		{
			NiReplaceObject(&body, nullptr);
			NiReplaceObject(&root, nullptr);
		}
		bool Load(UInt32 refID)
		{
			TESForm* form = refID ? LookupForm(refID) : nullptr;
			if (!form || !form->GetIsReference() || !form->IsActor()) return false;
			auto* horse = (TESObjectREFR*)form;
			if (horse->IsDeleted() || !horse->baseForm
				|| !HorseAppearance::IsBase(horse->baseForm->refID)) return false;
			NiReplaceObject(&root, horse->GetRefNiNode());
			if (!root) return false;
			NiFixedString name = NiFixedString::Intern("Horse Body");
			NiAVObject* object = root->GetObjectByName(&name);
			if (object) NiReplaceObject(&body, object->GetNiGeometry());
			return body != nullptr;
		}
		bool Same(const Entry& entry) const
		{
			return body && (UInt32)root == entry.root && (UInt32)body == entry.body;
		}
	};

	static Entry* Find(UInt32 refID)
	{
		if (refID) for (auto& entry : s_entries) if (entry.refID == refID) return &entry;
		return nullptr;
	}

	static bool SupportedShader(BSShaderPPLightingProperty* shader)
	{
		if (!shader || *(UInt32*)shader != kVtbl_BSShaderPPLightingProperty || shader->m_controller
			|| !shader->textureSet || *(UInt32*)shader->textureSet != kVtbl_BSShaderTextureSet
			|| shader->word0A8 != kLayers || shader->word0AA) return false;
		for (UInt32 i = 0; i < kSlots; ++i) if (!shader->srcTextures[i]) return false;
		return true;
	}

	static bool Supported(BSShaderPPLightingProperty* shader, NiMaterialProperty* material)
	{
		return SupportedShader(shader) && material && *(UInt32*)material == kVtbl_NiMaterialProperty
			&& !material->m_controller && !material->isExternalEmit;
	}

	static void LogTexture(UInt32 refID, const Scene& scene, const char* phase, const char* requested)
	{
		auto* shader = (BSShaderPPLightingProperty*)scene.body->shaderProp;
		if (!shader || *(UInt32*)shader != kVtbl_BSShaderPPLightingProperty) return;
		auto* texture = shader->srcTextures[0] ? shader->srcTextures[0][0] : nullptr;
		const char* loaded = nullptr;
		//native getfilename returns the fixed string at +0x30; exact-type read adds no callbacks
		if (texture && *(UInt32*)texture == kVtbl_NiSourceTexture)
			loaded = ((NiSourceTexture*)texture)->ddsPath1;
		Log("horse coat: texture %s ref=%08X root=%p body=%p shader=%p index=%u requested=\"%s\" loaded=\"%s\" texture=%p type=%08X data=%p",
			phase, (unsigned)refID, (void*)scene.root, (void*)scene.body, (void*)shader, shader->shaderIndex,
			requested, loaded ? loaded : texture ? "<unsupported-or-empty>" : "<none>",
			(void*)texture, texture ? (unsigned)*(UInt32*)texture : 0, texture ? (void*)texture->textureData : nullptr);
	}

	static bool ReadShader(BSShaderPPLightingProperty* shader, Snapshot& value)
	{
		if (!SupportedShader(shader)) return false;
		TempNiRefObject keepShader(shader);
		auto* set = shader->textureSet;
		TempNiRefObject keepSet(set);
		value.shader = (UInt32)shader;
		value.set = (UInt32)set;
		value.flags1 = shader->flags1;
		value.flags2 = shader->flags2;
		for (UInt32 i = 0; i < kSlots; ++i) {
			const char* path = set->GetTextureFilename(i);
			if (path && strlen(path) >= MAX_PATH) return false;
			strcpy_s(value.paths[i], path ? path : "");
			value.arrays[i] = (UInt32)shader->srcTextures[i];
			for (UInt32 j = 0; j < kLayers; ++j)
				value.textures[i][j] = (UInt32)shader->srcTextures[i][j];
		}
		return shader->textureSet == set && SupportedShader(shader);
	}

	static bool ReadMaterial(NiMaterialProperty* material, Snapshot& value)
	{
		if (!material || *(UInt32*)material != kVtbl_NiMaterialProperty
			|| material->m_controller || material->isExternalEmit) return false;
		value.material = (UInt32)material;
		value.gloss = material->glossiness;
		value.alpha = material->alpha;
		memcpy(value.specular, &material->specularRGB, sizeof(value.specular));
		if (!std::isfinite(value.gloss) || !std::isfinite(value.alpha)) return false;
		for (float v : value.specular) if (!std::isfinite(v)) return false;
		return true;
	}

	static bool Read(BSShaderPPLightingProperty* shader, NiMaterialProperty* material, Snapshot& out)
	{
		TempNiRefObject keepMaterial(material);
		Snapshot value;
		if (!ReadShader(shader, value) || !ReadMaterial(material, value)) return false;
		out = value;
		return true;
	}

	static bool SameShader(const Snapshot& a, const Snapshot& b)
	{
		return a.shader == b.shader && a.set == b.set
			&& a.flags1 == b.flags1 && a.flags2 == b.flags2
			&& !memcmp(a.arrays, b.arrays, sizeof(a.arrays))
			&& !memcmp(a.textures, b.textures, sizeof(a.textures))
			&& !memcmp(a.paths, b.paths, sizeof(a.paths));
	}

	static bool SameMaterial(const Snapshot& a, const Snapshot& b)
	{
		return a.material == b.material && !memcmp(a.specular, b.specular, sizeof(a.specular))
			&& a.gloss == b.gloss && a.alpha == b.alpha;
	}

	static bool Same(const Snapshot& a, const Snapshot& b)
	{
		return SameShader(a, b) && SameMaterial(a, b);
	}

	static bool PathIs(const char* path, const char* relative)
	{
		if (!path || strlen(path) >= MAX_PATH) return false;
		char normalized[MAX_PATH];
		strcpy_s(normalized, path);
		for (char* c = normalized; *c; ++c) if (*c == '/') *c = '\\';
		path = normalized;
		if (!_strnicmp(path, "data\\", 5)) path += 5;
		if (!_strnicmp(path, "textures\\", 9)) path += 9;
		return !_stricmp(path, relative);
	}

	static int Index(const Snapshot& source)
	{
		for (UInt32 i = 0; i < HorseCoatBuildPolicy::kCoats; ++i) {
			char diffuse[MAX_PATH], normal[MAX_PATH];
			HorseCoatBuildPolicy::CoatFile(i, diffuse, sizeof(diffuse));
			HorseCoatBuildPolicy::CoatNormalFile(i, normal, sizeof(normal));
			if (PathIs(source.paths[0], diffuse + sizeof("textures\\") - 1) && PathIs(source.paths[1], normal + sizeof("textures\\") - 1)) return i;
		}
		return -1;
	}

	static bool OwnsShader(NiGeometry* body, BSShaderPPLightingProperty* shader)
	{
		return shader && body->shaderProp == shader
			&& ThisCall<BSShaderPPLightingProperty*>(kGetProperty, body, kShaderSlot) == shader
			&& body->shaderProp == shader;
	}

	static bool OwnsMaterial(NiGeometry* body, NiMaterialProperty* material)
	{
		return material && body->materialProp == material
			&& ThisCall<NiMaterialProperty*>(kGetProperty, body, kMaterialSlot) == material
			&& body->materialProp == material;
	}

	static bool Consistent(NiGeometry* body)
	{
		return ThisCall<BSShaderPPLightingProperty*>(kGetProperty, body, kShaderSlot) == body->shaderProp
			&& ThisCall<NiMaterialProperty*>(kGetProperty, body, kMaterialSlot) == body->materialProp;
	}

	static const void* Cached(NiGeometry* body, UInt32 slot)
	{
		return slot == kShaderSlot ? (const void*)body->shaderProp : body->materialProp;
	}

	static bool SiblingConsistent(NiGeometry* body, UInt32 slot)
	{
		UInt32 sibling = slot == kShaderSlot ? kMaterialSlot : kShaderSlot;
		return ThisCall<void*>(kGetProperty, body, sibling) == Cached(body, sibling);
	}

	template<class T> static bool Replace(NiGeometry* body, T* from, T* to, UInt32 slot)
	{
		//the sdk getter reads only the cache; native list ownership must also match
		if (!Consistent(body) || ThisCall<T*>(kGetProperty, body, slot) != from) return false;
		if (slot == kShaderSlot) {
			auto* outgoing = (BSShaderPPLightingProperty*)from;
			auto* incoming = (BSShaderPPLightingProperty*)to;
			if (outgoing->lastLight || incoming->lastLight) return false;
			//native removal follows body->shaderProp and unlinks both sides before the shader is detached
			CdeclCall(0xB5B0E0, body);
			if (!Consistent(body) || ThisCall<T*>(kGetProperty, body, slot) != from
				|| !outgoing->illuminatingLights.Empty()) return false;
			outgoing->lastRenderPassState = 0;
			incoming->lastRenderPassState = 0;
		}
		ThisCall(0x654640, body, from);
		bool empty = ThisCall<T*>(kGetProperty, body, slot) == nullptr;
		if (Cached(body, slot) != from || !SiblingConsistent(body, slot)) {
			if (empty) ThisCall(kAttachProperty, body, from);
			return false;
		}
		if (empty) ThisCall(kAttachProperty, body, to);
		if ((Cached(body, slot) != from && Cached(body, slot) != to) || !SiblingConsistent(body, slot)) return false;
		ThisCall(kRefreshProperties, body);
		return empty && ThisCall<T*>(kGetProperty, body, slot) == to;
	}

	static bool Owned(const Entry& entry, const Scene& scene)
	{
		return scene.Same(entry) && OwnsShader(scene.body, entry.shader)
			&& OwnsMaterial(scene.body, entry.material ? entry.material : entry.originalMaterial);
	}

	static bool Unchanged(const Entry& entry)
	{
		Snapshot source, current;
		return Read(entry.original, entry.originalMaterial, source) && Same(source, entry.clean)
			&& Read(entry.shader, entry.material ? entry.material : entry.originalMaterial, current)
			&& Same(current, entry.applied);
	}

	static void Release(Entry& entry, bool block = false)
	{
		Entry old = entry;
		entry = {};
		Scene scene;
		if (scene.Load(old.refID) && scene.Same(old)) {
			Snapshot current;
			bool shaderOwned = OwnsShader(scene.body, old.shader)
				&& ReadShader(old.shader, current) && SameShader(current, old.applied);
			bool materialOwned = OwnsMaterial(scene.body, old.material)
				&& ReadMaterial(old.material, current) && SameMaterial(current, old.applied);
			block |= old.blocked;
			if (old.shader) block |= !Owned(old, scene) || !shaderOwned || (old.material && !materialOwned);
			//refresh touches both caches; an incoherent foreign slot cannot be safely refreshed
			if (Consistent(scene.body) && materialOwned && OwnsMaterial(scene.body, old.material))
				Replace(scene.body, old.material, old.originalMaterial, kMaterialSlot);
			if (Consistent(scene.body) && shaderOwned && OwnsShader(scene.body, old.shader)
				&& ReadShader(old.shader, current) && SameShader(current, old.applied)) {
				LogTexture(old.refID, scene, "clear-before", old.clean.paths[0]);
				if (Replace(scene.body, old.shader, old.original, kShaderSlot) && scene.body->shaderProp == old.original)
					LogTexture(old.refID, scene, "clear-after", old.clean.paths[0]);
			}
			if (old.shader) block |= !OwnsShader(scene.body, old.original)
				|| !OwnsMaterial(scene.body, old.originalMaterial);
			if (block && !s_reset) {
				entry.refID = old.refID;
				entry.root = old.root;
				entry.body = old.body;
				entry.blocked = true;
			}
		}
		NiReplaceObject(&old.material, nullptr);
		NiReplaceObject(&old.originalMaterial, nullptr);
		NiReplaceObject(&old.shader, nullptr);
		NiReplaceObject(&old.original, nullptr);
	}

	struct Operation
	{
		explicit Operation(UInt32 refID = 0)
		{
			s_busy = true;
			s_active = refID;
			s_cancel = false;
		}
		~Operation()
		{
			for (UInt32 i = 0; i < kCapacity; ++i) {
				Entry* pending = nullptr;
				for (auto& entry : s_entries)
					if (entry.refID && (s_reset || entry.clear || (s_cancel && !entry.blocked && entry.refID == s_active))) {
						pending = &entry;
						break;
					}
				if (!pending) break;
				Release(*pending);
			}
			s_reset = s_cancel = s_busy = false;
			s_active = 0;
		}
	};

	static bool Isolated(const Entry& entry, const Snapshot& value)
	{
		const auto& clean = entry.clean;
		if (value.set == clean.set || value.shader == clean.shader) return false;
		for (UInt32 i = 0; i < kSlots; ++i) {
			if (value.arrays[i] == clean.arrays[i]) return false;
			if (i >= 2 && strcmp(value.paths[i], clean.paths[i])) return false;
			for (UInt32 j = 0; j < kLayers; ++j)
				if ((i >= 2 || j) && value.textures[i][j] != clean.textures[i][j]) return false;
		}
		return value.textures[0][0] && value.textures[1][0]
			&& (!entry.material || value.material != clean.material);
	}

	static bool Wet(Entry& entry, const Scene& scene, float wet)
	{
		if (!entry.material && wet > 0) {
			if (!(entry.shader->flags1 & BSShaderProperty::kFlag1_Specular)
				|| !OwnsMaterial(scene.body, entry.originalMaterial)) return false;
			//ordinary material clones share; native uniqueness copies a controller-free material
			CdeclCall(0xB57C60, scene.body);
			auto* material = ThisCall<NiMaterialProperty*>(kGetProperty, scene.body, kMaterialSlot);
			if (material && material != entry.originalMaterial && *(UInt32*)material == kVtbl_NiMaterialProperty)
				NiReplaceObject(&entry.material, material);
			entry.applied.material = (UInt32)entry.material;
			ThisCall(kRefreshProperties, scene.body);
			Scene fresh;
			Snapshot current;
			if (s_cancel || !fresh.Load(entry.refID) || !Owned(entry, fresh) || !entry.material
				|| !Supported(entry.shader, entry.material)
				|| !ReadMaterial(entry.material, current) || !SameMaterial(current, entry.applied)) return false;
		}
		if (entry.material && (wet != entry.wet || !entry.applied.material)) {
			entry.material->glossiness = entry.clean.gloss + (kWetGloss - entry.clean.gloss) * wet;
			for (UInt32 i = 0; i < 3; ++i)
				entry.material->specularRGB[i] = entry.clean.specular[i] * (1.0f + (kWetGain - 1.0f) * wet);
			++entry.material->m_uiRevID;
			entry.shader->lastRenderPassState = 0;
			entry.applied.gloss = entry.material->glossiness;
			memcpy(entry.applied.specular, &entry.material->specularRGB, sizeof(entry.applied.specular));
		}
		entry.wet = wet;
		return true;
	}

	static bool Installed(Entry& entry)
	{
		Scene scene;
		Snapshot current;
		return !s_cancel && Read(entry.shader, entry.material ? entry.material : entry.originalMaterial, current)
			&& Same(current, entry.applied)
			&& Isolated(entry, entry.applied) && scene.Load(entry.refID) && Owned(entry, scene)
			&& Unchanged(entry) && !s_cancel;
	}

	bool Apply(UInt32 refID, const char* diffuse, const char* normal, float wet)
	{
		if (s_busy || !std::isfinite(wet) || wet < 0 || wet > 1
			|| (diffuse && (!*diffuse || strlen(diffuse) >= MAX_PATH))
			|| (normal && (!*normal || strlen(normal) >= MAX_PATH))) return false;
		Operation operation(refID);
		Scene scene;
		if (!scene.Load(refID) || s_cancel) return false;
		Entry* entry = Find(refID);
		if (entry && !scene.Same(*entry)) {
			Release(*entry);
			entry = nullptr;
		}
		if (entry && entry->blocked) return false;
		if (entry && (!Owned(*entry, scene) || !Unchanged(*entry))) {
			Release(*entry, true);
			return false;
		}
		Snapshot clean;
		if (entry) clean = entry->clean;
		else if (!Read((BSShaderPPLightingProperty*)scene.body->shaderProp, scene.body->materialProp, clean)
			|| Index(clean) < 0 || !OwnsShader(scene.body, (BSShaderPPLightingProperty*)clean.shader)
			|| !OwnsMaterial(scene.body, (NiMaterialProperty*)clean.material)) return false;
		char paths[2][MAX_PATH];
		strcpy_s(paths[0], diffuse ? diffuse : clean.paths[0]);
		strcpy_s(paths[1], normal ? normal : clean.paths[1]);
		if (!wet && !strcmp(paths[0], clean.paths[0]) && !strcmp(paths[1], clean.paths[1])) {
			if (entry) Release(*entry);
			return !s_cancel;
		}
		if (entry && !strcmp(paths[0], entry->applied.paths[0]) && !strcmp(paths[1], entry->applied.paths[1])) {
			if ((wet == entry->wet || (wet > 0 && wet < 1 && std::fabs(wet - entry->wet) < kWetStep)))
				return !s_cancel;
			if (s_cancel || !Wet(*entry, scene, wet) || !Installed(*entry)) {
				Release(*entry);
				return false;
			}
			return !s_cancel;
		}
		if (!entry) {
			for (auto& slot : s_entries) if (!slot.refID) { entry = &slot; break; }
			if (!entry) return false;
		}
		auto* original = (BSShaderPPLightingProperty*)clean.shader;
		TempNiRefObject keepOriginal(original), keepOriginalMaterial((NiMaterialProperty*)clean.material);
		auto* cloned = (BSShaderPPLightingProperty*)original->Clone();
		TempNiRefObject keepClone(cloned);
		if (!Supported(cloned, (NiMaterialProperty*)clean.material) || cloned == original) return false;
		for (UInt32 i = 0; i < kSlots; ++i)
			if (cloned->srcTextures[i] == original->srcTextures[i]) return false;
		auto* textures = BSShaderTextureSet::Create();
		TempNiRefObject keepTextures(textures);
		if (!textures) return false;
		for (UInt32 i = 0; i < kSlots; ++i)
			textures->SetTextureFilename(i, i < 2 ? paths[i] : clean.paths[i]);
		NiReplaceObject(&cloned->textureSet, textures);
		//native texture loading changes layer zero only; the private clone retains layer one
		ThisCall(0xB66AD0, cloned, nullptr, nullptr);
		Snapshot candidate, source;
		Scene fresh;
		if (s_cancel || !fresh.Load(refID) || fresh.root != scene.root || fresh.body != scene.body
			|| !Read(original, (NiMaterialProperty*)clean.material, source) || !Same(clean, source)
			|| !Read(cloned, (NiMaterialProperty*)clean.material, candidate)) return false;
		Entry pending;
		pending.clean = clean;
		if (!Isolated(pending, candidate)) return false;
		for (UInt32 i = 0; i < 2; ++i) {
			if (strcmp(candidate.paths[i], paths[i])) return false;
			if (strcmp(paths[i], clean.paths[i]) && candidate.textures[i][0] == clean.textures[i][0]) return false;
		}
		if (entry->refID) {
			if (!Owned(*entry, fresh) || !Unchanged(*entry)) return false;
		} else {
			if (!OwnsShader(fresh.body, original) || !OwnsMaterial(fresh.body, (NiMaterialProperty*)clean.material)) return false;
			entry->refID = refID;
			entry->root = (UInt32)scene.root;
			entry->body = (UInt32)scene.body;
			entry->clean = clean;
			NiReplaceObject(&entry->original, original);
			NiReplaceObject(&entry->originalMaterial, (NiMaterialProperty*)clean.material);
		}
		auto* previous = entry->shader ? entry->shader : original;
		TempNiRefObject keepPrevious(previous);
		bool diffuseChanged = strcmp(paths[0], entry->shader ? entry->applied.paths[0] : clean.paths[0]) != 0;
		if (diffuseChanged) LogTexture(refID, scene, "switch-before", paths[0]);
		entry->applied = candidate;
		if (entry->material) ReadMaterial(entry->material, entry->applied);
		NiReplaceObject(&entry->shader, cloned);
		cloned->lastRenderPassState = 0;
		if (!Replace(scene.body, previous, cloned, kShaderSlot) || s_cancel
			|| !Wet(*entry, scene, wet) || !Installed(*entry)) {
			Release(*entry);
			return false;
		}
		if (diffuseChanged) LogTexture(refID, scene, "switch-after", paths[0]);
		Log("horse coat: material %08X coat=%d wet=%.3f private-shader=1 private-material=%u",
			refID, Index(clean), wet, entry->material != nullptr);
		return !s_cancel;
	}

	int Coat(UInt32 refID)
	{
		if (s_busy) return -1;
		Operation operation(refID);
		Scene scene;
		if (!scene.Load(refID) || s_cancel) return -1;
		auto* entry = Find(refID);
		Snapshot source;
		if (entry) {
			if (!Owned(*entry, scene) || !Unchanged(*entry)) return -1;
			source = entry->clean;
		} else if (!Read((BSShaderPPLightingProperty*)scene.body->shaderProp, scene.body->materialProp, source)) return -1;
		return s_cancel ? -1 : Index(source);
	}

	bool Current(UInt32 refID)
	{
		if (s_busy) return false;
		Operation operation(refID);
		auto* entry = Find(refID);
		Scene scene;
		return entry && scene.Load(refID) && Owned(*entry, scene) && !s_cancel;
	}

	bool Audit(UInt32 refID)
	{
		if (s_busy) return false;
		Operation operation(refID);
		auto* entry = Find(refID);
		Scene scene;
		return entry && scene.Load(refID) && Owned(*entry, scene) && Unchanged(*entry)
			&& Isolated(*entry, entry->applied) && !s_cancel;
	}

	void Clear(UInt32 refID)
	{
		if (s_busy) {
			if (refID == s_active) s_cancel = true;
			if (auto* entry = Find(refID)) entry->clear = true;
			return;
		}
		Operation operation(refID);
		if (auto* entry = Find(refID)) Release(*entry);
	}

	void Reset()
	{
		if (s_busy) { s_cancel = s_reset = true; return; }
		Operation operation;
		s_reset = true;
	}
}
