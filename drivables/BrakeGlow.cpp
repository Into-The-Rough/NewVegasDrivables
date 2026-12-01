#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/BrakeGlow.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "internal/class_vtbls.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::BrakeGlow
{
	constexpr const char* kNames[4] = { "BrakeGlowFL", "BrakeGlowFR", "BrakeGlowRL", "BrakeGlowRR" };
	constexpr float kGravity = 9.81f;
	constexpr float kReferenceSpeed = 30.0f;		//m/s, a 1 g stop from here is the reference braking power
	constexpr float kHeatTime = 2.0f;				//s at the reference power to reach 1
	constexpr float kHeatCap = 1.2f;
	constexpr float kCoolStill = 1.0f / 25.0f;		//share of heat lost per second parked
	constexpr float kCoolAirflow = 1.0f / 8.0f;		//extra share per second at the reference speed
	constexpr float kGlowStart = 0.3f;
	constexpr float kShimmerRate = 23.0f;
	constexpr float kShimmer = 0.05f;
	constexpr float kEmitBoost = 1.0f;			//extra emissive multiplier at full red, lets the disc bloom
	constexpr float kLogPeriod = 1.0f;

	static UInt32 s_vehicle;
	static float s_heat[4];
	static float s_clock;
	static float s_logClock;

	//an actor body fills the shape's property slots, a direct hull keeps them only in the property list
	static NiMaterialProperty* Material(NiGeometry* geometry)
	{
		if (!geometry) return nullptr;
		NiMaterialProperty* material = geometry->materialProp;
		if (material && *(UInt32*)material == kVtbl_NiMaterialProperty) return material;
		for (auto iter = geometry->m_propertyList.Begin(); iter; ++iter) {
			NiProperty* property = *iter;
			if (property && *(UInt32*)property == kVtbl_NiMaterialProperty) return (NiMaterialProperty*)property;
		}
		return nullptr;
	}

	static bool s_dumped;
	static float s_sinceMount;

	static const char* GlowSlot(NiGeometry* geometry)
	{
		auto* shader = geometry ? (BSShaderPPLightingProperty*)geometry->shaderProp : nullptr;
		if (!shader || *(UInt32*)shader != kVtbl_BSShaderPPLightingProperty || !shader->textureSet) return "no shader";
		const char* path = shader->textureSet->textures[2].m_data;
		return path && *path ? path : "empty";
	}

	//the engine hangs a skinned wheel shape off the actor root rather than its bone, and rigs name the
	//shape freely, so the shape is found by the material the authoring tool named for it
	static NiGeometry* FindGeometry(NiAVObject* object, const NiFixedString& name)
	{
		if (!object) return nullptr;
		if (NiGeometry* geometry = object->GetNiGeometry()) {
			NiMaterialProperty* material = Material(geometry);
			return material && *material->m_blockName == *name ? geometry : nullptr;
		}
		NiNode* node = object->GetNiNode();
		if (!node) return nullptr;
		for (auto iter = node->m_children.Begin(); iter; ++iter)
			if (NiGeometry* found = FindGeometry(*iter, name)) return found;
		return nullptr;
	}

	static void Properties(NiGeometry* geometry)
	{
		char line[512];
		int n = sprintf_s(line, "brake glow: %s vtbl %08X list", geometry->m_blockName.Get(), *(UInt32*)geometry);
		int count = 0;
		for (auto iter = geometry->m_propertyList.Begin(); iter && count < 8; ++iter, count++) {
			NiProperty* property = *iter;
			n += sprintf_s(line + n, sizeof(line) - n, " %08X", property ? *(UInt32*)property : 0);
		}
		n += sprintf_s(line + n, sizeof(line) - n, " slots");
		for (int i = 0; i < 6; i++) {
			NiProperty* property = geometry->GetProperty(i);
			n += sprintf_s(line + n, sizeof(line) - n, " %08X", property ? *(UInt32*)property : 0);
		}
		Log("%s", line);
	}

	static void Dump(NiAVObject* object, int depth, int& budget)
	{
		if (!object || budget <= 0) return;
		if (NiGeometry* geometry = object->GetNiGeometry()) {
			NiMaterialProperty* material = Material(geometry);
			Log("brake glow: shape %*s%s material %s", depth * 2, "", geometry->m_blockName.Get(),
				material ? material->m_blockName.Get() : "none");
			if (strstr(geometry->m_blockName.Get(), "Wheel")) Properties(geometry);
			budget--;
			return;
		}
		NiNode* node = object->GetNiNode();
		if (!node) return;
		for (auto iter = node->m_children.Begin(); iter; ++iter)
			Dump(*iter, depth + 1, budget);
	}

	constexpr const char* kWheelNodes[4] = { "WheelFL", "WheelFR", "WheelRL", "WheelRR" };

	//a direct hull keeps an unskinned wheel shape under its wheel node but drops property names, an
	//actor body keeps the names but hangs the skinned shape off the root, so both routes are tried
	static NiGeometry* UnderWheelNode(NiAVObject* root, unsigned wheel)
	{
		static NiFixedString keys[] = { NiFixedString::Intern(kWheelNodes[0]),
			NiFixedString::Intern(kWheelNodes[1]), NiFixedString::Intern(kWheelNodes[2]),
			NiFixedString::Intern(kWheelNodes[3]) };
		NiFixedString& key = keys[wheel];
		NiAVObject* object = root ? root->GetObjectByName(&key) : nullptr;
		NiNode* node = object ? object->GetNiNode() : nullptr;
		if (!node) return nullptr;
		for (auto iter = node->m_children.Begin(); iter; ++iter) {
			NiAVObject* child = *iter;
			NiGeometry* geometry = child ? child->GetNiGeometry() : nullptr;
			if (geometry && Material(geometry)) return geometry;
		}
		return nullptr;
	}

	static NiGeometry* Geometry(NiAVObject* root, unsigned wheel)
	{
		if (NiGeometry* geometry = UnderWheelNode(root, wheel)) return geometry;
		static NiFixedString keys[] = { NiFixedString::Intern(kNames[0]),
			NiFixedString::Intern(kNames[1]), NiFixedString::Intern(kNames[2]),
			NiFixedString::Intern(kNames[3]) };
		return FindGeometry(root, keys[wheel]);
	}

	//dull red first, orange through the middle, straw at the top
	static void Colour(float heat, float shimmer, float rgb[3])
	{
		float t = (heat - kGlowStart) / (1.0f - kGlowStart);
		if (!(t > 0)) { rgb[0] = rgb[1] = rgb[2] = 0; return; }
		if (t > 1) t = 1;
		float gain = 1.0f + shimmer * t;
		if (t < 0.5f) {
			rgb[0] = (0.35f + t * 1.3f) * gain;
			rgb[1] = (0.02f + t * 0.16f) * gain;
			rgb[2] = 0;
		}
		else {
			rgb[0] = gain;
			rgb[1] = (0.10f + (t - 0.5f) * 0.7f) * gain;
			rgb[2] = (t - 0.5f) * 0.2f * gain;
		}
	}

	void Update(TESObjectREFR* vehicle, const Config& config, const Wheel* wheels, unsigned count,
		float speed, float dt)
	{
		if (!vehicle) return;
		NiAVObject* root = (NiAVObject*)GetVehicleNode(vehicle);
		if (!root) return;
		NiGeometry* geometry[4] = {};
		for (unsigned w = 0; w < count && w < 4; w++)
			geometry[w] = Geometry(root, w);
		if (vehicle->refID != s_vehicle) {
			s_vehicle = vehicle->refID;
			for (float& heat : s_heat) heat = 0;
			s_logClock = 0;
			s_sinceMount = 0;
			s_dumped = false;
			Log("brake glow: vehicle %08X root %p", s_vehicle, root);
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		float pace = std::isfinite(speed) ? std::fabs(speed) / kReferenceSpeed : 0;
		s_clock += dt;
		if (s_clock > 3600) s_clock -= 3600;
		s_logClock += dt;
		s_sinceMount += dt;
		if (!s_dumped && s_sinceMount > 2.0f) {
			s_dumped = true;
			bool missing = false;
			for (unsigned w = 0; w < count && w < 4; w++) {
				if (!geometry[w]) { missing = true; continue; }
				Properties(geometry[w]);
				NiMaterialProperty* material = Material(geometry[w]);
				Log("brake glow: %s geometry %p material %p glow slot %s",
					kNames[w], geometry[w], material, GlowSlot(geometry[w]));
			}
			if (missing) {
				int budget = 80;
				Log("brake glow: wheel shape missing, tree under root %p", root);
				Dump(root, 0, budget);
			}
		}
		float shimmer = kShimmer * std::sin(s_clock * kShimmerRate);
		float cool = kCoolStill + kCoolAirflow * pace;
		//each braked wheel carries its share of the machine, two on a bike, four on a car
		unsigned braked = 0;
		for (unsigned w = 0; w < count && w < 4; w++)
			if (geometry[w]) braked++;
		float referencePower = config.mass * kGravity / (braked ? braked : 4) * kReferenceSpeed;
		float power[4] = {};
		bool active = config.brakeGlowPreview > 0;
		for (unsigned w = 0; w < count && w < 4; w++) {
			float torque = wheels[w].brakeTorque, omega = wheels[w].wheelOmega;
			if (std::isfinite(torque) && std::isfinite(omega)) power[w] = std::fabs(torque * omega);
			float& heat = s_heat[w];
			if (referencePower > 0) heat += power[w] / referencePower / kHeatTime * dt;
			heat -= heat * cool * dt;
			if (heat > kHeatCap) heat = kHeatCap; else if (heat < 0) heat = 0;
			if (heat > 0.02f || power[w] > 0) active = true;
			NiMaterialProperty* material = Material(geometry[w]);
			if (!material) continue;
			float rgb[3];
			Colour(config.brakeGlowPreview > 0 ? config.brakeGlowPreview : heat, shimmer, rgb);
			material->emissiveRGB.r = rgb[0];
			material->emissiveRGB.g = rgb[1];
			material->emissiveRGB.b = rgb[2];
			material->emitMult = 1.0f + kEmitBoost * rgb[0];
			material->m_uiRevID++;
		}
		if (active && s_logClock >= kLogPeriod) {
			s_logClock = 0;
			Log("brake glow: heat %.2f/%.2f/%.2f/%.2f power %.0f/%.0f/%.0f/%.0f of %.0f pace %.2f preview %.2f",
				s_heat[0], s_heat[1], s_heat[2], s_heat[3], power[0], power[1], power[2], power[3],
				referencePower, pace, config.brakeGlowPreview);
		}
	}

	float Heat(unsigned wheel)
	{
		return wheel < 4 ? s_heat[wheel] : 0;
	}
}
