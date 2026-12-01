#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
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
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/FlightQuery.h"
#include "drivables/Rotorcraft.h"
#include "drivables/RideApi.h"
#include "nvse/PluginAPI.h"
#include "audio/RotorcraftAudioState.h"
#include "dynamics/RotorWash.h"

#include "drivables/Searchlight.h"
#include "dynamics/Searchlight.h"

namespace Drivables::Searchlight
{
	using namespace SearchlightPolicy;
	static Mode s_mode = kOff;
	static UInt32 s_hullID = 0;
	static UInt32 s_cellID = 0;
	static UInt32 s_rootIdentity = 0;
	static UInt32 s_sceneIdentity = 0;
	static bool s_allowed = false;
	static bool s_missing = false;
	static bool s_hit = false;
	static bool s_directionValid = false;
	static bool s_poolVisible = false;
	static bool s_queued = false;
	static float s_lightTimer = 0;
	static float s_queueGrace = 0;
	static float s_distance = kRange;
	static NiVector3 s_direction = { 0, 0, -1 };
	static NiVector3 s_hold = { 0, 0, 0 };
	static NiVector3 s_end = { 0, 0, 0 };
	static NiVector3 s_normal = { 0, 0, 1 };
	//one process-owned source, reused across rides; scene queues own their lighting data
	static NiPointLight* s_pool = nullptr;

	static NiAVObject* Find(NiNode* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}

	static TESObjectREFR* Hull()
	{
		TESForm* form = s_hullID ? LookupForm(s_hullID) : nullptr;
		return form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
	}

	static bool Finite(const NiVector3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	static bool Normalize(NiVector3& v)
	{
		float length = Finite(v) ? std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) : 0;
		if (length < 0.001f) return false;
		v.x /= length; v.y /= length; v.z /= length;
		return true;
	}

	static void Hide()
	{
		TESObjectREFR* hull = Hull();
		NiNode* root = hull ? hull->GetRefNiNode() : nullptr;
		if (NiAVObject* beam = Find(root, "SearchlightBeam")) beam->Hide();
		if (s_pool) s_pool->Hide();
		if (s_poolVisible) {
			ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
			if (scene) if (LightingData* data = scene->FindPointLight(s_pool)) scene->UpdateQueuedLight(data);
		}
		s_poolVisible = false;
	}

	void Reset()
	{
		if (!s_hullID && s_mode == kOff) return;
		Hide();
		if (s_mode != kOff) Log("vertibird searchlight: off/reset hull %08X", s_hullID);
		s_mode = kOff;
		s_hullID = s_cellID = s_rootIdentity = s_sceneIdentity = 0;
		s_allowed = s_directionValid = s_hit = s_queued = s_missing = false;
		s_lightTimer = s_queueGrace = 0;
	}

	void Gate(bool allowed)
	{
		if (!allowed && s_allowed) Hide();
		if (allowed && !s_allowed) s_lightTimer = 0;
		s_allowed = allowed;
	}

	void Cycle(TESObjectREFR* hull)
	{
		if (!hull || !s_allowed) return;
		if (s_hullID != hull->refID) {
			Reset();
			s_allowed = true;
			s_hullID = hull->refID;
		}
		if (!Find(hull->GetRefNiNode(), "SearchlightBeam")) {
			CornerMessage("Searchlight unavailable.");
			Log("vertibird searchlight: missing mesh hull %08X", s_hullID);
			return;
		}
		if (s_mode == kAim && !s_directionValid) return;
		s_mode = Next(s_mode);
		if (s_mode == kHold) s_hold = s_end;
		if (s_mode == kOff) Hide();
		s_lightTimer = 0;
		CornerMessage(s_mode == kAim ? "Searchlight: aim." : s_mode == kHold
			? "Searchlight: holding position." : "Searchlight off.");
		Log("vertibird searchlight: hull %08X mode %u hit %u distance %.0f", s_hullID, s_mode, s_hit, s_distance);
	}

	void Follow(TESObjectREFR* hull, bool lit)
	{
		if (!hull || !s_allowed) return;
		if (s_hullID != hull->refID) {
			Reset();
			s_allowed = true;
			s_hullID = hull->refID;
		}
		Mode mode = lit && Find(hull->GetRefNiNode(), "SearchlightBeam") ? kAim : kOff;
		if (mode == s_mode) return;
		s_mode = mode;
		if (s_mode == kOff) Hide();
		s_lightTimer = 0;
		Log("vertibird searchlight: hull %08X %s for its passenger", s_hullID, s_mode == kAim ? "lit" : "off");
	}

	static bool Pool()
	{
		if (s_pool) return true;
		s_pool = NiPointLight::Create();
		if (!s_pool) return false;
		InterlockedIncrement(&s_pool->m_uiRefCount);
		//standalone lights bypass reference init; these two bits opt out of jip's base-form setup
		s_pool->m_flags |= NiAVObject::kNiFlag_DisplayObject
			| NiAVObject::kNiFlag_IsPointLight | NiAVObject::kNiFlag_DoneInitLights;
		s_pool->Hide();
		s_pool->ambientColor = { 0, 0, 0 };
		s_pool->diffuseColor = { 0.92f, 0.95f, 1.0f };
		s_pool->fadeValue = 3;
		s_pool->radius = Radius(0);
		s_pool->radius0E4 = 1;
		s_pool->baseLight = nullptr;
		s_pool->obj0EC = nullptr;
		s_pool->resetTraits = false;
		s_pool->extraFlags = 0;
		return true;
	}

	static void Light(float dt)
	{
		if (!s_hit) {
			if (s_poolVisible) {
				s_pool->Hide();
				ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
				if (scene) if (LightingData* data = scene->FindPointLight(s_pool)) scene->UpdateQueuedLight(data);
				s_poolVisible = false;
			}
			return;
		}
		if (!Pool()) return;
		NiVector3 pool(s_end.x + s_normal.x * 24, s_end.y + s_normal.y * 24, s_end.z + s_normal.z * 24);
		s_pool->LocalTranslate() = pool;
		s_pool->WorldTranslate() = pool;
		s_pool->radius = Radius(s_distance);
		s_pool->Show();
		if (!s_poolVisible) s_lightTimer = 0;
		s_poolVisible = true;
		//movement is frame-rate; the scene membership audit has its own cadence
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
		LightingData* data = scene->FindPointLight(s_pool);
		if (data) {
			s_queued = true;
			scene->UpdateQueuedLight(data);
		}
		else if (!s_queued || s_queueGrace <= 0) {
			s_queued = scene->QueuePointLight(s_pool, true) != nullptr;
			s_queueGrace = 1;
		}
	}

	static bool TraceBeam(TESObjectREFR* hull, const NiVector3& origin)
	{
		float fraction = 1;
		NiVector3 normal;
		bool complete = false;
		bool hit = ProbeRay(origin.x, origin.y, origin.z,
			origin.x + s_direction.x * kRange, origin.y + s_direction.y * kRange,
			origin.z + s_direction.z * kRange, VehicleFilterInfo(hull, LAYER_CAMERAPICK),
			&fraction, nullptr, nullptr, nullptr, nullptr, &normal, true, &complete);
		if (!complete) { s_hit = false; Hide(); return false; }
		s_distance = Distance(hit, fraction);
		s_hit = hit && s_distance < kRange && s_distance > 8 && Normalize(normal);
		if (s_hit) s_normal = normal;
		s_end = { origin.x + s_direction.x * s_distance, origin.y + s_direction.y * s_distance,
			origin.z + s_direction.z * s_distance };
		return true;
	}

	void Update(TESObjectREFR* hull, const NiVector3* aim, float dt, bool missileCamera)
	{
		if (!s_allowed || s_mode == kOff) return;
		if (!hull || hull->refID != s_hullID || !hull->parentCell || hull->IsDeleted()) { Reset(); return; }
		NiNode* root = hull->GetRefNiNode();
		NiAVObject* mount = Find(root, "SearchlightMount");
		NiAVObject* beam = Find(root, "SearchlightBeam");
		if (!mount || !beam || !beam->m_parent) {
			Hide();
			if (!s_missing) Log("vertibird searchlight: model unavailable hull %08X", s_hullID);
			s_missing = true;
			return;
		}
		s_missing = false;
		if (s_cellID != hull->parentCell->refID || s_rootIdentity != (UInt32)root) {
			Hide();
			s_cellID = hull->parentCell->refID;
			s_rootIdentity = (UInt32)root;
			s_directionValid = false;
			s_lightTimer = 0;
			if (s_mode == kHold) s_mode = kAim;
		}
		NiVector3 origin = mount->WorldTranslate();
		if (!Finite(origin) || !std::isfinite(dt) || dt <= 0) { Hide(); return; }
		NiVector3 target = s_mode == kHold ? s_hold : aim && !missileCamera ? *aim
			: NiVector3(origin.x + s_direction.x * kRange, origin.y + s_direction.y * kRange,
				origin.z + s_direction.z * kRange);
		NiVector3 desired(target.x - origin.x, target.y - origin.y, target.z - origin.z);
		if (!Normalize(desired)) { Hide(); return; }
		//the belly lamp stops just below the horizon, clear of its own airframe
		if (desired.z > -0.08f) desired.z = -0.08f;
		Normalize(desired);
		if (!s_directionValid) { s_direction = desired; s_directionValid = true; }
		float blend = 1 - std::exp(-dt / 0.12f);
		s_direction = { s_direction.x + (desired.x - s_direction.x) * blend,
			s_direction.y + (desired.y - s_direction.y) * blend,
			s_direction.z + (desired.z - s_direction.z) * blend };
		Normalize(s_direction);
		if (!TraceBeam(hull, origin)) return;
		NiVector3 forward(s_end.x - origin.x, s_end.y - origin.y, s_end.z - origin.z);
		float beamLength = Finite(forward) ? std::sqrt(forward.x * forward.x
			+ forward.y * forward.y + forward.z * forward.z) : 0;
		if (!Normalize(forward)) { Hide(); return; }
		NiVector3 right(-forward.y, forward.x, 0);
		if (!Normalize(right)) { right = { 0, -forward.z, forward.y }; Normalize(right); }
		NiVector3 up(-forward.z * right.y, forward.z * right.x,
			forward.x * right.y - forward.y * right.x);
		NiMatrix33 world;
		world.cr[0][0] = forward.x; world.cr[1][0] = forward.y; world.cr[2][0] = forward.z;
		world.cr[0][1] = right.x; world.cr[1][1] = right.y; world.cr[2][1] = right.z;
		world.cr[0][2] = up.x; world.cr[1][2] = up.y; world.cr[2][2] = up.z;
		NiTransform& parent = beam->m_parent->m_transformWorld;
		if (!std::isfinite(parent.scale) || parent.scale <= 0.001f) { Hide(); return; }
		NiTransform inverse;
		parent.GetInverse(inverse);
		beam->LocalRotate() = inverse.rotate;
		beam->LocalRotate().MultiplyMatrices(world);
		beam->m_transformLocal.scale = (std::max)(1.0f, beamLength) * inverse.scale;
		beam->Show();
		NiUpdateData update;
		beam->UpdateDownwardPass(update, 0);
		beam->m_parent->UpdateUpwardPass();
		Light(dt);
	}
}
