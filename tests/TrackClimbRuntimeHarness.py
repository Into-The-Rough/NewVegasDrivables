"""Exercise the production arc adapter with the SDK's actual transform copy."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]


def block(text, name):
    start = text.index(name)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


fixture = r'''
#include "dynamics/TrackClimb.h"
#include <immintrin.h>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#define __fastcall
using UInt8=unsigned char;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;
 NiVector3(float a,float b,float c):x(a),y(b),z(c){}
 explicit NiVector3(__m128 v){float a[4];_mm_storeu_ps(a,v);x=a[0];y=a[1];z=a[2];}
 __m128 PS()const{return _mm_set_ps(0,z,y,x);}
 operator float*(){return &x;}
};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 operator float*()const{return const_cast<float*>(&cr[0][0]);}
 void FromEulerPRYInv(__m128);
 __m128 MultiplyVector(__m128 value)const{
  NiVector3 v(value);
  return _mm_set_ps(0,cr[2][0]*v.x+cr[2][1]*v.y+cr[2][2]*v.z,
   cr[1][0]*v.x+cr[1][1]*v.y+cr[1][2]*v.z,cr[0][0]*v.x+cr[0][1]*v.y+cr[0][2]*v.z);
 }
};
@transform@;
static_assert(sizeof(NiTransform)==0x34);
static_assert(offsetof(NiTransform,scale)==0x30);
struct NiAVObject {NiAVObject* m_parent=nullptr;NiTransform m_transformWorld;};
struct TESObjectREFR {unsigned refID=1;};
constexpr unsigned kMaxLinks=64;
struct Link {NiAVObject* node=nullptr;NiVector3 restPos;};
struct Slot {unsigned linkCount[2]{};Link links[2][kMaxLinks];} slot;
Slot& SlotFor(unsigned,UInt8*){return slot;}
@adapter@
int main(){
 TESObjectREFR vehicle;
 NiAVObject root,parent,nodes[10];
 TrackClimb::Vector loop[]={{-100,0,0},{100,0,0},{130,0,30},{140,0,60},{130,0,90},
  {100,0,100},{-100,0,100},{-130,0,90},{-140,0,60},{-130,0,30}};
 slot.linkCount[0]=10;
 for(unsigned i=0;i<10;++i){nodes[i].m_parent=&parent;slot.links[0][i]={&nodes[i],{loop[i].x,loop[i].y,loop[i].z}};}
 parent.m_transformWorld.translate={500,-200,40};
 parent.m_transformWorld.rotate.cr[0][0]=0;parent.m_transformWorld.rotate.cr[0][1]=-1;
 parent.m_transformWorld.rotate.cr[1][0]=1;parent.m_transformWorld.rotate.cr[1][1]=0;
 for(float scale:{.5f,1.f,2.f}) for(int direction:{-1,1}){
  parent.m_transformWorld.scale=scale;
  unsigned char before[sizeof(NiTransform)];std::memcpy(before,&parent.m_transformWorld,sizeof(before));
  TrackClimb::Sample local[TrackClimb::kSamples],world[TrackClimb::kSamples];TrackClimb::Vector forward;
  auto expected=TrackClimb::Arc(loop,10,direction,local);
  auto count=ClimbArc(&vehicle,&root,0,direction,world,forward);
  if(count!=expected){std::fprintf(stderr,"FAIL: world arc lost samples at scale %.1f (%u != %u)\n",scale,count,expected);return 1;}
  assert(count>=2 && std::fabs(forward.y-direction)<.00001f && std::fabs(forward.x)<.00001f);
  for(unsigned i=0;i<count;++i){
   assert(std::fabs(world[i].point.x-(500-scale*local[i].point.y))<.0001f);
   assert(std::fabs(world[i].point.y-(-200+scale*local[i].point.x))<.0001f);
   assert(std::fabs(world[i].point.z-(40+scale*local[i].point.z))<.0001f);
   assert(std::fabs(TrackClimb::Dot(world[i].tangent,world[i].outward))<.00001f);
  }
  assert(!std::memcmp(before,&parent.m_transformWorld,sizeof(before)));
 }
 TrackClimb::Sample out[TrackClimb::kSamples];TrackClimb::Vector forward;
 for(float scale:{0.f,-1.f,std::numeric_limits<float>::quiet_NaN()}){
  parent.m_transformWorld.scale=scale;assert(!ClimbArc(&vehicle,&root,0,1,out,forward));
 }
 parent.m_transformWorld.scale=1;
 nodes[4].m_parent=&root;assert(!ClimbArc(&vehicle,&root,0,1,out,forward));
 nodes[4].m_parent=&parent;
 assert(!ClimbArc(&vehicle,&root,1,1,out,forward));
 std::puts("PASS: SDK transform scale, rotated world arcs in both directions at three scales, invalid scale and hierarchy gates");
}
'''

transform = block((root / 'internal/Ni_types.h').read_text(), 'struct NiTransform\n')
adapter = block((root / 'drivables/Tracks.cpp').read_text(), 'unsigned ClimbArc(')
with TemporaryDirectory(prefix='track-climb-') as temp:
    source = Path(temp) / 'harness.cpp'
    binary = Path(temp) / 'harness'
    source.write_text(fixture.replace('@transform@', transform).replace('@adapter@', adapter))
    subprocess.run(['g++', '-std=c++17', '-O1', '-ftrivial-auto-var-init=pattern',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I', str(root), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
