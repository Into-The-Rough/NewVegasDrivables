"""Compare original traversal acquisition and production query packing."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import re
root=Path(__file__).resolve().parents[1]
old=subprocess.check_output(['git','show','5f7ebb83:Drivables.cpp'],cwd=root,text=True)
a=old.index('\tstatic HoverGlideFrameGate AdvanceHoverGlide');old=old[a:old.index('\n\tstatic void TraceHoverGlidePublication',a)]
old=old[old.index('{'):].replace('HoverGlideFrameGate gate;', 'Gate gate;').replace('HoverGlide::State& state = s_hoverGlide;', '')
old=old.replace('!s_airborne && s_fFrontGnd && s_fRearGnd','frame.supported').replace('s_fCalibrated && s_engineOn\n\t\t\t&& !s_rollover && !s_hkRollover.active && s_hkFollowLive','frame.enabled')
bind={'s_fGndZ':'frame.ground','s_hoverMotion.height':'frame.height','s_planePitchPrev':'frame.planePitch','s_planeRollPrev':'frame.planeRoll','sinA':'frame.sinHeading','cosA':'frame.cosHeading'}
for f in ['forwardSpeed','leftSpeed','direction','dt']:bind[f]='frame.'+f
for a,b in sorted(bind.items(),key=lambda x:-len(x[0])):old=re.sub(r'(?<![\w.])'+re.escape(a)+r'\b',b,old)
prod='\n'.join(l for l in (root/'drivables/HoverGlideRuntime.cpp').read_text().splitlines() if not l.startswith('#include'))
prefix=r'''
#include <cmath>
#include <cassert>
#include <cstdio>
#include <vector>
struct NiVector3{float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct Bound{NiVector3 center;float radius=160;};
struct NiAVObject{Bound* m_kWorldBound=nullptr;};
struct TESForm{};
struct TESObjectREFR{unsigned long refID=7;NiVector3 position;};
struct PlayerCharacter:TESObjectREFR{};
#include "drivables/HoverGlideRuntime.h"
using namespace Drivables;using namespace HoverGlideRuntime;
void Log(const char*,...){}
static int scenario=0;static std::vector<float> trace;
static TESObjectREFR obstacle;static NiAVObject rootNode;static unsigned char driveBody,faceBody;
unsigned char* GetVehicleNode(TESObjectREFR*){return (unsigned char*)&rootNode;}
namespace Drivables::SceneQueries {
 bool ProbeRay(const Context& q,const RayRequest& r,const RayOutputs& o){
  assert(q.driveBody==&driveBody&&q.frame==0&&q.isVehicleBase==nullptr&&r.filterInfo==37&&r.skipDriveBody);
  trace.insert(trace.end(),{r.from.x,r.from.y,r.from.z,r.to.x,r.to.y,r.to.z});
  bool toe=r.from.x!=r.to.x||r.from.y!=r.to.y;
  *o.fraction=.3f;if(o.actorRefID)*o.actorRefID=scenario==2?42:0;
  if(o.owner)*o.owner=&obstacle;if(o.body)*o.body=&faceBody;
  return toe?scenario!=0:scenario==5;
 }
 bool ProbeGroundSelected(const Context& q,const GroundRequest& r,const GroundOutputs& o){
  assert(q.driveBody==&driveBody&&q.frame==93&&r.filterInfo==37&&r.ignoreA&&r.ignoreB&&!r.policy);
  trace.insert(trace.end(),{r.position.x,r.position.y,r.position.z});
  *o.height=scenario==4?400:60;if(o.ownerRefID)*o.ownerRefID=obstacle.refID;
  if(o.body)*o.body=&faceBody;if(o.normal)*o.normal={0,0,1};return scenario!=3;
 }
}
bool ProbeRay(float x,float y,float z,float x1,float y1,float z1,UInt32 filter,float* fraction,
 UInt32* actor=nullptr,TESObjectREFR** owner=nullptr,int* material=nullptr,UInt8** body=nullptr){
 return SceneQueries::ProbeRay({&driveBody,0,nullptr},{{x,y,z},{x1,y1,z1},filter},{fraction,actor,owner,material,body});
}
bool ProbeGround(float x,float y,float z,UInt32 filter,float* height,int* material,TESForm** base,
 TESObjectREFR* a,TESObjectREFR* b,UInt32* owner,UInt8** body,NiVector3* normal){
 return SceneQueries::ProbeGroundSelected({&driveBody,93,nullptr},{{x,y,z},filter,a,b},{height,material,base,owner,body,normal});
}
Gate Before(HoverGlide::State& state,TESObjectREFR* veh,PlayerCharacter* pc,
 const Config& c,const SceneQueries::Context& queries,UInt32 filterInfo,Frame frame)
'''
test=r'''
int main(){
 HoverGlide::State a,b;Config c;c.hoverBike=true;c.hoverHeight=35;c.probeHalfWidth=60;
 TESObjectREFR veh;PlayerCharacter pc;SceneQueries::Context q{&driveBody,93,nullptr};
 float ground[4]={0,0,0,0};Bound bound;rootNode.m_kWorldBound=&bound;
 for(unsigned i=0;i<1200;++i){
  if(i%83==0){a={};b={};}scenario=(i/13)%6;
  c.hoverBike=i%59!=0;rootNode.m_kWorldBound=i%7?&bound:nullptr;
  Frame f{.3f,.953939f,12,1,i%107<53?1.0f:-1.0f,.016f,ground,.01f,.02f,35,i%17!=0,i%23!=0};
  trace.clear();auto x=Before(a,&veh,&pc,c,q,37,f);auto expected=trace;
  trace.clear();auto y=Advance(b,&veh,&pc,c,q,37,f);assert(trace==expected&&trace.size()<=42);
  assert(x.sweep.decision==y.sweep.decision&&x.sweep.reason==y.sweep.reason&&x.sweep.rise==y.sweep.rise&&x.sweep.extraLift==y.sweep.extraLift&&x.sweep.distance==y.sweep.distance);
  assert(x.currentGlide==y.currentGlide&&x.currentBlock==y.currentBlock&&x.column==y.column&&x.distance==y.distance&&x.hitX==y.hitX&&x.hitY==y.hitY&&x.refID==y.refID&&x.body==y.body);
  STATE_CHECKS
 }
 puts("hover glide: 1200 frames, ordered rays/ground, reverse, unsupported, actor, roof and missing geometry PASS");
}
'''
h=(root/'dynamics/HoverGlide.h').read_text()
checks=[]
for struct,prefixfield in [('State',''),('Column','column[w].')]:
 s=re.split(r'struct '+struct+r'\s*\{',h)[1].split('};')[0]
 fields=re.findall(r'^\s*(?:bool|float|unsigned|int|Phase|Decision|Reason) (\w+)\s*=',s,re.M)
 lines=''.join(f'assert(a.{prefixfield}{f}==b.{prefixfield}{f});' for f in fields)
 checks.append('for(int w=0;w<3;++w){'+lines+'}' if prefixfield else lines)
test=test.replace('STATE_CHECKS','\n'.join(checks))
with TemporaryDirectory() as folder:
 cpp=Path(folder)/'glide.cpp';cpp.write_text(prefix+old+prod+test)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
  exe=Path(folder)/'glide'
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
