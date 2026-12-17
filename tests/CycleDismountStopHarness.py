"""Queue ordinary bicycle exits until the existing brakes bring the ride to rest."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
path = ROOT / 'tests/CycleTransitionHarness.py'
context = {'__file__': str(path)}
exec(compile(path.read_text().split("tests = r'''")[0], str(path), 'exec'), context)
fixture = context['fixture']
production = context['production']
source = (ROOT / 'Drivables.cpp').read_text()
start = source.index('if (s_cur == &s_playerSession && CycleAnim::DismountBraking())')
end, depth = source.index('{', start) + 1, 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
control = source[start:end]
assert source.index('Racing::RiderControls(veh->refID') < start < source.index('float throttle = s_actions.throttle - s_actions.reverse;')
actions = (ROOT / 'drivables/DriveActions.h').read_text().split('namespace Drivables', 1)[1]
fixture = fixture.replace('namespace CycleAnim {using namespace CyclePolicy;',
                          'namespace Drivables' + actions + '\nnamespace CycleAnim {using namespace CyclePolicy;')
globals = '\nstatic TESIdleForm* s_forms[kEntryCount];static unsigned s_serial=0;static Rider s_player;\n'
globals += 'static bool s_built=true,s_buildOk=true;void BuildForms(TESIdleForm*){}\n'
tests = r'''
}
using namespace Drivables;
struct Session{} s_playerSession,other;Session* s_cur=&s_playerSession;DriveActions s_actions;
void Controls(){
''' + control + r'''
}
int main(){
 using namespace CycleAnim;using namespace CyclePolicy;
 TESIdleForm forms[kEntryCount],foreign;
 for(unsigned i=0;i<kEntryCount;++i){s_forms[i]=&forms[i];forms[i].refID=i+1;forms[i].anim.nifPath.m_data=kEntries[i].path;}
 AnimData data;BaseProcess process;process.data=&data;player.baseProcess=&process;data.actor=&player;
 AnimIdle idle,queued;BSAnimGroupSequence sequence;data.animSequence[7]=&sequence;idle.agSequence=&sequence;
 auto reset=[&](){
  End(s_player,&player);data.idleAnim=data.queuedIdleAnim=nullptr;data.plays=0;data.nSceneRoot=&data;
  Begin(&player,&forms[0],false);Update(s_player,&player,Signals{},.02f);
  data.idleAnim=&idle;idle.idleForm=data.request;sequence.state=NiControllerSequence::kState_Animating;
  sequence.lastScaledTime=0;Update(s_player,&player,Signals{},.02f);assert(s_player.seenActive);
 };
 for(float hz:{30.f,60.f,144.f})for(float speed:{.0f,.97f,1.83f,-1.83f,5.9f}){
  reset();unsigned before=data.plays;assert(BeginDismount(&player,speed)>0&&DismountBraking());
  bool moving=std::fabs(speed)>.2f;
  assert(data.plays==before+(moving?0:1));
  float elapsed=0;
  while(s_player.transition.stopping){
   s_actions={};s_actions.throttle=1;s_actions.reverse=1;s_actions.boost=true;s_actions.jump=true;s_actions.steer=1;
   Controls();assert(s_actions.brake==1&&!s_actions.throttle&&!s_actions.reverse&&!s_actions.boost&&!s_actions.jump&&!s_actions.steer);
   float sign=speed<0?-1.f:1.f;speed=sign*std::fmax(0.f,std::fabs(speed)-3.5f/hz);
   Signals in;in.speedMS=speed;in.brake=true;in.pedalling=false;
   sequence.lastScaledTime+=1/hz;Update(s_player,&player,in,1/hz);elapsed+=1/hz;
   assert(!s_player.transition.done&&elapsed<2);
   if(std::fabs(speed)>.2f)assert(data.plays==before&&TransitionActive());
  }
  assert(data.plays==before+1&&s_player.machine.state==kSDismount&&s_player.transition.time==0);
  idle.idleForm=data.request;
  for(float t=0;t<1.69f;t+=1/hz){sequence.lastScaledTime=t;Update(s_player,&player,Signals{},1/hz);assert(DismountBraking()&&data.plays==before+1);}
  sequence.lastScaledTime=1.7f;Update(s_player,&player,Signals{},1/hz);assert(!DismountBraking()&&!TransitionActive());
  s_actions={};s_actions.throttle=1;Controls();assert(s_actions.throttle==1&&s_actions.brake==0);
 }
 reset();unsigned before=data.plays;assert(BeginDismount(&player,1.83f)>0);
 s_cur=&other;s_actions={};s_actions.throttle=1;Controls();assert(s_actions.throttle==1&&!s_actions.brake);s_cur=&s_playerSession;
 queued.idleForm=&foreign;data.queuedIdleAnim=&queued;Update(s_player,&player,Signals{},.02f);
 assert(!TransitionActive()&&!DismountBraking()&&data.queuedIdleAnim==&queued&&data.plays==before);
 data.queuedIdleAnim=nullptr;reset();before=data.plays;assert(BeginDismount(&player,1)>0);
 callback=[](){End(s_player,&player);};Update(s_player,&player,Signals{},.02f);
 assert(!s_player.active&&!DismountBraking()&&data.plays==before+1);
 reset();before=data.plays;assert(BeginDismount(&player,1)>0);Signals stuck;stuck.speedMS=1;
 for(unsigned i=0;i<26;++i)Update(s_player,&player,stuck,.1f);
 assert(!TransitionActive()&&!DismountBraking()&&data.plays==before);
 reset();s_player.seenActive=false;data.idleAnim=nullptr;queued.idleForm=s_player.current;data.queuedIdleAnim=&queued;
 before=data.plays;assert(BeginDismount(&player,0)>0&&s_player.transition.stopping);
 for(unsigned i=0;i<20;++i)Update(s_player,&player,Signals{},.02f);
 assert(data.plays==before&&DismountBraking());data.queuedIdleAnim=nullptr;data.idleAnim=&idle;idle.idleForm=s_player.current;
 Update(s_player,&player,Signals{},.02f);assert(data.plays==before+1&&!s_player.transition.stopping);
 reset();before=data.plays;assert(BeginDismount(&player,NAN)==0&&data.plays==before&&!DismountBraking());
 assert(BeginDismount(&player,1)>0);Signals airborne;airborne.airborne=true;
 Update(s_player,&player,airborne,.1f);assert(s_player.transition.stopping&&data.plays==before);
 Signals invalid;invalid.speedMS=NAN;Update(s_player,&player,invalid,.1f);
 assert(s_player.transition.stopping&&data.plays==before);
 data.nSceneRoot=nullptr;for(unsigned i=0;i<26;++i)Update(s_player,&player,Signals{},.1f);
 assert(!DismountBraking()&&data.plays==before);data.nSceneRoot=&data;reset();
 assert(BeginDismount(&player,1)>0);End(s_player,&player);Begin(&player,&forms[0],false);
 assert(!DismountBraking()&&!s_player.transition.stopping);
 puts("PASS dismount: recorded rolling speeds, reverse, stationary, 30/60/144 Hz, actual brake wiring, owned-loop readiness, one clip, stalled brake timeout, foreign idle, callback cancellation and NPC controls");
}
'''
with tempfile.TemporaryDirectory(prefix='cycle-dismount-stop-') as directory:
    cpp = Path(directory) / 'stop.cpp'
    cpp.write_text(fixture + context['context']['entries'] + globals + production + tests)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-no-pie']):
        exe = cpp.with_suffix('')
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
