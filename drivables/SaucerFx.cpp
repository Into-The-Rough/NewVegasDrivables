#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include <cmath>
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/Rotorcraft.h"
#include "drivables/SaucerFx.h"

namespace Drivables::SaucerFx
{
	constexpr float kProbeInterval = 0.1f;
	constexpr float kMembershipInterval = 0.1f;
	constexpr float kProbeDepth = 2000.0f;
	constexpr float kNearGap = 1600.0f;	//the ground light and belly glow fade in below this
	constexpr float kHidden = 0.001f;
	static const char* const kRimLights = "##RimLights";
	static const char* const kBellyGlow = "##BellyGlow";
	static const char* const kRimWarp = "##RimLightsWarp";
	static const char* const kVents[2] = { "##JetVentL", "##JetVentR" };
	constexpr float kWarpEngageRate = 4.0f;
	constexpr float kWarpReleaseRate = 2.5f;
	constexpr float kWarpBelly = 0.6f;		//belly glow growth at full warp
	constexpr float kWarpPlume = 0.8f;		//jet plume growth at full warp

	static UInt32 s_hullID = 0;
	static UInt32 s_sceneIdentity = 0;
	static NiPointLight* s_light = nullptr;
	static bool s_lightVisible = false;
	static bool s_queued = false;
	static bool s_groundValid = false;
	static float s_probeTimer = 0;
	static float s_lightTimer = 0;
	static float s_queueGrace = 0;
	static NiVector3 s_ground = { 0, 0, 0 };
	static float s_warp = 0;
	static NiNode* s_ventRoot = nullptr;	//identity only, never dereferenced
	static float s_ventBase[2] = { 0, 0 };

	static NiAVObject* Find(NiNode* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}

	static void Scale(NiNode* root, const char* name, float scale)
	{
		NiAVObject* node = Find(root, name);
		if (!node || node->m_transformLocal.scale == scale) return;
		node->m_transformLocal.scale = scale;
		NiUpdateData update;
		node->UpdateDownwardPass(update, 0);
	}

	//the plumes keep the scale the mesh authored, warp grows them from it
	static void Vents(NiNode* root, float stretch)
	{
		if (root != s_ventRoot) {
			s_ventRoot = root;
			for (int i = 0; i < 2; i++) {
				NiAVObject* vent = Find(root, kVents[i]);
				s_ventBase[i] = vent ? vent->m_transformLocal.scale : 0;
			}
		}
		for (int i = 0; i < 2; i++)
			if (s_ventBase[i] > 0) Scale(root, kVents[i], s_ventBase[i] * stretch);
	}

	static TESObjectREFR* Hull(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		return form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
	}

	static void HideLight()
	{
		if (!s_light) return;
		s_light->Hide();
		if (s_lightVisible) {
			ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
			if (scene) if (LightingData* data = scene->FindPointLight(s_light)) scene->UpdateQueuedLight(data);
		}
		s_lightVisible = false;
	}

	//one process-owned light reused across rides, the searchlight's pattern
	static bool Pool()
	{
		if (s_light) return true;
		s_light = NiPointLight::Create();
		if (!s_light) return false;
		InterlockedIncrement(&s_light->m_uiRefCount);
		s_light->m_flags |= NiAVObject::kNiFlag_DisplayObject
			| NiAVObject::kNiFlag_IsPointLight | NiAVObject::kNiFlag_DoneInitLights;
		s_light->Hide();
		s_light->ambientColor = { 0, 0, 0 };
		s_light->diffuseColor = { 0.35f, 1.0f, 0.8f };
		s_light->fadeValue = 2;
		s_light->radius = 400;
		s_light->radius0E4 = 1;
		s_light->baseLight = nullptr;
		s_light->obj0EC = nullptr;
		s_light->resetTraits = false;
		s_light->extraFlags = 0;
		return true;
	}

	static void ProbeGround(TESObjectREFR* hull)
	{
		const NiVector3& from = hull->position;
		float fraction = 1;
		NiVector3 normal;
		bool complete = false;
		bool hit = ProbeRay(from.x, from.y, from.z, from.x, from.y, from.z - kProbeDepth,
			VehicleFilterInfo(hull, LAYER_CAMERAPICK), &fraction, nullptr, nullptr, nullptr,
			nullptr, &normal, true, &complete);
		if (!complete) return;
		s_groundValid = hit && std::isfinite(fraction) && fraction > 0 && fraction < 1;
		if (s_groundValid) s_ground = { from.x, from.y, from.z - kProbeDepth * fraction };
	}

	static void Light(float brightness, float dt)
	{
		if (brightness < 0.05f || !s_groundValid) { HideLight(); return; }
		if (!Pool()) return;
		NiVector3 at(s_ground.x, s_ground.y, s_ground.z + 90.0f);
		s_light->LocalTranslate() = at;
		s_light->WorldTranslate() = at;
		s_light->radius = 300.0f + 550.0f * brightness;
		s_light->fadeValue = 1.0f + 2.5f * brightness;
		s_light->Show();
		if (!s_lightVisible) s_lightTimer = 0;
		s_lightVisible = true;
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

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		const VehicleSessionState& session = s_playerSession;
		if (!session.driving || !IsVtolAircraft(session.cfg) || UsesRotorcraftPresentation(session.cfg)) {
			if (s_hullID) Release();
			return;
		}
		TESObjectREFR* hull = Hull(session.vehRefID);
		NiNode* root = hull && hull->parentCell ? hull->GetRefNiNode() : nullptr;
		if (!root) { HideLight(); return; }
		//the mesh opts in, a craft without a belly glow has none of this
		if (!Find(root, kBellyGlow)) { if (s_hullID) Release(); return; }
		if (s_hullID != hull->refID) {
			if (s_hullID) Release();
			s_hullID = hull->refID;
			s_groundValid = false;
			s_probeTimer = 0;
		}
		float spool = Rotorcraft::Get(hull->refID).speed;
		if (!std::isfinite(spool)) spool = 0;
		const FlightPlanner::State& flight = session.flight;
		float gap = flight.supportContactValid && std::isfinite(flight.supportGap) ? flight.supportGap : kNearGap;
		float closeness = 1.0f - gap / kNearGap;
		closeness = closeness < 0 ? 0 : closeness > 1 ? 1 : closeness;
		s_warp += (session.boostActive ? kWarpEngageRate : -kWarpReleaseRate) * dt;
		s_warp = s_warp < 0 ? 0 : s_warp > 1.0f ? 1.0f : s_warp;
		bool lit = spool > 0.25f;
		Scale(root, kRimLights, lit && s_warp < 0.5f ? 1.0f : kHidden);
		Scale(root, kRimWarp, lit && s_warp >= 0.5f ? 1.0f : kHidden);
		Scale(root, kBellyGlow, spool < 0.05f ? kHidden : (0.35f + 0.65f * spool) * (1.0f + kWarpBelly * s_warp));
		Vents(root, 1.0f + kWarpPlume * s_warp);
		s_probeTimer -= dt;
		if (s_probeTimer <= 0) {
			s_probeTimer = kProbeInterval;
			ProbeGround(hull);
		}
		Light(spool * (0.25f + 0.75f * closeness), dt);
	}

	void Release()
	{
		if (TESObjectREFR* hull = Hull(s_hullID)) {
			if (NiNode* root = hull->GetRefNiNode()) {
				Scale(root, kRimLights, kHidden);
				Scale(root, kRimWarp, kHidden);
				Scale(root, kBellyGlow, kHidden);
				Vents(root, 1.0f);
			}
		}
		HideLight();
		s_hullID = 0;
		s_groundValid = false;
		s_warp = 0;
	}

	void Reset()
	{
		HideLight();
		s_hullID = 0;
		s_sceneIdentity = 0;
		s_ventRoot = nullptr;
		s_warp = 0;
		s_queued = false;
		s_groundValid = false;
		s_probeTimer = s_lightTimer = s_queueGrace = 0;
	}
}
