"""Check rollback placement parity without overriding the engine-evaluated root pair."""
from pathlib import Path
import subprocess

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'drivables/RiderAnim.cpp').read_text()
start = source.index('\t\tNiVector3 delta = {', source.index('\tbool ApplyBicycleRiderVisual('))
placement = source[start:source.index('\t\tr.visualActive = true;', start)]
stub = r'''
#include <cmath>
#include <cstdio>
#include <cassert>
#include <cstring>
#include <cstdint>
#define __thiscall
using UInt8=unsigned char;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}
 NiVector3 PS()const{return *this;} void SetPS(NiVector3 v){*this=v;}
};
struct NiMatrix33 {
 float cr[3][3];
 NiMatrix33& operator*=(const NiMatrix33& b){
  NiMatrix33 out={};for(int i=0;i<3;i++)for(int j=0;j<3;j++)for(int k=0;k<3;k++)out.cr[i][j]+=cr[i][k]*b.cr[k][j];
  return *this=out;
 }
 NiVector3 operator*(NiVector3 v)const{return {
  cr[0][0]*v.x+cr[0][1]*v.y+cr[0][2]*v.z,
  cr[1][0]*v.x+cr[1][1]*v.y+cr[1][2]*v.z,
  cr[2][0]*v.x+cr[2][1]*v.y+cr[2][2]*v.z};}
};
NiMatrix33 Transpose(NiMatrix33 r){for(int i=0;i<3;i++)for(int j=i+1;j<3;j++){float t=r.cr[i][j];r.cr[i][j]=r.cr[j][i];r.cr[j][i]=t;}return r;}
struct NiTransform {
 NiMatrix33 rotate;NiVector3 translate;float scale=1;
};
struct NiAVObject {
 NiAVObject* m_parent=nullptr;NiTransform m_transformLocal,m_transformWorld;
 NiVector3& WorldTranslate(){return m_transformWorld.translate;}
};
void Multiply(NiMatrix33* a,NiMatrix33* out,NiMatrix33* b){NiMatrix33 result=*a;result*=*b;*out=result;}
const uintptr_t kAddr_MatrixMultiply=reinterpret_cast<uintptr_t>(&Multiply);
NiVector3 VectorSub(NiVector3 a,NiVector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
NiVector3 WorldDeltaToLocal(NiAVObject* parent,NiVector3 v){auto q=Transpose(parent->m_transformWorld.rotate)*v;
 float s=parent->m_transformWorld.scale;return {q.x/s,q.y/s,q.z/s};}
void UpdateSceneObject(UInt8*){}
struct Rider {NiVector3 world;NiMatrix33 rotation;bool motorcycle=true;NiAVObject *motorcycleNonAccum,*visualPivot;};
struct Actor {};
Actor player;unsigned neutralized=0;NiAVObject* neutralizedPivot=nullptr;
bool IsPlayerRider(Actor* a){return a==&player;}
//the stand-in skeleton has no overlay nodes, so the real walk would touch nothing
namespace RiderOverlayNodes {unsigned Neutralize(NiAVObject* pivot){++neutralized;neutralizedPivot=pivot;return 0;}}
'''
main = r'''
void Read(NiTransform& t){for(auto& row:t.rotate.cr)for(auto& v:row)assert(scanf("%f",&v)==1);
 assert(scanf("%f%f%f%f",&t.translate.x,&t.translate.y,&t.translate.z,&t.scale)==4);}
int main(){int count;assert(scanf("%d",&count)==1);
 while(count--){NiAVObject native,pivot,ancestor,actorRoot;NiTransform wanted;Read(native.m_transformLocal);Read(ancestor.m_transformWorld);Read(wanted);
  //the actor root differs from the pivot parent (Bip01), as it does in game
  actorRoot.m_transformWorld.translate={-17,41,9};
  native.m_parent=&pivot;pivot.m_parent=&ancestor;
  auto before=native.m_transformLocal;auto parent=&ancestor;auto root=&actorRoot;
  Rider r{wanted.translate,wanted.rotate,true,&native,&pivot};NiMatrix33 bodyRotation=r.rotation;
  Actor* actor=&player;neutralized=0;neutralizedPivot=nullptr;
'''+placement+r'''
  assert(!memcmp(&before,&native.m_transformLocal,sizeof(before)));
  assert(neutralized==1&&neutralizedPivot==&pivot);
  auto& t=pivot.m_transformLocal;
  for(auto& row:t.rotate.cr)for(float v:row)printf("%.9g ",v);
  printf("%.9g %.9g %.9g %.9g\n",t.translate.x,t.translate.y,t.translate.z,t.scale);
 }
}
'''

def affine(rotation, position, scale=1):
    m = np.eye(4)
    m[:3, :3] = rotation*scale
    m[:3, 3] = position
    return m

def record(rotation, position, scale=1):
    return [*rotation.flat, *position, scale]

rng = np.random.default_rng(941)

def random_rotation():
    q, _ = np.linalg.qr(rng.normal(size=(3, 3)))
    q[:, 0] *= np.linalg.det(q)
    return q

rows, expected, parents, animated = [], [], [], []
for cycle in range(400):
    frame, seat = random_rotation(), rng.uniform(-5000, 5000, 3)
    parent_scale = rng.uniform(.7, 1.4)
    if cycle == 0:
        frame, seat, parent_scale = np.eye(3), np.array([10, 20, 30]), 1
    for rewrite in range(4):
        parent_r, parent_p = random_rotation(), rng.uniform(-5000, 5000, 3)
        native_r, native_p, native_s = random_rotation(), rng.uniform(-100, 100, 3), rng.uniform(.6, 1.5)
        if rewrite == 0:
            native_r, native_p, native_s = np.eye(3), np.array([0, 0, 60.4 if cycle%2 else 43.3]), 1
        if cycle == 0 and rewrite == 0:
            parent_r, parent_p = np.eye(3), np.array([-17, 41, 9])
        rows.append(record(native_r, native_p, native_s)+record(parent_r, parent_p, parent_scale)+record(frame, seat))
        parents.append(affine(parent_r, parent_p, parent_scale))
        animated.append(affine(native_r, native_p, native_s))
        expected.append(affine(frame, parent_p - np.array([-17, 41, 9]) + seat, parent_scale) @ animated[-1])
input_text = str(len(rows))+'\n'+'\n'.join(' '.join(map(str, row)) for row in rows)+'\n'
work = ROOT/'build/motorcycle_root_fix'
work.mkdir(parents=True, exist_ok=True)
cpp, exe = work/'root.cpp', work/'root'
for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
    cpp.write_text(stub+main)
    subprocess.run(['g++', '-std=c++17', '-I'+str(ROOT), *flags, str(cpp), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)], input=input_text, text=True, capture_output=True, check=True)
    output = np.array([list(map(float, line.split())) for line in result.stdout.splitlines()])
    for row, parent, native, want in zip(output, parents, animated, expected):
        pivot = affine(row[:9].reshape(3, 3), row[9:12], row[12])
        assert np.allclose(parent@pivot@native, want, atol=.006, rtol=0)
    print('motorcycle root rollback: 1600 evaluated root/parent transform cases preserve previous placement and native channels PASS')

#a fixed authored root cannot substitute for the evaluated native pose.
assert np.isclose(expected[0][2, 3], 73.3)
assert not np.isclose(expected[0][2, 3], 30+74.2)
print('fixed KF-height assumption rejected; this is rollback parity, not in-game pose acceptance')
