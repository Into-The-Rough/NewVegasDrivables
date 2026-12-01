"""Keep stopped riders above the bicycle frame while retaining reachable foot plants."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/RiderAnim.cpp').read_text()
start = source.index('\n\t\t\tif (want) {', source.index('bool stopped = speed'))
end, depth = source.index('{', start) + 1, 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
block = source[start:end]
constants = '\n'.join(re.search(r'constexpr float ' + name + r'[^;]*;', source)[0]
                      for name in ('kDabSide', 'kDabReachSlack', 'kDabMaxSlide'))
fixture = r'''
#include <cmath>
#include <cassert>
#include <cstdio>
#include <initializer_list>
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiAVObject {struct {NiVector3 translate;} m_transformWorld;};
NiVector3 VectorSub(NiVector3 a,NiVector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
NiVector3 VectorAddScaled(NiVector3 a,NiVector3 b,float s){return {a.x+b.x*s,a.y+b.y*s,a.z+b.z*s};}
float VectorLength(NiVector3 a){return std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);}
bool NormalizeVector(NiVector3& a){float d=VectorLength(a);if(d<.0001f)return false;a={a.x/d,a.y/d,a.z/d};return true;}
void Log(const char*,...){}
struct Rider {NiAVObject* pedalL;NiAVObject* pedalR;NiVector3 dabApplied,dabSlide;bool dabRefusedLogged=false;};
struct Nodes {NiAVObject* thighL;NiAVObject* thighR;NiAVObject* calfL;NiAVObject* calfR;NiAVObject* footL;NiAVObject* footR;};
''' + constants + r'''
int Plant(Rider& r,Nodes& n,int want,float floorZ){
 NiVector3 sideFlat={1,0,0},plant;bool leftIsPlus=true;float speed=0,lean=0;
''' + block + r'''
 return want;
}
int main(){
 NiAVObject pedalL,pedalR,hipL,hipR,kneeL,kneeR,footL,footR;
 Rider r{&pedalL,&pedalR};Nodes n{&hipL,&hipR,&kneeL,&kneeR,&footL,&footR};
 pedalL.m_transformWorld.translate={7,-8.48f,20};pedalR.m_transformWorld.translate={-7,-8.48f,20};
 auto pose=[&](){
  hipL.m_transformWorld.translate=VectorAddScaled({4,0,72.77f},r.dabApplied,1);
  kneeL.m_transformWorld.translate=VectorAddScaled({4,0,42.77f},r.dabApplied,1);
  footL.m_transformWorld.translate=VectorAddScaled({4,0,11.77f},r.dabApplied,1);
  hipR.m_transformWorld.translate=VectorAddScaled({-4,0,72.77f},r.dabApplied,1);
  kneeR.m_transformWorld.translate=VectorAddScaled({-4,0,42.77f},r.dabApplied,1);
  footR.m_transformWorld.translate=VectorAddScaled({-4,0,11.77f},r.dabApplied,1);
 };
 for(int side:{-1,1}){
  r.dabApplied={};r.dabSlide={};pose();
  assert(!Plant(r,n,side,6.796f));
  assert(VectorLength(r.dabSlide)==0);
  assert(!Plant(r,n,side,-3.204f));
  assert(Plant(r,n,side,16.796f)==side);
  assert(VectorLength(r.dabSlide)>0&&VectorLength(r.dabSlide)<=3);
  NiVector3 once=r.dabSlide;
  for(int pass=0;pass<100;++pass){
   r.dabApplied=r.dabSlide;pose();assert(Plant(r,n,side,16.796f)==side);
   assert(VectorLength(VectorSub(once,r.dabSlide))<.00001f);
   assert(hipL.m_transformWorld.translate.z>=69.77f);
  }
 }
 puts("PASS stopped bicycle: road/curb shortfalls refuse whole-body sinking, reachable raised-ground plants remain, repeated poses cannot accumulate slide");
}
'''
with tempfile.TemporaryDirectory(prefix='bicycle-dab-clearance-') as directory:
    cpp = Path(directory) / 'dab.cpp'
    cpp.write_text(fixture)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-no-pie']):
        exe = cpp.with_suffix('')
        subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
