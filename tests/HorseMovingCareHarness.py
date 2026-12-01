"""Exercise production moving-care clocks, pair ownership and native callbacks."""
import ast
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
tree = ast.parse((ROOT / 'tests/HorseMotionLifetimeHarness.py').read_text())
fixture = next(ast.literal_eval(node.value) for node in tree.body
               if isinstance(node, ast.Assign) and any(
                   isinstance(target, ast.Name) and target.id == 'fixture' for target in node.targets))
fixture = fixture.replace('#include "drivables/HorseMotion.h"', '#include "drivables/HorseMovingCare.h"\n#include <set>')
fixture = fixture.replace('static NiFixedString Intern(const char* value){return {value};}',
                          'static NiFixedString Intern(const char* value){static std::set<std::string> pool;return {pool.insert(value).first->c_str()};}')
fixture = fixture.replace('Event {None,Clone,Add,Activate,Deactivate}', 'Event {None,Load,Clone,Add,Activate,Deactivate}')
fixture = fixture.replace('Event trigger=Event::None;', 'Event trigger=Event::None; unsigned triggerAt=1;')
fixture = fixture.replace('if(trigger==event){', 'if(trigger==event && !--triggerAt){')
fixture = fixture.replace('unsigned m_uiNumKeys=2;', 'unsigned m_uiNumKeys=0;')
fixture = fixture.replace('unsigned char priority=90;', 'unsigned char priority=98; void* interpolator=(void*)1;')
fixture = fixture.replace('ControlledBlock blocks[2]', 'ControlledBlock blocks[25]')
fixture = fixture.replace('void* idTags=blocks;', 'struct IDTag {NiFixedString m_kAVObjectName,m_kCtlrType;}; IDTag tags[25];IDTag* idTags=tags;')
fixture = fixture.replace('bool failClone=false,failAdd=false;', 'bool failClone=false,failAdd=false; unsigned failActivate=0,activations=0;')
fixture = fixture.replace('float lastTime=-FLT_MAX,', 'float startTime=-FLT_MAX,endTime=0; float lastTime=-FLT_MAX,')
fixture = fixture.replace('state=ease>0?kState_EaseOut:kState_Inactive;', 'state=ease>0?kState_EaseOut:kState_Inactive;startTime=-FLT_MAX;endTime=ease;')
fixture = fixture.replace('if(state!=kState_Inactive)return false;', 'if(state!=kState_Inactive || ++activations==failActivate)return false;')
fixture = fixture.replace('state=ease>0?kState_EaseIn:kState_Animating;weight=value;',
                          'state=ease>0?kState_EaseIn:kState_Animating;lastTime=offset=-FLT_MAX;weight=value;')
fixture = fixture.replace('struct Actor:TESForm {BaseProcess* baseProcess=nullptr;};',
                          'struct Actor:TESForm {BaseProcess* baseProcess=nullptr;bool dead=false,disabled=false,deleted=false;bool GetDead(){return dead;}bool GetDisabled(){return disabled;}bool IsDeleted(){return deleted;}};')
begin = fixture.index('struct ModelLoader {')
end = fixture.index('template<class T>', begin)
fixture = fixture[:begin] + r'''
struct ModelLoader {
 BSAnimGroupSequence sources[4];KFModel models[4];unsigned loaded=0;bool malformed=false;
 ModelLoader(){for(unsigned i=0;i<4;++i)models[i].controllerSequence=&sources[i];}
 static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
 KFModel* LoadKFModel(const char* path);
};
''' + fixture[end:]
fixture = fixture.replace('auto* copy=new NiControllerSequence;', '''auto* copy=new NiControllerSequence;
 copy->cycleType=source->cycleType;copy->endKeyTime=source->endKeyTime;
 copy->numControlledBlocks=source->numControlledBlocks;
 for(unsigned i=0;i<copy->numControlledBlocks;++i){copy->blocks[i]=source->blocks[i];copy->tags[i]=source->tags[i];}''')
fixture = fixture[:fixture.index('namespace HorseAnimClock {')] + r'''
namespace HorseAnimClock {
void SeedPhase(NiControllerSequence* sequence,float target,float clock) {
 assert(sequence&&std::isfinite(target)&&std::isfinite(clock)&&sequence->frequency>0);
 float offset=target/sequence->frequency-clock;
 if(sequence->lastTime!=-FLT_MAX){
  sequence->lastTime+=offset-sequence->offset;
  sequence->weightedLastTime+=target-sequence->lastScaledTime;
 }
 sequence->offset=offset;sequence->lastScaledTime=target;
}
}
'''
production = '\n'.join(line for line in (ROOT / 'drivables/HorseMovingCare.cpp').read_text().splitlines()
                       if not line.startswith('#include'))
tests = r'''
namespace Care=Drivables::HorseMovingCare;
KFModel* ModelLoader::LoadKFModel(const char* path) {
 unsigned bank=strstr(path,"Canter")?1:0,actor=strstr(path,"Rider_")?1:0,index=bank*2+actor;
 auto& sequence=sources[index];sequence.endKeyTime=4;sequence.frequency=1;sequence.cycleType=NiControllerSequence::kCycle_Clamp;
 sequence.numControlledBlocks=actor?25:2;
 for(unsigned i=0;i<sequence.numControlledBlocks;++i){sequence.blocks[i].priority=98;sequence.tags[i]={{Care::kBones[actor][i]},{"NiTransformController"}};}
 if(malformed)sequence.tags[1]=sequence.tags[0];
 ++loaded;Dispatch(Event::Load);return &models[index];
}
static HorseMotion::PoseClock published[2];
static int publishedOwner=0;
namespace HorseMotion {
 int PublishedPose(unsigned,Actor*,AnimData*,PoseClock& out){out=published[0];return publishedOwner;}
 int PublishedRiderPose(unsigned,Actor*,AnimData*,PoseClock& out){out=published[1];return publishedOwner;}
}
void NativeUpdate(NiControllerSequence* sequence,float clock) {
 if(sequence->state==NiControllerSequence::kState_Inactive)return;
 if(sequence->offset==-FLT_MAX)sequence->offset=-clock;
 if(sequence->state==NiControllerSequence::kState_EaseOut){
  if(sequence->startTime==-FLT_MAX){sequence->startTime=clock;sequence->endTime+=clock;}
  if(clock>=sequence->endTime){sequence->Deactivate(0,false);return;}
 }
 float input=clock+sequence->offset;
 float accumulated=sequence->lastTime==-FLT_MAX?sequence->frequency*input:
  sequence->weightedLastTime+sequence->frequency*(input-sequence->lastTime);
 sequence->lastTime=input;sequence->weightedLastTime=accumulated;
 sequence->lastScaledTime=std::fmax(0.f,std::fmin(sequence->endKeyTime,accumulated));
}
struct Pair {
 Actor actors[2];BaseProcess processes[2];AnimData data[2];BSAnimGroupSequence bases[2];IdleAnim idle;
 unsigned gait=5;float phase=.2f,duration=.8f,rate=1,horseOffset=0,curve=0;bool eligible=true,layersReady=true,poseReady=true;
 Pair(unsigned value=5,float initial=.2f):gait(value),phase(initial),duration(value==14?2.f/3:.8f) {
  publishedOwner=0;Care::Reset();
  for(unsigned i=0;i<2;++i){actors[i].refID=i+1;actors[i].baseProcess=&processes[i];processes[i].animation=&data[i];data[i].actor=&actors[i];data[i].timePassed=10;Drivables::forms[i+1]=&actors[i];Replace(i);}
  Sync();
 }
 void Replace(unsigned i){
  auto* old=data[i].nSceneRoot;data[i].nSceneRoot=new NiNode;data[i].controllerMngr=data[i].nSceneRoot->manager;
  bases[i].manager=data[i].controllerMngr;bases[i].state=NiControllerSequence::kState_Animating;bases[i].endKeyTime=duration;
  data[0].animSequence[0]=&bases[0];idle.agSequence=&bases[1];data[1].idleAnim=&idle;
  if(old)Release(old);
 }
 void Sync(){for(unsigned i=0;i<2;++i){
  bases[i].lastScaledTime=std::fmod(phase+(i?0:horseOffset)+duration,duration);bases[i].frequency=rate;
  published[i].identity=reinterpret_cast<std::uintptr_t>(&published[i]);published[i].time[0]=bases[i].lastScaledTime;
  published[i].frequency=rate;published[i].weights[0]=1-std::fabs(curve);published[i].weights[1]=std::fmax(0.f,-curve);published[i].weights[2]=std::fmax(0.f,curve);
 }}
 Care::Frame Frame(){return {{&actors[0],&data[0],&bases[0]},{&actors[1],&data[1],&bases[1]},gait,eligible,layersReady,poseReady};}
 void Update(){Care::Update(Frame());}
 void Step(float dt=1.f/60,bool native=true){
  phase=std::fmod(phase+dt*rate,duration);Sync();
  for(unsigned i=0;i<2;++i){data[i].timePassed+=dt;if(native)for(auto& row:data[i].controllerMngr->sequences)NativeUpdate(row.second,data[i].timePassed);}
  Update();
 }
 bool Request(){bool result=Care::Request(1,2);Update();return result;}
 void Start(float dt=1.f/60){assert(Request());for(unsigned i=0;i<400&&Care::s_state.stage==Care::Stage::Pending;++i)Step(dt);assert(Care::s_state.stage==Care::Stage::Playing);}
 NiControllerSequence* Sequence(unsigned actor){return Care::Sequence(Care::s_state.contexts[actor],Care::Bank(gait),actor);}
 ~Pair(){trigger=Event::None;callback={};Care::Reset();for(auto& row:data)Release(row.nSceneRoot);Drivables::forms.clear();}
};
unsigned checks=0;
void CheckAt(bool value,unsigned line){++checks;if(!value){std::fprintf(stderr,"check %u failed at generated line %u\n",checks,line);for(unsigned i=messages.size()>8?messages.size()-8:0;i<messages.size();++i)std::fprintf(stderr,"%s\n",messages[i].c_str());}assert(value);}
#define Check(value) CheckAt(value,__LINE__)
void ColdSources(){for(auto& bank:Care::s_sources)for(auto& source:bank)source={};}
int main(){
 Check(Care::Supported(5)&&Care::Supported(14)&&!Care::Supported(6)&&!Care::Supported(11));
 for(unsigned gait:{5u,14u})for(float rate:{.5f,1.f,2.f})for(float fraction:{0.f,.02f,.2f,.5f,.8f,.99f})for(float fps:{30.f,60.f,144.f}){
  Pair pair(gait,fraction*(gait==14?2.f/3:.8f));pair.rate=rate;pair.Sync();if(gait==14)publishedOwner=1;
  unsigned loaded=ModelLoader::GetSingleton()->loaded;
  Check(Care::Request(1,2));Check(Care::OwnsPose(1,2));Check(ModelLoader::GetSingleton()->loaded==loaded);pair.Update();
  unsigned frames=0;bool played=false;float elapsed=0;
  while(Care::OwnsPose(1,2)&&frames++<2000){pair.Step(1/fps);elapsed+=1/fps;played|=Care::s_state.stage==Care::Stage::Playing;}
  Check(played);Check(!Care::OwnsPose(1,2));Check(Care::TakeResult(1,2)==Care::Result::Completed);Check(Care::TakeResult(1,2)==Care::Result::None);
  Check(elapsed<10);Check(Care::s_state.stage==Care::Stage::None);
 }
 Check(liveClones==0);
 {
  Pair pair;pair.Start();unsigned loaded=ModelLoader::GetSingleton()->loaded,count=clones;
  for(unsigned i=0;i<1000;++i)pair.Update();
  Check(Care::OwnsPose(1,2)&&clones==count&&ModelLoader::GetSingleton()->loaded==loaded);
  for(unsigned i=0;i<400&&Care::OwnsPose(1,2);++i){pair.rate=i<40?.6f:i<80?1.8f:1.1f;pair.Step();}
  Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 {
  Pair pair;pair.Start();for(unsigned actor=0;actor<2;++actor){auto* sequence=pair.Sequence(actor);sequence->lastScaledTime=3.2f;sequence->lastTime=Care::s_state.seededTime[actor];}
  pair.Update();Check(Care::s_state.stage==Care::Stage::Playing&&!Care::s_state.returned[0]&&!Care::s_state.returned[1]);Check(!Care::ContactReached(1,2));
  for(unsigned i=0;i<100&&!Care::ContactReached(1,2);++i)pair.Step();Check(Care::ContactReached(1,2));
 }
 {
  Pair pair;pair.Start();for(unsigned i=0;i<400&&Care::OwnsPose(1,2);++i)pair.Step(1.f/60,false);
  Check(Care::TakeResult(1,2)==Care::Result::Unavailable);
 }
 for(bool immediate:{false,true}){
  Pair pair;pair.Start();Care::Cancel(1,immediate);
  if(!immediate){Check(Care::OwnsPose(1,2));pair.Step();Check(Care::s_state.stage==Care::Stage::Fading);for(unsigned i=0;i<40&&Care::OwnsPose(1,2);++i)pair.Step();}
  Check(!Care::OwnsPose(1,2));Check(Care::TakeResult(1,2)==Care::Result::Cancelled);
 }
 {
  Pair pair;pair.Start();for(unsigned i=0;i<400&&Care::s_state.stage!=Care::Stage::Fading;++i)pair.Step();Check(Care::s_state.stage==Care::Stage::Fading);
  Care::Cancel(1,false);for(unsigned i=0;i<40&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Cancelled);
 }
 for(unsigned fault=0;fault<8;++fault){
  Pair pair;pair.Start();
  if(fault==0)pair.eligible=false;
  if(fault==1){pair.gait=14;pair.duration=2.f/3;}
  if(fault==2)pair.Replace(1);
  if(fault==3)pair.data[0].timePassed-=.1f;
  if(fault==4)pair.phase+=.2f;
  if(fault==5)pair.horseOffset=.1f;
  if(fault==6)pair.actors[1].dead=true;
  if(fault==7)pair.data[0].controllerMngr->RemoveAll();
  pair.Step();Check(!Care::OwnsPose(1,2));
  auto result=Care::TakeResult(1,2);Check(result!=Care::Result::Completed&&result!=Care::Result::None);
  for(auto& row:pair.data)for(auto& entry:row.controllerMngr->sequences)Check(entry.second->state==NiControllerSequence::kState_Inactive);
 }
 for(unsigned fault=0;fault<5;++fault){
  Pair pair;pair.Start();auto* sequence=pair.Sequence(0);
  if(fault==0)sequence->state=NiControllerSequence::kState_EaseIn;
  if(fault==1)sequence->partnerSequence=&pair.bases[0];
  if(fault==2)sequence->destFrame=1;
  if(fault==3)sequence->cycleType=NiControllerSequence::kCycle_Loop;
  if(fault==4)sequence->weight=.5f;
  pair.Update();Check(!Care::OwnsPose(1,2));Check(Care::TakeResult(1,2)==Care::Result::Unavailable);
 }
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Activate,Event::Deactivate})for(unsigned occurrence:{1u,2u})for(unsigned mutation=0;mutation<4;++mutation){
  Pair pair;ColdSources();
  if(event==Event::Deactivate)pair.Start();
  trigger=event;triggerAt=occurrence;callback=[&]{if(mutation==0)Care::Reset();else if(mutation==1)Care::Cancel(1,false);else if(mutation==2)pair.Replace(0);else pair.Replace(1);};
  if(event==Event::Deactivate)Care::Cancel(1,true);
  else {Check(pair.Request());for(unsigned i=0;i<400&&Care::OwnsPose(1,2);++i)pair.Step();}
  Check(trigger==Event::None);Check(!Care::OwnsPose(1,2));Check(Care::TakeResult(1,2)==(mutation==0?Care::Result::None:Care::Result::Cancelled));
  for(auto& row:pair.data)for(auto& entry:row.controllerMngr->sequences)Check(entry.second->state==NiControllerSequence::kState_Inactive);
 }
 Check(liveClones==0);
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Activate})for(unsigned mutation=0;mutation<5;++mutation){
  Pair pair(14);ColdSources();publishedOwner=1;trigger=event;triggerAt=1;
  callback=[&]{if(mutation==0)pair.data[0].animSequence[0]=nullptr;else if(mutation==1)pair.idle.agSequence=nullptr;
   else if(mutation==2)++published[1].identity;else if(mutation==3)publishedOwner=0;else pair.bases[0].endKeyTime+=.1f;};
  Check(pair.Request());for(unsigned i=0;i<400&&Care::OwnsPose(1,2);++i)pair.Step();
  Check(trigger==Event::None);Check(!Care::OwnsPose(1,2));Check(Care::TakeResult(1,2)==Care::Result::Cancelled);
  for(auto& row:pair.data)for(auto& entry:row.controllerMngr->sequences)Check(entry.second->state==NiControllerSequence::kState_Inactive);
 }
 for(Event event:{Event::Add,Event::Activate})for(unsigned occurrence:{1u,2u})for(unsigned mutation=0;mutation<2;++mutation){
  Pair pair;ColdSources();trigger=event;triggerAt=occurrence;NiControllerSequence* foreign=nullptr;
  callback=[&]{auto* manager=pair.data[0].controllerMngr;
   if(!mutation)manager->RemoveAll();else{
    auto item=manager->sequences.begin();Check(item!=manager->sequences.end());auto* old=item->second;
    foreign=new NiControllerSequence;foreign->refs=1;foreign->manager=manager;foreign->state=NiControllerSequence::kState_Animating;
    item->second=foreign;Release(old);
   }
  };
  Check(pair.Request());for(unsigned i=0;i<400&&Care::OwnsPose(1,2);++i)pair.Step();
  Check(trigger==Event::None);Check(!Care::OwnsPose(1,2));Check(Care::TakeResult(1,2)==Care::Result::Unavailable);
  if(foreign)Check(foreign->state==NiControllerSequence::kState_Animating);
  for(auto& row:pair.data)for(auto& entry:row.controllerMngr->sequences)if(entry.second!=foreign)Check(entry.second->state==NiControllerSequence::kState_Inactive);
 }
 {
  Pair pair;ColdSources();trigger=Event::Activate;triggerAt=1;callback=[&]{Check(!Care::Request(1,2));pair.Update();};pair.Start();
  for(unsigned i=0;i<400&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 for(unsigned failure=0;failure<5;++failure){
  Pair pair;ColdSources();failClone=failure==0;failAdd=failure==1;failActivate=failure==2?activations+1:failure==3?activations+2:0;ModelLoader::GetSingleton()->malformed=failure==4;
  Check(pair.Request());for(unsigned i=0;i<400&&Care::OwnsPose(1,2);++i)pair.Step();
  Check(Care::TakeResult(1,2)==Care::Result::Unavailable);Check(!Care::OwnsPose(1,2));
  for(auto& row:pair.data)for(auto& entry:row.controllerMngr->sequences)Check(entry.second->state==NiControllerSequence::kState_Inactive);
  failClone=failAdd=false;failActivate=0;ModelLoader::GetSingleton()->malformed=false;
 }
 {
  Pair pair;ColdSources();Check(pair.Request());pair.rate=.4f;pair.Sync();for(unsigned i=0;i<300&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Unavailable);
 }
 {
  Pair pair(14);publishedOwner=-1;Check(pair.Request());for(unsigned i=0;i<20;++i)pair.Step();Check(Care::OwnsPose(1,2));publishedOwner=1;
  for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 {
  Pair pair;pair.horseOffset=.1f;pair.Sync();Check(pair.Request());for(unsigned i=0;i<20;++i)pair.Step();Check(Care::OwnsPose(1,2));pair.horseOffset=0;
  for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 for(unsigned gait:{5u,14u})for(float difference:{-.0021f,-.0019f,.0019f,.0021f}){
  Pair pair(gait);pair.horseOffset=difference;pair.Sync();if(gait==14)publishedOwner=1;Check(pair.Request());
  bool played=false;for(unsigned i=0;i<600&&Care::OwnsPose(1,2);++i){pair.Step();played|=Care::s_state.stage==Care::Stage::Playing;}
  bool aligned=std::fabs(difference)<.002f;Check(played==aligned);Check(Care::TakeResult(1,2)==(aligned?Care::Result::Completed:Care::Result::Unavailable));
 }
 {
  Pair pair(14);Check(pair.Request());for(unsigned i=0;i<5;++i)pair.Step();publishedOwner=1;pair.Step();Check(Care::OwnsPose(1,2));
  for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 {
  Pair pair;pair.layersReady=false;Check(pair.Request());for(unsigned i=0;i<60;++i)pair.Step();Check(Care::s_state.stage==Care::Stage::Pending);
  pair.layersReady=true;for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 {
  Pair pair;pair.layersReady=false;Check(pair.Request());for(unsigned i=0;i<300&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Unavailable);
 }
 {
  Pair pair;pair.Start();pair.layersReady=false;pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Cancelled);Check(!Care::OwnsPose(1,2));
 }

 for(float rate:{.5f,1.2f}){
  Pair pair(14,.5f);publishedOwner=1;pair.rate=rate;pair.horseOffset=.001f;pair.curve=.109f;pair.Sync();
  unsigned count=clones;size_t logCount=messages.size();Check(pair.Request());
  for(unsigned i=0;i<132;++i){if(i==80)pair.curve=.003f;pair.Step();}
  Check(Care::s_state.stage==Care::Stage::Pending);Check(clones==count);Check(messages.size()==logCount+1);
  Check(messages.back().find("curve settling")!=std::string::npos);Check(messages.back().find("0.1090")!=std::string::npos);
  pair.curve=0;bool played=false;
  for(unsigned i=0;i<650&&Care::OwnsPose(1,2);++i){pair.Step();played|=Care::s_state.stage==Care::Stage::Playing;}
  Check(played);Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 {
  Pair pair(14);publishedOwner=1;pair.curve=.041f;pair.Sync();Check(pair.Request());
  unsigned count=clones;for(unsigned i=0;i<300&&Care::OwnsPose(1,2);++i){if(i%40==0)Check(!Care::Request(1,2));pair.Step();}
  Check(clones==count);Check(Care::TakeResult(1,2)==Care::Result::Unavailable);
  Check(messages[messages.size()-2].find("admission timeout stage pending gait 14")!=std::string::npos);
  Check(messages.back().find("curve settling")!=std::string::npos);
 }
 {
  Pair pair(14,.60f);publishedOwner=1;pair.curve=.109f;pair.Sync();Check(pair.Request());
  for(unsigned i=0;i<20;++i)pair.Step();
  for(float curve:{-.11f,.109f}){
   pair.phase=pair.duration-.025f;pair.curve=0;pair.Step();pair.Step();
   Check(Care::s_state.stage==Care::Stage::Pending);Check(!pair.Sequence(0)&&!pair.Sequence(1));
   pair.curve=curve;for(unsigned i=0;i<20;++i)pair.Step();
  }
  pair.curve=0;for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }

 for(unsigned fault=0;fault<5;++fault){
  Pair pair(14,.4f);publishedOwner=1;Check(pair.Request());for(unsigned i=0;i<10;++i)pair.Step();
  if(fault==0)pair.curve=.1f;
  if(fault==1)pair.horseOffset=.0025f;
  if(fault==2)pair.poseReady=false;
  if(fault==3)pair.layersReady=false;
  if(fault==4)publishedOwner=-1;
  pair.Step();pair.curve=pair.horseOffset=0;pair.poseReady=pair.layersReady=true;publishedOwner=1;
  for(unsigned i=0;i<6;++i)pair.Step();Check(Care::s_state.stage==Care::Stage::Pending);
  Check(!pair.Sequence(0)&&!pair.Sequence(1));
  for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 for(unsigned gait:{5u,14u}){
  Pair pair(gait);if(gait==14)publishedOwner=1;pair.poseReady=false;Check(pair.Request());
  unsigned count=clones;for(unsigned i=0;i<150;++i)pair.Step();
  Check(Care::s_state.stage==Care::Stage::Pending&&clones==count);pair.poseReady=true;
  for(unsigned i=0;i<650&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 {
  Pair pair;pair.poseReady=false;Check(pair.Request());for(unsigned i=0;i<300&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Unavailable);
 }
 for(unsigned intermediate:{3u,14u}){
  Pair pair;pair.poseReady=false;Check(pair.Request());for(unsigned i=0;i<100;++i)pair.Step();
  pair.gait=intermediate;pair.Step();Check(Care::s_state.stage==Care::Stage::Pending&&Care::s_state.elapsed>1.6f);
  pair.gait=14;pair.duration=2.f/3;for(auto& base:pair.bases)base.endKeyTime=pair.duration;
  pair.phase=std::fmod(pair.phase,pair.duration);pair.poseReady=true;publishedOwner=1;
  for(unsigned i=0;i<650&&Care::OwnsPose(1,2);++i)pair.Step();Check(Care::TakeResult(1,2)==Care::Result::Completed);
 }
 for(bool unsupported:{false,true}){
  Pair pair;pair.Start();if(unsupported)pair.gait=3;else pair.poseReady=false;pair.Step();
  Check(Care::TakeResult(1,2)==Care::Result::Cancelled);
 }
 Check(liveClones==0);std::printf("PASS: %u moving-care admission, native clock, return, fade and callback checks\n",checks);
}
'''
with TemporaryDirectory(prefix='horse-moving-care-') as directory:
    source = Path(directory) / 'care.cpp'
    source.write_text(fixture + production + tests)
    exe = Path(directory) / 'care'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(ROOT), str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
