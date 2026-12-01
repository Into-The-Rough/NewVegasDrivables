"""Check tap/hold input against the real gait caps and stored-key lifetime."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/MountGaitInput.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
baseline = subprocess.check_output(['git', 'show', '03544c86:drivables/MountGaitInput.cpp'], cwd=root, text=True)
baseline = '\n'.join(line for line in baseline.splitlines() if not line.startswith('#include'))
baseline = baseline.replace('namespace Drivables::MountGaitInput\n{', 'namespace Drivables::BaselineGaitInput\n{\n\tusing MountGaitInput::State;', 1)
def block(text, marker):
    a = text.index(marker); b = text.index('{', a) + 1; depth = 1
    while depth:
        depth += (text[b] == '{') - (text[b] == '}'); b += 1
    return text[a:b]
shape = 'namespace Drivables {\n' + block((root / 'drivables/PlayerDriveInput.cpp').read_text(), '\tfloat ShapePadAxis(') + '\n}\n'
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "drivables/Config.h"
#include "drivables/MountGaitInput.h"
#include "drivables/DriveActions.h"
#include "drivables/HorseGaitPolicy.h"
namespace Drivables { void Log(const char*,...){} }
'''
tests = r'''
int main(){
 using namespace Drivables;
 Config cfg;cfg.animSpeedBase=100;cfg.mountRunAnimSpeed=200;cfg.mountCanterAnimSpeed=300;
 cfg.mountGallopAnimSpeed=450;cfg.mountCanterThreshold=280;cfg.mountGallopThreshold=420;cfg.mountSprintThreshold=600;
 MountGaitInput::State state;DriveActions keys;keys.throttle=1;
 auto step=[&](float dt,bool rear=false,bool enabled=true){return MountGaitInput::Read(state,keys,cfg,enabled,false,false,rear,200,0.2f,dt);};
 assert(state.livingMountGait==2);float caps[4];HorseGaitPolicy::Caps(cfg,caps);
 assert(step(0.01f).cap==caps[2]);
 keys.boost=true;assert(!step(0.1f).sprint);keys.boost=false;
 assert(step(0.01f).cap==caps[3]&&state.livingMountGait==3);
 keys.reverse=1;auto down=step(0.1f);assert(state.livingMountGait==3&&down.reverse==0&&keys.reverse==0);
 keys.reverse=1;down=step(0.2f);assert(down.reverse==1&&state.livingMountGait==3);
 keys.reverse=0;step(0.01f);assert(state.livingMountGait==3);
 keys.reverse=1;down=step(0.1f);assert(state.livingMountGait==3&&down.reverse==0);
 keys.reverse=0;step(0.01f);assert(state.livingMountGait==2);
 keys.reverse=1;step(0.05f,true);keys.reverse=0;step(0.01f);assert(state.livingMountGait==2);
 keys.reverse=1;MountGaitInput::Read(state,keys,cfg,true,false,false,false,0,0.2f,0.1f);
 keys.reverse=0;step(0.01f);assert(state.livingMountGait==2);
 keys.boost=true;
 assert(step(0.3f).sprint);keys.boost=false;step(0.01f);assert(state.livingMountGait==2);
 keys.boost=true;step(0.01f,true);keys.boost=false;step(0.01f);assert(state.livingMountGait==2);
 keys.boost=true;auto disabled=step(0.01f,false,false);assert(disabled.sprint&&disabled.cap==0);
 auto saved=state;state={};assert(!state.livingMountBoostDown&&state.livingMountGait==2);
 state=saved;assert(state.livingMountBoostHeld==saved.livingMountBoostHeld);
 Config shipped;
 LivingMount::Params turn={708.75f,91.875f,183.75f,75,216.7685f,140,708.75f,620,336,260,84.375f,.8f,.5f,.65f,507.2f,420,
  shipped.mountTurnClipEnter,shipped.mountTurnClipExit};
 auto bends=[&](LivingMount::State& horse,float steerCommand){
  LivingMount::Input in={0,0,0,steerCommand,false,true};LivingMount::Output o{};
  for(int i=0;i<60;++i)o=LivingMount::Step(horse,turn,in,91.875f,.05f);
  return o.animationGroup==LivingMount::kRightGroup;};
 LivingMount::State keysHorse={100,0,false,false,false,0,0};
 assert(!bends(keysHorse,ShapePadAxis(.66f))&&bends(keysHorse,ShapePadAxis(.68f)));
 assert(bends(keysHorse,ShapePadAxis(.53f))&&!bends(keysHorse,ShapePadAxis(.50f)));
 auto look=[](float stick){return LivingMount::ViewSteer(0,0,1,ShapePadAxis(stick),35);};
 LivingMount::State viewHorse={100,0,false,false,false,0,0};
 assert(!bends(viewHorse,look(.52f))&&bends(viewHorse,look(.54f)));
 assert(bends(viewHorse,look(.42f))&&!bends(viewHorse,look(.41f)));
 puts("mount gait input: tap-up, back tap steps down on release, a held rein keeps the gait, sprint release, rear chord, disabled ladder and reset/copy PASS");
 state={};state.livingMountGait=2;
 DriveActions pad;pad.brake=1;
 auto ride=[&](float dt,float speed=300){return MountGaitInput::Read(state,pad,cfg,true,false,false,false,speed,0,dt);};
 auto tap=ride(.05f);assert(state.livingMountGait==2&&tap.brake==0&&pad.brake==0);
 pad.brake=1;tap=ride(.1f);assert(state.livingMountGait==2&&tap.brake==0);
 pad.brake=1;auto held=ride(.2f);assert(state.livingMountGait==2&&held.brake==1);
 pad.brake=0;pad.reverse=1;held=ride(.05f,60);assert(state.livingMountGait==2&&held.reverse==1);
 pad.reverse=0;auto released=ride(.05f);assert(released.cap==caps[2]&&released.brake==0&&state.livingMountGait==2);
 pad.brake=1;tap=ride(.05f);assert(state.livingMountGait==2&&tap.cap==caps[2]&&tap.brake==0);
 pad.brake=0;released=ride(.05f);assert(state.livingMountGait==1&&released.cap==caps[1]);
 pad.brake=1;ride(.05f);pad.brake=0;released=ride(.05f);assert(state.livingMountGait==0&&released.cap==caps[0]);
 state.livingMountGait=2;pad.brake=.4f;held=ride(.05f);assert(state.livingMountGait==2&&held.brake==.4f);
 pad.brake=0;ride(.05f);
 state.livingMountGait=2;pad.throttle=1;pad.brake=1;held=ride(.05f);
 assert(state.livingMountGait==2&&held.brake==1);pad={};ride(.05f);
 puts("pad gait input: a brake tap steps down on release at speed, a hold brakes and keeps the gait, brake to reverse is one press PASS");
 //the pre-change ladder stepped down on the press, a back press now steps down on a tap's
 //release and never on a hold. boost stays off while back is held so each step is attributable
 MountGaitInput::State now,before;unsigned seed=12345,taps=0,holds=0;
 for(unsigned f=0;f<40000;++f){
  seed=seed*1103515245u+12345u;unsigned r=seed>>8;
  bool fwd=r&1,back=r&2,boost=r&4,hand=(r&56)==0,rear=(r&448)==0,enabled=(r&3584)!=0;
  if(back&&!fwd)boost=false;
  bool stepping=now.livingMountBackStep;
  DriveActions a;a.handbrake=hand?1.f:0;a.boost=boost;
  if(fwd&&back){a.throttle=1;a.brake=1;}else if(fwd)a.throttle=1;else if(back)a.reverse=1;
  DriveActions b=a;float speed=float((r>>12)%700),dt=float((r>>22)%9)*.02f;
  auto x=MountGaitInput::Read(now,a,cfg,enabled,f%97==0,f%89==0,rear,speed,.3f,dt);
  auto y=BaselineGaitInput::Read(before,b,cfg,enabled,f%97==0,f%89==0,rear,speed,.3f,dt);
  assert(x.forward==y.forward&&x.reverse==y.reverse&&x.brake==y.brake&&x.steer==y.steer&&x.sprint==y.sprint
   &&x.coast==y.coast&&x.sweepYaw==y.sweepYaw&&x.cap==(y.cap==0?0:caps[now.livingMountGait]));
  assert(a.throttle==b.throttle&&a.brake==b.brake&&a.reverse==b.reverse&&a.handbrake==b.handbrake&&a.boost==b.boost);
  assert(now.livingMountBoostDown==before.livingMountBoostDown
   &&now.livingMountBackDown==before.livingMountBackDown&&now.livingMountBoostHeld==before.livingMountBoostHeld
   &&now.livingMountBackHeld==before.livingMountBackHeld);
  if(now.livingMountBackStep)assert(now.livingMountGait==before.livingMountGait+1);
  else if(now.livingMountGait!=before.livingMountGait){
   assert(now.livingMountGait==before.livingMountGait+1);before.livingMountGait=now.livingMountGait;++holds;
  }
  else if(stepping&&!now.livingMountBackDown)++taps;
 }
 assert(taps>500&&holds>500);
 printf("keyboard gait input: 40000 random frames match the pre-change ladder bit for bit apart from the back step, %u taps step down on release, %u holds keep the gait PASS\n",taps,holds);
 puts("pad stick bend: keys steering 67 to 52 percent, view steering at full throttle 53 to 42 percent PASS");
 state={};state.livingMountGait=2;keys={};keys.throttle=1;cfg.mountSwimSprint=true;
 auto swim=[&](bool water,float dt=.05f,bool mounting=false,bool patting=false){
  return MountGaitInput::Read(state,keys,cfg,true,mounting,patting,false,120,.2f,dt,water);};
 keys.boost=true;assert(swim(true).sprint&&state.livingMountGait==2);
 keys.boost=false;assert(!swim(true).sprint&&state.livingMountGait==2);
 keys.reverse=1;auto waterBack=swim(true);
 assert(waterBack.reverse==1&&keys.reverse==1&&state.livingMountGait==2);
 keys.reverse=0;keys.boost=true;assert(swim(true).sprint);
 assert(swim(false).sprint&&state.livingMountGait==2);
 keys.boost=false;swim(false);assert(state.livingMountGait==2);
 keys.boost=true;swim(false,.05f);keys.boost=false;swim(false);
 assert(state.livingMountGait==3);
 keys.boost=true;swim(true);keys.boost=false;swim(false);
 assert(state.livingMountGait==3);
 keys.throttle=0;keys.brake=1;swim(true);swim(false);
 assert(state.livingMountGait==3);
 keys={};keys.throttle=1;keys.boost=true;
 assert(!swim(true,.05f,true).sprint&&!swim(true,.05f,false,true).sprint);
 cfg.mountSwimSprint=false;assert(!swim(true).sprint);
 puts("swim input: held boost and back cross shores without phantom land-gait taps; water boost gates PASS");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'gait.cpp'
    cpp.write_text(fixture + shape + source + baseline + tests)
    exe = Path(folder) / 'gait'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
