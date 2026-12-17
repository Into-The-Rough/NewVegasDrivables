"""Production pivot cancellation: published blend continuity and native callback mutation."""
import ast
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
module = ast.parse((ROOT/'tests/HorseMotionLifetimeHarness.py').read_text())
fixture = next(ast.literal_eval(n.value) for n in module.body if isinstance(n, ast.Assign)
               and any(isinstance(t, ast.Name) and t.id == 'fixture' for t in n.targets))
fixture = fixture.replace('#include "drivables/HorseMotion.h"', '#include "drivables/HorseMotion.h"\n#include "drivables/HorsePivotNative.h"\n#include <set>')
fixture = fixture.replace('static NiFixedString Intern(const char* value){return {value};}', 'static NiFixedString Intern(const char* value){static std::set<std::string> names;return {names.insert(value).first->c_str()};}')
fixture = fixture.replace('Event {None,Clone,Add,Activate,Deactivate}', 'Event {None,Clone,Add,Activate,Deactivate,Stop,FreeQueued,Play}')
fixture = fixture.replace('struct NiControllerSequence:NiRefObject {', '''struct NiBlendInterpolator {
 struct Item {void* interpolator=nullptr;float weight=1,easeSpinner=1;};
 unsigned arraySize=1,interpCount=2;Item items[1];Item* interpArray=items;
};
struct NiControllerSequence:NiRefObject {''')
fixture = fixture.replace('kState_EaseIn,kState_EaseOut};', 'kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};')
fixture = fixture.replace('struct ControlledBlock {unsigned char priority=90;};', 'struct ControlledBlock {unsigned char priority=90;void* interpolator=nullptr;NiBlendInterpolator* blendInterpolator=nullptr;unsigned blendIdx=0;};')
fixture = fixture.replace('void* idTags=blocks;', 'struct IDTag {NiFixedString m_kAVObjectName;}; IDTag tags[2];IDTag* idTags=tags;')
fixture = fixture.replace('bool cloned=false;', 'bool cloned=false;const char* sequenceName=nullptr;float startTime=0,endTime=0;')
fixture = fixture.replace('state=ease>0?kState_EaseOut:kState_Inactive;', 'state=ease>0?kState_EaseOut:kState_Inactive;startTime=-FLT_MAX;endTime=ease;')
fixture = fixture.replace('struct IdleAnim {BSAnimGroupSequence* agSequence=nullptr;};', 'struct TESIdleForm {};\nstruct IdleAnim {BSAnimGroupSequence* agSequence=nullptr;TESIdleForm* idleForm=nullptr;unsigned unk08=0,unk10=0;};')
fixture = fixture.replace('IdleAnim* idleAnim=nullptr;', 'unsigned byte0CD=0;IdleAnim* idleAnim=nullptr;IdleAnim* queuedIdleAnim=nullptr;IdleAnim requested;unsigned plays=0;void StopIdle();void PlayIdle(TESIdleForm*);')
fixture=fixture.replace('BSAnimGroupSequence* animSequence[1]={};', 'BSAnimGroupSequence* animSequence[1]={}; BSAnimGroupSequence* animSeq100=nullptr;')
fixture += r'''
void AnimData::PlayIdle(TESIdleForm* form){assert(!idleAnim&&!queuedIdleAnim);requested={nullptr,form};queuedIdleAnim=&requested;++plays;Dispatch(Event::Play);}
void AnimData::StopIdle(){
 if(idleAnim&&idleAnim->agSequence){auto* seq=idleAnim->agSequence;
  if(seq->state==NiControllerSequence::kState_EaseIn||seq->state==NiControllerSequence::kState_TransDest)return;
  seq->Deactivate(2.f/3,false);
 }
 idleAnim=nullptr;queuedIdleAnim=nullptr;Dispatch(Event::Stop);
}
template<class T> T ThisCall(unsigned address,AnimData* data,IdleAnim** slot){assert(address==0x498670&&(slot==&data->queuedIdleAnim||(slot==&data->idleAnim&&!(*slot)->agSequence&&!(*slot)->unk08&&!(*slot)->unk10)));*slot=nullptr;Dispatch(Event::FreeQueued);return 0;}
template<class T> T ThisCall(unsigned address,AnimData* data,bool queue,bool force){assert(address==0x498910&&!queue&&!force);auto* saved=data->queuedIdleAnim;data->StopIdle();data->idleAnim=saved;}
'''
production = '\n'.join(line for line in (ROOT/'drivables/HorsePivotNative.cpp').read_text().splitlines() if not line.startswith('#include'))
tests = r'''
struct Pair {
 Actor actor;BaseProcess process;AnimData data;TESIdleForm form,foreign;IdleAnim idle,queued;
 BSAnimGroupSequence* sequence;NiBlendInterpolator blend;
 Pair(){actor.refID=1;actor.baseProcess=&process;process.animation=&data;data.actor=&actor;data.nSceneRoot=new NiNode;data.controllerMngr=data.nSceneRoot->manager;data.timePassed=10;Drivables::forms[1]=&actor;
  sequence=new BSAnimGroupSequence;sequence->sequenceName="Meshes\\Drivables\\HAP_Horse\\actions\\turn_left.kf";
  data.controllerMngr->AddSequence(sequence,NiFixedString::Intern(sequence->sequenceName),true);
  sequence->state=NiControllerSequence::kState_EaseIn;sequence->lastTime=10;sequence->startTime=9.8f;sequence->endTime=10.4667f;
  sequence->numControlledBlocks=1;sequence->tags[0].m_kAVObjectName=NiFixedString::Intern("Bip01 Head");
  sequence->blocks[0].interpolator=&blend;sequence->blocks[0].blendInterpolator=&blend;blend.items[0].interpolator=&blend;blend.items[0].easeSpinner=.15f;
  idle={sequence,&form};data.idleAnim=&idle;
 }
 ~Pair(){trigger=Event::None;callback={};Release(data.nSceneRoot);Drivables::forms.clear();}
};
float Ease(NiControllerSequence* seq,float time){return std::max(0.f,std::min(1.f,(seq->endTime-time)/(seq->endTime-seq->startTime)));}
int main(){
 assert(!HorsePivotNative::Ready(nullptr));
 for(unsigned slot=0;slot<2;++slot)for(unsigned state=0;state<=5;++state){
  Pair pair;pair.data.idleAnim=nullptr;auto* seq=pair.sequence;seq->state=state;
  if(slot)pair.data.animSeq100=seq;else pair.data.animSequence[0]=seq;
  assert(HorsePivotNative::Ready(&pair.data)==(state==NiControllerSequence::kState_Inactive));
  seq->state=NiControllerSequence::kState_Inactive;assert(HorsePivotNative::Ready(&pair.data));
  seq->manager=nullptr;assert(!HorsePivotNative::Ready(&pair.data));seq->manager=pair.data.controllerMngr;
 }

 for(unsigned state:{NiControllerSequence::kState_EaseIn,NiControllerSequence::kState_TransDest}){
  Pair pair;pair.sequence->state=state;
  if(state==NiControllerSequence::kState_TransDest){pair.blend.items[0].easeSpinner=1;pair.blend.items[0].weight=.15f;}
  assert(HorsePivotNative::Stop(&pair.data,&pair.form));
  assert(!pair.data.idleAnim&&pair.sequence->state==NiControllerSequence::kState_EaseOut);
  assert(std::fabs(Ease(pair.sequence,10)-.15f)<.00001f);
  assert(std::fabs(pair.sequence->endTime-10.1f)<.00001f);
  assert(HorsePivotNative::Active(&pair.data,false));
  assert(!HorsePivotNative::Active(&pair.data,true));
  assert(Ease(pair.sequence,10.05f)<.15f&&Ease(pair.sequence,10.11f)==0);
  pair.sequence->state=NiControllerSequence::kState_Inactive;assert(!HorsePivotNative::Active(&pair.data,false));
 }
 {
  Pair pair;pair.queued={nullptr,&pair.form};pair.data.queuedIdleAnim=&pair.queued;pair.idle.idleForm=&pair.foreign;
  assert(HorsePivotNative::Stop(&pair.data,&pair.form));assert(!pair.data.queuedIdleAnim&&pair.data.idleAnim==&pair.idle);
 }
 {
  Pair pair;pair.queued={nullptr,&pair.foreign};pair.data.queuedIdleAnim=&pair.queued;
  assert(HorsePivotNative::Stop(&pair.data,&pair.form));assert(pair.data.idleAnim==&pair.queued&&!pair.data.queuedIdleAnim);
 }
 {
  Pair pair;pair.idle.agSequence=nullptr;pair.queued={nullptr,&pair.foreign};pair.data.queuedIdleAnim=&pair.queued;
  assert(HorsePivotNative::Stop(&pair.data,&pair.form,&pair.form));
  assert(!pair.data.idleAnim&&pair.data.queuedIdleAnim==&pair.queued&&!pair.data.plays);
 }
 for(Event event:{Event::Deactivate,Event::Stop,Event::FreeQueued})for(unsigned mutation=0;mutation<4;++mutation){
  Pair pair;pair.queued={nullptr,&pair.form};pair.data.queuedIdleAnim=&pair.queued;
  trigger=event;callback=[&]{
   if(mutation==0)++generation;
   else if(mutation==1){auto* old=pair.data.nSceneRoot;pair.data.nSceneRoot=new NiNode;pair.data.controllerMngr=pair.data.nSceneRoot->manager;Release(old);}
   else if(mutation==2){pair.idle.idleForm=&pair.foreign;pair.data.idleAnim=&pair.idle;}
   else pair.data.controllerMngr->RemoveAll();
  };
  bool ok=HorsePivotNative::Stop(&pair.data,&pair.form);
  assert(trigger==Event::None);if(mutation<2)assert(!ok);
  if(mutation==2)assert(pair.data.idleAnim&&pair.data.idleAnim->idleForm==&pair.foreign);
 }
 {
  Pair pair;trigger=Event::Deactivate;callback=[&]{assert(!HorsePivotNative::Stop(&pair.data,&pair.form));};
  assert(HorsePivotNative::Stop(&pair.data,&pair.form));assert(trigger==Event::None);
 }
 {
  Pair pair;pair.blend.interpCount=1;
  assert(HorsePivotNative::Stop(&pair.data,&pair.form));assert(pair.data.idleAnim==&pair.idle);
 }
 for(unsigned state:{NiControllerSequence::kState_Animating,NiControllerSequence::kState_EaseIn,NiControllerSequence::kState_TransDest}){
  Pair pair;pair.sequence->state=state;TESIdleForm seat;
  assert(HorsePivotNative::Stop(&pair.data,&pair.form,&seat));
  assert(pair.sequence->state==NiControllerSequence::kState_EaseOut);
  assert(pair.data.queuedIdleAnim&&pair.data.queuedIdleAnim->idleForm==&seat&&pair.data.plays==1);
  assert(HorsePivotNative::Active(&pair.data,false));
  assert(HorsePivotNative::Stop(&pair.data,&pair.form,&seat));assert(pair.data.plays==1);
 }
 for(bool queued:{false,true}){
  Pair pair;TESIdleForm seat;pair.queued={nullptr,&pair.foreign};
  if(queued)pair.data.queuedIdleAnim=&pair.queued;else pair.idle.idleForm=&pair.foreign;
  assert(HorsePivotNative::Stop(&pair.data,&pair.form,&seat));assert(pair.data.plays==0);
 }
 for(unsigned mutation=0;mutation<5;++mutation){
  Pair pair;TESIdleForm seat;trigger=Event::Play;
  callback=[&]{
   if(mutation==0)++generation;
   else if(mutation==1){auto* old=pair.data.nSceneRoot;pair.data.nSceneRoot=new NiNode;pair.data.controllerMngr=pair.data.nSceneRoot->manager;Release(old);}
   else if(mutation==2){pair.queued={nullptr,&pair.foreign};pair.data.queuedIdleAnim=&pair.queued;}
   else if(mutation==3)pair.data.controllerMngr->RemoveAll();
   else assert(!HorsePivotNative::Stop(&pair.data,&pair.form,&seat));
  };
  bool ok=HorsePivotNative::Stop(&pair.data,&pair.form,&seat);assert(trigger==Event::None);
  if(mutation<2)assert(!ok);else assert(ok);
  if(mutation==2)assert(pair.data.queuedIdleAnim->idleForm==&pair.foreign);
 }
 puts("seated return: requested before outgoing fade completes; queued/current foreign requests preserved; no duplicate request; play callback mutation and recursion passed");
 puts("pivot native: partial-entry cancellation preserves published blend; fading survives idle-slot removal; queued requests, 12 callback mutations, reentry and unpublished blend guards passed");
}
'''
with TemporaryDirectory(prefix='horse-pivot-') as directory:
    source=Path(directory)/'pivot.cpp';binary=Path(directory)/'pivot'
    source.write_text(fixture+'\n'+production+'\n'+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(ROOT),str(source),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
