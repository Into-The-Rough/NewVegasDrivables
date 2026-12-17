#!/usr/bin/env python3
"""Mount stand policy: authored numbers add nothing, a profile's stand moves the clip's standing pose onto it."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
mount = (root / 'drivables/HorseMount.cpp').read_text()
config = (root / 'drivables/Config.h').read_text()
keys = (root / 'drivables/ConfigKeys.cpp').read_text()


def block(text, name):
    start = text.index(name)
    end, depth = text.index('{', start) + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


assert 'float mountStandSide = 37.0f;' in config and 'float mountStandDown = 106.0f;' in config
for key, field in (('fMountStandSide', 'mountStandSide'), ('fMountStandDown', 'mountStandDown')):
    assert re.search(r'key == "%s"\) \{\s*c\.%s = \(float\)atof\(val\.c_str\(\)\);' % (key, field), keys), key
assert 'kMountStandSide' not in mount and 'kMountStandDown' not in mount

ground = block(mount, 'bool MountGroundPoint(')
assert 'config.mountStandSide' in ground and 'config.mountStandDown' in ground
assert 'MountStandPolicy::kAuthoredBack' in ground

visual = block(mount, 'static bool ApplyVisualRider(')
extra = visual.index('MountStandPolicy::Extra(')
assert visual.index('IsBoardingClip(r.currentClip)') < extra
assert 'PelvisUnderNonAccum(pelvis, nonAccum, at, between)' in visual[:extra]
walk = mount[mount.index('static bool PelvisUnderNonAccum('):mount.index('static bool ApplyVisualRider(')]
assert 'node == nonAccum' in walk and 'between < 8' in walk and 'm_transformLocal.rotate, out' in walk
assert extra < visual.index('NiVector3 delta = {') < visual.index('r.lastTarget = target;')
assert extra > visual.index('if (r.brakePose > 0)')
assert 'SlopeVector(SlopeProduct(targetRotation, wrapper), local)' in visual and 'kAddr_MakeZRotation, &wrapper, -1.5707963f' in visual
boarding = block(mount, 'static bool IsBoardingClip(')
for clip in ('kMountLeft', 'kDismountRight', 'kShoulderLeft', 'kQuickDismountRight'):
    assert clip in boarding, clip
request = block(mount, 'static bool Request(')
assert 'IsBoardingClip(clip)' in request and 'mountStandSide' in request

harness = r'''
#include "drivables/MountStandPolicy.h"
#include <cassert>
#include <cmath>
#include <initializer_list>
using namespace Drivables::MountStandPolicy;
static bool Zero(float v){return v==0.f;}
int main(){
 //the horse's own numbers leave every pose untouched
 for(float x:{-116.18f,-5.56f,0.f,70.86f})for(float y:{-61.f,-37.24f,-1.2f,0.f,8.f,36.98f,60.02f})
 for(float z:{-60.4f,-46.f,-0.f,8.02f,12.3f}){
  Travel t=Extra({x,y,z},kAuthoredSide,kAuthoredDown);
  assert(Zero(t.x)&&Zero(t.y)&&Zero(t.z));
 }
 //the clip's last key lands the pelvis at the profile's side and the feet at its down
 for(float side:{30.f,37.f,43.4f,48.1f,60.f})for(float down:{70.f,97.5f,106.f,120.f})for(float sign:{-1.f,1.f}){
  Travel end{-kAuthoredBack,sign*kAuthoredSide,-kAuthoredPelvisDrop};
  Travel t=Extra(end,side,down);
  assert(Zero(t.x));
  assert(std::fabs(end.y+t.y-sign*side)<1e-4f);
  assert(std::fabs(end.z+t.z-kAuthoredLegs+down)<1e-4f);
 }
 //the seat stays the seat
 for(float side:{0.f,48.1f})for(float down:{0.f,97.5f}){
  Travel t=Extra({0,0,0},side,down);assert(Zero(t.y)&&Zero(t.z));
 }
 //a clip that swings further out than the horse's stand is moved by the flank's extra width and no more
 Travel quick=Extra({0,60.02f,-46},48.1f,106);
 assert(std::fabs(quick.y-11.1f)<1e-4f&&Zero(quick.z));
 Travel right=Extra({0,-60.02f,-46},48.1f,106);
 assert(std::fabs(right.y+11.1f)<1e-4f);
 //the leg swinging over the back rises above the seat as authored
 Travel over=Extra({0,0,12.3f},43.4f,97.5f);
 assert(Zero(over.y)&&Zero(over.z));
 //half way down and out takes half of each
 Travel half=Extra({0,18.5f,-23},48.1f,97.5f);
 assert(std::fabs(half.y-5.55f)<1e-4f&&std::fabs(half.z-4.25f)<1e-4f);
 //a deeper crouch than the stand takes the whole lift, never more
 Travel deep=Extra({0,37,-60.4f},43.4f,97.5f);
 assert(std::fabs(deep.z-8.5f)<1e-4f);
 return 0;
}
'''
with TemporaryDirectory(prefix='mount-stand-') as folder:
    cpp = Path(folder) / 'test.cpp'
    cpp.write_text(harness)
    exe = Path(folder) / 'test'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('mount stand policy: authored numbers add nothing, profile stands land, no flipped scale; config keys, ground point and visual wiring present')
