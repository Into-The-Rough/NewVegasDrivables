"""Exercise the production seat correction against composed scene transforms."""
from pathlib import Path
import subprocess

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/RiderAnim.cpp').read_text()
start = source.index('\t\tif (s_seatedRiderBaseLow == kFormID_HoverBikeBaseLow')
body = source[start:source.index('\n\t\tstatic NiFixedString pelvisKey =', start)]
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
  frame.found=missing==1 ? nullptr : &marker;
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
for n in range(250):
    parent_r, marker_r = rotation(), rotation()
    marker_p = rng.uniform(-150000, 150000, 3)
    scale = rng.uniform(.7, 1.4)
    #the two captured heights from the reported mounts, plus arbitrary inherited poses
    root_height = [83.8, 70.0, rng.uniform(40, 100)][n % 3]
    old_pelvis = marker_p + marker_r @ np.array([2, -7, root_height])
    anchor = (np.array(transform(marker_r, marker_p, scale), dtype=np.float32))
    want = anchor[9:12].astype(float) + anchor[:9].reshape(3, 3)[:, 2] * anchor[12] * 3
    for base, active, missing in [(0xB2D, 1, 0), (0xAE9, 1, 0), (0xAE6, 1, 0),
                                  (0, 1, 0), (0xB2D, 0, 0), (0xB2D, 1, 1),
                                  (0xB2D, 1, 2), (0xB2D, 1, 3)]:
        rows.append([base, active, missing, *transform(parent_r, [0, 0, 0], scale),
                     *anchor, *transform(rotation(), old_pelvis, 1)])
        expected.append(want if base == 0xB2D and active and not missing
                        else np.array(old_pelvis, dtype=np.float32))

work = ROOT / 'build/hoverbike-seat'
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
    print('hoverbike seat: 2000 rotated/scaled, inherited-height, missing-node and excluded-rider cases PASS')
