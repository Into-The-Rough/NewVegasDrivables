"""Replay the actual movement hook through its native Move input boundary."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import subprocess

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--before', action='store_true')
args = parser.parse_args()
source = subprocess.check_output(['git', 'show', 'fbeef220:Drivables.cpp'], cwd=ROOT, text=True) if args.before else (ROOT / 'Drivables.cpp').read_text()
start = source.rindex('static bhkCharacterController* __fastcall CreatureMoveHook(')
end = source.index('\t\tHoverGlide::State* glide', start)
production = source[start:end] + '\n return s_originalCreatureMove(actor,dt,delta,flags);\n}\n'
sdk = (ROOT / 'internal/havok.h').read_text()
start = sdk.index('enum StateType', sdk.index('class hkpCharacterState :'))
end = sdk.index('};', start) + 2
states = sdk[start:end]
fixture = r'''
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <limits>
#include <initializer_list>
#define __fastcall
using UInt32=unsigned;using UInt8=unsigned char;
struct NiVector3 {float x=0,y=0,z=0;};
struct hkpCharacterState {STATES};
struct hkpCharacterProxy {NiVector3 velocity;};
struct bhkCharacterController {struct {unsigned hkState=0;}chrContext;NiVector3 velocity,throwbackVelocity;float throwbackTimer=0;void* refObject=nullptr;};
struct Actor {unsigned refID=1;void* baseForm=this;NiVector3 rotation;bhkCharacterController* controller=nullptr;};
struct Config {bool livingMount=true,hopper=false;float mountSwimSpeed=120;};
struct VehicleSessionState {Config cfg;bool flightAuthority=false;}s_playerSession,ai,car,*s_cur=&s_playerSession,*selected=&s_playerSession;
#define s_cfg (s_cur->cfg)
float s_moveWX=0,s_moveWY=120,s_hopperLaunchMS=0,s_landCaptureTime=0;
constexpr UInt32 kRetAddr_EngineMoveCall=42;
UInt32 caller=kRetAddr_EngineMoveCall,originals=0;
bool registered=false,coasting=false,parked=false;
NiVector3 received;
UInt32 receivedFlags=0;
UInt32 _ReturnAddress(){return caller;}
VehicleSessionState* SessionForVehicle(UInt32){return selected;}
struct BankScope {VehicleSessionState* previous;BankScope(VehicleSessionState* next):previous(s_cur){s_cur=next;}~BankScope(){s_cur=previous;}};
bool IsRegisteredVehicleBase(void*){return registered;}
bool IsRegisteredVehicleActor(Actor*){return registered;}
void RecordLiveVehicle(unsigned){}
void HkBisectSample(const char*,Actor*){}
UInt8* GetCharCtrl(Actor* actor){return (UInt8*)actor->controller;}
bool BeginHopperLaunch(Actor*,bhkCharacterController*){return false;}
void LimitLandingDescent(UInt8*){}
bool IsUnoccupiedCoasting(unsigned){return coasting;}
bool ParkedFrozenContains(unsigned){return parked;}
void FreezeAllSequences(Actor*){}
void ResetFallTime(Actor*,UInt8*){}
bhkCharacterController* s_originalCreatureMove(Actor* actor,float,NiVector3* delta,UInt32 flags){++originals;received=*delta;receivedFlags=flags;return actor->controller;}
namespace VehicleHooks {
bhkCharacterController* Move(Actor* actor,float dt,NiVector3* delta,UInt32 flags){return s_originalCreatureMove(actor,dt,delta,flags);}
}
namespace NativeTravellerFollow {bool Active(unsigned){return false;}bool Moving(unsigned){return false;}}
namespace HorseLead {bool ApplyMove(Actor*,float,NiVector3*){return false;}}
namespace CowboyLasso {bool ApplyHorseMove(Actor*,float,NiVector3*){return false;}}
'''.replace('STATES', states)
if not args.before:
    motion = (ROOT / 'drivables/MountMotion.cpp').read_text()
    fixture += r"""
float s_heading = 0;
unsigned repairs = 0;
void Log(const char*, ...) {}
void SetAngleZ(Actor* actor, float x, float y, float z)
{
 ++repairs;
 actor->rotation = {x,y,z};
}
"""
    if 'void RepairAiRotation(' in motion:
        a = motion.index('void RepairAiRotation(')
        b = motion.index('\n\t}', a) + 3
        fixture += 'namespace MountMotion {\n' + motion[a:b] + '\n}\n'
checks = r'''
void Move(Actor& horse,float dt){originals=0;NiVector3 delta{7,8,9};auto* got=CreatureMoveHook(&horse,nullptr,dt,&delta,0x1234);assert(got==horse.controller&&originals==1&&receivedFlags==0x1234&&s_cur==&s_playerSession);}
int main(){
 bhkCharacterController cc;Actor horse;horse.controller=&cc;
 for(unsigned state=0;state<=6;++state)for(float speed:{0.f,120.f})for(float heading:{0.f,1.5707963f,-2.2f}){
  cc.chrContext.hkState=state;s_moveWY=speed;horse.rotation.z=heading;
  Move(horse,.016f);
  assert(std::fabs(received.x+speed*std::sin(heading)*.016f)<.0001f);
  assert(std::fabs(received.y-speed*std::cos(heading)*.016f)<.0001f);
  assert(std::fabs(received.z-(state==hkpCharacterState::kState_Swimming?1.92f:0))<.0001f);
 }
 cc.chrContext.hkState=hkpCharacterState::kState_Swimming;
 for(unsigned hz:{30,60,144}){float rise=0;for(unsigned i=0;i<hz;++i){Move(horse,1.f/hz);rise+=received.z;}assert(std::fabs(rise-120)<.001f);}
 Move(horse,.5f);assert(received.z==60);
 for(float dt:{0.f,-.1f,.501f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){Move(horse,dt);assert(received.z==0);}
 for(float speed:{0.f,-1.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){s_cfg.mountSwimSpeed=speed;Move(horse,.016f);assert(received.z==0);}
 s_cfg.mountSwimSpeed=120;
 horse.controller=nullptr;Move(horse,.016f);assert(received.z==0);horse.controller=&cc;
 selected=&ai;Move(horse,.016f);assert(received.z==0);
#ifndef BEFORE
 s_heading=1.25f;
 s_moveWX=0; s_moveWY=120;
 for(float bad:{NAN,INFINITY,-INFINITY,FLT_MAX}) {
  unsigned start=repairs;
  horse.rotation={0,0,bad};Move(horse,.016f);
  assert(repairs==start+1&&horse.rotation.z==s_heading);
  assert(std::fabs(received.x+120*std::sin(s_heading)*.016f)<.0001f);
  assert(std::fabs(received.y-120*std::cos(s_heading)*.016f)<.0001f);
  horse.rotation={bad,bad,.75f};Move(horse,.016f);
  assert(repairs==start+2&&horse.rotation.x==0&&horse.rotation.y==0&&horse.rotation.z==.75f);
  Move(horse,.016f);assert(repairs==start+2);
 }
 s_heading=NAN;horse.rotation.z=INFINITY;Move(horse,.016f);
 assert(horse.rotation.z==0&&std::isfinite(received.x)&&std::isfinite(received.y));
 unsigned count=repairs;
 horse.rotation.x=NAN;selected=&s_playerSession;Move(horse,.016f);
 car.cfg.livingMount=false;selected=&car;Move(horse,.016f);
 caller=0;selected=&ai;Move(horse,.016f);caller=kRetAddr_EngineMoveCall;
 assert(repairs==count&&std::isnan(horse.rotation.x));
 horse.rotation={};
#endif
 car.cfg.livingMount=false;selected=&car;Move(horse,.016f);assert(received.z==0);
 selected=&s_playerSession;s_cfg.livingMount=false;Move(horse,.016f);assert(received.z==0);s_cfg.livingMount=true;
 caller=0;Move(horse,.016f);assert(received.x==7&&received.y==8&&received.z==9);
 caller=kRetAddr_EngineMoveCall;selected=nullptr;Move(horse,.016f);assert(received.z==9);
 registered=true;parked=false;Move(horse,.016f);assert(received.z==9);
 parked=true;Move(horse,.016f);assert(received.x==0&&received.y==0&&received.z==0);
 puts("horse swim: native vertical intent, idle/forward, headings, 30/60/144 Hz, invalid inputs, exact ownership and foreign/vehicle/parked isolation passed");
}
'''
with TemporaryDirectory(prefix='horse-swim-move-') as temp:
    temp = Path(temp)
    cpp = temp / 'test.cpp'
    cpp.write_text(('#define BEFORE\n' if args.before else '') + fixture + production + checks)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']]:
        exe = temp / 'test'
        subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
