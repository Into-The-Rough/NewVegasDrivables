"""Replay controller/proxy writes and native displacement requests."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import re
root=Path(__file__).resolve().parents[1]
src=subprocess.check_output(['git','show','5f7ebb83:Drivables.cpp'],cwd=root,text=True)
a=src.index('\t\t//actor z is controller-owned',src.index('static VehicleStepLanding AdvanceVehicleStepLanding'))
a=src.index('\n',src.index('if (actor) if (UInt8* vcc = GetCharCtrl(actor))',a))+1
b=src.index('\n\t\treturn { landedThisFrame',a);body=src[a:b];body=body[:body.rindex('\t\t}')]
bind={'s_fVertVel2':'heaveVelocity','s_landCaptureTime':'landing.landCaptureTime','s_landReboundTime':'landing.landReboundTime','s_airDur':'landing.airDur','s_fGndZ':'support.ground','ph':'support.hit','contactPitch':'support.pitch','contactRoll':'support.roll','s_rideRest':'support.restHeight','veh->position.z':'frame.z','velX':'frame.forwardSpeed','velY':'frame.leftSpeed','sinA':'frame.sinHeading','cosA':'frame.cosHeading','dt':'frame.dt','s_airborne':'frame.airborne','s_rollover':'frame.rollover'}
for f in ['jumpGrace','pushUX','pushUY','roadFollowHk','tumbleBounceHk']:bind['s_'+f]='state.'+f
for a,b in [('ZCaps','zCaps'),('RoadGapFrames','roadGapFrames'),('AirTethers','airTethers'),('Assist','assists'),('RoadGap','roadGap'),('RoadPlane','roadPlane'),('PushXY','pushXY'),('PushZ','pushZ')]:bind['s_dbg'+a]='diagnostics.'+b
for a,b in sorted(bind.items(),key=lambda x:-len(x[0])):body=re.sub(r'(?<![\w.])'+re.escape(a)+r'\b',b,body)
prod='\n'.join(l for l in (root/'drivables/ControllerSupport.cpp').read_text().splitlines() if not l.startswith('#include'))
if 'bool BeginLaunch(' in prod:
 def owned_function(marker):
  start=prod.index(marker);end=prod.index('{',start)+1;depth=1
  while depth:depth+=(prod[end]=='{')-(prod[end]=='}');end+=1
  return prod[start:end]
 prod=prod.replace(owned_function('bool BeginLaunch('),'').replace(owned_function('void TryBodyLaunch('),'')
prefix=r'''
#include <cmath>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <vector>
#define __thiscall
struct NiVector3{float x,y,z;};
struct Vec4{float x=0,y=0,z=0,w=0;};
struct hkpCharacterProxy{char pad[0x10]{};Vec4 velocity;};
class bhkCharacterController{public:char pad[8]{};hkpCharacterProxy* refObject=nullptr;char rest[0x4F0-8-sizeof(void*)]{};Vec4 velocity;};
#include "drivables/ControllerSupport.h"
using namespace Drivables;using namespace ControllerSupport;
static std::vector<float> trace;
void Push(UInt8* controller,NiVector3* displacement,float duration){
 assert(controller&&duration==.2f);auto* c=(bhkCharacterController*)controller;
 trace.insert(trace.end(),{displacement->x,displacement->y,displacement->z,duration,c->velocity.z});
}
static uintptr_t kAddr_CharCtrlSetPush=(uintptr_t)&Push;
template<class T> T ThisCall(UInt32 addr,bhkCharacterController* c,NiVector3* p,float dt){assert(addr==0xC6D4D0);Push((UInt8*)c,p,dt);}
namespace Drivables{float Remap(float v,float a,float b,float c,float d){float t=(v-a)/(b-a);if(t<0)t=0;else if(t>1)t=1;return c+(d-c)*t;}}
void Before(State& state,UInt8* vcc,const Config& c,const LandingRuntime::State& landing,
 const Support& support,Frame frame,float heaveVelocity,Diagnostics diagnostics){
'''
test=r'''
int main(){
 State a[3]{},b[3]{};Config c;LandingRuntime::State landing;
 UInt32 da[4]{},db[4]{};float fa[4]{},fb[4]{};
 for(unsigned i=0;i<9000;++i){
  unsigned n=i%3;if(i%151==0){a[n]={};b[n]={};}
  if(i%193==0){a[n]=a[(n+1)%3];b[n]=b[(n+1)%3];}
  c.roadFollow=float(i%7)*.3f;c.roadGapTime=float(i%5)*.05f;c.roadGapMax=float(i%13);c.extraGravity=500;
  float ground[4]={3,7,9,5};bool hit[4]={i%2==0,i%3==0,i%5==0,i%7==0};
  landing.landCaptureTime=i%3?0:.5f;landing.landReboundTime=i%5?0:.3f;landing.airDur=float(i%31)*.02f;
  a[n].jumpGrace=b[n].jumpGrace=i%11?0:.25f;
  a[n].tumbleBounceHk=b[n].tumbleBounceHk=float(i%5)*2;
  a[n].pushUX=b[n].pushUX=float(int(i%41)-20)*10;a[n].pushUY=b[n].pushUY=30;
  bhkCharacterController ca,cb;hkpCharacterProxy pa,pb;
  ca.velocity={1,2,float(int(i%101)-50),4};cb.velocity=ca.velocity;pa.velocity={5,6,7,8};pb.velocity=pa.velocity;
  ca.refObject=i%17?&pa:nullptr;cb.refObject=i%17?&pb:nullptr;
  Support support{ground,hit,float(int(i%31)-15)*.04f,float(int(i%23)-11)*.02f,40};
  Frame f{float(i%4+1)/240,float(i%300),float(i%33),float(int(i%21)-10),.3f,.953939f,i%2==0,i%3==0};
  float heave=float(int(i%9)-4);
  trace.clear();Before(a[n],(UInt8*)&ca,c,landing,support,f,heave,{da[0],da[1],da[2],da[3],fa[0],fa[1],fa[2],fa[3]});auto expected=trace;
  trace.clear();Apply(b[n],&cb,c,landing,support,f,heave,{db[0],db[1],db[2],db[3],fb[0],fb[1],fb[2],fb[3]});
  assert(trace==expected&&ca.velocity.z==cb.velocity.z&&pa.velocity.z==pb.velocity.z);
  assert(cb.velocity.x==1&&cb.velocity.y==2&&cb.velocity.w==4&&pb.velocity.x==5&&pb.velocity.y==6&&pb.velocity.w==8);
  assert(a[n].tumbleBounceHk==b[n].tumbleBounceHk&&a[n].roadFollowHk==b[n].roadFollowHk);
  for(unsigned j=0;j<4;++j)assert(da[j]==db[j]&&fa[j]==fb[j]);
 }
 puts("controller support: 9000 frames, exact controller/proxy writes, caps, grade/air follow, displacement ABI and banks PASS");
}
'''
with TemporaryDirectory() as folder:
 cpp=Path(folder)/'controller.cpp';cpp.write_text(prefix+body+'}\n'+prod+test)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
  exe=Path(folder)/'controller'
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
