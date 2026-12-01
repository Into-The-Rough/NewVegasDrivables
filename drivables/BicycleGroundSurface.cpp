#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/BicycleGroundSurface.h"
#include "drivables/SceneApi.h"
#include "drivables/WheelClearance.h"
#include "drivables/WheelClearanceQueries.h"
#include "dynamics/BicycleGroundFit.h"
#include <cfloat>
#include <algorithm>

namespace Drivables::BicycleGroundSurface {
	NiPick* Probe::Picker(uint32_t owner)
	{
		for (uint32_t i = 0; i < count; ++i)
			if (slots[i].owner == owner) return slots[i].pick ? &*slots[i].pick : nullptr;
		if (count == std::size(slots)) return nullptr;
		auto& slot = slots[count++];
		slot.owner = owner;
		auto* root = BicycleRoads::Resolve(owner);
		if (!root) return nullptr;
		auto& pick = slot.pick.emplace(root);
		pick.pickType = NiPick::PICK_FIRST;
		pick.sortType = NiPick::SORT_YES;
		pick.intersectType = NiPick::INTERSECT_TRIANGLE;
		pick.coordType = NiPick::COORDS_WORLD;
		pick.bFrontOnly = true;
		pick.observeCull = true;
		pick.retnNormal = true;
		return &pick;
	}

	void Probe::Gather()
	{
		if (gathered) return;
		gathered = true;
		roads = BicycleRoads::Nearby(scene);
		for (uint32_t i = 0; i < roads.count; ++i) Picker(roads.ids[i]);
	}

	bool Probe::Height(NiPick& pick, float x, float y, float ceiling, float& height, float& normal)
	{
		NiVector3 start(x, y, ceiling), down(0, 0, -1);
		auto* bound = pick.originObj->m_kWorldBound;
		bool complete = bound && std::isfinite(bound->center.z) && std::isfinite(bound->radius) && bound->radius > 0;
		if (complete) {
			//bound picks project the sphere centre, so start above the entire root
			start.z = (std::max)(ceiling, bound->center.z + bound->radius + 1);
			pick.pickType = NiPick::PICK_ALL;
			pick.sortType = NiPick::SORT_NO;
			pick.intersectType = NiPick::INTERSECT_BOUND;
			++queries;
			if (pick.Pick(start, down)) {
				for (uint32_t i = 0; i < pick.numResults && i < pick.results.Size(); ++i) {
					auto* hit = pick.results[i];
					auto* geometry = hit && hit->result ? hit->result->GetTriBasedGeom() : nullptr;
					if (geometry && !patch.Query(geometry, x, y, ceiling, height, normal)) {
						complete = false;
						break;
					}
				}
			}
		}
		if (complete) return height > -FLT_MAX;
		pick.pickType = NiPick::PICK_FIRST;
		pick.sortType = NiPick::SORT_YES;
		pick.intersectType = NiPick::INTERSECT_TRIANGLE;
		start.z = ceiling;
		++fullPicks;
		if (!pick.Pick(start, down) || !pick.numResults || !pick.results.Size()) return false;
		auto* hit = pick.results[0];
		if (!hit || !hit->result) return false;
		height = hit->intersect.z;
		normal = hit->normal.z;
		return true;
	}

	bool Probe::operator()(float x, float y, float z, float& height)
	{
		GroundContactTrace contact;
		if (!ProbeVisualWheelSupport(x, y, z, scene.filterInfo, &height,
				scene.vehicle, scene.ignore, &contact)) return false;
		if (contact.motionType != hkpMotion::kMotionType_FixedRigid) return true;
		Gather();
		if (contact.ownerRefID) Picker(contact.ownerRefID);
		float collision = height;
		for (uint32_t i = 0; i < count; ++i) {
			if (!slots[i].pick) continue;
			auto& pick = *slots[i].pick;
			float visible = -FLT_MAX, normal = 0;
			if (!Height(pick, x, y, collision + BicycleGroundFit::kMaxLift, visible, normal)
				|| !std::isfinite(visible) || !std::isfinite(normal) || normal < 0.5f) continue;
			float delta = visible - collision;
			if (visible <= height || delta > BicycleGroundFit::kMaxLift || visible > z) continue;
			height = visible;
			if (delta > rise) rise = delta;
		}
		return true;
	}
}
