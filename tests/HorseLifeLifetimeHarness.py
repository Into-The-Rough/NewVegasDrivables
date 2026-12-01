"""Exercise production horse-life code against native ownership/callback fixtures."""
import ast
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT=Path(__file__).resolve().parents[1]
module=ast.parse((ROOT/'tests/HorseMotionLifetimeHarness.py').read_text())
fixture=next(ast.literal_eval(n.value) for n in module.body if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=='fixture' for t in n.targets))
fixture=fixture.replace('#include "drivables/HorseMotion.h"','#include "drivables/HorseLife.h"\n#include "drivables/HorseLifePolicy.h"\n#include <set>')
fixture=fixture.replace('static NiFixedString Intern(const char* value){return {value};}','static NiFixedString Intern(const char* value){static std::set<std::string> pool;return {pool.insert(value).first->c_str()};}')
fixture=fixture.replace('const char* Get()const{return text;}','const char* Get()const{return text?text:"NULL";}')
fixture=fixture.replace('unsigned m_uiNumKeys=2;','unsigned m_uiNumKeys=4;').replace('TextKey entries[2]={{0,{"m:stride"}},{1.f/3,{"m:stride_half"}}};','TextKey entries[4]={{0,{"start"}},{0,{"m:stride"}},{1.f/3,{"m:stride_half"}},{2.f/3,{"end"}}};')
fixture=fixture.replace('Event {None,Clone,Add,Activate,Deactivate}','Event {None,Load,Clone,Add,Activate,Deactivate}')
fixture=fixture.replace('void* idTags=blocks;','struct IDTag {NiFixedString m_kAVObjectName,m_kCtlrType;}; IDTag tags[4];IDTag* idTags=tags;')
fixture=fixture.replace('ControlledBlock blocks[2]','ControlledBlock blocks[4]')
fixture=fixture.replace('using UInt32=unsigned;', 'using UInt32=unsigned;using UInt8=unsigned char;')
start=fixture.index('struct ModelLoader {');end=fixture.index('template<class T>',start)
fixture=fixture[:start]+r'''
struct ModelLoader {
 BSAnimGroupSequence sources[104];KFModel models[104];unsigned loaded=0;
 ModelLoader(){for(unsigned i=0;i<104;++i)models[i].controllerSequence=&sources[i];}
 static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
 KFModel* LoadKFModel(const char* path){
  assert(std::strstr(path,"Meshes\\drivables\\hap_horse\\life\\")==path&&loaded<104);
  auto& model=models[loaded++];auto& seq=*model.controllerSequence;
  bool rider=std::strstr(path,"rider_")!=nullptr;
  seq.numControlledBlocks=rider?2:4;
  const char* names[]={"DrvHorseReinGripL","DrvHorseReinGripR","DrvHorseReinGuideL","DrvHorseReinGuideR"};
  for(unsigned i=0;i<seq.numControlledBlocks;++i){seq.blocks[i].priority=97;seq.tags[i]={{rider?(i?"Bip01 Head":"Bip01 Spine"):names[i]},{"NiTransformController"}};}
  if(std::strstr(path,"_Idle_")){seq.endKeyTime=30;seq.keys.entries[2].m_fTime=15;seq.keys.entries[3].m_fTime=30;}
  Dispatch(Event::Load);return &model;
 }
};
template<size_t N,class... Args> int sprintf_s(char (&out)[N],const char* format,Args...args){return std::snprintf(out,N,format,args...);}
''' +fixture[end:]
fixture=fixture.replace('auto* copy=new NiControllerSequence;', 'auto* copy=new NiControllerSequence;copy->numControlledBlocks=source->numControlledBlocks;for(unsigned i=0;i<source->numControlledBlocks;++i){copy->blocks[i]=source->controlledBlocks[i];copy->tags[i]=source->idTags[i];}')
fixture=fixture.replace('copy->keys.entries[1].m_fTime=source->keys.entries[1].m_fTime;', 'for(unsigned i=0;i<source->keys.m_uiNumKeys;++i)copy->keys.entries[i]=source->keys.entries[i];')
fixture=fixture.replace('unsigned clones=0,', 'bool failActivate=false;\nunsigned clones=0,')
fixture=fixture.replace('if(sequence->manager||failAdd)return false;', 'if(sequence->manager)return false;if(failAdd){failAdd=false;return false;}')
fixture=fixture.replace('if(state!=kState_Inactive)return false;', 'if(failActivate){failActivate=false;return false;}if(state!=kState_Inactive)return false;')
fixture=fixture.replace('float lastTime=-FLT_MAX,weightedLastTime=0,offset=0,destFrame=-FLT_MAX;', 'float lastTime=-FLT_MAX,weightedLastTime=0,offset=0,destFrame=-FLT_MAX,startTime=-FLT_MAX,endTime=0;')
fixture=fixture.replace('state=ease>0?kState_EaseOut:kState_Inactive;', 'state=ease>0?kState_EaseOut:kState_Inactive;startTime=-FLT_MAX;endTime=ease;')
fixture=fixture.replace('state=ease>0?kState_EaseIn:kState_Animating;', 'state=ease>0?kState_EaseIn:kState_Animating;startTime=-FLT_MAX;endTime=ease;')
production='\n'.join(line for line in (ROOT/'drivables/HorseLife.cpp').read_text().splitlines() if not line.startswith('#include'))
tests=r'''
NiControllerSequence* AddPivot(AnimData& data,unsigned side,unsigned state){
 const char* paths[]={"Meshes\\Drivables\\HAP_Horse\\actions\\turn_left.kf","Meshes\\Drivables\\HAP_Horse\\actions\\turn_right.kf"};
 auto* seq=new NiControllerSequence;seq->state=state;
 assert(data.controllerMngr->AddSequence(seq,NiFixedString::Intern(paths[side]),true));return seq;
}
//0xa37260: only the highest two priority groups contribute; highest ease gates both.
float TurnWeight(unsigned lifePriority,float lifeEase,float turnEase){
 struct Item{unsigned priority;float weight,ease;};
 Item items[]={{lifePriority,1,lifeEase},{60,1,turnEase},{20,1,1}};
 unsigned high=0,next=0;
 for(auto& i:items)if(i.ease>0){if(i.priority>high){next=high;high=i.priority;}else if(i.priority<high&&i.priority>next)next=i.priority;}
 float highSum=0,nextSum=0,highEase=0;
 for(auto& i:items)if(i.ease>0){if(i.priority==high){highSum+=i.weight*i.ease;highEase=std::max(highEase,i.ease);}else if(i.priority==next)nextSum+=i.weight*i.ease;}
 float denominator=highSum*highEase+nextSum*(1-highEase);
 return (60==high?turnEase*highEase:60==next?turnEase*(1-highEase):0)/denominator;
}
struct Pair {
 unsigned slot;Actor horse,rider;BaseProcess processes[2];AnimData data[2];BSAnimGroupSequence bases[2];IdleAnim idle;
 Pair(unsigned index=0):slot(index){
  Actor* actors[]={&horse,&rider};
  for(unsigned i=0;i<2;++i){actors[i]->refID=100+slot*2+i;actors[i]->baseProcess=&processes[i];processes[i].animation=&data[i];data[i].actor=actors[i];Replace(i);Drivables::forms[actors[i]->refID]=actors[i];}
 }
 void Replace(unsigned i){auto* old=data[i].nSceneRoot;data[i].nSceneRoot=new NiNode;data[i].controllerMngr=data[i].nSceneRoot->manager;
  data[i].animSequence[0]=&bases[i];idle.agSequence=&bases[1];data[1].idleAnim=&idle;bases[i].manager=data[i].controllerMngr;bases[i].state=NiControllerSequence::kState_Animating;if(old)Release(old);
 }
 HorseLife::Frame Frame(unsigned gait=HorseLife::Walk){return {&horse,&rider,&data[0],&data[1],&bases[1],gait,60,.5f,1.f/60,true,true,false,{1,0,0}};}
 ~Pair(){HorseLife::Clear(slot);for(auto& row:data){Drivables::forms.erase(row.actor->refID);Release(row.nSceneRoot);}}
};
int main(){
 {
  Pair pair;trigger=Event::Load;callback=[&]{HorseLife::Clear(0);++generation;};
  HorseLife::RequestSources(false);assert(HorseLife::PrepareSource());
  assert(trigger==Event::None&&!HorseLife::s_states[0].active&&liveClones==0);
  callback={};while(HorseLife::PrepareSource()){}
  assert(ModelLoader::GetSingleton()->loaded==104);
 }

 for(float level:{0.f,.01f,.25f,.75f,1.f}){
  Pair pair;auto frame=pair.Frame();HorseLife::Update(0,frame);
  for(unsigned actor=0;actor<2;++actor){
   pair.data[actor].timePassed=10;
   for(unsigned anchor=0;anchor<3;++anchor){
    auto* seq=HorseLife::Sequence(HorseLife::s_states[0].contexts[actor],actor,HorseLife::Walk,anchor);
    seq->state=NiControllerSequence::kState_EaseIn;seq->lastTime=10;
    seq->startTime=10-level*.18f;seq->endTime=10+(1-level)*.18f;
   }
  }
  frame.eligible=false;HorseLife::Update(0,frame);
  for(unsigned actor=0;actor<2;++actor)for(unsigned anchor=0;anchor<3;++anchor){
   auto* seq=HorseLife::Sequence(HorseLife::s_states[0].contexts[actor],actor,HorseLife::Walk,anchor);
   assert(seq->state==NiControllerSequence::kState_EaseOut);
   assert(std::fabs((seq->endTime-10)/(seq->endTime-seq->startTime)-level)<.00001f);
  }
 }
 //the incoming pivot must own the full blend before the rest tier disappears.
 for(unsigned fps:{30u,60u,144u}){
  float previous=0;bool oldDip=false;float oldPrevious=0;
  for(unsigned frame=0;frame<=fps;++frame){
   float time=float(frame)/fps;
   float incoming=std::min(1.f,std::max(0.f,(time-.04f)/(20.f/30)));
   float outgoing=std::max(0.f,1-time/.8f);
   float weight=TurnWeight(HorseLife::kHorseIdlePriority,outgoing,incoming);
   assert(weight+1.e-6f>=previous);previous=weight;
   if(time<.12f)assert(weight<.04f);
   float oldWeight=TurnWeight(60,std::max(0.f,1-time/.18f),incoming);
   if(oldWeight+.00001f<oldPrevious)oldDip=true;
   oldPrevious=oldWeight;
  }
  assert(previous>.999f&&oldDip);
 }
 //the native idle slot can be empty for the whole fade; wait for sequence state, not a timer.
 for(unsigned side=0;side<2;++side)for(unsigned state=1;state<=5;++state){
  Pair pair;auto frame=pair.Frame(HorseLife::Idle);auto* pivot=AddPivot(pair.data[0],side,state);
  assert(!pair.data[0].idleAnim);unsigned before=clones;
  for(unsigned i=0;i<120;++i){frame.dt=i%2?.01f:.025f;HorseLife::Update(0,frame);assert(!HorseLife::s_states[0].active&&HorseLife::WaitingForPivot(0));}
  assert(clones==before);
  pivot->state=NiControllerSequence::kState_Inactive;HorseLife::Update(0,frame);
  assert(HorseLife::s_states[0].active&&!HorseLife::WaitingForPivot(0));
 }
 {
  Pair pair;auto frame=pair.Frame(HorseLife::Idle);
  auto* left=AddPivot(pair.data[0],0,NiControllerSequence::kState_EaseOut);
  auto* right=AddPivot(pair.data[0],1,NiControllerSequence::kState_EaseOut);
  HorseLife::Update(0,frame);assert(HorseLife::WaitingForPivot(0));
  left->state=NiControllerSequence::kState_Inactive;HorseLife::Update(0,frame);
  assert(HorseLife::WaitingForPivot(0)&&!HorseLife::s_states[0].active);
  right->state=NiControllerSequence::kState_Inactive;HorseLife::Update(0,frame);
  assert(HorseLife::s_states[0].active);
 }
 {
  Pair pair;AddPivot(pair.data[0],0,NiControllerSequence::kState_EaseOut);
  HorseLife::Update(0,pair.Frame(HorseLife::Idle));assert(HorseLife::WaitingForPivot(0));
  pair.Replace(0);HorseLife::Update(0,pair.Frame(HorseLife::Idle));
  assert(HorseLife::s_states[0].active&&!HorseLife::WaitingForPivot(0));
 }
 {
  Pair pair;AddPivot(pair.data[0],0,NiControllerSequence::kState_EaseOut);
  HorseLife::Update(0,pair.Frame());assert(HorseLife::s_states[0].active&&!HorseLife::WaitingForPivot(0));
 }
 for(Event event:{Event::Clone,Event::Add,Event::Activate}){
  Pair pair;trigger=event;callback=[&]{AddPivot(pair.data[0],0,NiControllerSequence::kState_EaseOut);};
  HorseLife::Update(0,pair.Frame(HorseLife::Idle));assert(!HorseLife::s_states[0].active);
  trigger=Event::None;
 }
 assert(liveClones==0);
 {
  Pair pair;auto frame=pair.Frame();HorseLife::Update(0,frame);assert(HorseLife::s_states[0].active&&liveClones==6);
  assert(HorseLife::PoseActive(0));
  unsigned initial=clones;
  for(unsigned i=0;i<1000;++i){frame.speed=i*.1f;HorseLife::Update(0,frame);}
  assert(clones==initial);
  for(unsigned actor=0;actor<2;++actor)for(unsigned a=1;a<3;++a){auto* seq=HorseLife::Sequence(HorseLife::s_states[0].contexts[actor],actor,HorseLife::Walk,a);assert(seq->frequency==1&&seq->partnerSequence==HorseLife::Sequence(HorseLife::s_states[0].contexts[actor],actor,HorseLife::Walk,0));}
  frame.eligible=false;HorseLife::Update(0,frame);assert(!HorseLife::s_states[0].active);
  assert(HorseLife::PoseActive(0));
  for(unsigned actor=0;actor<2;++actor)for(unsigned a=0;a<3;++a)
   HorseLife::Sequence(HorseLife::s_states[0].contexts[actor],actor,HorseLife::Walk,a)->state=NiControllerSequence::kState_Inactive;
  assert(!HorseLife::PoseActive(0));
  auto* lastFade=HorseLife::Sequence(HorseLife::s_states[0].contexts[1],1,HorseLife::Walk,2);
  lastFade->state=NiControllerSequence::kState_EaseOut;assert(HorseLife::PoseActive(0));
  lastFade->state=NiControllerSequence::kState_Inactive;assert(!HorseLife::PoseActive(0));
  HorseLife::Clear(0);assert(!HorseLife::PoseActive(0));frame.eligible=true;HorseLife::Update(0,frame);assert(clones==initial&&HorseLife::s_states[0].active);
  pair.Replace(0);HorseLife::Update(0,pair.Frame());assert(HorseLife::s_states[0].active&&liveClones==6);
  pair.data[0].controllerMngr->RemoveAll();HorseLife::Update(0,pair.Frame());assert(!HorseLife::s_states[0].active);
  HorseLife::Update(0,pair.Frame());assert(HorseLife::s_states[0].active&&liveClones==6);
  HorseLife::Update(0,pair.Frame(HorseLife::Idle));assert(HorseLife::s_states[0].active&&liveClones==14);
  for(unsigned actor=0;actor<2;++actor)for(unsigned a=0;a<4;++a){
   auto* seq=HorseLife::Sequence(HorseLife::s_states[0].contexts[actor],actor,HorseLife::Idle,a);
   auto* source=HorseLife::Asset(actor,HorseLife::Idle,a).model->controllerSequence;
   for(unsigned b=0;b<seq->numControlledBlocks;++b){assert(seq->controlledBlocks[b].priority==(actor?97:59));assert(source->controlledBlocks[b].priority==97);}
   if(!actor){unsigned priority=seq->controlledBlocks[0].priority;
    assert(std::fabs(TurnWeight(priority,.000001f,1)-TurnWeight(priority,0,1))<.00001f);
    assert(std::fabs(TurnWeight(priority,.000001f,1)-TurnWeight(priority,0,1))<.00001f);
   }
  }
  assert(TurnWeight(97,.000001f,.27f)-TurnWeight(97,0,.27f)>.9f);
  assert(TurnWeight(97,.000001f,.6f)-TurnWeight(97,0,.6f)>.5f);
  auto curve=pair.Frame(HorseLife::Canter);curve.continuousCanter=true;curve.curves[0]=.5f;curve.curves[1]=.2f;curve.curves[2]=.3f;
  HorseLife::Update(0,curve);assert(HorseLife::s_states[0].active&&liveClones==32);
  Pair companion(1);HorseLife::Update(1,companion.Frame());assert(HorseLife::s_states[1].active);
  HorseLife::Clear(0);assert(HorseLife::s_states[1].active);
 }
 assert(liveClones==0);
 for(Event event:{Event::Clone,Event::Add,Event::Activate,Event::Deactivate})for(unsigned change=0;change<5;++change){
  Pair pair;auto frame=pair.Frame();
  if(event==Event::Deactivate)HorseLife::Update(0,frame);
  callback=[&]{
   HorseLife::Update(0,pair.Frame());
   if(change==0)HorseLife::Clear(0);
   if(change==1){++generation;HorseLife::Clear(0);}
   if(change==2)pair.Replace(0);
   if(change==3)pair.Replace(1);
   if(change==4){pair.data[1].idleAnim=nullptr;}
  };
  trigger=event;
  if(event==Event::Deactivate){frame.eligible=false;HorseLife::Update(0,frame);}
  else HorseLife::Update(0,frame);
  trigger=Event::None;HorseLife::Clear(0);
 }
 assert(liveClones==0);
 {
  Pair pair;unsigned before=ModelLoader::GetSingleton()->loaded;
  HorseLife::Update(0,pair.Frame(HorseLife::Sprint));assert(HorseLife::s_states[0].active);
  assert(ModelLoader::GetSingleton()->loaded==before);
 }
 assert(liveClones==0);
 for(bool activation:{false,true}){
  Pair pair;failAdd=!activation;failActivate=activation;
  HorseLife::Update(0,pair.Frame());assert(!HorseLife::s_states[0].active);
  unsigned before=clones;HorseLife::Update(0,pair.Frame());
  assert(!HorseLife::s_states[0].active&&clones==before);
  HorseLife::Clear(0);HorseLife::Update(0,pair.Frame());assert(HorseLife::s_states[0].active);
 }
 assert(liveClones==0);
 for(unsigned gait:{HorseLife::Walk,HorseLife::Trot,HorseLife::Gallop,HorseLife::Sprint,HorseLife::Canter}){
  Pair pair;auto frame=pair.Frame(gait);frame.continuousCanter=true;frame.curves[0]=.4f;frame.curves[1]=.6f;frame.curves[2]=0;
  HorseLife::Update(0,frame);assert(HorseLife::s_states[0].active);
  unsigned bank=HorseLife::CurveBank(gait);assert(HorseLife::s_states[0].bank==bank);
  for(unsigned actor=0;actor<2;++actor){float total=0;for(unsigned anchor=0;anchor<9;++anchor){auto* seq=HorseLife::Sequence(HorseLife::s_states[0].contexts[actor],actor,bank,anchor);assert(seq);total+=seq->weight;}assert(std::fabs(total-1)<.00001f);}
 }
 puts("horse life lifecycle: pivot fade handoff, both directions, reversal, replacement, moving gait independence, activation races and 21 callback cases passed");
}
'''
with TemporaryDirectory() as directory:
    source=Path(directory)/'life.cpp';binary=Path(directory)/'life'
    source.write_text(fixture+'\n'+production+'\n'+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(ROOT),str(source),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
