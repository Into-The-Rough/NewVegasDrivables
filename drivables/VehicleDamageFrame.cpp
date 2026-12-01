#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleDamageFrame.h"
#include "SceneApi.h"
#include "Config.h"
#include "OneBody.h"
#include "Tyres.h"
#include <cmath>

namespace Drivables
{
	Config* ProfileForVehicle(TESObjectREFR* vehicle);

	//the box comes from the wheel footprint the tyre code already trusts, the roof
	//from the model bound because no profile carries a height
	bool BuildDamageFrame(TESObjectREFR* veh, DamageFrame& frame)
	{
		NiAVObject* root = veh ? (NiAVObject*)GetVehicleNode(veh) : nullptr;
		Config* profile = ProfileForVehicle(veh);
		if (!root || !profile) return false;
		float front, rear, rear2, half;
		WheelFootprint(*profile, front, rear, rear2, half);
		if (rear2 > rear) rear = rear2;
		float wheelRadius = profile->wheelRadF > profile->wheelRadR
			? profile->wheelRadF : profile->wheelRadR;
		float roof = (front + rear) * 0.4f;
		if (root->m_kWorldBound && std::isfinite(root->m_kWorldBound->radius)
			&& root->m_kWorldBound->radius > 0)
			roof = root->m_kWorldBound->radius * 0.8f;
		if (roof < 60.0f) roof = 60.0f;
		else if (roof > 320.0f) roof = 320.0f;
		frame.root = root;
		frame.hullFrame = OneBody::ProfileFormForRef(veh) != 0;
		frame.sinYaw = sinf(veh->rotation.z);
		frame.cosYaw = cosf(veh->rotation.z);
		frame.box = VehicleDamageFx::FlameBoxFromFootprint(front, rear, half,
			wheelRadius, roof);
		return VehicleDamageFx::FlameBoxValid(frame.box);
	}

	NiVector3 DamageFrameLocal(const DamageFrame& frame, const NiVector3& world,
		bool point)
	{
		NiVector3 delta = world;
		if (point) {
			delta.x -= frame.root->m_transformWorld.translate.x;
			delta.y -= frame.root->m_transformWorld.translate.y;
			delta.z -= frame.root->m_transformWorld.translate.z;
		}
		if (frame.hullFrame) return WorldDeltaToLocal(frame.root, delta);
		//creature-era vehicles face y forward, the same yaw-only frame the tyre code uses
		return { delta.x * frame.sinYaw + delta.y * frame.cosYaw,
			-delta.x * frame.cosYaw + delta.y * frame.sinYaw, delta.z };
	}

}
