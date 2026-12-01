#pragma once
#include <cstdint>

//where a spawn point may sit: outside every town anchor, and for placement 1 the first quest marker in
//reach that is hidden, safe and holds a footprint. pure over data the callers read from the engine

namespace Drivables {
	namespace SpawnPoints {
		constexpr uint32_t kMaxMarkers = 32;

		struct Anchor {
			float x, y, radius;
		};

		struct Marker {
			float x, y, z, heading;
		};

		enum Placed : uint8_t {
			kPlaced,
			kRefused, //the footprint, its view or its town refused this marker, the next may pass
			kFailed //the ride itself failed, every marker would
		};

		struct Tally {
			uint32_t tried = 0, inView = 0, unsafe = 0, refused = 0;
			const char* unsafeWhy = nullptr;
		};

		//strictly inside an anchor's horizontal radius, the edge is outside
		bool InAnchor(const Anchor* anchors, uint32_t count, float x, float y);

		//distance along the unit ray from the origin to the first point at or past from that lies outside every
		//anchor, an anchor the ray enters is left by its radius plus the margin
		float RayExit(const Anchor* anchors, uint32_t count, float x, float y, float dx, float dy, float from, float margin);

		//markers whose horizontal distance from the origin lies within the band, shuffled with rolls in [0, 1)
		uint32_t Band(const Marker* markers, uint32_t count, float x, float y, float minReach, float maxReach,
			double (*roll)(), Marker* out, uint32_t max);

		//"1 in view, 2 unsafe (town), 1 no footprint" over the markers a search tried
		const char* Describe(const Tally& tally);

		//each marker in turn: one in view or unsafe is skipped, else place runs, a refusal moves on to the
		//next and a failure ends the search. the index of the marker that placed, else -1
		template<class InView, class Unsafe, class Place>
		int32_t FirstPlaced(const Marker* markers, uint32_t count, InView inView, Unsafe unsafe, Place place, Tally& tally)
		{
			for (uint32_t i = 0; i < count; i++) {
				tally.tried++;
				if (inView(markers[i])) {
					tally.inView++;
					continue;
				}
				const char* why = nullptr;
				if (unsafe(markers[i], &why)) {
					tally.unsafe++;
					tally.unsafeWhy = why;
					continue;
				}
				Placed result = place(markers[i]);
				if (result == kPlaced) return (int32_t)i;
				tally.refused++;
				if (result == kFailed) return -1;
			}
			return -1;
		}
	}
}
