//where each ride class's lane puts its body on a patrol road file, by the runtime's own Prepare, At and KeepRight
//  lane_bodies <road file> <traffic half width> <step> <half width><b|h|c|t> ...
//prints per class, way and own along: half direction along x y z heading lane, the lane across in the road frame
#include "dynamics/RoadCorridor.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
using namespace Lanes;

int main(int argc, char** argv)
{
	if (argc < 5) return 1;
	std::ifstream file(argv[1], std::ios::binary);
	std::stringstream text;
	text << file.rdbuf();
	Road road;
	if (!Parse(text.str().c_str(), road)) return 2;
	road.trafficHalfWidth = strtof(argv[2], nullptr);
	if (const char* why = Prepare(road)) {
		std::fprintf(stderr, "prepare: %s\n", why);
		return 3;
	}
	const float step = strtof(argv[3], nullptr);
	const uint32_t count = uint32_t(road.length / step) + 1;
	std::vector<float> lane(count);
	for (int k = 4; k < argc; ++k) {
		char* end = nullptr;
		const float w = strtof(argv[k], &end);
		const Kind kind = *end == 'b' ? Kind::Bike : *end == 'h' ? Kind::Horse
			: *end == 't'                                        ? Kind::Truck
																 : Kind::Car;
		for (uint8_t d = 0; d < 2; ++d) {
			for (uint32_t i = 0; i < count; ++i) lane[i] = KeepRight(road, Forward(road, d, (std::min)(road.length, i * step)), d, w, kind);
			//dynamics/DriverModel.h PlanRide: eased at kLaneSlope both ways, never past the kerb less kEdgeKeep
			for (uint32_t i = count - 1; i-- > 0;) lane[i] = (std::min)(lane[i], lane[i + 1] + kLaneSlope * step);
			for (uint32_t i = 1; i < count; ++i) lane[i] = (std::min)(lane[i], lane[i - 1] + kLaneSlope * step);
			for (uint32_t i = 0; i < count; ++i) {
				const float along = Forward(road, d, (std::min)(road.length, i * step));
				float kerb, opposite;
				Edges(road, along, d, kerb, opposite);
				const Station s = At(road, along);
				std::printf("%.1f %u %.2f %.3f %.3f %.3f %.6f %.3f\n", w, d, along, s.centre.x, s.centre.y, s.centre.z, s.heading,
					OwnAcross(d, (std::min)(lane[i], kerb - kEdgeKeep - w)));
			}
		}
	}
	return 0;
}
