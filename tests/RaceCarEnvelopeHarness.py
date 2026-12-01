"""Check the production race envelope against the measured hull, retaining safe fallbacks."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/Racing.cpp').read_text()
a = source.index('if (r.hullHalfLength > 0) r.car.halfLength =')
b = source.index('\n\t\t\t}', a)
fixture = r'''
#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdio>
struct Racer {RaceCore::Car car;float hullHalfLength=0,hullHalfWidth=0;};
void Apply(Racer& r){
'''+source[a:b]+r'''
}
int main(){
 Racer r;r.car.halfLength=150;r.car.halfWidth=65.52f;r.car.wheelbase=92.1f;
 Apply(r);assert(r.car.halfLength==150&&r.car.halfWidth==65.52f);
 r.hullHalfLength=86;r.hullHalfWidth=56.2f;
 Apply(r);assert(r.car.halfLength==86&&r.car.halfWidth>=r.hullHalfWidth);
 r.hullHalfLength=280;r.hullHalfWidth=115;
 Apply(r);assert(r.car.halfLength>=280&&r.car.halfWidth>=115);
 r.hullHalfLength=35;r.car.wheelbase=210;
 Apply(r);assert(r.car.halfLength>=r.car.wheelbase*.65f);
 puts("PASS measured kart and large hull envelopes, wheelbase coverage and unavailable-bounds fallback");
}
'''
with TemporaryDirectory(prefix='race-envelope-') as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-g', '-fsanitize=address,undefined',
                    '-I'+str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
