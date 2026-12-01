"""Run the production private sequence player against native ownership callbacks."""
import ast
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
ROOT=Path(__file__).resolve().parents[1]
module=ast.parse((ROOT/'tests/HorseMotionLifetimeHarness.py').read_text())
fixture=next(ast.literal_eval(n.value) for n in module.body if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=='fixture' for t in n.targets))
fixture=fixture.replace('#include "drivables/HorseMotion.h"','#include "drivables/HorseReactionAnimation.h"\n#include "drivables/HorseReactionClips.h"\n#include <set>')
fixture=fixture.replace('static NiFixedString Intern(const char* value){return {value};}','static NiFixedString Intern(const char* value){static std::set<std::string> pool;return {pool.insert(value).first->c_str()};}')
fixture=fixture.replace('Event {None,Clone,Add,Activate,Deactivate}','Event {None,Load,Clone,Add,Activate,Deactivate}')
fixture=fixture.replace('unsigned m_uiNumKeys=2;', 'unsigned m_uiNumKeys=0;')
fixture=fixture.replace('ControlledBlock blocks[2]','ControlledBlock blocks[5]')
fixture=fixture.replace('unsigned char priority=90;', 'unsigned char priority=90;void* controller=(void*)1;void* blendInterpolator=(void*)1;')
fixture=fixture.replace('void* idTags=blocks;', 'struct IDTag {NiFixedString m_kAVObjectName,m_kCtlrType;}; IDTag tags[5];IDTag* idTags=tags;')
fixture=fixture.replace('struct Actor:TESForm {BaseProcess* baseProcess=nullptr;};','struct Actor:TESForm {BaseProcess* baseProcess=nullptr;bool dead=false;bool IsDeleted(){return false;}bool GetDisabled(){return false;}bool GetDead(){return dead;}};')
a=fixture.index('struct ModelLoader {');b=fixture.index('template<class T>',a)
fixture=fixture[:a]+r'''
struct ModelLoader {
 static constexpr unsigned Count=Drivables::HorseReactionAnimation::Count;
 BSAnimGroupSequence sources[Count];KFModel models[Count];
 ModelLoader(){for(unsigned i=0;i<Count;++i)models[i].controllerSequence=&sources[i];}
 static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
 KFModel* LoadKFModel(const char* path){
  using namespace Drivables::HorseReactionAnimation;
  const char* names[]={"CareStill","CareRide","Greeting","AlarmStill","AlarmRide","RecoveryStill","RecoveryRide","Tail","CalmIdle"};
  unsigned i=0;while(i<9&&!strstr(path,names[i]))++i;assert(i<9);
  auto& s=sources[i];s.cycleType=i>=CalmRider?NiControllerSequence::kCycle_Loop:NiControllerSequence::kCycle_Clamp;s.endKeyTime=i==Tail?4:3;
  const char* ears[]={"Bip01 Ear L","Bip01 Ear R","Bip01 Neck2","Bip01 Head"};
  const char* tails[]={"Bip01 Tail01","Bip01 Tail02","Bip01 Tail03","Bip01 Tail04","Bip01 Tail05"};
  const char* arm[]={"Bip01 R Hand"};
  s.numControlledBlocks=i>=CalmRider?1:i==Tail?5:i==CareRide||i==AlarmRide||i==RecoveryRide?2:4;
  for(unsigned j=0;j<s.numControlledBlocks;++j){s.blocks[j].priority=98;s.tags[j]={{i==Tail?tails[j]:i>=CalmRider?arm[j]:ears[j]},{"NiTransformController"}};}
  Dispatch(Event::Load);return &models[i];
 }
};
''' +fixture[b:]
fixture=fixture.replace('auto* copy=new NiControllerSequence;', 'auto* copy=new NiControllerSequence;copy->cycleType=source->cycleType;copy->endKeyTime=source->endKeyTime;')
fixture+=r'''
template<std::size_t N,class... A>void sprintf_s(char(&out)[N],const char* format,A... args){std::snprintf(out,N,format,args...);}
'''
production='\n'.join(line for line in (ROOT/'drivables/HorseReactionAnimation.cpp').read_text().splitlines() if not line.startswith('#include'))
tests=r'''
using namespace Drivables::HorseReactionAnimation;
struct Pair {
 Actor horse;BaseProcess process;AnimData data;
 Pair(){horse.refID=1;horse.baseProcess=&process;process.animation=&data;data.actor=&horse;Replace();Drivables::forms[1]=&horse;}
 void Replace(){auto* old=data.nSceneRoot;data.nSceneRoot=new NiNode;data.controllerMngr=data.nSceneRoot->manager;if(old)Release(old);}
 ~Pair(){Reset();Drivables::forms.clear();Release(data.nSceneRoot);}
 NiControllerSequence* Seq(Clip clip){return data.controllerMngr->GetSequenceByName(s_sources[clip].name);}
};
int main(){
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Activate}) {
  Pair p;for(auto& s:s_sources)s.tried=false;
  trigger=event;callback=[]{Reset();};assert(!Start(1,Tail));
  assert(Progress(1,Dropping)<0);
 }
 assert(liveClones==0);
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Activate}) {
  Pair p;for(auto& s:s_sources)s.tried=false;
  trigger=event;callback=[]{Stop(1,Dropping);};assert(!Start(1,Tail));assert(Progress(1,Dropping)<0);
 }
 assert(liveClones==0);
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Activate}) {
  Pair p;for(auto& s:s_sources)s.tried=false;
  trigger=event;callback=[&]{p.Replace();};assert(!Start(1,CareRide));assert(Progress(1,Head)<0);
 }
 assert(liveClones==0);
 {
  Pair p;assert(Start(1,Tail));assert(!Start(1,Tail));assert(Start(1,CareRide));
  p.Seq(Tail)->lastScaledTime=1.8f;assert(Progress(1,Dropping)==1.8f);
  unsigned count=clones;for(unsigned i=0;i<1000;++i)Update();assert(clones==count);
  p.Seq(Tail)->lastScaledTime=3.36f;Update();assert(p.Seq(Tail)->state==NiControllerSequence::kState_EaseOut);
  Stop(1,Dropping,0);assert(p.Seq(Tail)->state==NiControllerSequence::kState_EaseOut);
  p.Seq(Tail)->state=NiControllerSequence::kState_Inactive;Update();assert(Progress(1,Dropping)<0);
  assert(Start(1,Tail));assert(clones==count);
  trigger=Event::Deactivate;callback=[]{Reset();};Stop(1,Dropping);assert(Progress(1,Dropping)<0&&Progress(1,Head)<0);
 }
 assert(liveClones==0);
 {
  Pair p;failClone=true;assert(!Start(1,Tail));failClone=false;failAdd=true;assert(!Start(1,Tail));failAdd=false;
  assert(Start(1,Tail));p.Replace();assert(Progress(1,Dropping)<0);Update();assert(Start(1,Tail));
 }
 {Pair p;assert(Start(1,Tail));p.horse.dead=true;Update();assert(p.Seq(Tail)->state==NiControllerSequence::kState_Inactive);}
 {
  Pair p;BSAnimGroupSequence base;base.manager=p.data.controllerMngr;base.state=NiControllerSequence::kState_Animating;base.endKeyTime=3;base.frequency=1.4f;base.lastScaledTime=.9f;
  IdleAnim idle{&base};p.data.idleAnim=&idle;p.data.timePassed=12;
  assert(Start(1,CalmRider));assert(p.Seq(CalmRider)->lastScaledTime==.9f&&p.Seq(CalmRider)->frequency==1.4f);
  p.data.timePassed=13;base.lastScaledTime=1.2f;base.frequency=1.1f;Update();assert(Progress(1,Gesture)==1&&p.Seq(CalmRider)->lastScaledTime==1.2f&&p.Seq(CalmRider)->frequency==1.1f);
  p.data.idleAnim=nullptr;Update();assert(p.Seq(CalmRider)->state==NiControllerSequence::kState_EaseOut);
 }
 assert(liveClones==0);puts("PASS: private sequences, reuse, lanes, native-clock phase, callback resets and scene replacement");
}
'''
with TemporaryDirectory() as tmp:
 src=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';src.write_text(fixture+'\n#define HORSE_REACTION_ANIMATION_TEST\n'+production+tests)
 subprocess.run(['g++','-std=c++17','-fsanitize=address,undefined','-g','-I',str(ROOT),str(src),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
