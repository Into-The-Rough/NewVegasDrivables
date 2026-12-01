#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "HorseLantern.h"
#include "HorseLanternPolicy.h"
#include "HorseAppearance.h"
#include "HorseOwnership.h"
#include "HeadlightRuntime.h"
#include "Config.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "Log.h"
#include <cmath>

namespace Drivables {
	extern Config s_cfgGlobal;
}

namespace Drivables::HorseLantern {
	using namespace HorseLanternPolicy;
	constexpr const char* kModel = "clutter\\graves\\GraveLantern.NIF";
	constexpr const char* kBone = "Bip01 Spine2";
	constexpr UInt32 kLightForm = 0x000E0C;
	constexpr unsigned kKnown = 4096;
	constexpr const char* kStrap = "LanternStrap";
	//the ring the handle hooks on is skinned to the breast: its point in each bone's own frame and that bone's
	//share, as tools/build_horse_lantern_strap.py prints them. the chest bone's axes run down, left and ahead
	struct Share {
		const char* bone;
		float weight;
		float at[3];
	};
	constexpr Share kHandleShares[] = {
		{"Bip01 Spine2", 0.4538f, {13.17f, 0.00f, 36.07f}},
		{"Bip01 Neck", 0.2095f, {23.64f, 0.00f, -1.49f}},
		{"Bip01 R Clavicle", 0.1760f, {-9.73f, -21.70f, 18.34f}},
		{"Bip01 L Clavicle", 0.1608f, {-9.73f, 21.70f, 18.34f}},
	};
	constexpr unsigned kShares = sizeof(kHandleShares) / sizeof(kHandleShares[0]);
	//the lantern's size against its model, and in model units its handle's height, its flame's and the
	//pendulum's length from the handle
	constexpr float kScale = 0.8f, kHandle = 28.0f, kFlame = 9.0f, kArm = 18.0f;

	struct Lantern {
		UInt32 horse = 0;
		Swing swing;
		Flame fire;
		Vec reach; //the last step's swing, none before the first
		float glow = 1;
		NiVector3 flame;
		NiAVObject* model = nullptr; //this module's clone, one reference held
		NiNode* bones[kShares] = {}; //the handle's bones under the model's parent's root, set when it is hung, one reference held each
		float distance2 = -1;
	};

	static Lantern s_lanterns[kCapacity];
	static NiPointLight* s_lights[kLights];
	static float s_fade = 1;
	static UInt32 s_known[kKnown];
	static float s_scan = 0;
	static bool s_modelMissing = false;

	static NiNode* Node(NiNode* root, const char* name)
	{
		NiAVObject* found = root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, name) : nullptr;
		return found ? found->GetNiNode() : nullptr;
	}

	static void ShowStrap(UInt32 horseID, bool shown)
	{
		TESForm* form = horseID ? LookupForm(horseID) : nullptr;
		NiNode* root = form && form->GetIsReference() ? ((TESObjectREFR*)form)->GetRefNiNode() : nullptr;
		NiAVObject* strap = root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, kStrap) : nullptr;
		if (!strap || ((strap->m_flags & NiAVObject::kNiFlag_Hidden) != 0) == !shown) return;
		strap->SetHidden(!shown);
		UpdateSceneObject((UInt8*)strap);
	}

	static void Hold(NiNode*& slot, NiNode* node)
	{
		if (slot == node) return;
		if (node) InterlockedIncrement((volatile LONG*)&node->m_uiRefCount);
		if (slot && !InterlockedDecrement((volatile LONG*)&slot->m_uiRefCount)) slot->Free();
		slot = node;
	}

	static void Drop(Lantern& lantern)
	{
		ShowStrap(lantern.horse, false);
		for (NiNode*& bone : lantern.bones) Hold(bone, nullptr);
		if (lantern.model) {
			if (lantern.model->m_parent) {
				NiNode* parent = lantern.model->m_parent;
				parent->RemoveObject(lantern.model);
				UpdateSceneObject((UInt8*)parent);
			}
			if (!InterlockedDecrement((volatile LONG*)&lantern.model->m_uiRefCount)) lantern.model->Free();
		}
		lantern = Lantern();
	}

	static NiAVObject* Clone()
	{
		if (s_modelMissing) return nullptr;
		void* loader = *(void**)0x11C3B3C;
		//0x447080 hands back the cached model's root and holds the model, 0x445300 is the paired release
		NiAVObject* source = loader ? ThisCall<NiAVObject*>(0x447080, loader, kModel, 0, 1, 0, 0, 0) : nullptr;
		NiAVObject* copy = nullptr;
		if (source) {
			//native NiObject::Clone fixes the copy's controller targets
			copy = ThisCall<NiAVObject*>(0xA5D680, source);
			if (copy) InterlockedIncrement((volatile LONG*)&copy->m_uiRefCount);
			ThisCall<void>(0x445300, loader, kModel, (UInt8)1, 1);
		}
		if (!copy) {
			s_modelMissing = true;
			Log("horse lantern: model %s unavailable, no lanterns", kModel);
			return nullptr;
		}
		copy->m_transformLocal.scale = kScale;
		copy->SetHidden(false);
		return copy;
	}

	static Actor* Horse(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->GetIsReference() || !form->IsActor()) return nullptr;
		Actor* horse = static_cast<Actor*>(form);
		return horse->IsDeleted() || horse->GetDisabled() || horse->GetDead() || !horse->parentCell ? nullptr : horse;
	}

	static bool Wanted(Actor* horse, PlayerCharacter* player)
	{
		if (horse->parentCell->IsInterior() != player->parentCell->IsInterior()
			|| horse->parentCell->worldSpace != player->parentCell->worldSpace) return false;
		float dx = horse->position.x - player->position.x, dy = horse->position.y - player->position.y;
		HorseLanternPolicy::Horse state;
		state.present = horse->GetRefNiNode() && dx * dx + dy * dy < kReach * kReach;
		if (!state.present) return false;
		state.dark = AutomaticHeadlightsWanted(horse);
		UInt32 rider = RideDriverForVehicle(horse->refID);
		state.npcRider = rider && rider != player->refID;
		state.owned = HorseOwnership::IsKnown(horse->refID);
		state.tack = HorseAppearance::TackVisible(horse);
		return Carries(state, {s_cfgGlobal.riderLanterns, s_cfgGlobal.horseLantern});
	}

	//a horse's 3d is rebuilt on a cell change, the clone outlives it and is hung again on the new skeleton
	static void Hang(Lantern& lantern)
	{
		Actor* horse = Horse(lantern.horse);
		NiNode* root = horse ? horse->GetRefNiNode() : nullptr;
		NiNode* bone = Node(root, kBone);
		NiNode* bones[kShares] = {};
		bool whole = bone != nullptr;
		for (unsigned i = 0; i < kShares; ++i) whole &= (bones[i] = Node(root, kHandleShares[i].bone)) != nullptr;
		if (!whole) {
			if (lantern.model->m_parent) {
				NiNode* parent = lantern.model->m_parent;
				parent->RemoveObject(lantern.model);
				UpdateSceneObject((UInt8*)parent);
			}
			return;
		}
		ShowStrap(lantern.horse, true);
		for (unsigned i = 0; i < kShares; ++i) Hold(lantern.bones[i], bones[i]);
		if (lantern.model->m_parent == bone) return;
		if (lantern.model->m_parent) lantern.model->m_parent->RemoveObject(lantern.model);
		bone->AddObject(lantern.model, true);
		UpdateSceneObject((UInt8*)bone);
	}

	static void Scan(PlayerCharacter* player)
	{
		for (Lantern& lantern : s_lanterns) {
			if (!lantern.horse) continue;
			Actor* horse = Horse(lantern.horse);
			if (!horse || !Wanted(horse, player)) {
				Log("horse lantern: %08X put out", lantern.horse);
				Drop(lantern);
			}
		}
		unsigned count = HorseAppearance::Known(s_known, kKnown);
		for (unsigned i = 0; i < count; ++i) {
			Lantern* slot = nullptr;
			bool hung = false;
			for (Lantern& lantern : s_lanterns) {
				if (lantern.horse == s_known[i]) {
					hung = true;
					break;
				}
				if (!lantern.horse && !slot) slot = &lantern;
			}
			if (hung || !slot) continue;
			Actor* horse = Horse(s_known[i]);
			if (!horse || !Wanted(horse, player) || !Node(horse->GetRefNiNode(), kBone)) continue;
			NiAVObject* model = Clone();
			if (!model) return;
			slot->horse = horse->refID;
			slot->model = model;
			Log("horse lantern: %08X lit", horse->refID);
		}
		for (Lantern& lantern : s_lanterns)
			if (lantern.model) Hang(lantern);
	}

	//the bone's world transform is the last frame's, the lantern's own is not keyed and holds until the next step
	static void Sway(Lantern& lantern, float dt)
	{
		NiNode* bone = lantern.model->m_parent;
		const NiTransform& world = bone->m_transformWorld;
		const auto& r = world.rotate.cr;
		auto out = [&](float x, float y, float z) {
			return Vec{r[0][0] * x + r[0][1] * y + r[0][2] * z, r[1][0] * x + r[1][1] * y + r[1][2] * z,
				r[2][0] * x + r[2][1] * y + r[2][2] * z};
		};
		Vec at = {world.translate.x, world.translate.y, world.translate.z};
		Vec pivot;
		for (unsigned i = 0; i < kShares; ++i) {
			const NiTransform& b = lantern.bones[i]->m_transformWorld;
			const float* l = kHandleShares[i].at;
			Vec skinned = {b.translate.x + (b.rotate.cr[0][0] * l[0] + b.rotate.cr[0][1] * l[1] + b.rotate.cr[0][2] * l[2]) * b.scale,
				b.translate.y + (b.rotate.cr[1][0] * l[0] + b.rotate.cr[1][1] * l[1] + b.rotate.cr[1][2] * l[2]) * b.scale,
				b.translate.z + (b.rotate.cr[2][0] * l[0] + b.rotate.cr[2][1] * l[1] + b.rotate.cr[2][2] * l[2]) * b.scale};
			pivot = pivot + skinned * kHandleShares[i].weight;
		}
		Vec down = out(1, 0, 0), left = out(0, 1, 0), ahead = out(0, 0, 1);
		float size = world.scale * kScale;
		Vec reach = Step(lantern.swing, pivot, down, left, ahead, kArm * size, dt);
		Vec turned = reach - lantern.reach;
		bool stepped = Dot(lantern.reach, lantern.reach) > 0.5f && std::isfinite(dt) && dt > 0;
		lantern.glow = Flicker(lantern.fire, (lantern.horse % 628) * 0.01f, stepped ? std::sqrt(Dot(turned, turned)) / dt : 0, dt);
		lantern.reach = reach;
		float parent[3][3];
		for (unsigned i = 0; i < 3; ++i)
			for (unsigned j = 0; j < 3; ++j) parent[i][j] = r[i][j];
		Pose pose = Hang(parent, at, world.scale, pivot, reach, ahead, left, kHandle * size);
		for (unsigned i = 0; i < 3; ++i)
			for (unsigned j = 0; j < 3; ++j) lantern.model->m_transformLocal.rotate.cr[i][j] = pose.rotate[i][j];
		lantern.model->m_transformLocal.translate = {pose.translate.x, pose.translate.y, pose.translate.z};
		UpdateSceneObject((UInt8*)lantern.model);
		Vec flame = pivot + reach * ((kHandle - kFlame) * size);
		lantern.flame = {flame.x, flame.y, flame.z};
	}

	static void Light(PlayerCharacter* player, float dt)
	{
		float distance2[kCapacity];
		for (unsigned i = 0; i < kCapacity; ++i) {
			Lantern& lantern = s_lanterns[i];
			distance2[i] = -1;
			if (!lantern.model) continue;
			if (!lantern.model->m_parent) continue;
			Sway(lantern, dt);
			const NiVector3& at = lantern.flame;
			float dx = at.x - player->position.x, dy = at.y - player->position.y, dz = at.z - player->position.z;
			distance2[i] = dx * dx + dy * dy + dz * dz;
		}
		unsigned lit[kLights];
		unsigned count = Nearest(distance2, kCapacity, lit, kLights);
		if (count && !s_lights[0]) {
			TESForm* form = LookupForm(SharedVehicleForm(kLightForm));
			if (form && form->typeID == kFormType_TESObjectLIGH) {
				s_fade = ((TESObjectLIGH*)form)->fadeValue;
				for (NiPointLight*& light : s_lights)
					light = CreateStandaloneHeadlight((TESObjectLIGH*)form, (float)((TESObjectLIGH*)form)->radius, 1.0f);
			}
			if (!s_lights[0]) Log("horse lantern: light record missing, lanterns only glow");
		}
		for (unsigned i = 0; i < kLights; ++i) {
			if (!s_lights[i]) continue;
			if (i >= count) {
				PlaceStandaloneLight(s_lights[i], nullptr);
				continue;
			}
			s_lights[i]->fadeValue = s_fade * s_lanterns[lit[i]].glow;
			PlaceStandaloneLight(s_lights[i], &s_lanterns[lit[i]].flame);
		}
	}

	void Update(float dt, bool gameplay)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !player->parentCell || !gameplay) return;
		if (std::isfinite(dt) && dt > 0) s_scan -= dt;
		if (s_scan <= 0) {
			s_scan = kScanSeconds;
			Scan(player);
		}
		Light(player, dt);
	}

	void Reset()
	{
		for (Lantern& lantern : s_lanterns) Drop(lantern);
		for (NiPointLight* light : s_lights)
			if (light) PlaceStandaloneLight(light, nullptr);
		s_scan = 0;
	}
}
