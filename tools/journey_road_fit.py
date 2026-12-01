"""Works out the widest ride each catalogued journey trip carries, with the road follower itself.

A ride is steered along both roads of a trip by the follower's own commands, on its own side of the road.

Wheeled rides: the widest that reaches the end of both roads with its body on the road is the trip's
fRideHalfWidth, 0 when none does. A wheeled ride that swings wide of a bend still has a course back, so reaching
the end is not enough: off the road it meets whatever stands there. kOffRoad is how far past the road's edge its
body may run, set from logged rides: of 45 riders on roads the bicycle keeps within 23 of, one was
stopped, and not at a bend; none rode a road it leaves by 24 to 47; of 23 on roads it leaves by 48 or more, 8 were.

Mounts: bMounts is 1 when a horse reaches the end of both roads. It is ridden as the game rides one: reined by the
follower's rein law, moved by LivingMount at the horse profile's turn and pace, and given the axle distances Config.h
falls back to since a horse's profile states none. It is not held to the road's edge: what stopped horses in game
was finding no course, and this test stops where they did.

The game gives a trip only to a wheeled ride no wider than fRideHalfWidth, and to a mount only with bMounts.

  python3 tools/journey_road_fit.py            write the key into every catalogue under config/drivables/journeys
  python3 tools/journey_road_fit.py --check    change nothing, fail when a catalogue's keys differ
"""
import argparse
import configparser
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
#half width and wheelbase of each wheeled class, narrowest first, and of a mount, whose wheelbase is Config.h's
#EffectiveDynamicsFrontDistance and RearDistance fallbacks
RIDES = ((35.0, 86.058), (45.0, 86.058))
MOUNT = (62.5, 210.0)
#units a wheeled ride's body may run past the road's edge
OFF_ROAD = 45

SOURCE = r'''
#include "dynamics/RoadSectionFollow.h"
#include "drivables/AiMountReins.h"
#include <cstdio>
#include <cstdlib>
using namespace RoadSectionFollow;
static bool Load(const char* path, Route& route)
{
	FILE* file = fopen(path, "r");
	if (!file) return false;
	char line[256];
	while (fgets(line, sizeof line, file)) {
		if (line[0] == '#' || line[0] == ';' || line[0] == '\n' || line[0] == '\r') continue;
		Node node; unsigned passing = 0;
		if (sscanf(line, "%f %f %f %f %f %f %u", &node.point.x, &node.point.y, &node.point.z, &node.halfWidth, &node.heightTolerance, &node.speedLimit, &passing) != 7) { fclose(file); return false; }
		node.passing = passing != 0;
		route.nodes.push_back(node);
	}
	fclose(file);
	route.keepRight = true;
	return !Prepare(route);
}
//where the ride stops for good or leaves the road by more than offRoad, a negative progress when it reaches the road's end
static float Ride(const Route& road, float half, float wheelbase, float cruise, float offRoad, bool mount, Point& at)
{
	State state;
	Input in; in.dt = 1.0f / 60; in.wheelbase = wheelbase; in.halfWidth = half; in.cruise = cruise;
	in.pose.point = At(road, 0);
	in.pose.heading = std::atan2(road.nodes[1].point.x - road.nodes[0].point.x, road.nodes[1].point.y - road.nodes[0].point.y);
	if (mount) in.turn = ReinLaw::Mount(true, 75, .5f);
	LivingMount::State horse{};
	horse.heading = in.pose.heading;
	//the horse profile's paces, turn and wind
	LivingMount::Params params{708.75f, 91.875f, 183.75f, 75, 216.7685f, 140, 0, 0, 0, 0, 84.375f, .8f, .5f, 0, 0, 0, .5f, .3f};
	float stuck = 0;
	for (unsigned tick = 0; tick < 600000u && state.phase == Phase::Driving; ++tick) {
		Frame frame = Plan(road, state, in);
		if (!frame.valid) { at = in.pose.point; return state.progress; }
		unsigned segment = Segment(road, frame.progress);
		if (offRoad > 0 && frame.nearestGap + half - (std::min)(road.nodes[segment].halfWidth, road.nodes[segment + 1].halfWidth) > offRoad) { at = in.pose.point; return state.progress; }
		Probes probes;
		for (unsigned lane = 0; lane < 3; ++lane) probes.lanes[lane] = {true, true, frame.courses[lane].range, frame.courses[lane].range};
		Command command = Step(state, frame, in, probes);
		if (mount) {
			LivingMount::Output moved = LivingMount::Step(horse, params, AiMountReins::Reins({command.throttle, command.reverse, command.brake, command.steer, in.cruise, false, command.pace}), 91.875f, in.dt);
			in.pose.point.x += moved.worldX * in.dt;
			in.pose.point.y += moved.worldY * in.dt;
			in.pose.heading = horse.heading;
			in.speed = horse.speed / WanderSteer::kUnitsPerMetre;
		} else {
			in.speed = (std::max)(0.0f, in.speed + (command.throttle * 3 - command.brake * 3) * in.dt);
			in.pose.heading += in.speed * 70 / in.wheelbase * std::tan(command.steer * in.steerLimit) * in.dt;
			in.pose.point.x += std::sin(in.pose.heading) * in.speed * 70 * in.dt;
			in.pose.point.y += std::cos(in.pose.heading) * in.speed * 70 * in.dt;
		}
		in.pose.point.z = At(road, state.progress).z;
		stuck = in.speed < .05f ? stuck + in.dt : 0;
		if (stuck > 40) { at = in.pose.point; return state.progress; }
	}
	if (state.phase != Phase::Arrived) { at = in.pose.point; return state.progress; }
	return -1;
}
int main(int argc, char** argv)
{
	float half = strtof(argv[1], nullptr), wheelbase = strtof(argv[2], nullptr), cruise = strtof(argv[3], nullptr), offRoad = strtof(argv[4], nullptr);
	bool mount = atoi(argv[5]) != 0;
	for (int i = 6; i < argc; ++i) {
		Route road;
		if (!Load(argv[i], road)) { printf("%s unreadable\n", argv[i]); continue; }
		Point at{};
		float stopped = Ride(road, half, wheelbase, cruise, offRoad, mount, at);
		if (stopped < 0) printf("%s rides\n", argv[i]);
		else printf("%s stops %.0f %.0f %.0f\n", argv[i], stopped, at.x, at.y);
	}
}
'''


def catalogues():
	return sorted(path.parent for path in (ROOT / 'config/drivables/journeys').glob('*/catalogue.ini'))


def measure(folder, binary):
	parser = configparser.ConfigParser(strict=False, interpolation=None)
	parser.optionxform = str
	parser.read(folder / 'catalogue.ini', encoding='latin1')
	cruise = parser.get('Catalogue', 'fCruise', fallback='4') if parser.has_section('Catalogue') else '4'
	trips = [(section, parser[section]) for section in parser.sections() if re.fullmatch(r'Trip\d+', section)]
	roads = [str(folder / trip[key]) for _, trip in trips for key in ('sOutward', 'sReturn')]
	stops = {}
	for half, wheelbase, limit, mount in (*((h, w, OFF_ROAD, 0) for h, w in RIDES), (*MOUNT, 0, 1)):
		out = subprocess.run([str(binary), str(half), str(wheelbase), cruise, str(limit), str(mount), *roads], check=True, capture_output=True, text=True, timeout=3600).stdout
		for line in out.splitlines():
			path, verdict, *where = line.split()
			if verdict != 'rides':
				stops.setdefault(path, {})[half] = where
	widths = {}
	for section, trip in trips:
		width = 0.0
		for half, _ in RIDES:
			if any(half in stops.get(str(folder / trip[key]), {}) for key in ('sOutward', 'sReturn')):
				break
			width = half
		mounts = not any(MOUNT[0] in stops.get(str(folder / trip[key]), {}) for key in ('sOutward', 'sReturn'))
		widths[section] = (width, int(mounts))
		for key in ('sOutward', 'sReturn'):
			for half, where in sorted(stops.get(str(folder / trip[key]), {}).items()):
				if where:
					print(f'  {folder.name} {section} ({trip["sName"]}) {trip[key]}: a ride of {half} stops at {where[0]} ({where[1]}/{where[2]})')
	return widths


def stored(folder):
	width, mounts, section = {}, {}, None
	for line in (folder / 'catalogue.ini').read_text(encoding='latin1').splitlines():
		if line.startswith('['):
			section = line.strip('[]')
		elif line.startswith('fRideHalfWidth=') and section:
			width[section] = float(line.split('=', 1)[1])
		elif line.startswith('bMounts=') and section:
			mounts[section] = int(line.split('=', 1)[1])
	return {section: (width[section], mounts[section]) for section in width if section in mounts}


def write(folder, widths):
	path = folder / 'catalogue.ini'
	raw = path.read_bytes()
	newline = '\r\n' if b'\r\n' in raw else '\n'
	lines = [line for line in raw.decode('latin1').split(newline) if not line.startswith(('fRideHalfWidth=', 'bMounts='))]
	out, section = [], None
	for line in lines:
		out.append(line)
		if line.startswith('['):
			section = line.strip('[]')
		elif line.startswith('sReturn=') and section in widths:
			out += [f'fRideHalfWidth={widths[section][0]:g}', f'bMounts={widths[section][1]}']
	path.write_bytes(newline.join(out).encode('latin1'))


def main():
	args = argparse.ArgumentParser()
	args.add_argument('--check', action='store_true')
	args = args.parse_args()
	with tempfile.TemporaryDirectory(prefix='journey-road-fit-') as tmp:
		source = Path(tmp) / 'fit.cpp'
		source.write_text(SOURCE, encoding='utf-8')
		binary = Path(tmp) / 'fit'
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++20', '-O2', '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
		wrong = 0
		for folder in catalogues():
			widths = measure(folder, binary)
			counts = {width: sum(1 for value in widths.values() if value[0] == width) for width in sorted({value[0] for value in widths.values()})}
			print(f'{folder.name}: {len(widths)} trips, widest wheeled ride carried: ' + ', '.join(f'{width:g} on {count}' for width, count in counts.items())
				+ f', mounts on {sum(value[1] for value in widths.values())}')
			if args.check:
				have = stored(folder)
				for section, width in widths.items():
					if have.get(section) != width:
						wrong += 1
						print(f'  {folder.name} {section}: the catalogue says {have.get(section)}, the roads carry {width}')
			else:
				write(folder, widths)
		if wrong:
			sys.exit(1)


if __name__ == '__main__':
	main()
