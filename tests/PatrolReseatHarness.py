"""A ride put back along its road is put past the blockers on its half, and the search for that spot always ends."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

SOURCE = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "dynamics/RoadCorridor.h"
using namespace Lanes;
static Blocker At(float begin, float end, float low, float high) { Blocker k; k.begin = begin; k.end = end; k.low = low; k.high = high; return k; }
int main()
{
	Road road;
	road.length = 60000;
	const float reach = 3000, clear = 600;
	//nothing in the way leaves the ride where it was put
	assert(PastBlockers(road, 0, {}, 5000, reach, clear) == 5000);
	//the case that hung the game: a blocker straddles the spot. the ride lands its clearance past it and the search ends
	assert(PastBlockers(road, 0, {At(4800, 5200, 20, 120)}, 5000, reach, clear) == 5800);
	//landing exactly on a blocker's far clearance is clear of it
	assert(PastBlockers(road, 0, {At(4800, 5200, 20, 120)}, 5800, reach, clear) == 5800);
	//each landing is checked against the rest: a second blocker under the first landing carries it on, in either order
	assert(PastBlockers(road, 0, {At(4800, 5200, 20, 120), At(5900, 6100, 20, 120)}, 5000, reach, clear) == 6700);
	assert(PastBlockers(road, 0, {At(5900, 6100, 20, 120), At(4800, 5200, 20, 120)}, 5000, reach, clear) == 6700);
	//a blocker on the other half, one behind and one beginning past the reach are left alone
	assert(PastBlockers(road, 0, {At(4800, 5200, -120, -20)}, 5000, reach, clear) == 5000);
	assert(PastBlockers(road, 0, {At(3000, 4300, 20, 120)}, 5000, reach, clear) == 5000);
	assert(PastBlockers(road, 0, {At(8100, 8300, 20, 120)}, 5000, reach, clear) == 5000);
	//the other way's own along runs from the far end and its half is the low side
	assert(PastBlockers(road, 1, {At(54800, 55200, -120, -20)}, 5000, reach, clear) == 5800);
	assert(PastBlockers(road, 1, {At(54800, 55200, 20, 120)}, 5000, reach, clear) == 5000);
	//never past the road's end, and a blocker at the end still ends the search
	assert(PastBlockers(road, 0, {At(59500, 59990, 20, 120)}, 59600, reach, clear) == 60000);
	assert(PastBlockers(road, 0, {At(59500, 60000, 20, 120)}, 60000, reach, clear) == 60000);
	//a blocker that covers the whole road, one with no length and bad numbers all end
	assert(PastBlockers(road, 0, {At(0, 60000, 20, 120)}, 100, reach, clear) == 60000);
	assert(PastBlockers(road, 0, {At(5000, 5000, 20, 120)}, 5000, reach, clear) == 5600);
	float bad = PastBlockers(road, 0, {At(NAN, NAN, 20, 120), At(4800, INFINITY, 20, 120)}, 5000, reach, clear);
	assert(bad == 60000);
	assert(std::isnan(PastBlockers(road, 0, {At(4800, 5200, 20, 120)}, NAN, reach, clear)));
	//a crowd of blockers end to end is walked once each
	std::vector<Blocker> row;
	for (int i = 0; i < 40; ++i) row.push_back(At(5000 + i * 700.0f, 5300 + i * 700.0f, 20, 120));
	assert(PastBlockers(road, 0, row, 5000, 60000, clear) == 5300 + 39 * 700.0f + clear);
	puts("patrol reseat: a ride put back lands clear of its blockers and the search ends");
}
'''


def main():
	with tempfile.TemporaryDirectory(prefix='patrol-reseat-') as tmp:
		source = Path(tmp) / 'reseat.cpp'
		source.write_text(SOURCE, encoding='utf-8')
		for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined']):
			binary = Path(tmp) / 'reseat'
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-I', str(ROOT), *flags, str(source),
				str(ROOT / 'src/LaneRoad.cpp'), '-o', str(binary)], check=True)
			#a search that never ends is the failure this guards, so the run is timed
			subprocess.run([str(binary)], check=True, timeout=20)
	roads = re.sub(r'\s+', '', (ROOT / 'drivables/PatrolRoads.cpp').read_text(encoding='utf-8'))
	assert '*progress=Lanes::PastBlockers(lanes,b->direction,*blockers,*progress,kReseatReach,kReseatClear);' in roads
	assert 'for(boolmoved=true;' not in roads, 'the reseat search lives in one tested place'
	print('patrol reseat: policy and wiring passed')


if __name__ == '__main__':
	main()
