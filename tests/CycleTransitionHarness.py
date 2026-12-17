"""Exercise bicycle boarding through the production special-idle controller."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
existing = root / 'tests/CycleKickAnimHarness.py'
context = {'__file__': str(existing)}
exec(compile(existing.read_text().split('with TemporaryDirectory(')[0], str(existing), 'exec'), context)
function = context['function']
fixture = context['fixture']
fixture = fixture.replace('void PlayIdle(TESIdleForm* form){request=form;++plays;}',
                          'void PlayIdle(TESIdleForm* form){request=form;++plays;if(callback){auto run=callback;callback={};run();}}')
fixture = '#include <functional>\nstd::function<void()> callback;\n' + fixture
production = context['production'] + '\n' + '\n'.join((
    function('FreeBody', 'bool', r'const Rider&[^;{}]*'),
    function('Begin', 'bool', r'Rider&[^;{}]*'),
    function('Begin', 'bool', r'PlayerCharacter\*[^;{}]*'),
    function('TransitionActive', 'bool', ''),
    function('TransitionActive', 'bool', r'const Rider&[^;{}]*'),
    function('TransitionSeconds', 'float'),
    function('MountVisible', 'bool'),
    function('BeginDismount', 'float', r'Rider&[^;{}]*'),
    function('BeginDismount', 'float', r'PlayerCharacter\*[^;{}]*'),
    function('DismountBraking', 'bool'),
    function('End', 'void', r'Rider&[^;{}]*'),
))

tests = r'''
}
int main(){
 using namespace CycleAnim;using namespace CyclePolicy;
 TESIdleForm forms[kEntryCount],foreign;
 for(unsigned i=0;i<kEntryCount;++i){s_forms[i]=&forms[i];forms[i].refID=i+1;forms[i].anim.nifPath.m_data=kEntries[i].path;}
 AnimData data;BaseProcess process;process.data=&data;player.baseProcess=&process;data.actor=&player;
 AnimIdle idle,queued;BSAnimGroupSequence sequence;
 data.animSequence[7]=&sequence;idle.agSequence=&sequence;
 Signals signals;signals.speedMS=8;signals.topSpeedMS=8;signals.sprint=true;
 for(bool right:{false,true})for(float dt:{1.f/30,1.f/60,1.f/144}){
  data.idleAnim=data.queuedIdleAnim=nullptr;data.plays=0;data.nSceneRoot=&data;
  assert(Begin(&player,&forms[0],true,right));assert(TransitionActive()&&!MountVisible());
  Update(s_player,&player,signals,dt);assert(data.plays==1&&s_player.machine.state==kSMount);
  assert((std::strstr(data.request->anim.nifPath.m_data,"MountRight")!=nullptr)==right);
  queued.idleForm=data.request;data.queuedIdleAnim=&queued;
  for(float t=0;t<.7f;t+=dt)Update(s_player,&player,signals,dt);
  assert(TransitionActive()&&data.plays==1&&!s_player.transition.seen);
  data.queuedIdleAnim=nullptr;data.idleAnim=&idle;idle.idleForm=data.request;
  sequence.state=NiControllerSequence::kState_EaseIn;sequence.lastScaledTime=.02f;
  Update(s_player,&player,signals,dt);assert(TransitionActive()&&!MountVisible());
  sequence.state=NiControllerSequence::kState_Animating;
  float previous=0;
  for(float t=.02f;t<1.69f;t+=dt){
   sequence.lastScaledTime=t;Update(s_player,&player,signals,dt);
   assert(TransitionActive()&&MountVisible()&&s_player.machine.state==kSMount&&data.plays==1);
   float weight=CycleTransition::SeatWeight(s_player.transition);assert(weight>=previous-1e-6f&&weight<=1.00001f);previous=weight;
  }
  sequence.lastScaledTime=CycleTransition::kSeconds;Update(s_player,&player,signals,dt);
  assert(!TransitionActive()&&s_player.machine.state==kSIdle&&data.plays==2);
  assert(CycleTransition::SeatWeight(s_player.transition)==1);
  idle.idleForm=data.request;sequence.lastScaledTime=0;Signals stopped;
  Update(s_player,&player,stopped,dt);assert(s_player.seenActive);
  assert(BeginDismount(&player)==CycleTransition::kSeconds&&TransitionActive());
  assert(!s_player.transition.fromRight&&std::strstr(data.request->anim.nifPath.m_data,"Dismount.kf"));
  idle.idleForm=data.request;unsigned requests=data.plays;
  for(float t=0;t<1.69f;t+=dt){
   sequence.lastScaledTime=t;Update(s_player,&player,signals,dt);
   assert(TransitionActive()&&s_player.machine.state==kSDismount&&data.plays==requests);
   if(t>.4f)assert(CycleTransition::SeatWeight(s_player.transition)==0);
  }
  sequence.lastScaledTime=CycleTransition::kSeconds;Update(s_player,&player,signals,dt);
  assert(!TransitionActive()&&s_player.transition.done&&CycleTransition::SeatWeight(s_player.transition)==0);
  Update(s_player,&player,signals,dt);assert(data.plays==requests&&s_player.machine.state==kSDismount);
  End(s_player,&player);assert(!s_player.active&&s_player.transition.kind==CycleTransition::kNone);
 }
 data.idleAnim=data.queuedIdleAnim=nullptr;data.nSceneRoot=&data;
 assert(Begin(&player,&forms[0],true));Update(s_player,&player,signals,.1f);
 queued.idleForm=&foreign;data.queuedIdleAnim=&queued;unsigned before=data.plays;
 Update(s_player,&player,signals,.1f);
 assert(!TransitionActive()&&s_player.yieldIdle&&FreeBody(s_player)&&data.plays==before&&data.queuedIdleAnim==&queued);
 End(s_player,&player);assert(data.queuedIdleAnim==&queued);
 data.queuedIdleAnim=data.idleAnim=nullptr;data.nSceneRoot=nullptr;
 assert(Begin(&player,&forms[0],true));before=data.plays;
 for(unsigned i=0;i<26;++i)Update(s_player,&player,signals,.1f);
 assert(!TransitionActive()&&MountVisible()&&data.plays==before);
 data.nSceneRoot=&data;Update(s_player,&player,signals,.1f);assert(data.plays==before+1);
 data.idleAnim=&idle;idle.idleForm=data.request;sequence.state=NiControllerSequence::kState_Animating;
 sequence.lastScaledTime=.2f;Update(s_player,&player,Signals{},.1f);
 idle.idleForm=data.request;Update(s_player,&player,Signals{},.1f);
 callback=[](){End(s_player,&player);};
 assert(BeginDismount(&player)>0);assert(!s_player.active&&s_player.transition.kind==CycleTransition::kNone);
 data.idleAnim=data.queuedIdleAnim=nullptr;
 assert(Begin(&player,&forms[0],false));assert(!TransitionActive());
 Actor npc;npc.baseProcess=&process;Rider other;assert(Begin(other,&npc,&forms[0]));
 assert(other.transition.kind==CycleTransition::kNone);
 CycleTransition::State slow{CycleTransition::kMount};
 for(unsigned i=0;i<1000;++i)assert(!CycleTransition::Step(slow,true,i*.001f,.1f));
 assert(CycleTransition::Active(slow));
 CycleTransition::State stall{CycleTransition::kMount};
 CycleTransition::Step(stall,true,.1f,.1f);
 for(unsigned i=0;i<26;++i)CycleTransition::Step(stall,true,.1f,.1f);
 assert(stall.done);
 puts("PASS production bicycle mounting/dismounting at 30/60/144 Hz, asynchronous queues, native completion, slow clocks, load timeout, stalled clocks, foreign ownership, callback cancellation, resume and NPC isolation");
}
'''

with TemporaryDirectory(prefix='cycle-transition-') as directory:
    cpp, exe = Path(directory) / 'test.cpp', Path(directory) / 'test'
    globals = '\nstatic TESIdleForm* s_forms[kEntryCount];\nstatic unsigned s_serial=0;\n'
    globals += 'static Rider s_player;static bool s_built=true,s_buildOk=true;void BuildForms(TESIdleForm*){}\n'
    cpp.write_text(fixture + context['entries'] + globals + production + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
