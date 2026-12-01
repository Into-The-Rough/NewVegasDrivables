"""Exercise the extracted coordinator with real jump policy and clip-owner doubles."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/MountJump.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using UInt32=unsigned;
#include "drivables/MountJump.h"
#include "dynamics/HopperDynamics.h"
#include "drivables/SessionLimits.h"
namespace HorseMount {
 bool ready=false,active=false,due=false;
 std::vector<int> calls;
 bool CanPairJump(){calls.push_back(1);return ready;}
 bool JumpActionActive(){calls.push_back(2);return active;}
 bool TakeJumpLaunch(){calls.push_back(3);bool result=due;due=false;return result;}
 bool AiCanPairJump(unsigned i){assert(i<8);return CanPairJump();}
 bool AiJumpActionActive(unsigned i){assert(i<8);return JumpActionActive();}
 bool AiTakeJumpLaunch(unsigned i){assert(i<8);return TakeJumpLaunch();}
}
namespace Drivables {
 unsigned sounds=0;
 void PlayAttachedVehicleSound(const char*,float v){assert(v==1);++sounds;}
 void Log(const char*,...){}
}
'''
tests = r'''
int main(){
 using namespace Drivables;using namespace MountJump;
 for(bool ai:{false,true}) {
  for(bool paired:{false,true}) {
   State s;float velocity=0,grace=0;Launch launch{velocity,grace};
   Input in{true,true,false,true,false,true,7,0};
   HorseMount::ready=paired;HorseMount::active=false;HorseMount::due=false;
   unsigned previous=sounds;
   auto step=[&](){return ai?Ai(s,launch,in,2,42,0,0.016f):Player(s,launch,in,0.016f);};
   auto f=step();
   assert(f.output.request&&f.pairedTakeoff==paired);
   assert(s.livingMountJumping==!paired&&sounds==previous+!paired);
   if(paired){
    assert(velocity==0);HorseMount::active=true;HorseMount::due=true;
    if(ai)AiLaunch(launch,true,7,2);else PlayerLaunch(launch,true,7);
    assert(velocity==7&&sounds==previous+1&&!HorseMount::due);
    in.key=false;in.onGround=false;in.inAir=true;step();
    HorseMount::active=false;f=step();
    assert(s.livingMountJumping&&s.livingMountSawAirborne&&f.output.present);
   } else {
    assert(velocity==7&&grace>0);
    in.key=false;in.onGround=false;in.inAir=true;
    for(unsigned i=0;i<30;++i)step();
   }
   in.inAir=false;in.onGround=true;
   for(unsigned i=0;i<120;++i)step();
   assert(!s.livingMountJumping&&velocity==0);
  }
 }
 State s;float velocity=0,grace=0;Launch launch{velocity,grace};
 Input in{true,true,false,true,false,false,6,1};
 HorseMount::ready=false;HorseMount::active=false;
 assert(!Player(s,launch,in,0.016f).output.request);
 assert(s.livingMountJumpBuffered>0);
 in.key=false;in.fallCooldown=0;
 assert(Player(s,launch,in,0.016f).output.request);
 s={};s.livingMountJumpBuffered=0.2f;in.enabled=false;
 Player(s,launch,in,0.016f);assert(s.livingMountJumpBuffered==0);
 for(float dt:{1/30.0f,1/60.0f,1/144.0f}){
  s={};velocity=grace=0;in={false,true,true,true,false,false,6,0};
  for(unsigned i=0;i<60;++i){
   assert(!Player(s,launch,in,dt).output.request);
   assert(s.livingMountJumpBuffered==0&&s.livingMountJumpKeyDown);
  }
  in.enabled=true;in.actionLocked=false;
  assert(!Player(s,launch,in,dt).output.request&&velocity==0);
  in.key=false;Player(s,launch,in,dt);
  in.key=true;assert(Player(s,launch,in,dt).output.request&&velocity==6);
 }
 HorseMount::calls.clear();HorseMount::due=true;
 AiLaunch(launch,true,6,kMaxAiSessions);assert(HorseMount::calls.empty()&&HorseMount::due);
 puts("mount jump: slow/paired launch, player/AI handoff, touchdown, cooldown buffer, input disable and invalid bank PASS");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'jump.cpp'
    cpp.write_text(fixture + source + tests)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']]:
        exe = Path(folder) / 'jump'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
