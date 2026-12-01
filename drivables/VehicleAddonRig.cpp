#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "VehicleAddonRig.h"
#include "VehicleAddonRigPolicy.h"
#include "VehicleAddonRegistry.h"
#include "VehicleProfiles.h"
#include "HavokBodyApi.h"
#include "SceneApi.h"
#include "SeatNodeEpoch.h"
#include "CarAnimAddonAssets.h"
#include "CarAnim.h"
#include "Log.h"
#include <cstdio>

namespace Drivables::VehicleAddonRig
{
	static VehicleAddonRigPolicy::Cache s_cache;
	static bool s_validating = false;
	static_assert(VehicleAddonRigPolicy::Dynamic == hkpMotion::kMotionType_Dynamic
		&& VehicleAddonRigPolicy::Box == hkpMotion::kMotionType_Box
		&& VehicleAddonRigPolicy::Keyframed == hkpMotion::kMotionType_KeyframedRigid
		&& VehicleAddonRigPolicy::Fixed == hkpMotion::kMotionType_FixedRigid);

	static bool Reject(TESObjectREFR* vehicle, const char* field, const char* reason)
	{
		const char* id = vehicle ? SectionForVehicle(vehicle) : nullptr;
		Log("addon rig: %s ref %08X %s: %s; mount refused", id ? id : "unknown",
			vehicle ? vehicle->refID : 0, field, reason);
		return false;
	}

	static bool TransformValid(const NiTransform& transform)
	{
		return VehicleAddonRigPolicy::Transform(&transform.rotate.cr[0][0], &transform.translate.x, transform.scale);
	}

	static bool RequireNode(TESObjectREFR* vehicle, NiAVObject* root, const char* name,
		bool node, bool geometry = false)
	{
		if (!name || !*name) return Reject(vehicle, "node", "empty requested node name");
		NiFixedString key = NiFixedString::Intern(name);
		//0xa5e560: native pre-order lookup; virtual type getters distinguish nodes and geometry
		NiAVObject* object = root->GetObjectByName(&key);
		if (!object) return Reject(vehicle, name, "required node is missing");
		if (node && !object->GetNiNode()) return Reject(vehicle, name, "expected a NiNode control");
		if (geometry && !object->GetNiGeometry()) return Reject(vehicle, name, "expected glass geometry");
		if (!TransformValid(object->m_transformLocal)) return Reject(vehicle, name, "invalid local transform");
		return true;
	}

	static bool PropAvailable(TESObjectREFR* vehicle, const VehicleFeatures::PartIdentity& part, const VehicleFeatures::Form& prop)
	{
		TESForm* form = prop.id ? LookupForm(prop.id) : nullptr;
		//the sdk wrapper uses native 0x4895b0 model-component discovery
		const char* path = form ? form->GetModelPath() : nullptr;
		if (path && CarAnimAssets::ResourceExists(path)) return true;
		char reason[512];
		snprintf(reason, sizeof(reason), "%s [%s] sProp=%s has no available model",
			part.source.file.c_str(), part.source.section.c_str(), prop.reference.c_str());
		return Reject(vehicle, part.id.c_str(), reason);
	}

	static bool PartsValid(TESObjectREFR* vehicle, NiAVObject* root, const Config& config)
	{
		if (!config.partsProfile[0]) return true;
		const auto& features = VehicleAddons::Features();
		for (const auto& part : features.bonnets) if (part.parts == config.partsProfile)
			if (!RequireNode(vehicle, root, part.node.c_str(), true) || !PropAvailable(vehicle, part, part.prop)) return false;
		for (const auto& part : features.boots) if (part.parts == config.partsProfile)
			if (!RequireNode(vehicle, root, part.node.c_str(), true) || !PropAvailable(vehicle, part, part.prop)) return false;
		for (const auto& part : features.doors) if (part.parts == config.partsProfile)
			if (!RequireNode(vehicle, root, part.node.c_str(), true) || !PropAvailable(vehicle, part, part.prop)) return false;
		for (const auto& part : features.bumpers) if (part.parts == config.partsProfile)
			if (!RequireNode(vehicle, root, part.node.c_str(), true) || !PropAvailable(vehicle, part, part.prop)) return false;
		for (const auto& part : features.glass) if (part.parts == config.partsProfile)
			if (!RequireNode(vehicle, root, part.shape.c_str(), false, true)) return false;
		for (const auto& part : features.rearLamps) if (part.parts == config.partsProfile) {
			for (unsigned layer = 0; layer < 2; ++layer) {
				if (!RequireNode(vehicle, root, part.parents[layer].c_str(), true)
					|| !RequireNode(vehicle, root, part.glows[layer].c_str(), false)) return false;
				NiFixedString parentKey = NiFixedString::Intern(part.parents[layer].c_str());
				NiFixedString glowKey = NiFixedString::Intern(part.glows[layer].c_str());
				NiAVObject* parent = root->GetObjectByName(&parentKey);
				NiAVObject* glow = root->GetObjectByName(&glowKey);
				if (parent == glow || parent->GetObjectByName(&glowKey) != glow)
					return Reject(vehicle, part.glows[layer].c_str(), "lamp glow is outside its switched parent");
			}
			for (const auto& name : part.dead) if (!RequireNode(vehicle, root, name.c_str(), false)) return false;
			if (part.intactLayers) for (const auto& name : part.intact)
				if (!RequireNode(vehicle, root, name.c_str(), false)) return false;
		}
		return true;
	}

	bool CanMount(TESObjectREFR* vehicle, const Config& config)
	{
		if (!config.qualifiedForms) return true;
		if (!vehicle || !vehicle->baseForm || vehicle->IsDeleted() || vehicle->GetDisabled()) return false;
		if (s_validating) return false;
		struct Guard { ~Guard() { s_validating = false; } } guard;
		s_validating = true;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		//the shared resolver checks root collision+1c -> wrapper+10 -> body+08 and rigid type+28
		auto body = reinterpret_cast<hkpRigidBody*>(HkResolveBody(vehicle, &wrapper, &root));
		if (!body || !wrapper || !root) return Reject(vehicle, "collision", "loaded root has no rigid body");
		if (!body->cdBody.shape) return Reject(vehicle, "collision", "rigid body has no shape");
		if (!TransformValid(root->m_transformLocal) || !TransformValid(root->m_transformWorld))
			return Reject(vehicle, "root", "invalid transform");
		const hkpMotion& motion = body->motion;
		const hkpMotion* saved = motion.type == hkpMotion::kMotionType_KeyframedRigid
			|| motion.type == hkpMotion::kMotionType_FixedRigid ? motion.savedMotion : nullptr;
		//0xcb6f70 requires +1f8 saved motion to restore keyframed/fixed bodies; mass inverse is +cc in motion
		if (!VehicleAddonRigPolicy::RestorableMass(motion.type, motion.bodyMassInv, saved != nullptr,
			saved ? saved->type : 0, saved ? saved->bodyMassInv : 0))
			return Reject(vehicle, "collision", "body has no restorable dynamic mass");
		VehicleAddonRigPolicy::Scene scene{vehicle->refID, vehicle->baseForm->refID, SeatNodeEpoch::g_current,
			VehicleProfiles::LifetimeGeneration(), reinterpret_cast<std::uintptr_t>(root), reinterpret_cast<std::uintptr_t>(body)};
		if (s_cache.Accepted(scene)) return true;
		for (const char* name : {"Base", "RotControl", "SteerFL", "SteerFR", "WheelFL", "WheelFR", "WheelRL", "WheelRR"})
			if (!RequireNode(vehicle, root, name, true)) return false;
		if (config.tandemRear) for (const char* name : {"WheelR2L", "WheelR2R"})
			if (!RequireNode(vehicle, root, name, true)) return false;
		if (!PartsValid(vehicle, root, config)) return false;
		char missingPath[256];
		if (!CarAnimAssets::ValidateProfileResources(config, missingPath, sizeof(missingPath)))
			return Reject(vehicle, "animation", missingPath);
		if (config.driverIdleLow) {
			TESForm* idle = LookupForm(config.driverIdleLow);
			const char* path = idle && idle->typeID == kFormType_TESIdleForm
				? static_cast<TESIdleForm*>(idle)->anim.GetModelPath() : nullptr;
			if (!path || !CarAnimAssets::ResourceExists(path)) return Reject(vehicle, "sDriverIdleID", "driver idle has no available animation");
		}
		if (SeatNodeEpoch::g_current != scene.epoch || LookupForm(scene.ref) != vehicle
			|| vehicle->baseForm->refID != scene.base || vehicle->GetRefNiNode() != root)
			return false;
		s_cache.Accept(scene);
		return true;
	}
}
