"""Exercise real source scheduling and both animation layers across engine callbacks."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
shared = ROOT / 'tests/HorseOverlayHandoffHarness.py'
scope = {'__file__': str(shared)}
exec(shared.read_text().split("production = '\\n'.join")[0], scope)
fixture = '#define HORSE_PREPARATION_REAL\n' + scope['fixture']
fixture = fixture.replace('struct ModelLoader {', 'bool loaderReady=true;\nstruct ModelLoader {')
fixture = fixture.replace('static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}',
                          'static ModelLoader* GetSingleton(){static ModelLoader loader;return loaderReady?&loader:nullptr;}')
fixture = fixture.replace('struct Actor:TESForm {', 'struct Actor:TESForm {TESForm* baseForm=this;')
fixture += r'''
#include <limits>
struct LARGE_INTEGER {int64_t QuadPart;};
bool QueryPerformanceCounter(LARGE_INTEGER* value){static int64_t clock=0;value->QuadPart=++clock;return true;}
bool QueryPerformanceFrequency(LARGE_INTEGER* value){value->QuadPart=1000;return true;}
struct Config {bool mountContinuousCanter=true,mountRiderAnim=true,mountRiderPhaseCarry=true;};
Config* ProfileForForm(unsigned){static Config config;return &config;}
unsigned releases=0;
void ThisCall(unsigned address,ModelLoader* loader,const char* path,bool destroy){
 assert(address==0x445370&&loader&&path&&destroy);++releases;
}
namespace Drivables::VehicleProfiles {
 struct Entry {struct {bool livingMount=true,mountRiderAnim=true,mountRiderPhaseCarry=true,mountLife=true,mountRiderInertia=true;}cfg;};
 std::vector<Entry> profiles(1);uint64_t version=0;
 const std::vector<Entry>& Entries(){return profiles;}
 uint64_t LifetimeGeneration(){return version;}
}
'''
production = '\n'.join(line for name in ('drivables/HorseMotion.cpp', 'drivables/HorseLife.cpp', 'src/HorseAnimationPreparation.cpp')
                       for line in (ROOT / name).read_text().splitlines() if not line.startswith('#include'))
mount = (ROOT / 'drivables/MountAnimation.cpp').read_text()
a = mount.index('static UInt32 PresentedGroup(')
b = mount.index('\n\tbool Play(', a)
production += '\n' + mount[a:b]
tests = r'''
unsigned Loads(){return ModelLoader::GetSingleton()->loaded+MotionModelLoader::GetSingleton()->loaded;}
struct Pair {
 unsigned slot,gait=HorseMotion::Walk;Actor actors[2];BaseProcess processes[2];AnimData data[2];BSAnimGroupSequence bases[2];IdleAnim idle;
 Pair(unsigned index):slot(index){for(unsigned a=0;a<2;++a){
  actors[a].refID=100+index*2+a;actors[a].baseProcess=&processes[a];processes[a].animation=&data[a];
  data[a].actor=&actors[a];Drivables::forms[actors[a].refID]=&actors[a];Replace(a);
 }idle.agSequence=&bases[1];data[1].idleAnim=&idle;}
 void Replace(unsigned a){
  auto* old=data[a].nSceneRoot;data[a].nSceneRoot=new NiNode;data[a].controllerMngr=data[a].nSceneRoot->manager;
  data[a].animSequence[0]=&bases[a];bases[a].manager=data[a].controllerMngr;bases[a].state=NiControllerSequence::kState_Animating;
  if(old)Release(old);
 }
 void Clear(){HorseMotion::Clear(slot);HorseLife::Clear(slot);}
 void Update(bool eligible=false){
  HorseMotion::Frame motion={{&actors[0],&data[0],&bases[0]},{&actors[1],&data[1],&bases[1]},0,1,1.f/60,true,eligible,.3f,gait,HorseLife::PoseActive(slot)};
  HorseMotion::Update(slot,motion);
  const unsigned lifeGaits[]={HorseLife::Canter,HorseLife::Walk,HorseLife::Trot,HorseLife::Gallop,HorseLife::Sprint};
  HorseLife::Frame life={&actors[0],&actors[1],&data[0],&data[1],&bases[1],lifeGaits[gait],60,.3f,1.f/60,true,eligible&&HorseMotion::OverlayReady(slot),true,{1,0,0},true};
  HorseLife::Update(slot,life);
 }
 void Enter(){for(auto& d:data){d.timePassed+=1.f/60;for(auto& row:d.controllerMngr->sequences){auto* sequence=row.second;if(sequence->state)sequence->lastTime=d.timePassed;if(sequence->state==NiControllerSequence::kState_EaseIn)sequence->state=NiControllerSequence::kState_Animating;else if(sequence->state==NiControllerSequence::kState_EaseOut)sequence->Deactivate(0,false);}}}
 ~Pair(){Clear();for(auto& d:data){Drivables::forms.erase(d.actor->refID);Release(d.nSceneRoot);}}
};
void Step(const std::vector<Pair*>& pairs={},bool eligible=false){
 unsigned before=Loads()+clones;
 HorseAnimationPreparation::BeginFrame();
 for(auto* pair:pairs)pair->Update(eligible);
 HorseAnimationPreparation::FinishFrame();
 assert(Loads()+clones-before<=1);
 for(auto* pair:pairs)pair->Enter();
}
int main(int argc,char** argv){
 using namespace HorseAnimationPreparation;
 if(argc>1&&!std::strcmp(argv[1],"invalid-motion")){
  MotionModelLoader::GetSingleton()->sources[0].word70=1;
  for(unsigned i=0;i<150;++i)Step();
  assert(!HorseMotion::Available(HorseMotion::Canter)&&HorseMotion::Available(HorseMotion::Walk));
  assert(releases==1&&Loads()==72);
  Pair pair(0);for(unsigned i=0;i<30;++i)Step({&pair},true);
  assert(HorseMotion::ReadStatus(0).active);
  for(unsigned i=0;i<1000;++i)Step();
  assert(releases==1&&Loads()==72);
  puts("horse preparation: a rejected gait leaves other gaits usable without retries passed");return 0;
 }
 for(unsigned i=0;i<100;++i)assert(!HorseMotion::Available());
 assert(Loads()==0);
 loaderReady=false;
 for(unsigned i=0;i<3;++i){BeginFrame();FinishFrame();}
 loaderReady=true;assert(Loads()==0);
 {
  Pair early(0);
  BeginFrame();early.Update(true);assert(!HorseMotion::Prepared(&early.actors[0],HorseMotion::Walk));FinishFrame();
  assert(Loads()==1&&clones==0&&!HorseMotion::ReadStatus(0).active);
  assert(PresentedGroup(&early.actors[0],LivingMount::kLeftGroup)==LivingMount::kLeftGroup);
  trigger=Event::Load;callback=[&]{
   early.Clear();++generation;
   BeginFrame();{Work recursive;assert(!recursive);}early.Update(true);FinishFrame();
   HorseLife::PrepareSource();HorseMotion::PrepareSource();
  };
  for(unsigned i=0;i<200;++i)Step({&early},true);
  assert(trigger==Event::None);callback={};
  assert(Loads()==72&&ModelLoader::GetSingleton()->loaded==36&&HorseMotion::Available());
  assert(HorseMotion::ReadStatus(0).active&&HorseLife::PoseActive(0));
  assert(HorseMotion::Prepared(&early.actors[0],HorseMotion::Walk));
  assert(PresentedGroup(&early.actors[0],LivingMount::kLeftGroup)==LivingMount::kForwardGroup);
  ++generation;assert(!HorseMotion::Prepared(&early.actors[0],HorseMotion::Walk));
  Step({&early},true);assert(HorseMotion::Prepared(&early.actors[0],HorseMotion::Walk));
  for(unsigned gait:{HorseMotion::Canter,HorseMotion::Trot,HorseMotion::Gallop,HorseMotion::Sprint,HorseMotion::Walk}){
   early.gait=gait;
   for(unsigned i=0;i<90;++i)Step({&early},true);
   if(!(HorseMotion::ReadStatus(0).active&&HorseMotion::ReadStatus(0).gait==gait&&HorseLife::PoseActive(0))){
    auto m=HorseMotion::ReadStatus(0);auto& l=HorseLife::s_states[0];
    fprintf(stderr,"target %u motion %u active %u fading %u waiting %u life %u active %u fading %u mask %u\n",gait,m.gait,m.active,m.fading,m.waitingForOverlay,l.bank,l.active,l.fading,l.mask);
    for(auto& message:messages)fprintf(stderr,"%s\n",message.c_str());
   }
   assert(HorseMotion::ReadStatus(0).active&&HorseMotion::ReadStatus(0).gait==gait&&HorseLife::PoseActive(0));
   assert(HorseMotion::Prepared(&early.actors[0],gait)&&Loads()==72);
  }
  unsigned before=Loads();early.Clear();CancelFrame();Step({&early},true);assert(Loads()==before);
 }
 assert(liveClones==0);
 {
  std::vector<Pair*> pairs;
  for(unsigned i=0;i<=Drivables::kMaxAiSessions;++i)pairs.push_back(new Pair(i));
  for(unsigned i=0;i<20*pairs.size();++i)Step(pairs);
  assert(Loads()==72);
  for(auto* pair:pairs){assert(HorseMotion::Prepared(&pair->actors[0],HorseMotion::Walk));assert(!HorseMotion::ReadStatus(pair->slot).active);}
  for(auto* pair:pairs){
   auto& state=HorseLife::s_states[pair->slot];unsigned bank=HorseLife::CurveBank(HorseLife::Walk);
   for(unsigned actor=0;actor<2;++actor)for(unsigned a=0;a<9;++a)
    assert(bool(HorseLife::Sequence(state.contexts[actor],actor,bank,a))==(a%3==0));
  }
  auto* pair=pairs[0];pair->Replace(0);assert(!HorseMotion::Prepared(&pair->actors[0],HorseMotion::Walk));
  assert(PresentedGroup(&pair->actors[0],LivingMount::kLeftGroup)==LivingMount::kLeftGroup);
  trigger=Event::Clone;callback=[&]{pair->Replace(1);++generation;pair->Clear();};
  Step(pairs);assert(trigger==Event::None&&!HorseMotion::Prepared(&pair->actors[0],HorseMotion::Walk));callback={};
  for(unsigned i=0;i<30;++i)Step(pairs,true);
  for(auto* p:pairs)assert(HorseMotion::ReadStatus(p->slot).active&&HorseLife::PoseActive(p->slot));
  for(auto* p:pairs)delete p;
 }
 assert(liveClones==0&&Loads()==72);
 //expanding settings requests only the previously unused balance clips.
 Drivables::VehicleProfiles::profiles[0].cfg.mountRiderInertia=false;
 ++Drivables::VehicleProfiles::version;
 if(argc>1){trigger=Event::Load;callback=[] {
  auto* loader=ModelLoader::GetSingleton();loader->sources[loader->loaded-1].word70=1;
 };}
 for(unsigned i=0;i<150;++i)Step();
 assert(Loads()==140&&ModelLoader::GetSingleton()->loaded==104);
 assert(releases==unsigned(argc>1));callback={};
 unsigned before=Loads();
 for(unsigned i=0;i<1000;++i){assert(HorseMotion::Available());Step();}
 assert(Loads()==before);
 BeginFrame();BeginFrame();{Work first;assert(first);}FinishFrame();{Work second;assert(!second);}FinishFrame();
 BeginFrame();CancelFrame();{Work canceled;assert(!canceled);}FinishFrame();
 assert(!s_depth&&!s_busy);
 puts("horse preparation: global one-job limit, cold fallback, nested callbacks, all NPC slots, replacement, pruning, retained sources and rejected-model release passed");
}
'''
with TemporaryDirectory(prefix='horse-preparation-') as directory:
    source = Path(directory) / 'preparation.cpp'
    binary = Path(directory) / 'preparation'
    source.write_text(fixture + production + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
    subprocess.run([str(binary), 'invalid-source'], check=True)
    subprocess.run([str(binary), 'invalid-motion'], check=True)
