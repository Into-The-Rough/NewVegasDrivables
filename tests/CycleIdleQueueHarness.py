"""Drive the production cyclist against separate body slots and delayed loader tasks."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
path = root / 'tests/CycleTransitionHarness.py'
context = {'__file__': str(path)}
exec(compile(path.read_text().split("tests = r'''")[0], str(path), 'exec'), context)
fixture = context['fixture'].replace('request=form;++plays;', 'assert(!queuedIdleAnim);request=form;++plays;')
fixture = fixture.replace('*slot=nullptr;++data->cancels;', '''
 if(cancelRead)cancelRead();
 *slot=nullptr;++data->cancels;''')
fixture = fixture.replace('std::function<void()> callback;', 'std::function<void()> callback,cancelRead;')
assert 'assert(!queuedIdleAnim)' in fixture and 'if(cancelRead)' in fixture
globals = '''
static TESIdleForm* s_forms[kEntryCount];
static unsigned s_serial=0;
static Rider s_player;
static bool s_built=true,s_buildOk=true;
void BuildForms(TESIdleForm*){}
'''
tests = r'''
}
using namespace CycleAnim;
using namespace CyclePolicy;

struct Ride {
 Rider rider;
 AnimData body;
 BaseProcess process;
 Actor actor;
 BSAnimGroupSequence sequence;
 AnimIdle slots[24]={};
 Signals signals;
 Ride(){
  body.actor=&actor;
  actor.baseProcess=&process;
  process.data=&body;
  signals.speedMS=4;
  assert(Begin(rider,&actor,s_forms[0]));
 }
 void tick(float dt=.016f){
  callback=[&](){
   assert(body.plays<=24);
   auto& idle=slots[body.plays-1];
   idle.idleForm=body.request;
   body.queuedIdleAnim=&idle;
  };
  Update(rider,&actor,signals,dt);
  callback={};
 }
 void complete(AnimIdle* job){
  assert(job);
  job->unk08=1;
  job->unk10=1;
  if(body.queuedIdleAnim && !body.queuedIdleAnim->unk08){
   body.object12C=body.idleAnim;
   body.object130=body.queuedIdleAnim;
   body.idleAnim=body.queuedIdleAnim=nullptr;
   return;
  }
  if(body.queuedIdleAnim){
   body.idleAnim=body.queuedIdleAnim;
   body.queuedIdleAnim=nullptr;
  }
  if(body.idleAnim==job){
   job->agSequence=&sequence;
   body.animSequence[7]=&sequence;
  }
 }
 void start(){
  tick();
  complete(body.queuedIdleAnim);
  tick();
  assert(rider.seenActive && body.plays==1);
 }
};
int main(){
 TESIdleForm forms[kEntryCount],foreign;
 for(unsigned i=0;i<kEntryCount;++i){
  s_forms[i]=&forms[i];
  forms[i].anim.nifPath.m_data=kEntries[i].path;
 }
 const float limit=CycleTransition::kPatience;
 {
  Ride a;
  callback=[&](){
   auto& job=a.slots[0];
   job.idleForm=a.body.request;
   a.body.queuedIdleAnim=&job;
   a.complete(&job);
  };
  Update(a.rider,&a.actor,a.signals,.02f);
  a.tick();
  assert(a.rider.seenActive && a.body.plays==1 && !a.body.queuedIdleAnim);
 }
 {
  Ride a;
  AnimIdle active,queued;
  active.unk08=3;
  active.idleForm=s_forms[0];
  queued.idleForm=s_forms[0];
  a.body.idleAnim=&active;
  a.body.queuedIdleAnim=&queued;
  a.tick();
  assert(!a.body.plays && !a.rider.requests);
  a.body.queuedIdleAnim=nullptr;
  a.tick();
  assert(a.body.plays==1 && a.rider.requests==1);
 }
 for(float dt:{.016f,.033f,.1f})for(bool rest:{false,true}){
  Ride a,b;
  a.start();
  auto* pedal=a.rider.current;
  a.rider.clock.phase=.375f;
  a.signals.speedMS=0;
  a.tick(dt);
  auto* queued=a.body.queuedIdleAnim;
  assert(queued && queued->idleForm!=pedal);
  for(unsigned i=0;i<8;++i){
   a.signals.speedMS=i%2?0:4;
   a.tick(dt);
   assert(a.body.plays==2 && a.body.queuedIdleAnim==queued && !a.rider.requests);
  }
  b.start();
  a.signals.speedMS=rest?0:4;
  a.tick(dt);
  assert(!a.rider.requests && a.rider.clock.phase==.375f);
  a.complete(queued);
  a.tick(dt);
  assert(a.body.plays==(rest?2:3) && a.rider.clock.phase==.375f);
  if(!rest)assert(a.body.queuedIdleAnim->idleForm==pedal && a.rider.requests==1);
  assert(b.body.plays==1 && b.rider.seenActive);
 }
 {
  Ride a;
  for(unsigned i=1;i<=4;++i){
   a.tick();
   assert(a.body.plays==i);
   a.tick();
   a.tick(limit-.125f);
   assert(a.body.cancels==i-1 && a.body.queuedIdleAnim);
   a.tick(.125f);
   assert(!a.body.queuedIdleAnim && a.body.cancels==i && a.body.plays==i);
   a.tick(.25f);
  }
  a.tick(3);
  assert(a.body.plays==4);
 }
 {
  Ride a;
  a.start();
  a.body.idleAnim=nullptr;
  for(unsigned i=0;i<6;++i){
   a.tick(i?.25f:.001f);
   assert(a.body.plays==i+2);
   if(i<5)a.body.queuedIdleAnim=nullptr;
  }
  a.complete(a.body.queuedIdleAnim);
  a.tick();
  assert(a.rider.seenActive && a.body.plays==7);
 }
 {
  Ride a;
  a.tick();
  a.tick();
  auto* pending=a.body.queuedIdleAnim;
  a.actor.registered=false;
  a.tick(limit);
  assert(!a.body.cancels && a.body.queuedIdleAnim==pending);
  a.signals.speedMS=0;
  a.tick();
  assert(a.rider.machine.state==kSIdle && !a.rider.requests && a.body.plays==1);
  a.actor.registered=true;
  a.tick(limit-.125f);
  assert(!a.body.cancels && a.body.queuedIdleAnim==pending);
  a.tick(.125f);
  assert(a.body.cancels==1 && !a.body.queuedIdleAnim && a.body.plays==1);
  a.tick();
  assert(a.body.plays==2 && a.body.request==a.rider.current);
 }
 for(unsigned change=0;change<8;++change){
  Ride a;
  a.tick();
  a.tick();
  a.tick(2);
  auto* record=a.body.queuedIdleAnim;
  AnimIdle other=*record;
  if(change==0)a.body.queuedIdleAnim=&other;
  if(change==1)record->idleForm=s_forms[0];
  if(change==2)a.body.controllerMngr=&other;
  if(change==3)a.body.nSceneRoot=&other;
  if(change==4){a.body.nSceneRoot=nullptr;a.tick();a.body.nSceneRoot=&a.body;}
  if(change==5){record->unk10=1;a.tick();record->unk10=0;}
  if(change==6){record->agSequence=&a.sequence;a.tick();record->agSequence=nullptr;}
  if(change==7){a.body.byte0CD=1;a.tick();a.body.byte0CD=0;}
  a.tick(.5f);
  assert(!a.body.cancels && a.body.plays==1);
  bool waited=false;
  cancelRead=[&](){assert(a.body.queuedIdleAnim && a.body.plays==1);waited=true;};
  a.tick(limit);
  cancelRead={};
  assert(waited && a.body.cancels==1 && a.body.plays==1);
 }
 {
  Ride a;
  a.tick();
  a.tick();
  a.signals.speedMS=0;
  a.tick(1);
  a.signals.speedMS=4;
  a.tick(1.5f);
  assert(a.body.cancels==1 && a.body.plays==1);
 }
 {
  Ride a;
  a.start();
  a.signals.speedMS=0;
  a.tick();
  auto* job=a.body.queuedIdleAnim;
  a.tick();
  a.body.idleAnim=job;
  a.body.queuedIdleAnim=nullptr;
  a.signals.speedMS=4;
  a.tick(limit);
  assert(a.body.plays==2 && !a.rider.requests && !a.body.cancels);
  a.complete(job);
  a.tick();
  assert(a.body.plays==3 && a.rider.requests==1);
 }
 {
  Ride a;
  a.start();
  a.signals.speedMS=0;
  a.tick();
  a.tick();
  a.body.idleAnim->idleForm=&foreign;
  a.rider.seenActive=true;
  a.tick();
  assert(a.rider.yieldIdle);
  a.tick(limit);
  assert(a.body.cancels==1 && a.body.idleAnim->idleForm==&foreign);
  a.tick();
  assert(a.rider.yieldIdle && a.body.plays==2);
 }
 for(bool oldFirst:{false,true}){
  Ride a;
  AnimIdle active;
  active.idleForm=s_forms[0];
  a.body.idleAnim=&active;
  a.tick();
  a.tick(limit-.125f);
  assert(!a.rider.requests && !a.body.plays);
  a.tick(.125f);
  assert(a.body.plays==1 && !a.body.cancels);
  auto* job=a.body.queuedIdleAnim;
  if(oldFirst){
   a.complete(&active);
   assert(!a.body.idleAnim && !a.body.queuedIdleAnim);
   a.tick(.25f);
   assert(a.body.plays==2);
  }else{
   a.complete(job);
   a.tick();
   assert(a.body.plays==1 && a.rider.seenActive);
  }
 }
 {
  Ride a;
  a.tick();
  a.tick();
  auto* pending=a.body.queuedIdleAnim;
  a.body.object12C=pending;
  a.body.queuedIdleAnim=nullptr;
  a.tick(.25f);
  assert(a.body.plays==2);
  if constexpr(Drivables::BuildMode::Developer)assert(a.rider.parked==1 && a.rider.retries==1);
 }
 {
  Ride a;
  a.start();
  AnimIdle other;
  other.idleForm=s_forms[0];
  a.body.queuedIdleAnim=&other;
  assert(!StartKick(a.rider,&a.actor,1) && a.rider.machine.state==kSRide);
  other.idleForm=&foreign;
  a.tick();
  a.tick(limit+1);
  assert(a.rider.yieldIdle && !a.body.cancels && a.body.plays==1);
  End(a.rider,&a.actor);
  assert(a.body.idleAnim==&other && !a.body.queuedIdleAnim && !a.body.cancels);
 }
 for(bool succeeds:{false,true}){
  Ride a;
  a.start();
  assert(StartKick(a.rider,&a.actor,1));
  auto* kick=a.rider.current;
  for(unsigned attempt=2;attempt<=4;++attempt){
   a.body.queuedIdleAnim=nullptr;
   a.tick(.25f);
   assert(a.rider.requests==attempt && a.body.queuedIdleAnim);
  }
  auto* fourth=a.body.queuedIdleAnim;
  for(int i=0;i<20;i++)a.tick();
  assert(a.rider.current==kick && a.body.queuedIdleAnim==fourth && !a.body.cancels);
  if(succeeds){
   a.complete(fourth);
   a.tick();
   assert(a.rider.seenActive && a.rider.current==kick && !a.body.cancels);
  }else{
   a.tick(1.5f);
   assert(!a.body.queuedIdleAnim && a.body.cancels==1 && !a.rider.current);
  }
 }
 for(bool airborne:{false,true}){
  Ride a;
  a.start();
  assert(StartKick(a.rider,&a.actor,1));
  AnimIdle kick;
  kick.idleForm=a.rider.current;
  a.body.queuedIdleAnim=&kick;
  a.tick();
  a.signals.airborne=airborne;
  a.tick(airborne?limit:2.11f);
  assert(!a.rider.current && !a.body.queuedIdleAnim && a.body.cancels==1 && a.body.plays==2);
  a.tick();
  assert(!KickSide(a.rider) && (!a.body.queuedIdleAnim || a.body.queuedIdleAnim->idleForm!=kick.idleForm));
 }
 for(bool dismount:{false,true}){
  Ride a;
  if(dismount){
   a.start();
   assert(BeginDismount(a.rider,&a.actor,0)>0);
   a.slots[1].idleForm=a.rider.current;
   a.body.queuedIdleAnim=&a.slots[1];
  }else{
   a.rider.transition={CycleTransition::kMount};
   a.tick();
  }
  a.tick(0);
  a.tick(limit);
  assert(!TransitionActive(a.rider) && !a.body.queuedIdleAnim && a.body.cancels==1);
  assert(a.body.plays==(dismount?2:1));
 }
 puts("PASS cyclist idle queue, latest pose, body changes, release, retry limits, parked requests and action expiry");
}
'''
with TemporaryDirectory(prefix='cycle-queue-') as directory:
    cpp = Path(directory) / 'queue.cpp'
    exe = Path(directory) / 'queue'
    cpp.write_text(fixture + context['context']['entries'] + globals + context['production'] + tests)
    for flags in (['-O2', '-DDRIVABLES_BUILD_MODE=2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
