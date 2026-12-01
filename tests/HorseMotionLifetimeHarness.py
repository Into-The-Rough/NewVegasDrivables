"""Exercise the production layer against manager ownership and callback mutation."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT=Path(__file__).resolve().parents[1]
production='\n'.join(line for line in (ROOT/'drivables/HorseMotion.cpp').read_text().splitlines() if not line.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdarg>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "tests/HorsePreparationFixture.h"
#include "drivables/HorseMotion.h"
#include "drivables/HorseMotionPolicy.h"
#include "drivables/SessionLimits.h"
using UInt32=unsigned;
struct NiRefObject { unsigned refs=0; virtual ~NiRefObject()=default; };
void Release(NiRefObject* object){assert(object->refs);if(!--object->refs)delete object;}
struct TempNiRefObject {
 NiRefObject* object;
 TempNiRefObject(NiRefObject* p):object(p){if(p)++p->refs;}
 ~TempNiRefObject(){if(object)Release(object);}
};
struct NiFixedString {
 const char* text=nullptr;
 static NiFixedString Intern(const char* value){return {value};}
 const char* Get()const{return text;}
};
struct NiTextKeyExtraData {
 struct TextKey {float m_fTime;NiFixedString m_kText;};
 unsigned m_uiNumKeys=2;
 TextKey entries[2]={{0,{"m:stride"}},{1.f/3,{"m:stride_half"}}};
 TextKey* m_pKeys=entries;
};
struct NiControllerManager;
enum class Event {None,Clone,Add,Activate,Deactivate};
Event trigger=Event::None;
std::function<void()> callback;
void Dispatch(Event event){if(trigger==event){trigger=Event::None;auto handler=callback;handler();}}
unsigned clones=0,liveClones=0,deactivations=0,generation=0;
bool failClone=false,failAdd=false;
std::vector<std::string> messages;
struct NiControllerSequence:NiRefObject {
 enum {kCycle_Loop,kCycle_Reverse,kCycle_Clamp};
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut};
 struct ControlledBlock {unsigned char priority=90;};
 ControlledBlock blocks[2];ControlledBlock* controlledBlocks=blocks;unsigned numControlledBlocks=2;
 void* idTags=blocks;NiTextKeyExtraData keys;NiTextKeyExtraData* textKeyData=&keys;
 unsigned state=kState_Inactive,cycleType=kCycle_Loop,word70=0,unk6C=0;
 float beginKeyTime=0,endKeyTime=2.f/3,frequency=1,weight=1,lastScaledTime=.2f;
 float lastTime=-FLT_MAX,weightedLastTime=0,offset=0,destFrame=-FLT_MAX;
 NiControllerManager* manager=nullptr;NiControllerSequence* partnerSequence=nullptr;
 bool cloned=false;
 NiControllerSequence* Clone();
 virtual bool Deactivate(float ease,bool){Dispatch(Event::Deactivate);++deactivations;state=ease>0?kState_EaseOut:kState_Inactive;if(!ease)partnerSequence=nullptr;return true;}
 bool Activate(char,bool,float value,float ease,NiControllerSequence* partner=nullptr,bool=false){
  if(state!=kState_Inactive)return false;
  state=ease>0?kState_EaseIn:kState_Animating;weight=value;partnerSequence=partner;
  Dispatch(Event::Activate);return true;
 }
 ~NiControllerSequence(){if(cloned){if(state!=kState_Inactive)Deactivate(0,false);--liveClones;}}
};
struct BSAnimGroupSequence:NiControllerSequence {};
struct NiControllerManager:NiRefObject {
 std::map<std::string,NiControllerSequence*> sequences;
 bool alive=true;
 NiControllerSequence* GetSequenceByName(const NiFixedString& name){assert(alive);auto found=sequences.find(name.Get());return found==sequences.end()?nullptr:found->second;}
 bool AddSequence(NiControllerSequence* sequence,const NiFixedString& name,bool bind){
  assert(alive&&bind);
  if(sequence->manager||failAdd)return false;
  sequence->manager=this;++sequence->refs;sequences.emplace(name.Get(),sequence);
  Dispatch(Event::Add);return true;
 }
 void RemoveAll(){auto old=std::move(sequences);sequences.clear();for(auto& row:old)Release(row.second);}
 ~NiControllerManager(){RemoveAll();alive=false;}
};
struct NiNode:NiRefObject {
 NiControllerManager* manager;
 NiNode(){refs=1;manager=new NiControllerManager;manager->refs=1;}
 ~NiNode(){Release(manager);}
};
struct TESForm {unsigned refID=0;bool IsActor()const{return true;}virtual ~TESForm()=default;};
struct Actor;
struct IdleAnim {BSAnimGroupSequence* agSequence=nullptr;};
struct AnimData {enum {kSequence_Movement=0}; BSAnimGroupSequence* animSequence[1]={}; IdleAnim* idleAnim=nullptr; Actor* actor=nullptr;NiNode* nSceneRoot=nullptr;NiControllerManager* controllerMngr=nullptr;float timePassed=0;};
struct BaseProcess {AnimData* animation=nullptr;AnimData* GetAnimData(){return animation;}};
struct Actor:TESForm {BaseProcess* baseProcess=nullptr;};
namespace Drivables {
 std::map<unsigned,TESForm*> forms;
 TESForm* LookupForm(unsigned id){auto found=forms.find(id);return found==forms.end()?nullptr:found->second;}
 namespace RideContinuation {
  struct Token {unsigned generation;Actor* actor;AnimData* animation;};
  Token Capture(Actor* actor,AnimData* animation){return {::generation,actor,animation};}
  bool Current(const Token& token){return token.actor&&token.generation==::generation&&token.actor->baseProcess->GetAnimData()==token.animation;}
 }
}
struct KFModel {BSAnimGroupSequence* controllerSequence;};
struct ModelLoader {
 BSAnimGroupSequence sources[HorseMotion::GaitCount*6],ordinary[6];KFModel models[HorseMotion::GaitCount*6],ordinaryModels[6];unsigned loaded=0;
 ModelLoader(){for(unsigned i=0;i<HorseMotion::GaitCount*6;++i){models[i].controllerSequence=&sources[i];
  const float durations[]={2.f/3,32.f/30,.8f,.6f,16.f/30,1.2f};sources[i].endKeyTime=durations[i/6];sources[i].keys.entries[1].m_fTime=durations[i/6]/2;
  if(i<6)ordinaryModels[i].controllerSequence=&ordinary[i];}}
 static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
 KFModel* LoadKFModel(const char* path){
  unsigned index=strstr(path,"SpecialIdle")?3:0;
  if(strstr(path,"left")||strstr(path,"Left"))++index;
  else if(strstr(path,"right")||strstr(path,"Right"))index+=2;
  unsigned gait=0;
  if(strstr(path,"_Walk")||strstr(path,"mtforward")||strstr(path,"mtleft")||strstr(path,"mtright"))gait=1;
  else if(strstr(path,"_Trot")||strstr(path,"mtfastforward")||strstr(path,"mtfastleft")||strstr(path,"mtfastright"))gait=2;
  else if(strstr(path,"_Gallop")||strstr(path,"mtjumploopforward")||strstr(path,"mtjumploopbackward")||strstr(path,"mtdodgeback"))gait=3;
  else if(strstr(path,"_Sprint")||strstr(path,"mtfastbackward")||strstr(path,"mtdodgeleft")||strstr(path,"mtdodgeright"))gait=4;
  if(strstr(path,"footwork"))gait=HorseMotion::Footwork;
  if(strstr(path,"mtjumploopbackward"))++index;
  if(strstr(path,"mtdodgeback"))index+=2;
  ++loaded;
  return strstr(path,"\\horse_motion\\")?&models[gait*6+index]:&ordinaryModels[index];
 }
};
template<class T> T ThisCall(unsigned address,NiControllerSequence* source){
 assert(address==0xA5D680);
 if(failClone)return nullptr;
 auto* copy=new NiControllerSequence;copy->endKeyTime=source->endKeyTime;copy->keys.entries[1].m_fTime=source->keys.entries[1].m_fTime;
 //0xa3265f/0xa32683 preserve owner and partner when no clone-map replacement exists
 copy->manager=source->manager;copy->partnerSequence=source->partnerSequence;
 copy->cloned=true;++clones;++liveClones;Dispatch(Event::Clone);return static_cast<T>(copy);
}
NiControllerSequence* NiControllerSequence::Clone(){return ThisCall<NiControllerSequence*>(0xA5D680,this);}
void Log(const char* format,...){char text[1024];va_list args;va_start(args,format);vsnprintf(text,sizeof(text),format,args);va_end(args);messages.emplace_back(text);}
namespace HorseAnimClock {void SeedPhase(NiControllerSequence* sequence,float phase,float time){sequence->lastScaledTime=phase;sequence->offset=phase/sequence->frequency-time;}}
'''
motion_fixture = fixture
motion_fixture = motion_fixture.replace(' enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut};\n', ' enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};\n')
motion_fixture = motion_fixture.replace(' float lastTime=-FLT_MAX,weightedLastTime=0,offset=0,destFrame=-FLT_MAX;\n', ' float lastTime=-FLT_MAX,weightedLastTime=0,offset=0,destFrame=-FLT_MAX,startTime=-FLT_MAX,endTime=0;\n')
motion_fixture = motion_fixture.replace(' virtual bool Deactivate(float ease,bool){Dispatch(Event::Deactivate);++deactivations;state=ease>0?kState_EaseOut:kState_Inactive;if(!ease)partnerSequence=nullptr;return true;}\n', ' virtual bool Deactivate(float ease,bool){Dispatch(Event::Deactivate);++deactivations;state=ease>0?kState_EaseOut:kState_Inactive;startTime=-FLT_MAX;endTime=ease;if(!ease)partnerSequence=nullptr;return true;}\n')
motion_fixture = motion_fixture.replace('  state=ease>0?kState_EaseIn:kState_Animating;weight=value;partnerSequence=partner;\n', '  state=ease>0?kState_EaseIn:kState_Animating;startTime=-FLT_MAX;endTime=ease;weight=value;partnerSequence=partner;\n')
motion_fixture = motion_fixture.replace('struct AnimData {enum {kSequence_Movement=0}; BSAnimGroupSequence* animSequence[1]={}; IdleAnim* idleAnim=nullptr; Actor* actor=nullptr;NiNode* nSceneRoot=nullptr;NiControllerManager* controllerMngr=nullptr;float timePassed=0;};\n', 'struct AnimData {enum {kSequence_Movement=0}; BSAnimGroupSequence* animSequence[8]={}; BSAnimGroupSequence* animSeq100=nullptr; IdleAnim* idleAnim=nullptr; IdleAnim* queuedIdleAnim=nullptr; Actor* actor=nullptr;NiNode* nSceneRoot=nullptr;NiControllerManager* controllerMngr=nullptr;float timePassed=0;};\n')

tests=r'''
struct Pair {
 Actor horse,rider;BaseProcess processes[2];AnimData data[2];BSAnimGroupSequence bases[2];IdleAnim idle;
 Pair(){
  Actor* actors[2]={&horse,&rider};
  for(unsigned i=0;i<2;++i){actors[i]->refID=i+1;actors[i]->baseProcess=&processes[i];processes[i].animation=&data[i];data[i].actor=actors[i];Replace(i);Drivables::forms[i+1]=actors[i];}
 }
 void Replace(unsigned i){
  NiNode* old=data[i].nSceneRoot;data[i].nSceneRoot=new NiNode;data[i].controllerMngr=data[i].nSceneRoot->manager;
  data[i].animSequence[0]=&bases[i];idle.agSequence=&bases[1];data[1].idleAnim=&idle;
  bases[i].manager=data[i].controllerMngr;bases[i].state=NiControllerSequence::kState_Animating;
  if(old)Release(old);
 }
 HorseMotion::Frame Frame(){return {{&horse,&data[0],&bases[0]},{&rider,&data[1],&bases[1]},.5f,1,1.f/60,true,true};}
 void AdoptOrdinary(){for(unsigned i=0;i<6;++i){auto& source=ModelLoader::GetSingleton()->ordinary[i];source.manager=data[i/3].controllerMngr;source.state=NiControllerSequence::kState_Animating;}}
 ~Pair(){HorseMotion::Clear(0);for(auto& source:ModelLoader::GetSingleton()->ordinary){source.manager=nullptr;source.state=NiControllerSequence::kState_Inactive;}for(auto& row:data)Release(row.nSceneRoot);Drivables::forms.clear();}
};
void Tick(Pair& pair,float dt){
 for(auto& data:pair.data){
  data.timePassed+=dt;
  for(auto& entry:data.controllerMngr->sequences){
   auto* seq=entry.second;if(!seq->state)continue;
   if(seq->startTime==-FLT_MAX){seq->startTime=data.timePassed;seq->endTime+=data.timePassed;}
   seq->lastTime=data.timePassed;
   if(seq->state==NiControllerSequence::kState_EaseIn&&data.timePassed>=seq->endTime)seq->state=NiControllerSequence::kState_Animating;
   if(seq->state==NiControllerSequence::kState_EaseOut&&data.timePassed>=seq->endTime)seq->Deactivate(0,false);
  }
 }
}
bool Logged(const char* text){for(const auto& message:messages)if(message.find(text)!=std::string::npos)return true;return false;}
int main(int argc,char**){
 {
  Pair pair;
  assert(!HorseMotion::Available()&&ModelLoader::GetSingleton()->loaded==0);
  if(argc==1)pair.AdoptOrdinary();
  HorseMotion::RequestSources();while(HorseMotion::PrepareSource()){}
  if(argc>1)pair.AdoptOrdinary();
  assert(HorseMotion::Available());
 }

 {
  Pair pair;auto frame=pair.Frame();frame.overlayActive=true;
  unsigned initial=clones;HorseMotion::Update(0,frame);
  assert(clones==initial+6&&!HorseMotion::s_states[0].active);
  assert(HorseMotion::Prepared(&pair.horse,frame.gait));
  assert(HorseMotion::ReadStatus(0).waitingForOverlay&&!HorseMotion::OverlayReady(0));
  frame.overlayActive=false;HorseMotion::Update(0,frame);
  assert(HorseMotion::s_states[0].active&&!HorseMotion::OverlayReady(0));
  Tick(pair,.01f);Tick(pair,.2f);assert(HorseMotion::OverlayReady(0));
  float heldCurve=HorseMotion::ReadStatus(0).curve;
  frame.gait=HorseMotion::Gallop;frame.overlayActive=true;frame.yawRate=-1;
  for(unsigned i=0;i<40;++i){
   HorseMotion::Update(0,frame);Tick(pair,.01f);
   assert(HorseMotion::ReadStatus(0).waitingForOverlay&&!HorseMotion::OverlayReady(0));
   assert(HorseMotion::s_states[0].active&&!HorseMotion::s_states[0].fading);
   assert(HorseMotion::s_states[0].gait==HorseMotion::Canter);
   assert(HorseMotion::ReadStatus(0).curve==heldCurve);
  }
  frame.overlayActive=false;HorseMotion::Update(0,frame);
  assert(HorseMotion::s_states[0].active&&!HorseMotion::s_states[0].fading);
  assert(!HorseMotion::OverlayReady(0));
  for(unsigned i=0;i<HorseMotion::GaitCount*6;++i){Tick(pair,frame.dt);HorseMotion::Update(0,frame);}
  assert(HorseMotion::s_states[0].active&&HorseMotion::s_states[0].gait==HorseMotion::Gallop);
  assert(HorseMotion::OverlayReady(0));
  HorseMotion::Clear(0);assert(!HorseMotion::ReadStatus(0).waitingForOverlay);
 }
 {
  Pair pair;
  if(argc>1)assert(HorseMotion::Available());
  pair.AdoptOrdinary();
  assert(HorseMotion::Available());
  unsigned initialClones=clones;
  auto frame=pair.Frame();HorseMotion::Update(0,frame);assert(liveClones==6&&HorseMotion::s_states[0].active);
  for(auto& source:ModelLoader::GetSingleton()->sources)assert(!source.manager&&!source.partnerSequence);
  for(unsigned i=0;i<6;++i)assert(ModelLoader::GetSingleton()->ordinary[i].manager==pair.data[i/3].controllerMngr);
  for(unsigned i=0;i<1000;++i){pair.bases[0].frequency=pair.bases[1].frequency=.6f+i*.001f;HorseMotion::Update(0,frame);}
  assert(clones==initialClones+6);
  for(unsigned a=0;a<3;++a)HorseMotion::Sequence(HorseMotion::s_states[0].actors[0],a)->state=NiControllerSequence::kState_Animating;
  HorseMotion::PoseClock published;
  auto* leader=HorseMotion::Sequence(HorseMotion::s_states[0].actors[0],0);
  leader->lastScaledTime=.456f;pair.bases[0].lastScaledTime=.123f;
  assert(HorseMotion::PublishedPose(0,&pair.horse,&pair.data[0],published)==1);
  assert(published.time[0]==.456f&&published.frequency==leader->frequency);
  for(unsigned a=0;a<3;++a)HorseMotion::Sequence(HorseMotion::s_states[0].actors[1],a)->state=NiControllerSequence::kState_Animating;
  auto* riderLeader=HorseMotion::Sequence(HorseMotion::s_states[0].actors[1],0);
  riderLeader->lastScaledTime=.567f;pair.bases[1].lastScaledTime=.234f;
  assert(HorseMotion::PublishedRiderPose(0,&pair.rider,&pair.data[1],published)==1);
  assert(published.time[0]==.567f&&published.frequency==riderLeader->frequency);
  assert(HorseMotion::PublishedRiderPose(0,&pair.horse,&pair.data[0],published)==-1);
  riderLeader->state=NiControllerSequence::kState_EaseIn;
  assert(HorseMotion::PublishedRiderPose(0,&pair.rider,&pair.data[1],published)==-1);
  riderLeader->state=NiControllerSequence::kState_Animating;
  leader->state=NiControllerSequence::kState_EaseIn;
  assert(HorseMotion::PublishedPose(0,&pair.horse,&pair.data[0],published)==-1);
  leader->state=NiControllerSequence::kState_Animating;

  for(auto& row:pair.data)for(unsigned anchor=1;anchor<3;++anchor){auto* follower=row.controllerMngr->GetSequenceByName(HorseMotion::Names()[anchor]);assert(follower->frequency==1&&follower->partnerSequence==row.controllerMngr->GetSequenceByName(HorseMotion::Names()[0]));}
  frame.eligible=false;HorseMotion::Update(0,frame);assert(!HorseMotion::s_states[0].active);
  leader->state=NiControllerSequence::kState_EaseOut;
  assert(HorseMotion::PublishedPose(0,&pair.horse,&pair.data[0],published)==-1);
  for(unsigned a=0;a<3;++a)HorseMotion::Sequence(HorseMotion::s_states[0].actors[0],a)->state=NiControllerSequence::kState_Inactive;
  assert(HorseMotion::PublishedPose(0,&pair.horse,&pair.data[0],published)==0);
  riderLeader->state=NiControllerSequence::kState_EaseOut;
  assert(HorseMotion::PublishedRiderPose(0,&pair.rider,&pair.data[1],published)==-1);
  for(unsigned a=0;a<3;++a)HorseMotion::Sequence(HorseMotion::s_states[0].actors[1],a)->state=NiControllerSequence::kState_Inactive;
  assert(HorseMotion::PublishedRiderPose(0,&pair.rider,&pair.data[1],published)==0);

  HorseMotion::Clear(0);for(auto& row:pair.data)for(auto& item:row.controllerMngr->sequences)assert(item.second->state==NiControllerSequence::kState_Inactive);
  frame.eligible=true;HorseMotion::Update(0,frame);assert(HorseMotion::s_states[0].active&&clones==initialClones+6);
  pair.Replace(0);HorseMotion::Update(0,pair.Frame());assert(HorseMotion::s_states[0].active&&liveClones==6);
  //same actor/data/root/manager addresses, changed manager contents
  pair.data[0].controllerMngr->RemoveAll();HorseMotion::Update(0,pair.Frame());assert(!HorseMotion::s_states[0].active);
  HorseMotion::Update(0,pair.Frame());assert(HorseMotion::s_states[0].active&&liveClones==6);
 }
 assert(liveClones==0);
 {
  Pair pair;auto frame=pair.Frame();
  for(unsigned cycle=0;cycle<3;++cycle)for(unsigned gait=0;gait<HorseMotion::GaitCount;++gait){
   frame.gait=gait;HorseMotion::Update(0,frame);
   for(unsigned tick=0;tick<30;++tick){Tick(pair,1.f/60);HorseMotion::Update(0,frame);}
   assert(HorseMotion::s_states[0].active);
   assert(HorseMotion::s_states[0].gait==gait);
   auto status=HorseMotion::ReadStatus(0);
   assert(status.active&&!status.busy&&!status.cancel&&status.gait==gait);
   assert(status.curve==HorseMotion::s_states[0].curve.value);
   assert(!HorseMotion::ReadStatus(Drivables::kMaxAiSessions+1).active);
   for(unsigned actor=0;actor<2;++actor)for(unsigned bank=0;bank<HorseMotion::GaitCount;++bank)for(unsigned a=0;a<3;++a){
    auto* seq=HorseMotion::Sequence(HorseMotion::s_states[0].actors[actor],a,bank);
    if(bank==gait){assert(seq&&seq->state!=NiControllerSequence::kState_Inactive);seq->state=NiControllerSequence::kState_Animating;
     for(unsigned b=0;b<seq->numControlledBlocks;++b)assert(seq->controlledBlocks[b].priority==(actor?95:60));
    }
    else if(seq)assert(seq->state==NiControllerSequence::kState_Inactive);
   }
   HorseMotion::PoseClock clock;assert(HorseMotion::PublishedPose(0,&pair.horse,&pair.data[0],clock)==1&&clock.gait==gait);
   assert(HorseMotion::FootworkReady(0)==(gait==HorseMotion::Footwork));
   if(gait==HorseMotion::Footwork){
    for(float side:{-1.f,-.5f,0.f,.5f,1.f}){
     frame.footworkSide=side;HorseMotion::Update(0,frame);
     for(unsigned actor=0;actor<2;++actor)for(unsigned a=0;a<3;++a){
      auto* seq=HorseMotion::Sequence(HorseMotion::s_states[0].actors[actor],a,gait);
      float expected=a==0?1-std::fabs(side):a==1?std::fmax(0.f,-side):std::fmax(0.f,side);
      assert(seq->weight==expected&&seq->frequency==1);
     }
    }
    frame.footworkSide=0;
   }

  }
  assert(liveClones==HorseMotion::GaitCount*6);
  frame.gait=HorseMotion::GaitCount;HorseMotion::Update(0,frame);
  assert(!HorseMotion::s_states[0].active&&HorseMotion::s_states[0].fading);
  auto status=HorseMotion::ReadStatus(0);assert(!status.active&&status.fading&&!status.busy);
  for(unsigned actor=0;actor<2;++actor)for(unsigned a=0;a<3;++a)
   assert(HorseMotion::Sequence(HorseMotion::s_states[0].actors[actor],a,HorseMotion::GaitCount-1)->state==NiControllerSequence::kState_EaseOut);
 }
 assert(liveClones==0);

 {
  Pair pair;auto frame=pair.Frame();HorseMotion::Update(0,frame);
  Tick(pair,.01f);Tick(pair,.04f);
  auto& state=HorseMotion::s_states[0];auto* seq=HorseMotion::Sequence(state.actors[0],0,state.gait);
  float level=HorseMotion::EaseLevel(seq,pair.data[0].timePassed);
  assert(level>0&&level<1);
  frame.eligible=false;HorseMotion::Update(0,frame);
  assert(std::fabs(HorseMotion::EaseLevel(seq,pair.data[0].timePassed)-level)<.00001f);
  float oldEnd=seq->endTime;
  //the native pivot is queued after the outgoing movement starts releasing.
  pair.bases[0].state=NiControllerSequence::kState_EaseIn;
  pair.bases[0].startTime=pair.data[0].timePassed;
  pair.bases[0].endTime=pair.data[0].timePassed+2.f/3;
  HorseMotion::Update(0,frame);
  assert(seq->endTime>oldEnd&&seq->endTime>pair.bases[0].endTime);
  assert(std::fabs(HorseMotion::EaseLevel(seq,pair.data[0].timePassed)-level)<.00001f);
  float held=seq->endTime;
  HorseMotion::Update(0,frame);assert(std::fabs(seq->endTime-held)<.00001f);
 }
 {
  Pair pair;auto frame=pair.Frame();frame.yawRate=1;
  for(unsigned i=0;i<180;++i){HorseMotion::Update(0,frame);Tick(pair,frame.dt);}
  auto& state=HorseMotion::s_states[0];assert(state.curve.value>.99f);
  unsigned oldGait=state.gait;auto* old=HorseMotion::Sequence(state.actors[0],0,oldGait);
  frame.gait=HorseMotion::Walk;frame.yawRate=-1;
  HorseMotion::Update(0,frame);assert(!state.fading&&state.active&&state.outgoing==oldGait);
  unsigned count=deactivations;
  //the outgoing stride stays fully eased while its weight transfers to the new gait.
  for(unsigned i=0;i<5;++i){Tick(pair,frame.dt);HorseMotion::Update(0,frame);assert(old->state==NiControllerSequence::kState_Animating);}
  assert(deactivations==count&&state.curve.value<.99f);
  for(unsigned i=0;i<120;++i){Tick(pair,frame.dt);HorseMotion::Update(0,frame);}
  assert(state.active&&state.gait==HorseMotion::Walk&&state.curve.value<-.99f);
 }

 for(Event event:{Event::Clone,Event::Add,Event::Activate,Event::Deactivate})for(unsigned nth=1;nth<=6;++nth)for(unsigned change=0;change<5;++change){
  Pair pair;auto frame=pair.Frame();
  for(unsigned i=0;i<60;++i){HorseMotion::Update(0,frame);Tick(pair,frame.dt);}
  frame.gait=HorseMotion::Walk;
  unsigned seen=0;trigger=event;
  callback=[&]{
   if(++seen<nth){trigger=event;return;}
   HorseMotion::PoseClock observed;assert(HorseMotion::PublishedPose(0,&pair.horse,&pair.data[0],observed)==-1);
   if(change==0)HorseMotion::Clear(0);
   else if(change==1)pair.Replace(0);
   else if(change==2)++generation;
   else if(change==3)pair.data[0].animSequence[0]=nullptr;
   else pair.data[0].controllerMngr->RemoveAll();
  };
  for(unsigned i=0;i<30&&seen<nth;++i){HorseMotion::Update(0,frame);Tick(pair,frame.dt);}
  if(!(seen==nth&&trigger==Event::None&&!HorseMotion::s_states[0].active))fprintf(stderr,"event %u nth %u change %u seen %u active %u\n",unsigned(event),nth,change,seen,HorseMotion::s_states[0].active);
  assert(seen==nth&&trigger==Event::None&&!HorseMotion::s_states[0].active);
  for(auto& data:pair.data)for(auto& entry:data.controllerMngr->sequences){if(entry.second->state)fprintf(stderr,"remaining event %u nth %u change %u seq %s state %u\n",unsigned(event),nth,change,entry.first.c_str(),entry.second->state);assert(!entry.second->state);}
  callback={};
 }
 assert(liveClones==0);
 for(Event event:{Event::Clone,Event::Add,Event::Activate,Event::Deactivate})for(unsigned change=0;change<4;++change){
  Pair pair;auto frame=pair.Frame();
  if(event==Event::Deactivate)HorseMotion::Update(0,frame);
  trigger=event;
  callback=[&]{HorseMotion::PoseClock observed;assert(HorseMotion::PublishedPose(0,&pair.horse,&pair.data[0],observed)==-1);if(change==0)HorseMotion::Clear(0);else if(change==1)pair.Replace(0);else if(change==2)++generation;else pair.data[0].animSequence[0]=nullptr;};
  if(event==Event::Deactivate)HorseMotion::Clear(0);else HorseMotion::Update(0,frame);
  assert(trigger==Event::None&&!HorseMotion::s_states[0].active);
  callback={};
 }
 assert(liveClones==0);
 for(unsigned anchor=0;anchor<HorseMotion::GaitCount*6;++anchor){
  Pair pair;auto& source=ModelLoader::GetSingleton()->sources[anchor];
  source.manager=pair.data[(anchor%6)/3].controllerMngr;messages.clear();
  auto frame=pair.Frame();frame.gait=anchor/6;HorseMotion::Update(0,frame);
  assert(!HorseMotion::s_states[0].active&&!HorseMotion::Prepared(&pair.horse,frame.gait)&&Logged("stage source"));
  assert(source.manager==pair.data[(anchor%6)/3].controllerMngr);
  source.manager=nullptr;
 }
 for(unsigned failure=0;failure<2;++failure){
  Pair pair;failClone=failure==0;failAdd=failure==1;messages.clear();
  HorseMotion::Update(0,pair.Frame());
  assert(!HorseMotion::s_states[0].active&&!HorseMotion::Prepared(&pair.horse,pair.Frame().gait));
  assert(Logged(failClone?"stage clone ":"stage add "));
  failClone=failAdd=false;
  unsigned before=clones;HorseMotion::Update(0,pair.Frame());assert(clones==before);
 }
 assert(liveClones==0&&ModelLoader::GetSingleton()->loaded==HorseMotion::GaitCount*6);
 std::puts("horse motion lifetime: source isolation before/after adoption, changed source ownership, failure diagnostics, manager/content replacement and callback teardown passed");
}
'''
with TemporaryDirectory(prefix='horse-motion-') as directory:
    source=Path(directory)/'motion.cpp'
    source.write_text(motion_fixture+production+tests)
    exe=Path(directory)/'motion'
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(ROOT),str(source),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    subprocess.run([str(exe),'adopt-after-load'],check=True)
