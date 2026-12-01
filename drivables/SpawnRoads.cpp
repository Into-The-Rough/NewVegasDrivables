#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "SpawnRoads.h"
#include "JourneyContent.h"
#include "PatrolRoads.h"
#include <algorithm>
#include <cmath>

namespace Drivables::SpawnRoads {
	constexpr float kSpacing = 400.0f; //road distance between points
	//a trip whose stops lie in a line passing further than this from the origin is not read
	constexpr float kCourse = 12000.0f;

	unsigned Near(const NiVector3& origin, float minReach, float maxReach, NiVector3* out, unsigned max, bool* known)
	{
		*known = false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc && pc->parentCell ? pc->parentCell->worldSpace : nullptr;
		if (!world || !out || !max) return 0;
		unsigned count = PatrolRoads::Points(origin, minReach, maxReach, out, max, known);
		JourneyContent::Load(world->refID);
		unsigned trips = JourneyContent::Count();
		for (unsigned index = 0; index < trips && count < max; ++index) {
			const auto& outline = JourneyContent::At(index);
			if (!outline.valid || outline.world != world->refID) continue;
			*known = true;
			const float* a = outline.stops[0].parkingAt;
			const float* b = outline.stops[1].parkingAt;
			float dx = b[0] - a[0], dy = b[1] - a[1], length = dx * dx + dy * dy;
			float t = length > 1 ? std::clamp(((origin.x - a[0]) * dx + (origin.y - a[1]) * dy) / length, 0.0f, 1.0f) : 0;
			if (std::hypot(origin.x - (a[0] + dx * t), origin.y - (a[1] + dy * t)) > kCourse) continue;
			const auto& road = JourneyContent::Roads(index).roads[0];
			float last = -kSpacing;
			for (size_t i = 1; i + 1 < road.nodes.size() && i < road.distance.size() && count < max; ++i) {
				if (road.distance[i] - last < kSpacing) continue;
				const auto& p = road.nodes[i].point;
				float reach = std::hypot(p.x - origin.x, p.y - origin.y);
				if (reach < minReach || reach > maxReach) continue;
				last = road.distance[i];
				out[count++] = NiVector3(p.x, p.y, p.z);
			}
		}
		return count;
	}
}
