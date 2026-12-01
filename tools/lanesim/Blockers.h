#pragma once
#include "World.h"
#include <cstdio>

//every blocker the real statics make on a road and the passages each way takes past them, for judging the statics data
namespace Sim {
	inline void PrintBlockers(const World& world)
	{
		const Lanes::Road& road = world.roads[0];
		auto edid = [&](uint32_t ref) {
			for (const Static& s : world.statics)
				if (s.print.ref == ref) return s.edid;
			return std::string("?");
		};
		std::printf("{\"length\":%.0f,\"blockers\":[", road.length);
		for (size_t k = 0; k < world.blockers[0].size(); ++k) {
			const Lanes::Blocker& b = world.blockers[0][k];
			Lanes::Station st = Lanes::At(road, (b.begin + b.end) * .5f);
			std::printf("%s{\"begin\":%.0f,\"end\":%.0f,\"low\":%.0f,\"high\":%.0f,\"left\":%.0f,\"right\":%.0f,\"ref\":\"%06X\",\"edid\":\"%s\"}", k ? "," : "", b.begin,
				b.end, b.low, b.high, st.left, st.right, b.ref, edid(b.ref).c_str());
		}
		std::printf("],\"passages\":[");
		bool first = true;
		std::vector<Lanes::Passage> passages;
		for (uint8_t d = 0; d < 2; ++d) {
			Lanes::Passages(road, world.blockers[0], d, road.trafficHalfWidth, 0, road.length, passages);
			for (const Lanes::Passage& p : passages) {
				std::printf("%s{\"d\":%d,\"begin\":%.0f,\"end\":%.0f,\"across\":%.0f,\"borrowed\":%d,\"closed\":%d,\"ref\":\"%06X\",\"edid\":\"%s\"}", first ? "" : ",", d,
					p.begin, p.end, p.across, p.borrowed ? 1 : 0, p.closed ? 1 : 0, p.ref, edid(p.ref).c_str());
				first = false;
			}
		}
		std::printf("]}\n");
	}
}
