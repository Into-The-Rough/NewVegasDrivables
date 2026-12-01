"""Compare production clearance geometry and ordered query contracts across relocation."""
from pathlib import Path
import subprocess
import re

root=Path(__file__).resolve().parents[1]
work=root/'build/wheel_clearance_queries';work.mkdir(parents=True,exist_ok=True)
old=subprocess.check_output(['git','show','37258ac7:Drivables.cpp'],cwd=root,text=True)
new=(root/'drivables/WheelClearanceQueries.cpp').read_text()
header=(root/'drivables/WheelClearanceQueries.h').read_text()
names=re.findall(r'\b(\w+)\(',header)
def function(text,name):
 a=re.search(r'^\t(?:static )?(?:bool|float|void|WheelClearanceProbe) '+name+r'\(',text,re.M).start()
 b=text.index('{',a);c=b;d=1
 while d:c+=1;d+=(text[c]=='{')-(text[c]=='}')
 return text[a:c+1]
#the changed telemetry expression must remain a live read at each original call site
for name in names:
 a=function(old,name).replace('static ','',1).replace('s_cur == &s_playerSession','WheelClearancePlayerTelemetry()').replace(' = nullptr','')
 b=function(new,name)
 assert a==b,name
prefix=r'''
#include <cmath>
#include <cstdio>
#include <cassert>
#include <cstring>
#include <cstdint>
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiMatrix33 {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiAVObject {struct {NiMatrix33 rotate;NiVector3 translate;float scale=1;} m_transformWorld;};
#include "drivables/WheelClearanceQueries.h"
#include "dynamics/HavokBody.h"
static uint64_t hash=1469598103934665603ull;
static void mix(unsigned v){hash=(hash^v)*1099511628211ull;}
static void mix(float v){unsigned b;memcpy(&b,&v,4);mix(b);}
static int frame=0,rays=0;static bool captured=false,player=false;
namespace PuncturedTyre {void* Find(NiAVObject*){return captured?(void*)1:nullptr;}}
namespace Drivables {
int s_playerSession,other;int* s_cur=&other;
bool WheelClearancePlayerTelemetry(){return s_cur==&s_playerSession;}
bool ProbeGroundSelected(float x,float y,float z,UInt32 filter,float*out,int*,TESForm**,
 TESObjectREFR*a,TESObjectREFR*b,UInt32*,UInt8**,NiVector3*,GroundContactTrace*t,const GroundProbePolicy*p){
 assert(a!=(TESObjectREFR*)2&&b!=(TESObjectREFR*)1);mix(x);mix(y);mix(z);mix(filter);
 mix(unsigned(t!=nullptr));mix(unsigned(p!=nullptr));if(p){assert(p->visualWheelSupport&&p->axleZ==z);}
 ++rays;bool hit=(frame+rays)%7!=0;*out=std::sin(x*.2f)*7+std::cos(y*.1f)*6;
 if(t){t->valid=hit;t->hitZ=*out;t->normal={.1f,.2f,1};t->frame=frame;t->serial=rays;}
 return hit;
}
bool ProbeGround(float x,float y,float z,UInt32 f,float*out,int*m,TESForm**base,TESObjectREFR*a,TESObjectREFR*b,UInt32*o,UInt8**body,NiVector3*n,GroundContactTrace*t){return ProbeGroundSelected(x,y,z,f,out,m,base,a,b,o,body,n,t,nullptr);}
namespace SceneQueries {void ResolveGroundTraceMaterial(GroundContactTrace&t){mix(777u);t.material=3;}}
using SceneQueries::ResolveGroundTraceMaterial;
'''
checks=r'''
}
using namespace Drivables;
void observe(const WheelClearanceProbe&p){mix(unsigned(p.valid));mix(unsigned(p.derived));mix(unsigned(p.sample));mix(p.clearance);mix(p.centerX);mix(p.centerY);mix(p.centerZ);mix(p.supportX);mix(p.supportY);mix(p.supportZ);mix(p.groundZ);mix(p.safety);mix(unsigned(p.ground.valid));mix(p.ground.serial);mix(unsigned(p.ground.material));}
int main(){
 for(frame=0;frame<10000;++frame){
  rays=0;captured=frame%3==0;s_cur=frame%2?&other:&s_playerSession;
  NiAVObject w;float a=frame*.17f;w.m_transformWorld.rotate.cr[1][1]=cosf(a);w.m_transformWorld.rotate.cr[2][1]=sinf(a);
  w.m_transformWorld.translate={float(frame%11),float(frame%23),float(frame%43)-12};
  w.m_transformWorld.scale=frame%19==0?0:frame%17==0?NAN:(frame%4-2)*.7f;
  NiAVObject*wheel=frame%31==0?nullptr:&w;float radius=frame%27==0?0:12;float width=frame%5?4:0;
  WheelClearanceProbe p;
  MeasureWheelWidthClearance(wheel,(TESObjectREFR*)1,(TESObjectREFR*)2,37,radius,width,p);observe(p);
  MeasureWheelFootprintClearance(wheel,(TESObjectREFR*)1,(TESObjectREFR*)2,37,sinf(a),cosf(a),radius,width,.65f,2,p);observe(p);
  MoveWheelClearanceProbe(p,frame%37==0?NAN:3.5f);observe(p);
  GroundContactTrace trace;auto c=MakeWheelCentreProbe(wheel,5,radius,width,2,trace);KeepWheelClearance(p,c);observe(p);
  mix(unsigned(rays));
 }
 printf("10000 transformed/missing/degenerate wheel queries %llu\n",(unsigned long long)hash);
}
'''
outputs=[]
for label,src in [('before',old),('after',new)]:
 code='\n'.join(function(src,n).replace('static ','',1).replace(' = nullptr','') for n in names)
 cpp=work/(label+'.cpp');cpp.write_text(prefix+code+checks)
 for mode,flags in [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
  exe=work/(label+'_'+mode)
  subprocess.run(['g++','-std=c++17','-I',str(root),*flags,str(cpp),'-o',str(exe)],check=True)
  out=subprocess.check_output([str(exe)],text=True);print(label,mode,out.strip());outputs.append(out)
assert len(set(outputs))==1
