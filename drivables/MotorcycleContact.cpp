#include "internal/prefix.h"
#include "drivables/MotorcycleContact.h"
#include "drivables/SceneApi.h"
#include <cmath>
#include <cfloat>

namespace Drivables::MotorcycleContact
{
	bool Support(NiAVObject* wheel, const NiVector3& normal, NiVector3& point)
	{
		static NiFixedString key = NiFixedString::Intern("DrvMotorcycleContact");
		NiAVObject* marker = wheel ? wheel->GetObjectByName(&key) : nullptr;
		if (!marker || marker->m_parent != wheel) return false;
		//this private marker owns exactly one payload, not an arbitrary extra-data list
		if (marker->m_extraDataListLen != 1 || !marker->m_extraDataList) return false;
		auto* hull = (NiFloatsExtraData*)marker->m_extraDataList[0];
		constexpr unsigned kMaxPoints = 1024;
		if (!hull || *(UInt32*)hull != kVtbl_NiFloatsExtraData
			|| !hull->data || hull->count < 3 || hull->count > kMaxPoints * 3
			|| hull->count % 3) return false;
		const auto& transform = wheel->m_transformWorld;
		const auto& r = transform.rotate.cr;
		float direction[3];
		for (unsigned i = 0; i < 3; ++i) {
			direction[i] = (normal.x * r[0][i] + normal.y * r[1][i]
				+ normal.z * r[2][i]) * transform.scale;
			if (!std::isfinite(direction[i])) return false;
		}
		float minimum = FLT_MAX;
		unsigned selected = 0;
		//the baked convex hull preserves the mesh's support in every direction;
		//a bounding sphere cannot distinguish tread from the tyre sidewall
		for (unsigned i = 0; i < hull->count; i += 3) {
			float distance = hull->data[i] * direction[0] + hull->data[i+1] * direction[1]
				+ hull->data[i+2] * direction[2];
			if (!std::isfinite(distance)) return false;
			if (distance < minimum) { minimum = distance; selected = i; }
		}
		const float* v = hull->data + selected;
		point = {
			transform.translate.x + transform.scale * (r[0][0]*v[0] + r[0][1]*v[1] + r[0][2]*v[2]),
			transform.translate.y + transform.scale * (r[1][0]*v[0] + r[1][1]*v[1] + r[1][2]*v[2]),
			transform.translate.z + transform.scale * (r[2][0]*v[0] + r[2][1]*v[1] + r[2][2]*v[2])
		};
		return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
	}

	void Smoke(NiAVObject* root, const NiVector3* point, float buildup, bool active)
	{
		static NiFixedString sourceKey = NiFixedString::Intern("DrvMotorcycleBurnout");
		static NiFixedString smokeKey = NiFixedString::Intern("MotorcycleBurnoutSmoke");
		NiAVObject* source = root ? root->GetObjectByName(&sourceKey) : nullptr;
		NiAVObject* smoke = source ? source->GetObjectByName(&smokeKey) : nullptr;
		if (!smoke || *(UInt32*)smoke != kVtbl_NiParticleSystem) return;
		NiTimeController* controller = smoke->m_controller;
		if (!controller || *(UInt32*)controller != kVtbl_NiPSysEmitterCtlr
			|| controller->target != smoke) return;
		NiInterpolator* interpolator = ((NiInterpController*)controller)->GetInterpolator(0);
		if (!interpolator || *(UInt32*)interpolator != kVtbl_NiFloatInterpolator) return;
		auto* rate = (NiFloatInterpolator*)interpolator;
		if (rate->data) return;
		rate->value = 0;
		NiTimeController* radiusController = controller->nextCtrl;
		if (!radiusController || *(UInt32*)radiusController != kVtbl_NiPSysEmitterInitialRadiusCtlr
			|| radiusController->target != smoke) return;
		NiInterpolator* radiusInterpolator = ((NiInterpController*)radiusController)->GetInterpolator(0);
		if (!radiusInterpolator || *(UInt32*)radiusInterpolator != kVtbl_NiFloatInterpolator) return;
		auto* radius = (NiFloatInterpolator*)radiusInterpolator;
		if (radius->data) return;
		constexpr float kSmokeRadius = 24;
		constexpr float kMaxSmokeSize = 8;
		radius->value = kSmokeRadius;
		if (!active || !point || !source->m_parent || !std::isfinite(buildup)) return;
		const auto& parent = source->m_parent->m_transformWorld;
		if (!std::isfinite(parent.scale) || parent.scale < .001f) return;
		NiVector3 delta = { point->x-parent.translate.x, point->y-parent.translate.y,
			point->z-parent.translate.z };
		const auto& r = parent.rotate.cr;
		NiVector3 local = {
			(r[0][0]*delta.x+r[1][0]*delta.y+r[2][0]*delta.z)/parent.scale,
			(r[0][1]*delta.x+r[1][1]*delta.y+r[2][1]*delta.z)/parent.scale,
			(r[0][2]*delta.x+r[1][2]*delta.y+r[2][2]*delta.z)/parent.scale
		};
		if (!std::isfinite(local.x) || !std::isfinite(local.y) || !std::isfinite(local.z)) return;
		source->LocalTranslate() = local;
		UpdateSceneObject((UInt8*)source);
		if (buildup < 0) buildup = 0; else if (buildup > 1) buildup = 1;
		radius->value = kSmokeRadius * (1 + (kMaxSmokeSize - 1) * buildup);
		rate->value = 12 + 24 * buildup;
	}
}
