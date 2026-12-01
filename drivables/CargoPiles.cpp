#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "CargoPiles.h"
#include "Config.h"
#include "OneBody.h"
#include "SceneApi.h"
#include "VehicleCargo.h"
#include "Log.h"
#include <cmath>

namespace Drivables
{
	Config* ProfileForVehicle(TESObjectREFR* vehicle);
}

namespace Drivables::CargoPiles
{
	constexpr unsigned kStages = 5;
	constexpr const char* kNodes[kStages] = { "CargoPile20", "CargoPile40", "CargoPile60", "CargoPile80", "CargoPile100" };
	constexpr float kPeriod = 0.5f;
	constexpr unsigned kBatch = 64;
	static float s_timer = 0;

	static unsigned Stage(float weight, float limit)
	{
		float fraction = weight / limit;
		if (!(fraction > 0)) return 0;
		unsigned stage = (unsigned)(fraction * kStages + 0.5f);
		return stage > kStages ? kStages : stage;
	}

	static float StoredWeight(TESObjectREFR* vehicle)
	{
		//the weigh path creates container changes when absent, a never-opened bed weighs nothing
		if (!GetExtraType(&vehicle->extraDataList, ExtraContainerChanges)) return 0;
		float weight = 0;
		return VehicleCargoWeight(vehicle, weight) && std::isfinite(weight) && weight > 0 ? weight : 0;
	}

	static void Apply(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		if (!form || form->typeID != kFormType_TESObjectREFR) return;
		auto vehicle = (TESObjectREFR*)form;
		if (!vehicle->baseForm || vehicle->IsDeleted()) return;
		UInt8* root = GetVehicleNode(vehicle);
		if (!root) return;
		auto find = (UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName;
		NiAVObject* nodes[kStages];
		for (unsigned i = 0; i < kStages; i++) nodes[i] = (NiAVObject*)find(root, kNodes[i]);
		if (!nodes[0]) return;
		Config* config = ProfileForVehicle(vehicle);
		if (!config || !(config->cargoLimit > 0)) return;
		float weight = StoredWeight(vehicle);
		unsigned stage = Stage(weight, config->cargoLimit);
		for (unsigned i = 0; i < kStages; i++) {
			NiAVObject* node = nodes[i];
			if (!node) continue;
			bool hide = stage != i + 1;
			if (bool(node->m_flags & 1) == hide) continue;
			node->SetHidden(hide);
			UpdateSceneObject((UInt8*)node);
			if (!hide) Log("cargo: %08X shows %s, %.0f of %.0f lb", id, kNodes[i], weight, config->cargoLimit);
		}
	}

	void Update(float dt)
	{
		s_timer += dt;
		if (s_timer < kPeriod) return;
		s_timer = 0;
		UInt32 refs[kBatch];
		UInt32 after = 0;
		for (;;) {
			UInt32 count = OneBody::CopyHullRefsAfter(after, refs, kBatch);
			for (UInt32 i = 0; i < count; i++) Apply(refs[i]);
			if (count < kBatch) break;
			after = refs[count - 1];
		}
	}
}
