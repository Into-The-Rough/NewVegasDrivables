#include "drivables/RideDestinations.h"
#include <cmath>

namespace Drivables {
	namespace RideDestinations {
		Destination Resolve(const Place& place, const SpawnPoints::Anchor* anchors, uint32_t anchorCount)
		{
			Destination destination{place.refID, place.x, place.y, place.z, kUnanchoredArrival};
			float widest = -1.0f;
			for (uint32_t i = 0; i < anchorCount; i++) {
				const SpawnPoints::Anchor& anchor = anchors[i];
				float dx = place.x - anchor.x, dy = place.y - anchor.y;
				if (!(anchor.radius > widest) || dx * dx + dy * dy > anchor.radius * anchor.radius) continue;
				widest = anchor.radius;
				destination.x = anchor.x;
				destination.y = anchor.y;
				destination.radius = anchor.radius + kArrivalMargin;
			}
			return destination;
		}

		bool Arrived(const Destination& destination, float x, float y)
		{
			float dx = x - destination.x, dy = y - destination.y;
			return destination.refID && dx * dx + dy * dy <= destination.radius * destination.radius;
		}

		bool Pick(const Place* places, uint32_t count, const SpawnPoints::Anchor* anchors, uint32_t anchorCount, float x,
			float y, double roll, Destination* out)
		{
			Destination open[kMaxPlaces];
			uint32_t n = 0;
			for (uint32_t i = 0; i < count && n < kMaxPlaces; i++) {
				if (!places[i].refID || !std::isfinite(places[i].x) || !std::isfinite(places[i].y)) continue;
				Destination destination = Resolve(places[i], anchors, anchorCount);
				if (!Arrived(destination, x, y)) open[n++] = destination;
			}
			if (!n) return false;
			uint32_t pick = roll > 0 && roll < 1 ? (uint32_t)(roll * n) : 0;
			*out = open[pick < n ? pick : n - 1];
			return true;
		}
	}
}
