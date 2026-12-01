#include "../dynamics/RoadSectionFollow.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using namespace RoadSectionFollow;

//the first stretch after 3000 units where passing stays allowed for 1200 units on a wide road
static float PassingWindow(const Route& road)
{
	for (unsigned i = 0; i + 1 < road.nodes.size(); ++i) {
		if (road.distance[i] < 3000) continue;
		bool open = true;
		for (unsigned j = i; j < road.nodes.size() && road.distance[j] <= road.distance[i] + 1200; ++j)
			open = open && road.nodes[j].passing && road.nodes[j].halfWidth >= 130;
		if (open) return road.distance[i] + 300;
	}
	return 0;
}

static bool Ride(const Route& road, bool passing, bool edge, bool whole = false)
{
	State state;
	float window = PassingWindow(road);
	state.progress = state.progressAnchor = whole ? 0 : edge ? window + 540 : 2631;
	Input input;
	input.dt = 1.0f / 60;
	input.wheelbase = 86.058f;
	input.pose.point = At(road, state.progress);
	unsigned segment = Segment(road, state.progress);
	auto a = road.nodes[segment].point, b = road.nodes[segment + 1].point;
	input.pose.heading = std::atan2(b.x - a.x, b.y - a.y);
	if (edge) {
		//start on the passing side, at the road margin, mid pass
		float tangent = input.pose.heading;
		float offset = road.nodes[segment].halfWidth - 25;
		input.pose.point.x += std::cos(tangent) * offset;
		input.pose.point.y -= std::sin(tangent) * offset;
		input.pose.heading = tangent - .3f;
		state.side = 1;
		state.passTime = 2;
		state.passUntil = window + 850;
	}
	bool didPass = false, didRejoin = false;
	float finish = window + 2000;
	if (!whole && (window <= 0 || finish > road.distance.back() - 600)) {
		std::printf("FAIL no passing window on this road\n");
		return false;
	}
	for (unsigned tick = 0; tick < (whole ? 60000u : 10000u)
		&& (whole ? state.phase == Phase::Driving : state.progress < finish); ++tick) {
		Frame frame = Plan(road, state, input);
		if (!frame.valid) {
			std::printf("FAIL bend passing=%u edge=%u at %.1f gap %.1f: %s\n",
				passing, edge, state.progress, frame.nearestGap, frame.rejection);
			return false;
		}
		Probes probes;
		for (unsigned lane = 0; lane < 3; ++lane)
			probes.lanes[lane] = {true,true,frame.courses[lane].range,frame.courses[lane].range};
		if (passing && state.progress > window && state.progress < window + 450) {
			probes.lanes[0].solid = 200;
			probes.lanes[1].solid = 240;
		}
		Command command = Step(state, frame, input, probes);
		didPass |= state.side != 0;
		didRejoin |= frame.rejoining;
		//wheel angle and wheelbase constrain yaw; a stationary bike cannot rotate in place
		input.speed = (std::max)(0.0f, input.speed + (command.throttle * 3 - command.brake * 3) * input.dt);
		input.pose.heading += input.speed * 70 / input.wheelbase * std::tan(command.steer * input.steerLimit) * input.dt;
		input.pose.point.x += std::sin(input.pose.heading) * input.speed * 70 * input.dt;
		input.pose.point.y += std::cos(input.pose.heading) * input.speed * 70 * input.dt;
		input.pose.point.z = At(road, state.progress).z;
	}
	bool passed = (whole ? state.phase == Phase::Arrived && input.speed < .3f
		: state.progress >= finish) && (!passing || didPass) && (!edge || didRejoin);
	std::printf("%s %s passing=%u edge=%u reaches %.1f/%.1f phase %u speed %.2f\n",
		passed ? "PASS" : "FAIL", whole ? "whole route" : "bend", passing, edge,
		state.progress, road.distance.back(), unsigned(state.phase), input.speed);
	return passed;
}

static bool Read(const char* path, Route& road)
{
	std::ifstream file(path);
	std::string line;
	while (std::getline(file, line)) {
		if (line.empty() || line[0] == '#') continue;
		Node node;
		unsigned passing;
		std::istringstream row(line);
		if (!(row >> node.point.x >> node.point.y >> node.point.z >> node.halfWidth
			>> node.heightTolerance >> node.speedLimit >> passing)) return false;
		node.passing = passing != 0;
		road.nodes.push_back(node);
	}
	return !Prepare(road);
}

int main(int argc, char** argv)
{
	if (argc != 2 && argc != 3) return 1;
	Route road;
	if (!Read(argv[1], road)) return 2;
	if (!Ride(road,false,false) || !Ride(road,true,false) || !Ride(road,false,true)
		|| !Ride(road,false,false,true)) return 3;
	if (argc == 3) {
		Route returning;
		if (!Read(argv[2], returning) || !Ride(returning,false,false,true)) return 4;
	}
	return 0;
}
