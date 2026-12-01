"""Run the production walker push hook as Win32 code against a model of the engine's callback."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
work = root / 'build/walker_push'
work.mkdir(parents=True, exist_ok=True)
source = (root / 'drivables/WalkerPush.cpp').read_text()
source = source[source.index('namespace Drivables::WalkerPush'):]
for constant, stand_in in (('constexpr UInt32 kCallbackSlot = 0x10C49AC;', 'const UInt32 kCallbackSlot = (UInt32)&slot;'),
                           ('constexpr UInt32 kMoveLimitMass = 0x11B0128;', 'const UInt32 kMoveLimitMass = (UInt32)&limit;')):
    assert source.count(constant) == 1, constant
    source = source.replace(constant, stand_in)
main = (root / 'main.cpp').read_text()
assert 'Drivables::WalkerPush::InitHooks();' in main and 'Drivables::WalkerPush::Report();' in main
keys = (root / 'drivables/ConfigKeys.cpp').read_text()
ini = (root / 'config/NewVegasDrivables.ini').read_text()
for key in ('fWalkerPushRate', 'fWalkerPushFullMass', 'fWalkerPushStopMass'):
    assert keys.count('"%s"' % key) == 2 and ini.count('\n%s=' % key) == 1, key
fixture = r'''
#include <windows.h>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
using UInt8=unsigned char;
using UInt32=unsigned;
static_assert(sizeof(void*)==4);
constexpr unsigned LAYER_CAMERAPICK=35;
struct hkpMotion { float bodyMassInv=0; };
struct hkpRigidBody { UInt8 layerType=0; hkpMotion motion; };
namespace Drivables {
 struct Config { float walkerPushRate=80,walkerPushFullMass=95,walkerPushStopMass=400; };
 Config s_cfgGlobal;
}
static unsigned writes=0,slot=0;
static float limit=95;
static void SafeWrite32(unsigned address,unsigned value) { *(unsigned*)address=value;++writes; }
static void Log(const char*,...) {}
#include "drivables/WalkerPushPolicy.h"
'''
tests = r'''
namespace W=Drivables::WalkerPush;
static unsigned originals=0,hullPushes=0;
static void *expectedListener,*expectedProxy;
static const W::Interaction* expectedEvent;
static W::Shove* expectedShove;
//0xC6F280 up to its bookkeeping
static void __fastcall Engine(void* listener,void*,void* proxy,const W::Interaction* event,W::Shove* shove) {
 assert(listener==expectedListener&&proxy==expectedProxy&&event==expectedEvent&&shove==expectedShove);
 ++originals;
 float inverse=event->body->motion.bodyMassInv,mass=inverse!=0?1.f/inverse:0;
 float* j=shove->impulse;
 float size=sqrtf(j[0]*j[0]+j[1]*j[1]+j[2]*j[2]);
 if(mass<=0||limit<=mass) { for(int i=0;i<4;++i)j[i]=0;return; }
 unsigned layer=event->body->layerType&0x7F;
 float gain=layer==6?0.f:layer==10?(limit*.5f>=mass?3.f:.1f):layer==14?.1f:2.f;
 if(size/mass>1000)gain*=1000/(size/mass);
 for(int i=0;i<4;++i)j[i]*=gain;
}
struct Outcome { float impulse[4]; };
static Outcome Push(unsigned layer,float mass,float dt,bool hooked=true) {
 hkpRigidBody body;body.layerType=static_cast<UInt8>(layer|0x80);body.motion.bodyMassInv=mass>0?1.f/mass:0;
 W::Interaction event{};event.dt=dt;event.body=&body;
 W::Shove shove{{3,4,0,0},{7,8,9,1}};
 int listener,proxy;
 expectedListener=&listener;expectedProxy=&proxy;expectedEvent=&event;expectedShove=&shove;
 if(hooked&&layer==LAYER_CAMERAPICK&&mass>0&&Drivables::s_cfgGlobal.walkerPushRate>0)++hullPushes;
 volatile W::Callback call=hooked?*reinterpret_cast<W::Callback*>(&slot):reinterpret_cast<W::Callback>(Engine);
 unsigned before,after,count=originals;
 __asm mov before,esp
 call(&listener,&proxy,&event,&shove);
 __asm mov after,esp
 assert(before==after&&originals==count+1);
 assert(shove.position[0]==7&&shove.position[1]==8&&shove.position[2]==9&&shove.position[3]==1);
 Outcome out;for(int i=0;i<4;++i)out.impulse[i]=shove.impulse[i];
 return out;
}
static float Size(const Outcome& o) { return sqrtf(o.impulse[0]*o.impulse[0]+o.impulse[1]*o.impulse[1]+o.impulse[2]*o.impulse[2]); }
static bool Same(const Outcome& a,const Outcome& b) { for(int i=0;i<4;++i)if(a.impulse[i]!=b.impulse[i])return false;return true; }
static bool Near(float a,float b) { return fabsf(a-b)<=1e-4f*(1+fabsf(b)); }
int main() {
 auto& tuning=Drivables::s_cfgGlobal;
 const float dt=1.f/60;
 slot=reinterpret_cast<unsigned>(Engine);
 W::InitHooks();
 assert(writes==1&&slot==reinterpret_cast<unsigned>(W::Interact)&&W::s_original==reinterpret_cast<W::Callback>(Engine));
 W::InitHooks();assert(writes==1);

 //every body that is no live hull keeps the engine's answer
 for(unsigned layer=0;layer<64;++layer) for(float mass: {0.f,5.f,30.f,47.f,48.f,94.f,95.f,110.f,1150.f}) {
  if(layer==LAYER_CAMERAPICK&&mass>0)continue;
  assert(Same(Push(layer,mass,dt),Push(layer,mass,dt,false)));
 }
 assert(!W::s_shoves.load());

 //the switch at zero hands live hulls back to the engine as well
 tuning.walkerPushRate=0;
 for(float mass: {5.f,30.f,94.f,95.f,110.f,1150.f}) assert(Same(Push(35,mass,dt),Push(35,mass,dt,false)));
 assert(Size(Push(35,94,dt))==10&&Size(Push(35,96,dt))==0&&!W::s_shoves.load());
 tuning.walkerPushRate=80;

 //a live hull takes a share of the engine's doubled shove that falls with its weight and never jumps
 float last=0;
 for(float mass=0.25f;mass<=600;mass+=0.25f) {
  Outcome out=Push(35,mass,dt);
  float share=80*dt/mass;if(share>1)share=1;
  float authority=mass<=95?1:mass>=400?0:(400-mass)/305;
  assert(Near(Size(out),10*share*authority));
  assert(Near(out.impulse[0]*4,out.impulse[1]*3)&&out.impulse[0]>=0&&out.impulse[2]==0);
  if(mass>0.25f) assert(Size(out)<=last+1e-5f);
  if(mass>=20) assert(last-Size(out)<0.02f);
  last=Size(out);
 }
 assert(Size(Push(35,1,dt))==10);
 float empty=Size(Push(35,30,dt)),ridden=Size(Push(35,110,dt)),below=Size(Push(35,94.75f,dt)),above=Size(Push(35,95,dt));
 assert(ridden>0&&ridden<empty*0.3f&&above>0&&below-above<0.01f);
 assert(Size(Push(35,400,dt))==0&&Size(Push(35,1150,dt))==0);

 //the push over a second does not depend on the frame rate
 float slow=Size(Push(35,110,1.f/30))*30,fast=Size(Push(35,110,1.f/120))*120;
 assert(Near(slow,fast)&&Near(slow,Size(Push(35,110,dt))*60));

 //the two masses move the fade, a reversed pair is a plain cut at the stop mass
 tuning.walkerPushFullMass=200;assert(Near(Size(Push(35,200,dt)),10*80*dt/200));
 tuning.walkerPushStopMass=150;assert(Near(Size(Push(35,149,dt)),10*80*dt/149)&&Size(Push(35,150,dt))==0);
 tuning.walkerPushFullMass=95;tuning.walkerPushStopMass=400;

 //no step, no push
 assert(Size(Push(35,30,0))==0&&Size(Push(35,30,-1))==0&&Size(Push(35,30,NAN))==0);
 assert(hullPushes>2400&&W::s_shoves.load()==hullPushes);
 puts("PASS walker push: Win32 ABI, engine answer off live hulls and at rate 0, share by weight continuous over 0.25 to 600 kg, frame rate, fade masses");
}
'''
(work / 'test.cpp').write_text(fixture + source + tests)
bridge = (root / 'tests/CollisionOwnerBridgeHarness.py').read_text()
project = bridge.split("project = '''", 1)[1].split("'''", 1)[0]
project = project.replace('\\\\', '\\').replace('<Optimization>MaxSpeed</Optimization>', '<Optimization>Disabled</Optimization><BasicRuntimeChecks>EnableFastChecks</BasicRuntimeChecks>')
project = project.replace('<LanguageStandard>', '<AdditionalIncludeDirectories>$(ProjectDir)..\\..\\</AdditionalIncludeDirectories><LanguageStandard>')
(work / 'test.vcxproj').write_text(project)
windows_project = subprocess.check_output(['wslpath', '-w', str(work / 'test.vcxproj')], text=True).strip()
subprocess.run(['/mnt/c/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/MSBuild.exe',
                windows_project, '-p:Configuration=Release', '-p:Platform=Win32', '-verbosity:minimal'], check=True)
subprocess.run([str(work / 'bin/test.exe')], check=True)
