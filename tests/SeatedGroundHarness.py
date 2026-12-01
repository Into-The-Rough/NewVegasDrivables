"""Exercise fitted pelvis clearance independently of the animation origin."""
from pathlib import Path
import subprocess

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/RiderAnim.cpp').read_text()
target = source[source.index('static void BuildSeatedRiderTarget'):source.index('bool ApplySeatedRiderVisual')]
assert 'RiderGroundZ()' not in target
start = source.index('\n\t\tstatic NiFixedString pelvisKey =')
body = source[start:source.index('\t\ts_seatedRiderVisualActive = true;', start)]
stub = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "dynamics/RiderAlignment.h"
using UInt8 = unsigned char;
struct NiVector3 { float x, y, z; };
struct NiMatrix33 { float cr[3][3]; };
struct NiTransform { NiMatrix33 rotate; NiVector3 translate; float scale; };
struct NiFixedString { static NiFixedString Intern(const char*) { return {}; } };
struct NiAVObject {
 NiTransform m_transformWorld;
 NiVector3 local;
 NiAVObject* found = nullptr;
 NiAVObject* GetObjectByName(NiFixedString*) { return found; }
 NiVector3& LocalTranslate() { return local; }
 NiVector3& WorldTranslate() { return m_transformWorld.translate; }
};
constexpr unsigned kFormID_HoverBikeBaseLow = 0xB2D;
unsigned s_seatedRiderBaseLow;
bool s_seatedRiderIdleActive, s_seatedRiderVisualActive = true;
NiAVObject *s_seatedRiderVehicleFrame, *s_seatedRiderVisualPivot, *parent;
NiAVObject pelvis;
NiVector3 published;
NiMatrix33 s_seatedRiderRotation;
float ground;
float RiderGroundZ() {return ground;}
void Log(const char*, ...) {}
NiVector3 WorldDeltaToLocal(NiAVObject* p, NiVector3 d) {
 auto& m = p->m_transformWorld.rotate.cr;
 float s = p->m_transformWorld.scale;
 return {(m[0][0]*d.x+m[1][0]*d.y+m[2][0]*d.z)/s,
  (m[0][1]*d.x+m[1][1]*d.y+m[2][1]*d.z)/s,
  (m[0][2]*d.x+m[1][2]*d.y+m[2][2]*d.z)/s};
}
void UpdateSceneObject(UInt8*) {
 //under a pivot translation every descendant moves by parent.rotation * scale * delta
 auto q = s_seatedRiderVisualPivot->local;
 NiVector3 d{q.x-published.x, q.y-published.y, q.z-published.z};
 auto& m = parent->m_transformWorld.rotate.cr;
 float s = parent->m_transformWorld.scale;
 auto& p = pelvis.WorldTranslate();
 p.x += s*(m[0][0]*d.x+m[0][1]*d.y+m[0][2]*d.z);
 p.y += s*(m[1][0]*d.x+m[1][1]*d.y+m[1][2]*d.z);
 p.z += s*(m[2][0]*d.x+m[2][1]*d.y+m[2][2]*d.z);
 published = q;
}
void Apply() {
'''
main = r'''
}
void Read(NiTransform& t) {
 for (auto& row : t.rotate.cr) for (auto& v : row) assert(scanf("%f", &v) == 1);
 assert(scanf("%f%f%f%f", &t.translate.x,&t.translate.y,&t.translate.z,&t.scale)==4);
}
int main() {
 unsigned count; assert(scanf("%u", &count)==1);
 while(count--) {
  NiAVObject ancestor{}, frame{}, marker{}, pivot{};
  parent=&ancestor; s_seatedRiderVehicleFrame=&frame; s_seatedRiderVisualPivot=&pivot;
  unsigned active, missing;
  assert(scanf("%u%u%u",&s_seatedRiderBaseLow,&active,&missing)==3);
  s_seatedRiderIdleActive=active;
  Read(ancestor.m_transformWorld); Read(marker.m_transformWorld); Read(pelvis.m_transformWorld);
  ground=marker.m_transformWorld.translate.z;
  s_seatedRiderRotation=marker.m_transformWorld.rotate;
  pivot.found=missing==2 ? nullptr : &pelvis;
  if(missing==3) s_seatedRiderVehicleFrame=nullptr;
  published=pivot.local={7,-19,36};
  auto before=pelvis.m_transformWorld.rotate;
  Apply(); auto once=pelvis.WorldTranslate(); Apply(); auto twice=pelvis.WorldTranslate();
  assert(!memcmp(&before,&pelvis.m_transformWorld.rotate,sizeof(before)));
  printf("%.9g %.9g %.9g %.9g %.9g %.9g\n",once.x,once.y,once.z,twice.x,twice.y,twice.z);
 }
}
'''

rng = np.random.default_rng(923)


def rotation():
    q, _ = np.linalg.qr(rng.normal(size=(3, 3)))
    q[:, 0] *= np.linalg.det(q)
    return q


def transform(r, p, s):
    return [*r.flat, *p, s]


rows, expected = [], []
for n in range(500):
    parent_r, frame_r = rotation(), rotation()
    ground = rng.uniform(-5000, 5000)
    pelvis_z = ground + rng.uniform(-80, 100)
    scale = rng.uniform(.7, 1.4)
    if n == 0:
        #corvega: animation origin lies on the road, pelvis is safely in the seat
        ground, pelvis_z, frame_r = -336, -336.1 + 50, np.eye(3)
    if n == 1:
        ground = -100000
    if n == 2:
        ground = float('nan')
    pelvis_at = np.array([10., -30., pelvis_z])
    for missing in (0, 2):
        rows.append([0, 1, missing, *transform(parent_r, [0, 0, 0], scale),
                     *transform(frame_r, [0, 0, ground], 1),
                     *transform(rotation(), pelvis_at, 1)])
        want = pelvis_at.copy()
        if missing != 2 and np.isfinite(ground) and -90000 < ground < 90000:
            floor = ground + 12 + (1 - np.clip(frame_r[2,2], 0, 1))*45
            want[2] = max(want[2], floor)
        expected.append(want)

work = ROOT / 'build/car_pose_regression_20261008/ground-test'
work.mkdir(parents=True, exist_ok=True)
cpp, exe = work / 'seat.cpp', work / 'seat'
cpp.write_text(stub + body + main)
inputs = str(len(rows)) + '\n' + '\n'.join(' '.join(map(str, row)) for row in rows) + '\n'
for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
    subprocess.run(['g++', '-std=c++17', '-I' + str(ROOT), *flags, str(cpp), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)], input=inputs, text=True, capture_output=True, check=True)
    actual = np.array([list(map(float, line.split())) for line in result.stdout.splitlines()])
    #single-precision world coordinates near 150k have a 1/64-unit resolution
    assert np.allclose(actual[:, :3], expected, atol=.04, rtol=0)
    assert np.allclose(actual[:, 3:], actual[:, :3], atol=.04, rtol=0)
    print('seated ground: 1000 upright/inverted, clear/buried, missing pelvis and missing probe cases PASS')
