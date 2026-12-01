#include "../dynamics/RoadSectionFollow.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

int main(int count, char** paths)
{
	using namespace RoadSectionFollow;
	for (int file = 1; file < count; ++file) {
		std::ifstream stream(paths[file]);
		if (!stream) return 1;
		Route road;
		std::string line;
		while (std::getline(stream, line)) {
			if (line.empty() || line[0] == '#') continue;
			Node node;
			unsigned passing;
			std::istringstream row(line);
			if (!(row >> node.point.x >> node.point.y >> node.point.z >> node.halfWidth
				>> node.heightTolerance >> node.speedLimit >> passing)) return 2;
			node.passing = passing != 0;
			road.nodes.push_back(node);
		}
		if (const char* error = Prepare(road)) { std::printf("%s: %s\n", paths[file], error); return 3; }
		for (float along = 0; along < road.distance.back(); along += 20) {
			State state; state.progress = state.progressAnchor = along;
			Input input; input.dt = 1.0f/60; input.speed = 3;
			input.pose.point = At(road, along);
			unsigned i = Segment(road, along);
			auto a = road.nodes[i].point, b = road.nodes[i+1].point;
			input.pose.heading = std::atan2(b.x-a.x, b.y-a.y);
			Frame frame = Plan(road, state, input);
			if (!frame.valid) { std::printf("%s: controller cannot follow at %.0f\n", paths[file], along); return 4; }
		}
		std::printf("%s: %zu points, %.0f units, controller accepts the full centre course\n", paths[file], road.nodes.size(), road.distance.back());
	}
	return count < 2;
}
