"""Compile the standing-care coordinator and exercise native callback contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import subprocess

ROOT = Path(__file__).resolve().parents[1]
production = '\n'.join(line for line in (ROOT/'drivables/HorseReciprocalCare.cpp').read_text().splitlines() if not line.startswith('#include'))
bones = json.loads((ROOT/'assets/work/horse-reciprocal-care/exports.json').read_text())['clips'][0]['tracks']
fixture = r'''
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdarg>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include "drivables/HorseReciprocalCare.h"
#include "drivables/HorseReactionAnimation.h"
using UInt32=unsigned;
enum class Event {None,Create,Copy,Path,Load,Clone,Add,Play,Blend,Deactivate,Stop,ClearQueue,HorseStart,HorseFollow,HorseStop};
static Event trigger=Event::None;
static std::function<void()> callback;
static void Dispatch(Event event){if(trigger==event){trigger=Event::None;auto fn=callback;fn();}}
static unsigned aliveSequences=0,created=0,played=0,blended=0,stopped=0,cleared=0;
static bool failClone=false,failAdd=false,failBlend=false;
static unsigned invalidSource=0;static bool missingBound=false;
struct NiRefObject {unsigned refs=0;virtual ~NiRefObject()=default;};
static void Release(NiRefObject* p){assert(p&&p->refs);if(!--p->refs)delete p;}
struct TempNiRefObject {NiRefObject* ptr;TempNiRefObject(NiRefObject* p):ptr(p){if(p)++p->refs;}~TempNiRefObject(){if(ptr)Release(ptr);}TempNiRefObject(const TempNiRefObject&)=delete;};
struct NiFixedString {const char* value=nullptr;static NiFixedString Intern(const char* text){static std::set<std::string> pool;return {pool.insert(text).first->c_str()};}const char* Get()const{return value;}};
struct NiTextKeyExtraData {unsigned m_uiNumKeys=0;};
struct NiControllerManager;
struct NiControllerSequence:NiRefObject {
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest,kState_MorphSource};
 enum {kCycle_Loop,kCycle_Reverse,kCycle_Clamp};
 struct ControlledBlock {unsigned char priority=98;void* interpolator=(void*)1;void* controller=(void*)1;void* blendInterpolator=(void*)1;};
 struct IDTag {NiFixedString m_kAVObjectName,m_kCtlrType;};
 ControlledBlock blocks[62],*controlledBlocks=blocks;
 IDTag tags[62],*idTags=tags;
 unsigned numControlledBlocks=62,state=kState_Inactive,cycleType=kCycle_Clamp,unk6C=0,word70=0;
 float beginKeyTime=0,endKeyTime=.4f,frequency=1,lastScaledTime=0,endTime=0,destFrame=0;
 NiControllerManager* manager=nullptr;
 NiControllerSequence* partnerSequence=nullptr;
 NiTextKeyExtraData keys,*textKeyData=&keys;
 bool dynamic=false,main=false;
 NiControllerSequence* Clone();
 bool Deactivate(float ease,bool){assert(refs);state=ease>0?kState_EaseOut:kState_Inactive;endTime=ease;Dispatch(Event::Deactivate);return true;}
 ~NiControllerSequence(){if(dynamic)--aliveSequences;}
};
using BSAnimGroupSequence=NiControllerSequence;
struct NiControllerManager:NiRefObject {
 std::map<std::string,NiControllerSequence*> sequences;
 NiControllerSequence* GetSequenceByName(const NiFixedString& name){auto i=sequences.find(name.Get());return i==sequences.end()?nullptr:i->second;}
 bool AddSequence(NiControllerSequence* seq,const NiFixedString& name,bool bind){assert(bind);if(failAdd||seq->manager)return false;seq->manager=this;if(missingBound)seq->blocks[8].controller=nullptr;++seq->refs;sequences.emplace(name.Get(),seq);Dispatch(Event::Add);return true;}
 bool BlendFromPose(NiControllerSequence* seq,float frame,float seconds,int priority,NiControllerSequence* sync){assert(seq->manager==this&&priority==98&&!sync);if(failBlend||seq->state!=NiControllerSequence::kState_Inactive)return false;seq->state=NiControllerSequence::kState_TransDest;seq->lastScaledTime=seq->destFrame=frame;seq->endTime=seconds;++blended;Dispatch(Event::Blend);return true;}
 ~NiControllerManager(){for(auto& [name,seq]:sequences)Release(seq);}
};
struct NiNode:NiRefObject {NiControllerManager* manager;NiNode(){refs=1;manager=new NiControllerManager;manager->refs=1;}~NiNode(){Release(manager);}};
static NiControllerSequence* NewSequence(){auto* p=new NiControllerSequence;p->dynamic=true;++aliveSequences;return p;}
NiControllerSequence* NiControllerSequence::Clone(){if(failClone)return nullptr;auto* copy=NewSequence();copy->endKeyTime=endKeyTime;copy->cycleType=cycleType;copy->frequency=frequency;copy->manager=manager;copy->partnerSequence=partnerSequence;for(unsigned i=0;i<62;++i){copy->tags[i]=tags[i];copy->blocks[i]=blocks[i];}++created;Dispatch(Event::Clone);return copy;}
constexpr unsigned kFormType_TESIdleForm=0x48;
struct TESForm {unsigned refID=0,typeID=0;virtual bool IsActor()const{return false;}virtual ~TESForm()=default;static TESForm* CreateFormByType(unsigned);};
struct TESIdleForm:TESForm {
 enum {eIFgf_groupIdle=0};
 struct Model {std::string path;const char* GetModelPath(){return path.c_str();}void SetModelPath(const char* p){path=p;Dispatch(Event::Path);}}anim;
 struct Data {unsigned groupFlags=0,loopMin=1,loopMax=1,flags=0;}data;
 TESIdleForm* parent=nullptr;TESIdleForm* previous=nullptr;void* children=nullptr;
 void CopyFrom(TESForm*){Dispatch(Event::Copy);}
 TESIdleForm(){typeID=kFormType_TESIdleForm;}
};
namespace Drivables {static std::map<unsigned,TESForm*> forms;TESForm* LookupForm(unsigned id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}}
static std::vector<std::unique_ptr<TESForm>> allocatedForms;
TESForm* TESForm::CreateFormByType(unsigned type){assert(type==kFormType_TESIdleForm);auto form=std::make_unique<TESIdleForm>();form->refID=0xff000000u+unsigned(allocatedForms.size());auto* ptr=form.get();allocatedForms.push_back(std::move(form));Drivables::forms[ptr->refID]=ptr;Dispatch(Event::Create);return ptr;}

extern const char* assetBones[];
struct Actor;
struct AnimIdle {NiControllerSequence* agSequence=nullptr;TESIdleForm* idleForm=nullptr;unsigned unk08=1,unk10=0;};
struct AnimData {
 unsigned byte0CD=0;Actor* actor=nullptr;NiNode* nSceneRoot=nullptr;NiControllerManager* controllerMngr=nullptr;float timePassed=0;
 AnimIdle* idleAnim=nullptr;AnimIdle* queuedIdleAnim=nullptr;
 void PlayIdle(TESIdleForm* form){assert(!idleAnim&&!queuedIdleAnim);auto* seq=NewSequence();seq->main=true;seq->endKeyTime=3.6f;seq->state=NiControllerSequence::kState_EaseIn;seq->endTime=.25f;for(unsigned i=0;i<62;++i){seq->tags[i]={{assetBones[i]},{"NiTransformController"}};seq->blocks[i].priority=90;}
 auto key=NiFixedString::Intern(("main"+std::to_string(played)).c_str());seq->manager=controllerMngr;++seq->refs;controllerMngr->sequences.emplace(key.Get(),seq);idleAnim=new AnimIdle{seq,form};++played;Dispatch(Event::Play);}
 void StopNative(bool queue){auto* old=idleAnim;idleAnim=nullptr;if(old){old->agSequence->state=NiControllerSequence::kState_EaseOut;old->agSequence->endTime=.1f;delete old;}if(queue){delete queuedIdleAnim;queuedIdleAnim=nullptr;}else{idleAnim=queuedIdleAnim;queuedIdleAnim=nullptr;}++stopped;Dispatch(Event::Stop);}
 void StopIdle(){StopNative(true);}
 ~AnimData(){delete idleAnim;delete queuedIdleAnim;Release(nSceneRoot);}
};
struct BaseProcess {AnimData* animation=nullptr;AnimData* GetAnimData(){return animation;}~BaseProcess(){delete animation;}};
struct Actor:TESForm {BaseProcess* baseProcess=nullptr;bool dead=false;bool IsActor()const override{return true;}bool IsDeleted(){return false;}bool GetDisabled(){return false;}bool GetDead(){return dead;}~Actor(){delete baseProcess;}};
struct KFModel {NiControllerSequence* controllerSequence=nullptr;};
const char* assetBones[]={__BONES__};
struct ModelLoader {
 NiControllerSequence sources[2];KFModel models[2];
 ModelLoader(){for(unsigned i=0;i<2;++i)models[i].controllerSequence=&sources[i];}
 static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
 KFModel* LoadKFModel(const char* path){unsigned i=strstr(path,"_L")?0:1;auto& source=sources[i];source.numControlledBlocks=62;source.frequency=1;source.cycleType=NiControllerSequence::kCycle_Clamp;source.keys.m_uiNumKeys=0;source.manager=nullptr;source.partnerSequence=nullptr;source.state=NiControllerSequence::kState_Inactive;
 for(unsigned b=0;b<62;++b){source.tags[b]={{assetBones[b]},{"NiTransformController"}};source.blocks[b].priority=98;source.blocks[b].interpolator=(void*)1;}
 if(invalidSource==1)source.tags[1].m_kAVObjectName=source.tags[0].m_kAVObjectName;
 if(invalidSource==2)source.tags[4].m_kAVObjectName={"Bip01 Tail"};
 if(invalidSource==3)source.blocks[7].priority=90;
 if(invalidSource==4)source.frequency=2;
 if(invalidSource==5)source.keys.m_uiNumKeys=1;
 if(invalidSource==6)source.blocks[8].interpolator=nullptr;
 Dispatch(Event::Load);return &models[i];}
};
template<class T> T ThisCall(unsigned address,AnimData* data,AnimIdle** slot){assert(address==0x498670&&(slot==&data->queuedIdleAnim||(slot==&data->idleAnim&&!(*slot)->agSequence&&!(*slot)->unk08&&!(*slot)->unk10)));delete *slot;*slot=nullptr;++cleared;Dispatch(Event::ClearQueue);}
template<class T> T ThisCall(unsigned address,AnimData* data,bool a,bool b){assert(address==0x498910&&!a&&!b);data->StopNative(false);}
static std::vector<std::string> messages;
void Log(const char* format,...){char line[1024];va_list args;va_start(args,format);vsnprintf(line,sizeof(line),format,args);va_end(args);messages.emplace_back(line);}
namespace Drivables::HorseReactionAnimation {
 static bool horseActive=false,horseFail=false;static Clip horseClip=Count;static float horsePhase=0,horseRate=1,horseFade=-1;static unsigned horseStarts=0,horseFollows=0;
 bool StartPaired(unsigned horse,Clip clip,float phase,float rate){assert(horse==1);if(horseFail||horseActive)return false;horseActive=true;horseClip=clip;horsePhase=phase;horseRate=rate;horseFade=-1;++horseStarts;Dispatch(Event::HorseStart);return true;}
 bool FollowPaired(unsigned horse,Clip clip,float phase,float rate){assert(horse==1);if(horseFail||!horseActive||horseClip!=clip||fabs(phase-horsePhase)>.08001f)return false;horsePhase=phase;horseRate=rate;++horseFollows;Dispatch(Event::HorseFollow);return true;}
 void StopClip(unsigned,Clip,float ease){horseFade=ease;if(ease<=0)horseActive=false;Dispatch(Event::HorseStop);}
}
'''.replace('__BONES__', ','.join(json.dumps(b) for b in bones))
tests=r'''
using namespace Drivables::HorseReciprocalCare;
namespace RA=Drivables::HorseReactionAnimation;
struct Pair {
 Actor player,horse;TESIdleForm source,foreign;
 Pair(){player.refID=0x14;horse.refID=1;source.refID=0x3bcb;foreign.refID=0x42;Drivables::forms[0x14]=&player;Drivables::forms[1]=&horse;Drivables::forms[source.refID]=&source;Drivables::forms[foreign.refID]=&foreign;Replace();Replace(false);RA::horseFail=false;RA::horseActive=false;invalidSource=0;for(auto& s:s_sources){s.model=nullptr;s.tried=false;}}
 void Replace(bool rider=true){auto& actor=rider?player:horse;auto* old=actor.baseProcess;actor.baseProcess=new BaseProcess;auto* data=new AnimData;data->actor=&actor;data->nSceneRoot=new NiNode;data->controllerMngr=data->nSceneRoot->manager;data->timePassed=rider?100:500;actor.baseProcess->animation=data;delete old;}
 AnimData& P(){return *player.baseProcess->animation;}AnimData& H(){return *horse.baseProcess->animation;}
 NiControllerSequence* Main(){return P().idleAnim?P().idleAnim->agSequence:nullptr;}
 void Step(float dt=.05f){for(auto* data:{&P(),&H()}){data->timePassed+=dt;for(auto& [name,seq]:data->controllerMngr->sequences){
 if(seq->state==NiControllerSequence::kState_EaseOut){seq->lastScaledTime=fmin(seq->endKeyTime,seq->lastScaledTime+dt*seq->frequency);seq->endTime-=dt;if(seq->endTime<=.00001f)seq->state=NiControllerSequence::kState_Inactive;}
 else if(seq->state==NiControllerSequence::kState_TransDest){seq->endTime-=dt;if(seq->endTime<=.00001f){seq->state=NiControllerSequence::kState_Animating;seq->lastScaledTime=seq->destFrame;}}
 else if(seq->state==NiControllerSequence::kState_EaseIn||seq->state==NiControllerSequence::kState_Animating){seq->lastScaledTime=fmin(seq->endKeyTime,seq->lastScaledTime+dt*seq->frequency);if(seq->state==NiControllerSequence::kState_EaseIn){seq->endTime-=dt;if(seq->endTime<=.00001f)seq->state=NiControllerSequence::kState_Animating;}}
 }}
 if(RA::horseActive){RA::horsePhase=fmin(3.6f,RA::horsePhase+dt*RA::horseRate);if(RA::horseFade>=0){RA::horseFade-=dt;if(RA::horseFade<=0)RA::horseActive=false;}}
 }
 Sample Tick(float dt=.05f){Step(dt);return Update(dt);}
 void Start(bool left=true,bool enjoyed=false){assert(Begin(1,left,enjoyed));auto sample=Tick();assert(sample.status==Status::Playing&&!sample.contact);}
 void To(float phase){while(s_state.phase+0.001f<phase){auto sample=Tick();assert(sample.status==Status::Playing);}}
 void End(){trigger=Event::None;Stop();for(unsigned i=0;i<10&&Busy();++i){Step();Update(.05f);}assert(!Busy());}
 ~Pair(){End();Drivables::forms.erase(0x14);Drivables::forms.erase(1);Drivables::forms.erase(source.refID);Drivables::forms.erase(foreign.refID);}
};
int main(){
 for(bool left:{false,true})for(bool enjoyed:{false,true}){Pair p;p.Start(left,enjoyed);assert(RA::horseClip==(enjoyed?(left?RA::CareEnjoyLeft:RA::CareEnjoyRight):(left?RA::CareAcceptLeft:RA::CareAcceptRight)));unsigned contacts=0;Sample sample{Status::Playing,0,false};for(unsigned i=0;i<100&&sample.status==Status::Playing;++i){sample=p.Tick();contacts+=sample.contact;}assert(sample.status==Status::Completed&&contacts==1);for(unsigned i=0;i<4;++i)assert(Update(.05f).status==Status::Completed&&!Update(.05f).contact);}
 assert(!aliveSequences);
 for(Event event:{Event::Create,Event::Copy,Event::Path,Event::Load,Event::Clone,Event::Add,Event::Play}){Pair p;s_forms[0]=0;trigger=event;callback=[]{Stop();assert(!Begin(1,true,false));};assert(!Begin(1,true,false));p.End();}
 assert(!aliveSequences);
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Play})for(bool rider:{false,true}){Pair p;trigger=event;callback=[&]{p.Replace(rider);};assert(!Begin(1,true,false));p.End();}
 assert(!aliveSequences);
 for(Event event:{Event::HorseStart,Event::HorseFollow})for(bool reset:{false,true}){Pair p;assert(Begin(1,true,false));if(event==Event::HorseFollow)assert(p.Tick().status==Status::Playing);trigger=event;callback=[&]{if(reset)Stop();else p.Replace();};assert(p.Tick().status!=Status::Completed);p.End();}
 for(unsigned bad=1;bad<=6;++bad){Pair p;invalidSource=bad;assert(!Begin(1,true,false));}
 {Pair p;failClone=true;assert(!Begin(1,true,false));failClone=false;}
 {Pair p;failAdd=true;assert(!Begin(1,true,false));failAdd=false;}
 {Pair p;assert(Begin(1,true,false));p.Step(.3f);assert(Update(.3f).status==Status::Failed);}
 {Pair p;p.Start();RA::horsePhase+=.2f;assert(p.Tick().status==Status::Failed);}
 {Pair p;p.Start();p.Main()->lastScaledTime+=.5f;assert(Update(.01f).status==Status::Failed);}
 {Pair p;p.Start();p.P().timePassed-=1;assert(Update(.01f).status==Status::Failed);}
 {Pair p;p.Start();p.H().timePassed+=.4f;assert(Update(.01f).status==Status::Failed);}
 {Pair p;p.Start();p.Main()->frequency=1.5f;RA::horseRate=1.5f;assert(p.Tick().status==Status::Playing);}
 {Pair p;p.Start();p.To(1.5f);p.Main()->state=NiControllerSequence::kState_Inactive;assert(Update(.01f).status==Status::Failed);}
 {Pair p;p.Start();p.To(1.5f);p.Main()->state=NiControllerSequence::kState_EaseOut;assert(Update(.01f).status==Status::Failed);}
 {Pair p;p.Start();p.To(3.5f);auto* old=p.Main();delete p.P().idleAnim;p.P().idleAnim=new AnimIdle{old,&p.foreign};assert(Update(.01f).status==Status::Failed);p.P().idleAnim->agSequence=nullptr;}
 for(float phase:{.25f,.75f,1.25f,2.f,3.f})for(bool left:{false,true}){Pair p;p.Start(left);p.To(phase);Withdraw();auto sample=p.Tick();assert(sample.status==Status::Withdrawing);unsigned count=0;while(sample.status==Status::Withdrawing&&count++<40)sample=p.Tick();assert(sample.status==Status::Cancelled);assert(!sample.contact);}
 for(Event event:{Event::Blend,Event::Deactivate,Event::Stop})for(bool reset:{false,true}){Pair p;p.Start();p.To(1.5f);Withdraw();trigger=event;callback=[&]{if(reset)Stop();else p.Replace();};Sample sample{Status::Withdrawing,0,false};for(unsigned i=0;i<40&&sample.status!=Status::Failed&&sample.status!=Status::Cancelled;++i)sample=p.Tick();assert(sample.status!=Status::Completed);p.End();}
 {Pair p;p.Start();p.To(1.5f);Withdraw();failBlend=true;assert(p.Tick().status==Status::Failed);failBlend=false;}
 {Pair p;p.Start();p.To(1.5f);p.P().queuedIdleAnim=new AnimIdle{nullptr,&p.foreign};unsigned n=stopped;assert(Update(.01f).status==Status::Failed);assert(stopped==n+1&&p.P().idleAnim&&p.P().idleAnim->idleForm==&p.foreign);p.End();assert(p.P().idleAnim&&p.P().idleAnim->idleForm==&p.foreign);}
 {Pair p;assert(Begin(1,true,false));p.P().queuedIdleAnim=p.P().idleAnim;p.P().idleAnim=nullptr;Stop();assert(!Busy()&&p.P().queuedIdleAnim==nullptr);}
 {Pair p;p.Start();p.To(3.55f);trigger=Event::Stop;callback=[]{Stop();};auto sample=p.Tick(.05f);assert(sample.status!=Status::Completed);}
 {Pair p;p.Start();auto phase=s_state.phase;for(unsigned i=0;i<40;++i){auto sample=Update(0);assert(sample.status==Status::Playing&&sample.phase==phase&&!sample.contact);}p.Step(.1f);assert(Update(.1f).status==Status::Playing);}

 {Pair p;missingBound=true;assert(!Begin(1,true,false));missingBound=false;}
 {Pair p;p.Start();p.To(3.35f);p.Main()->state=NiControllerSequence::kState_EaseOut;p.Main()->endTime=.5f;Sample sample{Status::Playing,0,false};for(unsigned i=0;i<8&&sample.status==Status::Playing;++i)sample=p.Tick();assert(sample.status==Status::Completed);}
 {Pair p;p.Start();p.To(3.35f);p.Main()->state=NiControllerSequence::kState_EaseOut;p.Main()->endTime=.05f;assert(p.Tick().status==Status::Failed);}
 {Pair p;assert(Begin(1,true,false));p.Main()->endKeyTime=NAN;assert(p.Tick().status==Status::Failed);}
 {Pair p;assert(Begin(1,true,false));p.Main()->blocks[3].controller=nullptr;assert(p.Tick().status==Status::Failed);}
 {Pair p;RA::horseActive=true;RA::horseFade=-1;RA::horseClip=RA::CareAcceptLeft;assert(Begin(1,true,false));assert(p.Tick().status==Status::Failed);assert(RA::horseActive);}
 {Pair p;p.Start();p.End();auto id=s_forms[0];auto* old=(TESIdleForm*)Drivables::LookupForm(id);old->anim.path="foreign";p.Start();assert(s_forms[0]!=id&&old->anim.path=="foreign");}
 {Pair p;trigger=Event::Load;callback=[]{auto* form=(TESIdleForm*)Drivables::LookupForm(s_state.form);form->anim.path="foreign";};assert(!Begin(1,true,false));}
 {Pair p;trigger=Event::Add;callback=[&]{auto& map=p.P().controllerMngr->sequences;auto* seq=map.begin()->second;map.clear();::Release(seq);};assert(!Begin(1,true,false));}
 for(bool reset:{false,true}){Pair p;assert(Begin(1,true,false));p.P().queuedIdleAnim=p.P().idleAnim;p.P().idleAnim=nullptr;trigger=Event::ClearQueue;callback=[&]{if(reset)Stop();else p.Replace();};Stop();p.End();}
 {Pair p;p.Start();p.To(1.5f);Withdraw();trigger=Event::HorseStop;callback=[]{Stop();};assert(p.Tick().status!=Status::Completed);p.End();}
 {Pair p;p.Start();p.To(1.5f);Withdraw();trigger=Event::Stop;callback=[&]{auto& map=p.P().controllerMngr->sequences;for(auto i=map.begin();i!=map.end();++i)if(!i->second->main){auto* seq=i->second;map.erase(i);::Release(seq);break;}};Sample sample{Status::Withdrawing,0,false};for(unsigned i=0;i<30&&sample.status==Status::Withdrawing;++i)sample=p.Tick();assert(sample.status==Status::Failed);}

 {Pair p;p.Start();p.To(3.55f);trigger=Event::HorseStop;callback=[&]{auto* main=p.Main();delete p.P().idleAnim;p.P().idleAnim=new AnimIdle{main,&p.foreign};};assert(p.Tick().status==Status::Failed);}

 {Pair p;p.Start();p.End();auto id=s_forms[0];p.foreign.refID=id;p.foreign.anim.path=kPaths[0];Drivables::forms[id]=&p.foreign;p.Start();assert(s_forms[0]!=id&&Drivables::LookupForm(id)==&p.foreign);Drivables::forms.erase(id);p.foreign.refID=0x42;}
 assert(!aliveSequences);puts("PASS: paired standing clocks, owned endpoint, source contracts, side/stage, withdrawal, foreign queues and callback lifetime");
}
'''
with TemporaryDirectory() as tmp:
    src, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    src.write_text(fixture+'\n#define HORSE_RECIPROCAL_CARE_TEST\n'+production+tests)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-fsanitize=address,undefined','-g','-I',str(ROOT),str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
