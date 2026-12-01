"""Journey riders keep to their own side of every catalogued road, so two meeting on a shared stretch pass instead of stopping nose to nose."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

SOURCE = r'''
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "dynamics/RoadSectionFollow.h"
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
int main(int argc, char** argv)
{
	//two riders of this half width pass when their lanes' centres stand their two bodies and the lane gap apart
	const float bodies[2] = {35.0f, 62.5f};
	double length = 0, passable[2] = {0, 0};
	unsigned roads = 0;
	for (int i = 1; i < argc; ++i) {
		Route route;
		if (!Load(argv[i], route)) { printf("unreadable %s\n", argv[i]); return 1; }
		++roads;
		for (unsigned n = 0; n + 1 < route.nodes.size(); ++n) {
			float leg = route.distance[n + 1] - route.distance[n];
			length += leg;
			for (unsigned b = 0; b < 2; ++b) {
				float offset = RoadLaneGeometry::Offset(route, n, n, bodies[b], kLaneMargin, kLaneOffset, kLaneGap);
				//each rides offset to its own right, so their centres are twice that apart
				if (2 * offset >= 2 * bodies[b] + kLaneGap) passable[b] += leg;
			}
		}
		//a rider at the road's start is aimed to the right of where the bare centre line would aim it
		Input in; in.dt = 1.f / 60; in.halfWidth = bodies[0];
		in.pose.point = route.nodes[0].point;
		in.pose.heading = std::atan2(route.nodes[1].point.x - route.nodes[0].point.x, route.nodes[1].point.y - route.nodes[0].point.y);
		Route centre = route;
		centre.keepRight = false;
		Frame frame = Plan(route, {}, in), plain = Plan(centre, {}, in);
		assert(frame.valid && plain.valid);
		float h = plain.courses[1].heading;
		float aside = (frame.courses[1].target.x - plain.courses[1].target.x) * std::cos(h) - (frame.courses[1].target.y - plain.courses[1].target.y) * std::sin(h);
		assert(aside > 5);
	}
	printf("%u roads, %.0f units: two bicycles pass on %.1f%% of it, two horses on %.1f%%\n", roads, length, 100 * passable[0] / length, 100 * passable[1] / length);
	assert(roads >= 50 && passable[0] / length > 0.95 && passable[1] / length > 0.9);
}
'''


def main():
	roads = sorted(str(path) for path in (ROOT / 'config/drivables/journeys').glob('*/trip-*.txt'))
	assert len(roads) >= 50, len(roads)
	with tempfile.TemporaryDirectory(prefix='journey-keep-right-') as tmp:
		source = Path(tmp) / 'keep.cpp'
		source.write_text(SOURCE, encoding='utf-8')
		binary = Path(tmp) / 'keep'
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-O2', '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
		subprocess.run([str(binary), *roads], check=True, timeout=120)
	content = re.sub(r'\s+', '', (ROOT / 'drivables/JourneyContent.cpp').read_text(encoding='utf-8'))
	assert 'route.keepRight=true;if(constchar*reason=RoadSectionFollow::Prepare(route)){' in content, 'every journey road is ridden on its right'
	print('journey keep right: every catalogued road is ridden on its own side and wiring passed')


if __name__ == '__main__':
	main()
