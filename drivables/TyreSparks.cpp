#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/TyreSparks.h"
#include "drivables/Config.h"
#include "drivables/SceneApi.h"
#include "internal/class_vtbls.h"
#include <cmath>

namespace Drivables::TyreSparks
{
	constexpr const char* kNames[6] = { "TyreSparksFL", "TyreSparksFR", "TyreSparksRL", "TyreSparksRR",
		"TyreSparksR2L", "TyreSparksR2R" };
	constexpr float kFlatThreshold = 0.6f;
	constexpr float kMinSupport = 0.3f;
	constexpr float kMinSpeed = 2.5f;
	constexpr float kFullSpeed = 22.0f;
	constexpr float kBirthsIdle = 18.0f;
	constexpr float kBirthsFull = 70.0f;
	constexpr unsigned char kSurfaceHard = 1, kSurfaceMetal = 2;

	static NiFloatInterpolator* Rate(NiAVObject* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		NiAVObject* object = root ? root->GetObjectByName(&key) : nullptr;
		if (!object || (*(UInt32*)object != kVtbl_NiParticleSystem && *(UInt32*)object != kVtbl_BSStripParticleSystem)) return nullptr;
		NiTimeController* controller = object->m_controller;
		if (!controller || *(UInt32*)controller != kVtbl_NiPSysEmitterCtlr || controller->target != object) return nullptr;
		NiInterpolator* interpolator = ((NiInterpController*)controller)->GetInterpolator(0);
		if (!interpolator || *(UInt32*)interpolator != kVtbl_NiFloatInterpolator) return nullptr;
		auto* rate = (NiFloatInterpolator*)interpolator;
		return rate->data ? nullptr : rate;
	}

	void Update(TESObjectREFR* vehicle, const Config& config, const Wheel* wheels, unsigned count,
		float speed, float dt)
	{
		NiAVObject* root = (NiAVObject*)GetVehicleNode(vehicle);
		if (!root || !config.nodeWheels) return;
		float pace = std::isfinite(speed) ? std::fabs(speed) : 0;
		for (unsigned w = 0; w < count && w < 6; w++) {
			NiFloatInterpolator* rate = Rate(root, kNames[w]);
			if (!rate) continue;
			const Wheel& wheel = wheels[w];
			bool grinding = wheel.flat >= kFlatThreshold && wheel.support >= kMinSupport
				&& (wheel.surface == kSurfaceHard || wheel.surface == kSurfaceMetal) && pace >= kMinSpeed;
			float births = 0;
			if (grinding) {
				float t = (pace - kMinSpeed) / (kFullSpeed - kMinSpeed);
				if (t < 0) t = 0; else if (t > 1) t = 1;
				births = kBirthsIdle + (kBirthsFull - kBirthsIdle) * t;
			}
			rate->value = births;
		}
	}

	void Silence(TESObjectREFR* vehicle)
	{
		NiAVObject* root = (NiAVObject*)GetVehicleNode(vehicle);
		if (!root) return;
		for (const char* name : kNames)
			if (NiFloatInterpolator* rate = Rate(root, name)) rate->value = 0;
	}
}
