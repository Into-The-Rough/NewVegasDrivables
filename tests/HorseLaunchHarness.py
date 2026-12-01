"""Check the production launch adapter against the native character length contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'Drivables.cpp').read_text()
start = source.index('static bool BeginHopperLaunch(')
end = source.index('\n\t//on-load discovery', start)
launch = source[start:end]
owned = 'ControllerSupport::BeginLaunch(' in launch
if owned:
 native=(root/'drivables/ControllerSupport.cpp').read_text()
 start=native.index('bool BeginLaunch(');end=native.index('{',start)+1;depth=1
 while depth:depth+=(native[end]=='{')-(native[end]=='}');end+=1
 launch='namespace Drivables::ControllerSupport{'+native[start:end]+'}\n'+launch
fixture = r'''
#include "dynamics/HopperDynamics.h"
#include "dynamics/HavokBody.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using UInt32=unsigned;
namespace hkpCharacterState { enum { kState_OnGround=0 }; }
struct bhkCharacterController { struct { unsigned hkState=0; } chrContext; unsigned wantState=11; float jumpHeight=0; } controller;
struct Actor { bool available=true,accept=true; unsigned jumps=0,refID=7;
 void Jump(){++jumps;if(accept)controller.wantState=1;}
};
void* GetCharCtrl(Actor* actor){return actor->available?&controller:nullptr;}
struct { bool livingMount=true,dynamicsTrace=false;const char* sndJump=""; } s_cfg;
float s_hopperLaunchMS=5;
unsigned conversions=0,consumes=0;
//native 0x4a3e90 multiplies by 1/(69.99125671386719/10).
constexpr float nativeScale=1.0f/(69.99125671386719f/10.0f);
template<class T> T CdeclCall(unsigned address,float length){assert(address==0x4A3E90);++conversions;return length*nativeScale;}
template<class T> void ThisCall(unsigned address,bhkCharacterController* cc){assert(address==0xC6CBA0);++consumes;cc->chrContext.hkState=cc->wantState;cc->wantState=11;}
void Log(const char*,...){}
void PlayAttachedVehicleSound(const char*,float){}
namespace Drivables {
 namespace RideContinuation {
  struct Token {};struct PlayerToken {};
  Token Capture(Actor*){return {};}PlayerToken CapturePlayer(Actor*){return {};}
  bool Current(Token){return true;}bool CurrentPlayer(PlayerToken){return true;}
 }
 namespace HorseTravel {
  uint32_t CurrentGeneration(){return 1;}
  bool CurrentBinding(uint32_t id,uint32_t generation){return id==7&&generation==1;}
 }
 namespace HorseImpactAudio {void Launch(uint32_t id,uint32_t generation){assert(id==7&&generation==1);}}
}
LAUNCH
int main(){
 Actor actor;
 for(float velocity:{4.5f,5.f,6.f}) {
  controller={};s_hopperLaunchMS=velocity;s_cfg.livingMount=true;
  assert(BeginHopperLaunch(&actor,&controller));
  float gameHeight=controller.jumpHeight/nativeScale;
  float metres=gameHeight/70;
  assert(std::fabs(metres-velocity*velocity/(2*9.81f))<.00001f);
  assert(s_hopperLaunchMS==0 && controller.chrContext.hkState==1);
 }
 assert(conversions==3 && consumes==3);
 controller={};s_hopperLaunchMS=5;s_cfg.livingMount=false;
 assert(BeginHopperLaunch(&actor,&controller));
 assert(conversions==3);
 assert(std::fabs(controller.jumpHeight-HopperDynamics::JumpHeight(5)*70*.0699219f)<.00001f);
 controller={};controller.chrContext.hkState=2;s_hopperLaunchMS=5;
 assert(!BeginHopperLaunch(&actor,&controller) && s_hopperLaunchMS==5 && consumes==4);
 controller={};actor.accept=false;
 assert(!BeginHopperLaunch(&actor,&controller) && consumes==4);
 assert(!BeginHopperLaunch(nullptr,&controller));
 std::puts("horse launch: configured height in native units, non-horse compatibility and native ground/request gates passed");
}
'''.replace('LAUNCH', launch)
if owned:
 fixture=fixture.replace('using UInt32=unsigned;', '')
 fixture=fixture.replace('struct { bool livingMount=true,dynamicsTrace=false;const char* sndJump=""; } s_cfg;',
  '#include "drivables/ControllerSupport.h"\nusing namespace Drivables; Config s_cfg;')
 fixture=fixture.replace('float s_hopperLaunchMS=5;',
  'struct {ControllerSupport::State controllerSupport;} bank; auto* s_cur=&bank; auto& s_playerSession=bank;\n#define s_hopperLaunchMS (bank.controllerSupport.launchMS)')
with TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / 'launch.cpp').write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie', '-I', str(root), str(path / 'launch.cpp'), '-o', str(path / 'launch')], check=True)
    subprocess.run([str(path / 'launch')], check=True)
