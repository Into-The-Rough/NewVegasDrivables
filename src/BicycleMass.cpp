#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "src/BicycleMass.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::BicycleMass {
	void Apply(hkpRigidBody* body, const Config& config, bool occupied, uint32_t refID)
	{
		if (!body || !Supports(config)) return;
		auto& motion = body->motion;
		if (motion.type != hkpMotion::kMotionType_Sphere
			&& motion.type != hkpMotion::kMotionType_Box) return;
		float oldInv = motion.bodyMassInv;
		float mass = (config.mass > 15.0f ? config.mass : 15.0f) + RiderMass(config, occupied);
		if (!std::isfinite(oldInv) || oldInv <= 0 || !std::isfinite(mass)) return;
		float inverse = 1.0f / mass;
		if (std::fabs(oldInv - inverse) <= inverse * 0.00001f) return;
		float scale = inverse / oldInv;
		if (!std::isfinite(scale) || scale <= 0) return;
		hkMatrix3x4 inertia;
		motion.GetInertiaInvLocal(&inertia);
		for (int column = 0; column < 3; ++column) {
			for (int row = 0; row < 3; ++row) {
				inertia.cr[column][row] *= scale;
				if (!std::isfinite(inertia.cr[column][row])) return;
			}
		}
		//setmass only writes inverse mass, sphere/box slot 0x20 sets inverse inertia separately
		motion.SetBodyMass(mass);
		motion.SetInertiaInvLocal(&inertia);
		Log("bicycle mass: %08X %.1f -> %.1f kg occupied %u", refID, 1.0f / oldInv, mass, occupied ? 1u : 0u);
	}

	void Release(uint32_t refID, const Config& config)
	{
		if (!refID || !Supports(config)) return;
		uint8_t* world = nullptr;
		NiAVObject* root = nullptr;
		Apply((hkpRigidBody*)HkResolveBodyByID(refID, &world, &root), config, false, refID);
	}
}
