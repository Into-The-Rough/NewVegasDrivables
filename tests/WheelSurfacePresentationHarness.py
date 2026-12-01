"""Compare production tyre emitters, pulse histories and reset order with baseline."""
from pathlib import Path
import re
import subprocess

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/wheel_surface_presentation'
WORK.mkdir(parents=True,exist_ok=True)
old=subprocess.check_output(['git','show','56c13900:Drivables.cpp'],cwd=ROOT,text=True)
a=old.index('\n\t\t\tstatic const char* smokeNode[6]');b=old.index('\n\t\t\tUpdateVehicleDamageSmoke(',a)
body=old[a:b]
a=old.index('\tstatic void ResetTireFxNodes(');b=old.index('\n\t}',a)+3
reset=old[a:b]
current=(ROOT/'drivables/WheelSurfacePresentation.cpp').read_text()
current='\n'.join(l for l in current.splitlines() if not l.startswith('#include'))
fields=['tireSmokeScale','tireDustScale','tireFxPulse','donutSmokeBuildup','tireSmoke','tireSmokeWheel','tireDustWheel']
prefix=r'''
#include <cstdio>
#include <cmath>
#include <cstring>
#include <cassert>
#include <vector>
#include <string>
#include "drivables/WheelSurfacePresentation.h"
#include "dynamics/WheelSurfaceFx.h"
#include "drivables/MaterialApi.h"
struct NiAVObject{};
struct NiVector3 {float x=0,y=0,z=0;};
constexpr int kMaterial_Water=8;
namespace Drivables {
using DrivingDynamics::ContactPatch;
struct Session {WheelSurfacePresentation::State fx;NiVector3 motorcycleRearContact;bool motorcycleRearContactValid=false;}banks[3],*s_cur=&banks[0];
Config c;DrivingDynamics::State s_dynamics;
SInt32 s_wheelMaterial[4];UInt8 s_wheelSurface[4];int tandemMaterial[4];float s_tandemWheelSupport[4];
uint64_t hash=1469598103934665603ull;
void digest(const void* p,size_t n){auto b=(const unsigned char*)p;for(size_t i=0;i<n;++i){hash^=b[i];hash*=1099511628211ull;}}
float Approach(float cur,float target,float rate,float dt){return cur+(target-cur)*(1-powf(.5f,rate*dt));}
#ifdef CURRENT_BUILD
//0x83a910 reads dword_11a17f8
int MaterialSurfaceType(int m){static const int k[36]={0,0,7,0,8,2,0,0,9,5,0,2,5,2,0,0,3,4,6,1,2,2,3,4,6,4,2,2,5,5,2,5,10,11,12,7};return m<0?-1:m<36?k[m]:0;}
#else
int MaterialSurfaceType(int material){return material<0?-1:material;}
#endif
SURFACE_CLASS
void SetNodeScale(UInt8*,const char* name,float scale){assert(std::isfinite(scale));digest(name,strlen(name));digest(&scale,sizeof(scale));}
namespace MotorcycleContact {void Smoke(NiAVObject*,const NiVector3* point,float build,bool active){digest(&build,sizeof(build));digest(&active,sizeof(active));bool have=point!=nullptr;digest(&have,sizeof(have));if(point)digest(point,sizeof(*point));}}
}
'''
macros=''
for f in fields:
    macros+='#define s_'+f+' (s_cur->fx.'+f+')\n'
reset=reset.replace('s_cur->donutSmokeBuildup','s_cur->fx.donutSmokeBuildup')
body=body.replace('s_cur->donutSmokeBuildup','s_cur->fx.donutSmokeBuildup')
baseline='namespace Drivables {\n'+macros+reset+'\nvoid Step(UInt8* root,bool tyreSurfaceFx,float dt){'+body+'\n}\nvoid Reset(UInt8* root){ResetTireFxNodes(root);}\n}\n'
adapter=r'''
namespace Drivables {
void Step(UInt8* root,bool enabled,float dt){WheelSurfacePresentation::Update(s_cur->fx,root,c,s_dynamics,{s_wheelMaterial,s_wheelSurface,tandemMaterial,s_tandemWheelSupport},{s_cur->motorcycleRearContact,s_cur->motorcycleRearContactValid},enabled,dt);}
void Reset(UInt8* root){WheelSurfacePresentation::Reset(s_cur->fx,root);}
//raw havok ids reach the gate, not 0x83a910 sound categories
void SurfaceChecks(){
 NiAVObject root;s_cur=&banks[0];*s_cur={};c=Config();c.mass=1500;c.wheelRadF=c.wheelRadR=34.5f;
 auto drive=[&](int material){
  *s_cur={};
  for(unsigned w=0;w<4;++w){auto& p=s_dynamics.patch[w];p=ContactPatch();p.supported=true;p.velocityLong=12;p.wheelOmega=40;p.slipRatio=.5f;p.normalLoad=3600;
   s_wheelMaterial[w]=material;s_wheelSurface[w]=SurfaceClass(material);}
  Step((UInt8*)&root,true,.016f);
 };
 drive(kHavokWater);for(int w=0;w<4;++w)assert(!s_cur->fx.tireDustWheel[w]&&!s_cur->fx.tireSmokeWheel[w]);
 drive(kHavokGrass);for(int w=0;w<4;++w)assert(s_cur->fx.tireDustWheel[w]&&!s_cur->fx.tireSmokeWheel[w]);
 drive(kHavokBrokenConcrete);for(int w=0;w<4;++w)assert(!s_cur->fx.tireDustWheel[w]&&s_cur->fx.tireSmokeWheel[w]);
 drive(-1);for(int w=0;w<4;++w)assert(!s_cur->fx.tireDustWheel[w]&&!s_cur->fx.tireSmokeWheel[w]);
}
}
'''
checks=r'''
namespace Drivables {
void Replay(){
 NiAVObject root;
 for(unsigned i=0;i<18000;++i){
  s_cur=&banks[i%3];if(i%97==0)*s_cur={};if(i%131==0)banks[(i+1)%3]=*s_cur;
  c.bicycle=i%3==0;c.motorcycle=i%7==0;c.tandemRear=i%5==0;c.mass=100+i%1000;c.wheelRadF=10+i%30;c.wheelRadR=20+i%25;
  s_dynamics.donut.active=i%11<7;s_dynamics.donut.blend=(i%10)*.1f;
  for(unsigned w=0;w<4;++w){auto& p=s_dynamics.patch[w];p.supported=(i+w)%4!=0;p.velocityLong=(int(i%60)-30)*.5f;p.wheelOmega=float(int(i%120)-60);p.slipRatio=(int(i%20)-10)*.1f;p.slipAngle=(int(i%15)-7)*.1f;p.normalLoad=float((i+w)%30)*200;
   s_wheelMaterial[w]=int((i+w)%11)-1;s_wheelSurface[w]=(i+w)%4;tandemMaterial[w]=int((i+w*3)%11)-1;s_tandemWheelSupport[w]=(i+w)%3*.3f;
   if(i%13==0)s_cur->fx.tireFxPulse[w]=.8f;
  }
  s_cur->motorcycleRearContact={float(i%10),2,3};s_cur->motorcycleRearContactValid=i%2;
  Step((UInt8*)&root,i%17!=0,i%3==0?.006f:i%3==1?.016f:.05f);
  if(i%43==0)Reset((UInt8*)&root);
  DIGEST
 }
 printf("%llu\n",(unsigned long long)hash);
}
}
int main(){
 Drivables::Replay();
#ifdef CURRENT_BUILD
 Drivables::SurfaceChecks();
#endif
}
'''
runtime=(ROOT/'drivables/WheelSurfaceRuntime.cpp').read_text()
start=runtime.index('\tUInt8 SurfaceClass(int material)');end=runtime.index('\n\t}',start)+3
prefix=prefix.replace('SURFACE_CLASS',runtime[start:end])
start=old.index('\tfloat Approach(');end=old.index('\n\t}',start)+3
prefix=prefix.replace('float Approach(float cur,float target,float rate,float dt){return cur+(target-cur)*(1-powf(.5f,rate*dt));}',old[start:end])
checks=checks.replace('DIGEST',''.join('digest(&s_cur->fx.'+f+',sizeof(s_cur->fx.'+f+'));' for f in fields))
for mode,flags in [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
    results=[]
    for name,code in [('baseline',baseline),('current',current+adapter)]:
        cpp=WORK/(name+'.cpp');exe=WORK/(name+'_'+mode);cpp.write_text(('#define CURRENT_BUILD\n' if name=='current' else '')+prefix+code+checks)
        subprocess.run(['g++','-std=c++17',*flags,'-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
        results.append(subprocess.check_output([str(exe)],text=True).strip())
    assert results[0]==results[1],results
    print(mode,'18000 frames: emitter calls, all histories, pulses, reset and bank copies match',results[0],flush=True)
    print(mode,'havok water and unresolved suppress, grass dusts, broken concrete smokes',flush=True)
