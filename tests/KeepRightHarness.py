"""Run the road controller in both directions, including every installed patrol road."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
code = r'''
#include "dynamics/RoadSectionFollow.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
using namespace RoadSectionFollow;

static Route Straight(float width)
{
	Route r;
	for (unsigned i = 0; i <= 30; ++i) r.nodes.push_back({{0, i * 150.f, 0}, width, 35, 5, true});
	assert(!Prepare(r));
	return r;
}

static Route Reverse(Route r)
{
	std::reverse(r.nodes.begin(), r.nodes.end());
	assert(!Prepare(r));
	return r;
}

static Probes Open(const Frame& f)
{
	Probes p;
	for (unsigned i = 0; i < 3; ++i) p.lanes[i] = {true, true, f.courses[i].range, f.courses[i].range};
	return p;
}

static void Move(Input& in, const Command& cmd)
{
	in.speed = std::max(0.f, in.speed + (cmd.throttle * 3 - cmd.brake * in.brakeDecel) * in.dt);
	in.pose.heading += in.speed * 70 / in.wheelbase * std::tan(cmd.steer * in.steerLimit) * in.dt;
	in.pose.point.x += std::sin(in.pose.heading) * in.speed * 70 * in.dt;
	in.pose.point.y += std::cos(in.pose.heading) * in.speed * 70 * in.dt;
}

int main(int argc, char** argv)
{
	Input in;
	in.dt = 1.f / 60;
	Route plain = Straight(240), road = plain;
	road.keepRight = true;
	assert(Plan(plain, {}, in).courses[1].target.x == 0);
	for (float width : {35.f, 62.5f, 100.f}) {
		in.halfWidth = width;
		Frame f = Plan(road, {}, in);
		assert(f.valid && f.courses[1].target.x > width);
		State steering;
		assert(Step(steering, f, in, Open(f)).steer > 0);
		for (const auto& c : f.courses) if (c.allowed) {
			assert(c.target.x > width && c.target.x + width < road.nodes[0].halfWidth);
			assert(c.probeTarget.x > width && c.probeMid.x > width);
		}
		Route back = Reverse(road);
		Input reverse = in;
		reverse.pose = {back.nodes[0].point, 3.14159265f};
		Frame other = Plan(back, {}, reverse);
		assert(other.valid && other.courses[1].target.x < -width);
		State passing;
		passing.parkedPass = true;
		Frame bypass = Plan(road, passing, in);
		assert(bypass.courses[0].allowed && bypass.courses[0].target.x < -width);
		assert(bypass.courses[0].probeMid.x < -width && bypass.courses[0].probeTarget.x < -width);
		Frame reverseBypass = Plan(back, passing, reverse);
		assert(reverseBypass.courses[0].allowed && reverseBypass.courses[0].target.x > width);
		State s;
		Probes blocked = Open(f);
		for (auto& p : blocked.lanes) p.solid = 0;
		Command stop = Step(s, f, in, blocked);
		assert(stop.brake == 1 && stop.throttle == 0);
		Route single = Straight(width + 20);
		single.keepRight = true;
		f = Plan(single, {}, in);
		assert(f.valid && f.courses[1].target.x >= 0 && f.courses[1].target.x + width < width + 20);
		assert(!f.courses[0].allowed && !f.courses[2].allowed);
		assert(!Plan(single, passing, in).courses[0].allowed);
		for (auto& n : single.nodes) n.halfWidth = width - 1;
		assert(!Plan(single, {}, in).valid);
	}
	for (float width : {35.f, 62.5f, 100.f}) {
		Route ways[2] = {road, Reverse(road)};
		State states[2];
		Input inputs[2];
		for (unsigned i = 0; i < 2; ++i) {
			inputs[i].dt = 1.f / 60;
			inputs[i].halfWidth = i ? width : 100;
			inputs[i].wheelbase = 240;
			inputs[i].pose = {ways[i].nodes[0].point, i ? 3.14159265f : 0};
		}
		bool passed = false;
		for (unsigned tick = 0; tick < 10000; ++tick) {
			for (unsigned i = 0; i < 2; ++i) {
				Frame f = Plan(ways[i], states[i], inputs[i]);
				assert(f.valid);
				Move(inputs[i], Step(states[i], f, inputs[i], Open(f)));
			}
			if (std::fabs(inputs[0].pose.point.y - inputs[1].pose.point.y) < 300)
				assert(inputs[0].pose.point.x - inputs[1].pose.point.x > inputs[0].halfWidth + inputs[1].halfWidth);
			passed |= inputs[0].pose.point.y > inputs[1].pose.point.y;
			if (states[0].phase == Phase::Arrived && states[1].phase == Phase::Arrived) break;
		}
		assert(passed && states[0].phase == Phase::Arrived && states[1].phase == Phase::Arrived);
		assert(std::fabs(inputs[0].pose.point.x) < 25 && std::fabs(inputs[1].pose.point.x) < 25);
	}
	unsigned samples = 0;
	for (int file = 1; file < argc; ++file) {
		Route r;
		r.keepRight = true;
		std::ifstream stream(argv[file]);
		assert(stream);
		std::string line;
		while (std::getline(stream, line)) {
			if (line.empty() || line[0] == '#' || line[0] == ';') continue;
			Node n;
			unsigned passing;
			std::istringstream row(line);
			//a patrol road line carries its reach to each side, the single width is the side both share
			float left, right;
			assert(row >> n.point.x >> n.point.y >> n.point.z >> left >> right >> n.heightTolerance >> n.speedLimit >> passing);
			n.halfWidth = std::min(left, right);
			n.passing = passing != 0;
			r.nodes.push_back(n);
		}
		assert(!Prepare(r));
		for (unsigned direction = 0; direction < 2; ++direction) {
			for (float along = 0; along < r.distance.back(); along += 20) {
				State s;
				s.progress = s.progressAnchor = along;
				Input input;
				input.dt = 1.f / 60;
				input.speed = 3;
				input.halfWidth = 62.5f;
				input.wheelbase = 240;
				input.pose.point = At(r, along);
				unsigned i = Segment(r, along);
				auto a = r.nodes[i].point, b = r.nodes[i + 1].point;
				input.pose.heading = std::atan2(b.x - a.x, b.y - a.y);
				Frame f = Plan(r, s, input);
				if (!f.valid) {
					std::fprintf(stderr, "%s direction %u at %.0f: %s\n", argv[file], direction, along, f.rejection);
					return 1;
				}
				assert(f.courses[1].offset >= 0 && f.courses[1].midOffset >= 0);
				++samples;
			}
			State driving;
			Input moving;
			moving.dt = 1.f / 60;
			moving.pose.point = r.nodes.front().point;
			moving.pose.heading = std::atan2(r.nodes[1].point.x - r.nodes[0].point.x, r.nodes[1].point.y - r.nodes[0].point.y);
			for (unsigned tick = 0; tick < 120000 && driving.phase == Phase::Driving; ++tick) {
				Frame f = Plan(r, driving, moving);
				if (!f.valid) {
					std::fprintf(stderr, "%s direction %u driving at %.0f: %s\n", argv[file], direction, driving.progress, f.rejection);
					return 2;
				}
				Move(moving, Step(driving, f, moving, Open(f)));
				moving.pose.point.z = At(r, driving.progress).z;
			}
			assert(driving.phase == Phase::Arrived && moving.speed < .3f);
			r = Reverse(r);
		}
	}
	std::printf("keep right: opposite traffic, mixed widths, single-file stops, parking, %u patrol samples and %d full trips passed\n", samples, 2 * (argc - 1));
}
'''

roads = sorted((root / 'config/drivables/patrols/falloutnv_esm-0DA726').glob('*.txt'))
assert roads
with TemporaryDirectory() as tmp:
    source, binary = Path(tmp) / 'test.cpp', Path(tmp) / 'test'
    source.write_text(code)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']]:
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                        '-I', str(root), str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary), *map(str, roads)], check=True)
