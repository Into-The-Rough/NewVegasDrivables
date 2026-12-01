"""Exercise the actual containment adapter against a motion setter and audio/reset fakes."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root=Path(__file__).resolve().parents[1]
source=(root/'drivables/HordeBoundary.cpp').read_text()
source=source[:source.index('\n\tvoid Draw(')]+'\n}\n'
source='\n'.join(l for l in source.splitlines() if not l.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include "drivables/HordeBoundaryPolicy.h"
#include "drivables/HordeBoundary.h"
struct NiVector3{float x,y,z;};
struct alignas(16) hkVector4{float x,y,z,w;};
struct Motion{hkVector4 linVelocity{},angVelocity{};unsigned writes=0;void SetLinearVelocity(hkVector4* p){assert((reinterpret_cast<size_t>(p)&15)==0);++writes;linVelocity=*p;}};
class hkpRigidBody{public:Motion motion;};
using SRWLOCK=int;
#define SRWLOCK_INIT 0
void AcquireSRWLockExclusive(SRWLOCK* p){assert(!*p);*p=1;}
void ReleaseSRWLockExclusive(SRWLOCK* p){assert(*p);*p=0;}
namespace Drivables{
constexpr float kHavokPerGameVel=.0699219f;
unsigned sounds=0;std::function<void()> callback;
void Log(const char*,...){}
void PlayOneShotVol(const char*,float){++sounds;if(callback)callback();}
}
'''
tests=r'''
using namespace Drivables;
using namespace Drivables::HordeBoundary;
using namespace Drivables::HordeBoundaryPolicy;
bool Close(float a,float b){return std::abs(a-b)<.002f;}
int main(){
 State state;auto result=Step(state,kCentreX,kCentreY,30,7,.016f);assert(!result.changed&&!result.warning);
 result=Step(state,kCentreX+kRadius,kCentreY,30,7,.016f);assert(result.hit&&result.changed&&Close(result.vx,-3)&&Close(result.vy,7));
 result=Step(state,kCentreX+kRadius-1,kCentreY,30,7,.016f);assert(!result.hit&&!result.changed&&state.repelling);
 assert(result.vx==30&&result.vy==7);
 //the logged tree position was inside the release band; it must receive no further push.
 result=Step(state,-41173,-100095,.42f,.26f,.016f);assert(!result.changed&&state.repelling);
 result=Step(state,kCentreX+kRadius+1,kCentreY,30,7,.016f);assert(result.changed&&!result.hit&&result.vx>=-3.01f);
 result=Step(state,kCentreX+kRadius-kRelease-1,kCentreY,30,7,.016f);assert(!state.repelling&&!result.changed);
 state={};result=Step(state,kCentreX+kRadius,kCentreY,-40,7,.016f);assert(!result.changed&&result.hit&&result.vx==-40);
 state={};result=Step(state,kCentreX,kCentreY+kRadius,7,30,.016f);assert(result.changed&&Close(result.vx,7)&&result.vy<0);
 result=Step(state,kCentreX,kCentreY+kRadius,7,30,-1);assert(!result.changed);
 assert(Inside(kCentreX,kCentreY)&&!Inside(NAN,0));
 //full throttle reapplied every frame cannot escape; repeat across supported frame rates.
 for(float hz:{20.f,30.f,60.f,144.f}){
  state={};float x=kCentreX+kRadius-100,y=kCentreY,vx=60,vy=0,maxX=x;
  for(int i=0;i<int(hz*8);++i){vx+=40/hz;auto a=Step(state,x,y,vx,vy,1/hz);vx=a.vx;vy=a.vy;x+=vx*70/hz;y+=vy*70/hz;maxX=std::max(maxX,x);}
  assert(maxX<kCentreX+kRadius+250);
 }
 hkpRigidBody body;float units=kHavokPerGameVel*70*2;
 body.motion.linVelocity={30*units,7*units,-9*units,0};body.motion.angVelocity={1,2,3,0};
 NiVector3 edge{kCentreX+kRadius,kCentreY,6872};
 assert(!Apply(123,&body,edge,2,.016f));Begin(123);assert(!Apply(123,&body,edge,2,.016f));
 Update(true);assert(!Apply(124,&body,edge,2,.016f));assert(!Apply(123,nullptr,edge,2,.016f));assert(!Apply(123,&body,edge,0,.016f));
 assert(Apply(123,&body,edge,2,.016f));assert(body.motion.writes==1);
 assert(Close(body.motion.linVelocity.y,7*units)&&Close(body.motion.linVelocity.z,-9*units));assert(body.motion.angVelocity.x==1&&body.motion.angVelocity.y==2&&body.motion.angVelocity.z==3);
 assert(sounds==0);Update(true);assert(sounds==1);Update(true);assert(sounds==1);
 Update(false);assert(!Apply(123,&body,edge,2,.016f)&&s_view.warning==0);
 assert(AllowsSpawn(kCentreX,kCentreY)&&!AllowsSpawn(edge.x,edge.y));
 assert(AllowsSpawn(kCentreX+kRadius-500,kCentreY)&&!AllowsSpawn(kCentreX+kRadius-500,kCentreY,true));
 Begin(123);Update(true);body.motion.linVelocity={30*units,0,0,0};Apply(123,&body,edge,2,.016f);
 callback=[](){assert(!s_lock);Reset();Update(true);};Update(true);callback={};assert(!s_vehicle&&!s_enabled&&s_view.warning==0);
 assert(AllowsSpawn(edge.x,edge.y));
 puts("horde boundary: radial push, tangent/vertical/angular preservation, throttle at 20/30/60/144Hz, ownership, pause, sound, reset/reentry and spawn inset passed");
}
'''
with TemporaryDirectory() as tmp:
 p=Path(tmp)/'boundary.cpp';p.write_text(fixture+source+tests);exe=Path(tmp)/'boundary'
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I',str(root),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
