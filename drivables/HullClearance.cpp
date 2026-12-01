#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "drivables/HullClearance.h"
#include "drivables/Config.h"
#include "drivables/FlightQuery.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "dynamics/HavokUnits.h"
#include <cmath>

namespace Drivables::HullClearance {
	float Measure(TESObjectREFR* vehicle, const Config& config)
	{
		if (!vehicle || !config.oneBody) return 0;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody(vehicle, &worldObj, &root);
		FlightShell::Vec3 low, high;
		//a monster truck's tyres are list children of its hull, child 0 is the chassis
		if (!body || !root || !FlightQuery::ReadShapeAabb(vehicle, low, high, false, config.monsterTruck ? 0 : -1))
			return 0;
		const hkTransform& transform = ((hkpRigidBody*)body)->motion.motionState.transform;
		constexpr float kHk = HavokUnits::kGameUnitsPerPosition;
		float origin[3] = {transform.translation.x * kHk, transform.translation.y * kHk, transform.translation.z * kHk};
		//hkMatrix3x4 is column major, column 2 is the hull's up axis in world space
		float up[3] = {transform.rotation.cr[2][0], transform.rotation.cr[2][1], transform.rotation.cr[2][2]};
		float scale = root->m_transformWorld.scale;
		if (!std::isfinite(scale) || scale < 0.001f) return 0;
		float bottoms = 0;
		int count = 0;
		for (int w = 0; w < 4; w++) {
			UInt8* node = ((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, kWheelNames6[w]);
			NiAVObject* wheel = (NiAVObject*)node;
			if (!wheel || !wheel->m_parent) continue;
			float lift = RestZ(node, kWheelNames6[w]) - wheel->LocalTranslate().z;
			NiNode* parent = wheel->m_parent;
			NiVector3 offset(parent->WorldRotate().MultiplyVector(_mm_set_ps(0, lift * parent->m_transformWorld.scale, 0, 0)));
			const NiVector3& at = wheel->WorldTranslate();
			float height = (at.x + offset.x - origin[0]) * up[0] + (at.y + offset.y - origin[1]) * up[1]
				+ (at.z + offset.z - origin[2]) * up[2];
			float radius = w < 2 ? config.wheelRadF : config.wheelRadR;
			if (!std::isfinite(height) || !std::isfinite(radius) || radius <= 0) continue;
			bottoms += height - radius * scale;
			count++;
		}
		if (!count) return 0;
		float clearance = (low.z - bottoms / count) / scale;
		Log("flat stance: %08X hull %.2f above %d tyre bottoms, flat drop limit %.2f", vehicle->refID,
			clearance, count, FlatTyre::StanceLimit(config.flatClearanceShare, clearance));
		return std::isfinite(clearance) && clearance > 0 ? clearance : 0;
	}
}
