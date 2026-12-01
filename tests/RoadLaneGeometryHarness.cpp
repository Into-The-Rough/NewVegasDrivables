#include "dynamics/RoadSectionFollow.h"
#include "src/RoadLaneGeometry.h"
#include "tests/RoadLaneGeometryCaptured.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <limits>
#include <sstream>

using RoadSectionFollow::Node;
using RoadSectionFollow::Point;
using RoadSectionFollow::Route;
namespace Lane = RoadLaneGeometry;

void Distances()
{
	assert(Lane::PointDistance({4, 5}, {0, 0}, {10, 0}) == 5);
	assert(Lane::PointDistance({-3, 4}, {0, 0}, {10, 0}) == 5);
	assert(Lane::PointDistance({13, 4}, {0, 0}, {10, 0}) == 5);
	assert(Lane::PointDistance({4, 5}, {10, 0}, {0, 0}) == 5);
	assert(Lane::PointDistance({5, 0}, {0, 0}, {10, 0}) == 0);
	assert(Lane::PointDistance({100004, -99995}, {100000, -100000}, {100010, -100000}) == 5);
	for (float scale : {1.0f, 0x1p100f, 0x1p-140f})
		assert(Lane::PointDistance({3 * scale, 4 * scale}, {0, 0}, {0, 0}) == 5 * scale);
	float nan = std::numeric_limits<float>::quiet_NaN(), infinity = std::numeric_limits<float>::infinity();
	assert(std::isnan(Lane::PointDistance({nan, 1}, {0, 0}, {0, 0})));
	assert(std::isinf(Lane::PointDistance({infinity, nan}, {0, 0}, {0, 0})));
	for (float offset : {std::nextafter(5.0f, 0.0f), 5.0f, std::nextafter(5.0f, 10.0f)}) {
		float distance = Lane::PointDistance({4, offset}, {0, 0}, {10, 0});
		assert((distance < 5) == (offset < 5));
		assert((distance <= 5) == (offset <= 5));
	}
}

Route Read(std::istream& stream)
{
	Route result;
	std::string line;
	while (std::getline(stream, line)) {
		std::istringstream row(line);
		Node node;
		//a captured journey line has one width, a patrol road line its reach to each side: the side both share is used
		float value[8];
		unsigned count = 0;
		while (count < 8 && row >> value[count]) ++count;
		if (count < 7) continue;
		bool sided = count == 8;
		node.point = {value[0], value[1], value[2]};
		node.halfWidth = sided ? std::min(value[3], value[4]) : value[3];
		node.heightTolerance = value[sided ? 5 : 4];
		node.speedLimit = value[sided ? 6 : 5];
		unsigned passing = value[sided ? 7 : 6] != 0;
		node.passing = passing != 0;
		result.nodes.push_back(node);
	}
	assert(!RoadSectionFollow::Prepare(result));
	return result;
}

Route Reverse(Route route)
{
	std::reverse(route.nodes.begin(), route.nodes.end());
	assert(!RoadSectionFollow::Prepare(route));
	return route;
}

Route Straight(float width)
{
	Route route;
	for (unsigned i = 0; i < 31; ++i) route.nodes.push_back({{0, i * 150.0f, 0}, width, 80, 12, true});
	assert(!RoadSectionFollow::Prepare(route));
	return route;
}

Lane::Box Footprint(const Route& route, float along, float width, float length, float offset)
{
	auto p = Lane::At(route, along, offset);
	auto a = Lane::At(route, along - 1, offset), b = Lane::At(route, along + 1, offset);
	float span = std::hypot(b.x - a.x, b.y - a.y);
	assert(span > 0);
	return {{p.x, p.y}, {(b.x - a.x) / span, (b.y - a.y) / span}, width, length};
}

bool Overlap(const Lane::Box& a, const Lane::Box& b)
{
	Lane::Vec axes[4] = {a.forward, {a.forward.y, -a.forward.x}, b.forward, {b.forward.y, -b.forward.x}};
	for (auto axis : axes) {
		auto radius = [&](const Lane::Box& box) {
			return std::fabs(Lane::Dot(axis, box.forward)) * box.length
				+ std::fabs(Lane::Cross(axis, box.forward)) * box.width;
		};
		float apart = std::fabs(Lane::Dot(Lane::Sub(a.center, b.center), axis));
		if (apart >= radius(a) + radius(b)) return false;
	}
	return true;
}

void DenseProof(const Route& route, unsigned segment, float width, float length, float offset)
{
	float start = route.distance[segment], end = route.distance[segment + 1];
	for (float along = start; along <= end; along += 5) {
		auto box = Footprint(route, along, width, length, offset);
		auto before = Lane::At(route, along - 1, offset), after = Lane::At(route, along + 1, offset);
		auto ca = Lane::Centre(route, along - 1), cb = Lane::Centre(route, along + 1);
		assert((after.x - before.x) * (cb.x - ca.x) + (after.y - before.y) * (cb.y - ca.y) > 0);
		for (unsigned x = 0; x <= 8; ++x)
			for (unsigned y = 0; y <= 8; ++y) {
				auto p = Lane::Corner(box, (int(x) - 4) * length / 4, (int(y) - 4) * width / 4);
				float nearest = 1.0e9f, signedGap = 0;
				bool inside = false;
				for (unsigned i = 0; i + 1 < route.nodes.size(); ++i) {
					auto a = route.nodes[i].point, b = route.nodes[i + 1].point;
					float dx = b.x - a.x, dy = b.y - a.y;
					float t = (std::max)(0.0f, (std::min)(1.0f, ((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy)));
					float distance = std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
					inside |= distance <= (std::min)(route.nodes[i].halfWidth, route.nodes[i + 1].halfWidth) + .01f;
					if (distance < nearest) {
						nearest = distance;
						signedGap = (p.x - a.x) * dy - (p.y - a.y) * dx;
					}
				}
				assert(inside && signedGap >= 0);
			}
	}
}

void Audit(const Route& route)
{
	Route reversed = Reverse(route);
	unsigned separated = 0, single = 0;
	for (unsigned i = 2; i + 3 < route.nodes.size(); ++i) {
		float width = 67.201f, length = 119.504f;
		float offset = Lane::Offset(route, i, i, width);
		bool own = Lane::Separated(route, i, width, length, offset, 5);
		if (own) {
			++separated;
			DenseProof(route, i, width, length, offset);
		} else {
			++single;
			auto span = Lane::Conflict(route, i, i, width, length, offset, 5);
			assert(span.singleFile && span.first == i && span.last == i);
			assert(span.begin == route.distance[i] && span.end == route.distance[i + 1]);
		}
		unsigned opposite = unsigned(route.nodes.size()) - 2 - i;
		float otherOffset = Lane::Offset(reversed, opposite, opposite, 87.595f);
		if (!own || !Lane::Separated(reversed, opposite, 87.595f, 193.884f, otherOffset, 5)) continue;
		for (float along = route.distance[i]; along < route.distance[i + 1]; along += 5)
			assert(!Overlap(Footprint(route, along, width, length, offset),
				Footprint(reversed, route.distance.back() - along, 87.595f, 193.884f, otherOffset)));
	}
	std::printf("lane geometry: %zu nodes, %u separated, %u single-file\n", route.nodes.size(), separated, single);
}

void Controller()
{
	using namespace RoadSectionFollow;
	auto road = Straight(220);
	road.keepRight = true;
	Input input;
	input.dt = 1.f / 60;
	input.halfWidth = 87.595f;
	input.pose.point = {110, 0, 0};
	input.cruise = 12;
	State state;
	auto normal = Plan(road, state, input);
	assert(normal.valid && std::fabs(normal.courses[1].target.x - 110) < .01f);
	road.nodes[8].halfWidth = 110;
	auto approaching = Plan(road, state, input);
	assert(approaching.valid && std::fabs(approaching.courses[1].target.x - 110) < .01f);
	road.nodes[8].halfWidth = 220;
	input.centreBegin = 400;
	input.centreEnd = 1400;
	auto before = Plan(road, state, input);
	assert(std::fabs(before.courses[1].target.x - 110) < .01f);
	state.progress = 500;
	input.pose.point.y = 500;
	auto within = Plan(road, state, input);
	assert(within.valid && std::fabs(within.courses[1].target.x) < .01f);
	state.progress = 1500;
	input.pose.point.y = 1500;
	auto after = Plan(road, state, input);
	assert(after.valid && std::fabs(after.courses[1].target.x - 110) < .01f);
	input.centreBegin = input.centreEnd = 0;
	input.mayBorrow = false;
	state.parkedPass = true;
	auto held = Plan(road, state, input);
	assert(!held.parkedCourse.allowed && !held.courses[0].allowed);
	input.mayBorrow = true;
	auto granted = Plan(road, state, input);
	assert(granted.parkedCourse.allowed && granted.courses[0].allowed);
	input.centreBegin = 1000;
	input.centreEnd = 3000;
	auto merged = Plan(road, state, input);
	assert(merged.valid && std::fabs(merged.courses[1].target.x) < .01f);
	assert(merged.parkedCourse.allowed && merged.courses[0].allowed);
	assert(merged.parkedCourse.target.x < -input.halfWidth);
	assert(merged.parkedCourse.probeMid.x < -input.halfWidth && merged.parkedCourse.probeTarget.x < -input.halfWidth);
	input.mayBorrow = false;
	assert(!Plan(road, state, input).parkedCourse.allowed);
	input.mayBorrow = true;
	for (auto& node : road.nodes) node.halfWidth = input.halfWidth + 20;
	assert(!Plan(road, state, input).parkedCourse.allowed);
}

int main(int argc, char** argv)
{
	Distances();
	Controller();
	auto straight = Straight(220);
	assert(std::fabs(Lane::Offset(straight, 5, 12, 87.595f) - 110) < .01f);
	assert(Lane::Separated(straight, 10, 87.595f, 193.884f, 110, 5));
	auto narrow = Straight(100);
	assert(!Lane::Separated(narrow, 10, 87.595f, 193.884f, Lane::Offset(narrow, 10, 10, 87.595f), 5));
	auto tooNarrow = Straight(70);
	assert(Lane::Room(tooNarrow, 5, 5, 87.595f, 15) == 0);
	assert(!Lane::Separated(straight, 10, 87.595f, 193.884f, 45.533f, 5));
	assert(!Lane::Separated(straight, 10, 87.595f, 193.884f, 110, -5));

	std::istringstream captured(kCapturedBend);
	auto bend = Read(captured);
	auto reverse = Reverse(bend);
	for (unsigned i = 1; i + 1 < bend.nodes.size(); ++i) {
		float along = bend.distance[i];
		auto before = Lane::At(bend, along - .01f, 110), after = Lane::At(bend, along + .01f, 110);
		assert(std::hypot(after.x - before.x, after.y - before.y) < .2f);
		auto opposite = Lane::At(reverse, reverse.distance.back() - along, -110);
		auto current = Lane::At(bend, along, 110);
		auto centre = Lane::At(bend, along, 0, true);
		auto merging = Lane::At(bend, along, .0001f, true);
		assert(std::hypot(centre.x - merging.x, centre.y - merging.y) < .01f);
		assert(std::hypot(opposite.x - current.x, opposite.y - current.y) < .04f);
	}
	float frontRoom = Lane::Room(bend, 8, 15, 87.595f, 15);
	assert(std::fabs(frontRoom - 117.405f) < .01f);
	assert(Lane::Offset(bend, 8, 15, 87.595f) > 100);
	auto corner = Lane::Conflict(bend, 9, 14, 87.595f, 193.884f, 110, 5);
	assert(corner.singleFile);
	assert(corner.begin == bend.distance[corner.first] && corner.end == bend.distance[corner.last + 1]);
	Audit(bend);
	Audit(reverse);

	auto sharp = Straight(220);
	sharp.nodes.resize(7);
	sharp.nodes[0].point = {0, 0, 0};
	sharp.nodes[1].point = {0, 150, 0};
	sharp.nodes[2].point = {0, 300, 0};
	sharp.nodes[3].point = {0, 450, 0};
	sharp.nodes[4].point = {40, 450, 0};
	sharp.nodes[5].point = {40, 300, 0};
	sharp.nodes[6].point = {40, 150, 0};
	assert(!RoadSectionFollow::Prepare(sharp));
	assert(Lane::Conflict(sharp, 2, 4, 67, 120, 100, 5).singleFile);

	auto began = std::chrono::steady_clock::now();
	unsigned result = 0;
	for (unsigned tick = 0; tick < 10000; ++tick)
		result += Lane::Separated(bend, 9 + tick % 8, 87.595f, 193.884f, 110, 5);
	float micros = std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - began).count();
	std::printf("lane geometry: %.2f us per classified truck segment (%u separated)\n", micros / 10000, result);
	for (int i = 1; i < argc; ++i) {
		std::ifstream file(argv[i]);
		assert(file);
		auto current = Read(file);
		Audit(current);
		Audit(Reverse(current));
	}
	std::puts("PASS full footprint, opposing separation, stable conflict span, local continuity and anti-fold fallback");
}
