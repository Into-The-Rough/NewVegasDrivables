#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "audio/SoundPlayback.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "drivables/Siren.h"
#include "dynamics/SirenPolicy.h"
#include <cmath>

namespace Drivables::Siren
{
	using namespace SirenPolicy;
	static bool s_on = false;
	static UInt32 s_vehicleID = 0;
	static UInt32 s_rootIdentity = 0;
	static UInt32 s_sceneIdentity = 0;
	static Lamp s_lamp = kDark;
	static float s_clock = 0;
	static float s_lightTimer = 0;
	static float s_queueGrace = 0;
	static bool s_queued = false;
	static bool s_lightVisible = false;
	static Sound s_sound;
	//one process-owned source reused across drives, the scene queues own their lighting data
	static NiPointLight* s_light = nullptr;
	static const char* const kGlows[2] = { "SirenGlowL", "SirenGlowR" };

	static NiAVObject* Find(NiNode* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}

	static TESObjectREFR* Vehicle()
	{
		TESForm* form = s_vehicleID ? LookupForm(s_vehicleID) : nullptr;
		return form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
	}

	static void ApplyLamp(NiNode* root, Lamp lamp)
	{
		for (int i = 0; i < 2; i++) {
			NiAVObject* glow = Find(root, kGlows[i]);
			bool hidden = lamp != i;
			if (!glow || ((glow->m_flags & 1) != 0) == hidden) continue;
			glow->SetHidden(hidden);
			//a hidden glow skips the scene update, its transform is stale when revealed
			if (!hidden) UpdateSceneObject((UInt8*)glow);
		}
	}

	static bool CreateLight()
	{
		if (s_light) return true;
		s_light = NiPointLight::Create();
		if (!s_light) return false;
		InterlockedIncrement(&s_light->m_uiRefCount);
		//standalone lights bypass reference init, these two bits opt out of jip's base-form setup
		s_light->m_flags |= NiAVObject::kNiFlag_DisplayObject
			| NiAVObject::kNiFlag_IsPointLight | NiAVObject::kNiFlag_DoneInitLights;
		s_light->Hide();
		s_light->ambientColor = NiColor(0, 0, 0);
		s_light->diffuseColor = NiColor(0, 0, 0);
		s_light->fadeValue = kLightFade;
		s_light->radius = kLightRadius;
		s_light->radius0E4 = 1;
		s_light->baseLight = nullptr;
		s_light->obj0EC = nullptr;
		s_light->resetTraits = false;
		s_light->extraFlags = 0;
		return true;
	}

	static void HideLight()
	{
		if (!s_light || !s_lightVisible) return;
		s_light->Hide();
		s_lightVisible = false;
		if (ShadowSceneNode* scene = ShadowSceneNode::GetSingleton())
			if (LightingData* data = scene->FindPointLight(s_light)) scene->UpdateQueuedLight(data);
	}

	static void QueueLight(float dt)
	{
		s_lightTimer -= dt;
		s_queueGrace -= dt;
		if (s_lightTimer > 0) return;
		s_lightTimer = kMembershipInterval;
		ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
		if (!scene) return;
		if (s_sceneIdentity != (UInt32)scene) {
			s_sceneIdentity = (UInt32)scene;
			s_queued = false;
		}
		LightingData* data = scene->FindPointLight(s_light);
		if (data) {
			s_queued = true;
			scene->UpdateQueuedLight(data);
		}
		else if (!s_queued || s_queueGrace <= 0) {
			s_queued = scene->QueuePointLight(s_light, true) != nullptr;
			s_queueGrace = 1;
		}
	}

	static void ShowLight(NiAVObject* glow, Lamp lamp, bool changed, float dt)
	{
		if (!CreateLight()) return;
		const NiMatrix33& rot = glow->WorldRotate();
		const NiVector3& at = glow->WorldTranslate();
		NiVector3 pos(at.x + kLightLift * rot.cr[0][2], at.y + kLightLift * rot.cr[1][2],
			at.z + kLightLift * rot.cr[2][2]);
		if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) { HideLight(); return; }
		s_light->LocalTranslate() = pos;
		s_light->WorldTranslate() = pos;
		if (changed || !s_lightVisible) {
			s_light->diffuseColor = lamp == kLeft ? NiColor(1.0f, 0.08f, 0.03f) : NiColor(0.15f, 0.35f, 1.0f);
			s_lightTimer = 0;
		}
		s_light->Show();
		s_lightVisible = true;
		QueueLight(dt);
	}

	static void Off(bool fade)
	{
		TESObjectREFR* vehicle = Vehicle();
		ApplyLamp(vehicle ? vehicle->GetRefNiNode() : nullptr, kDark);
		HideLight();
		if (s_sound.soundKey != 0xFFFFFFFF) {
			//native fade-and-release queues its own final stop, including a still-loading sound
			if (fade) ThisCall<bool>(0xAD8DA0, &s_sound, kReleaseMs);
			else ThisCall<bool>(0xAD88F0, &s_sound);
			s_sound = Sound();
		}
		s_on = false;
		s_lamp = kDark;
		s_vehicleID = s_rootIdentity = 0;
		s_clock = 0;
	}

	void Release()
	{
		if (!s_on) return;
		Log("siren: release %08X", s_vehicleID);
		Off(true);
	}

	void Reset()
	{
		if (!s_on) return;
		Log("siren: reset %08X", s_vehicleID);
		Off(false);
	}

	bool Toggle(TESObjectREFR* vehicle, const char* loopPath, float loopDb)
	{
		if (!vehicle) return false;
		if (s_on && s_vehicleID == vehicle->refID) {
			Off(true);
			Log("siren: off %08X", vehicle->refID);
			return false;
		}
		Reset();
		s_on = true;
		s_vehicleID = vehicle->refID;
		if (loopPath) SoundPlayback::StartCueLoop(s_sound, loopPath, loopDb);
		NiNode* root = vehicle->GetRefNiNode();
		Log("siren: on %08X key %08X lamps %u/%u", vehicle->refID, s_sound.soundKey,
			Find(root, kGlows[0]) ? 1u : 0u, Find(root, kGlows[1]) ? 1u : 0u);
		return true;
	}

	void Update(TESObjectREFR* vehicle, float dt)
	{
		if (!s_on) return;
		if (!vehicle || vehicle->refID != s_vehicleID || vehicle->IsDeleted() || !vehicle->parentCell) {
			Reset();
			return;
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		s_clock = Advance(s_clock, dt);
		NiNode* root = vehicle->GetRefNiNode();
		Lamp lamp = LampAt(s_clock);
		bool changed = lamp != s_lamp || (UInt32)root != s_rootIdentity;
		if (changed) {
			s_lamp = lamp;
			s_rootIdentity = (UInt32)root;
			ApplyLamp(root, lamp);
		}
		NiAVObject* glow = lamp == kDark ? nullptr : Find(root, kGlows[lamp]);
		if (glow) ShowLight(glow, lamp, changed, dt);
		else HideLight();
	}
}
