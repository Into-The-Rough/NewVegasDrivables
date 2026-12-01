"""Exit spots and the stuck watch from production: spot order and geometry, the standing column rule, and the push-without-moving rule a knockdown pauses."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

test = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "drivables/ExitClearancePolicy.h"
using namespace Drivables::ExitClearancePolicy;
static bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }
int main()
{
	const Vec ride{1000, 2000, 50};
	//heading 0 faces +y, the preferred spot 130 to its left (-x) as the fallback exit places it
	const Vec left{870, 2000, 70};
	Vec other = SpotAt(kOtherSide, ride, left, 0, 100);
	assert(Near(other.x, 1130) && Near(other.y, 2000) && Near(other.z, 70));
	Vec mirrored = SpotAt(kOtherSide, ride, other, 0, 100);
	assert(Near(mirrored.x, 870) && Near(mirrored.y, 2000));
	Vec behind = SpotAt(kBehind, ride, left, 0, 200);
	assert(Near(behind.x, 1000) && Near(behind.y, 2000 - 240));
	Vec small = SpotAt(kBehind, ride, left, 0, 40);
	assert(Near(small.y, 2000 - 130));
	Vec top = SpotAt(kAbove, ride, left, 0, 40);
	assert(Near(top.x, 1000) && Near(top.y, 2000) && Near(top.z, 50));
	assert(SpotAt(kPreferred, ride, left, 0, 40).x == left.x);
	//heading turned a quarter: the side axis turns with it
	Vec turned = SpotAt(kOtherSide, ride, {1000, 2130, 70}, 1.57079633f, 100);
	assert(Near(turned.x, 1000) && Near(turned.y, 1870));

	float stand = 0;
	const float bottomZ = 50 - kColumnDrop;
	assert(StandingRoom(true, 45, bottomZ, false, stand) && Near(stand, 65));
	//a carport or awning above a standing body's height is no roof, the probe stops at kHeadroom
	assert(!StandingRoom(true, 45, bottomZ, true, stand));
	assert(!StandingRoom(false, 45, bottomZ, false, stand));
	assert(!StandingRoom(true, bottomZ - 1, bottomZ, false, stand));
	assert(!StandingRoom(true, NAN, bottomZ, false, stand));
	const float topZ = 50 + kAboveReach;
	assert(StandingOnTop(topZ, bottomZ, true, 74, stand) && Near(stand, 94));
	assert(!StandingOnTop(topZ, bottomZ, true, topZ - kHeadroom + 1, stand));
	assert(!StandingOnTop(topZ, bottomZ, false, 74, stand));

	Watch w;
	assert(!Step(w, 0.1f, 0, 0, true, false));
	Begin(w, 0, 0);
	for (int i = 0; i < 9; ++i) assert(!Step(w, 0.1f, 1, 1, true, false));
	assert(Step(w, 0.1f, 1, 1, true, false) && !w.active);
	Begin(w, 0, 0);
	for (int i = 0; i < 30; ++i) assert(!Step(w, 0.1f, 0, 0, true, true));
	for (int i = 0; i < 30; ++i) assert(!Step(w, 0.1f, i * 10.0f, 0, true, false));
	Begin(w, 0, 0);
	for (int i = 0; i < 100; ++i) assert(!Step(w, 0.1f, 0, 0, false, false));
	assert(!w.active);
	Begin(w, 0, 0);
	assert(!Step(w, 0, 0, 0, true, false) && !Step(w, NAN, 0, 0, true, false) && w.still == 0);
	std::puts("PASS exit clearance: spot order and geometry, standing column, stuck watch");
}
'''

with tempfile.TemporaryDirectory(prefix='exit-clearance-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(test)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-I', str(ROOT),
                    str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
