"""Run both production layers through the native two-priority handoff contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import ast
import subprocess

ROOT = Path(__file__).resolve().parents[1]
life_path = ROOT / 'tests/HorseLifeLifetimeHarness.py'
scope = {'__file__': str(life_path)}
exec(life_path.read_text().split("production='\\n'.join")[0], scope)
fixture = scope['fixture']
module = ast.parse((ROOT / 'tests/HorseMotionLifetimeHarness.py').read_text())
original = next(ast.literal_eval(n.value) for n in module.body if isinstance(n, ast.Assign)
                and any(isinstance(t, ast.Name) and t.id == 'fixture' for t in n.targets))
loader = original[original.index('struct ModelLoader {'):original.index('template<class T>')]
loader = loader.replace('ModelLoader', 'MotionModelLoader').replace('keys.entries[1].m_fTime', 'keys.entries[2].m_fTime')
fixture = fixture.replace('struct ModelLoader {', loader + '\nstruct ModelLoader {')
fixture = fixture.replace('KFModel* LoadKFModel(const char* path){\n  assert',
    'KFModel* LoadKFModel(const char* path){\n  if(!std::strstr(path,"\\\\life\\\\"))return MotionModelLoader::GetSingleton()->LoadKFModel(path);\n  assert')
fixture = fixture.replace('#include "drivables/HorseLife.h"',
                          '#include "drivables/HorseLife.h"\n#include "drivables/HorseMotion.h"')
fixture = fixture.replace('BSAnimGroupSequence* animSequence[1]={}; IdleAnim* idleAnim=nullptr;',
    'BSAnimGroupSequence* animSequence[8]={}; BSAnimGroupSequence* animSeq100=nullptr; IdleAnim* queuedIdleAnim=nullptr; IdleAnim* idleAnim=nullptr;')
fixture = fixture.replace('copy->keys.entries[1].m_fTime=source->keys.entries[1].m_fTime;',
    'for(unsigned i=0;i<source->keys.m_uiNumKeys;++i)copy->keys.entries[i]=source->keys.entries[i];')
production = '\n'.join(line for name in ('HorseMotion.cpp', 'HorseLife.cpp')
    for line in (ROOT / 'drivables' / name).read_text().splitlines() if not line.startswith('#include'))
tests = r'''
struct Pair {
 Actor actors[2];BaseProcess processes[2];AnimData data[2];BSAnimGroupSequence bases[2];IdleAnim idle;
 Pair(){for(unsigned i=0;i<2;++i){
  actors[i].refID=i+1;actors[i].baseProcess=&processes[i];processes[i].animation=&data[i];
  data[i].actor=&actors[i];data[i].nSceneRoot=new NiNode;data[i].controllerMngr=data[i].nSceneRoot->manager;
  bases[i].manager=data[i].controllerMngr;bases[i].state=NiControllerSequence::kState_Animating;
  data[i].animSequence[0]=&bases[i];Drivables::forms[i+1]=&actors[i];
 }idle.agSequence=&bases[1];data[1].idleAnim=&idle;}
 ~Pair(){HorseLife::Clear(0);HorseMotion::Clear(0);for(auto& d:data)Release(d.nSceneRoot);Drivables::forms.clear();}
 void Tick(float dt){for(auto& d:data){d.timePassed+=dt;for(auto& entry:d.controllerMngr->sequences){
  auto* s=entry.second;if(!s->state)continue;
  if(s->startTime==-FLT_MAX){s->startTime=d.timePassed;s->endTime+=d.timePassed;}
  s->lastTime=d.timePassed;
  if(s->state==NiControllerSequence::kState_EaseIn&&d.timePassed>=s->endTime)s->state=NiControllerSequence::kState_Animating;
  if(s->state==NiControllerSequence::kState_EaseOut&&d.timePassed>=s->endTime)s->Deactivate(0,false);
 }}}
 void Step(unsigned gait,float dt,bool eligible=true,bool moving=false,float yaw=-1){
  HorseMotion::Frame motion={{&actors[0],&data[0],&bases[0]},{&actors[1],&data[1],&bases[1]},yaw,1,dt,true,eligible,.3f,gait,HorseLife::PoseActive(0),moving};
  HorseMotion::Update(0,motion);
  unsigned lifeGait=gait==HorseMotion::GaitCount?HorseLife::Idle:gait==HorseMotion::Canter?HorseLife::Canter:HorseLife::Gallop;
  HorseLife::Frame life={&actors[0],&actors[1],&data[0],&data[1],&bases[1],lifeGait,450,.3f,dt,true,eligible&&gait!=HorseMotion::Footwork&&HorseMotion::OverlayReady(0),false,{1,0,0},true};
  life.continuousCanter=HorseMotion::CurveWeights(0,life.curves);
  HorseLife::Update(0,life);
  //the life overlay may only blend over fully entered motion, never another partial tier.
  if(HorseLife::PoseActive(0)&&HorseMotion::s_states[0].active){
   for(unsigned actor=0;actor<2;++actor)for(unsigned a=0;a<3;++a){
    auto* s=HorseMotion::Sequence(HorseMotion::s_states[0].actors[actor],a,HorseMotion::s_states[0].gait);
    assert(s&&s->state==NiControllerSequence::kState_Animating);
   }
  }
  if(HorseMotion::s_states[0].fading)assert(!HorseLife::PoseActive(0));
  Tick(dt);
 }
};

//0xa37260 uses registered priorities, including zero-ease entries, and highest ease twice.
float Pose(unsigned priority,bool motion,float motionEase,bool action,float actionEase){
 struct Item{unsigned priority;float ease,pose;bool present;};
 Item items[]={{30,1,0,true},{60,actionEase,20,action},{priority,motionEase,-10,motion}};
 unsigned high=0,next=0;
 for(auto& i:items)if(i.present){if(i.priority>high){next=high;high=i.priority;}else if(i.priority<high&&i.priority>next)next=i.priority;}
 float highSum=0,nextSum=0,highEase=0;
 for(auto& i:items)if(i.present){if(i.priority==high){highSum+=i.ease;highEase=std::max(highEase,i.ease);}else if(i.priority==next)nextSum+=i.ease;}
 float denominator=highSum*highEase+nextSum*(1-highEase),pose=0;
 for(auto& i:items)if(i.present){float w=i.priority==high?i.ease*highEase:i.priority==next?i.ease*(1-highEase):0;pose+=i.pose*w/denominator;}
 return pose;
}
void CheckPriorities(){
 const unsigned priority=HorseMotion::kPriority[0];
 //recorded 219: entering motion must not suddenly promote a fading turn to full influence.
 float before=Pose(priority,false,0,true,.48726f);
 assert(std::fabs(Pose(priority,true,0,true,.48726f)-before)<.0001f);
 assert(std::fabs(Pose(95,true,0,true,.48726f)-before)>10);
 //recorded 238: removing the spent action must not reveal a previously excluded movement tier.
 assert(std::fabs(Pose(priority,true,.139354f,true,.000001f)-Pose(priority,true,.139354f,false,0))<.0001f);
 assert(std::fabs(Pose(95,true,.139354f,true,.000001f)-Pose(95,true,.139354f,false,0))>9);
 //recorded 310: an interrupted stop must remain continuous when private motion detaches first.
 assert(std::fabs(Pose(priority,true,.000001f,true,.034f)-Pose(priority,false,0,true,.034f))<.0001f);
 assert(std::fabs(Pose(95,true,.000001f,true,.034f)-Pose(95,false,0,true,.034f))>19);
 //the requested bend retains full strength once its entry is complete.
 assert(std::fabs(Pose(priority,true,1,false,0)+10)<.00001f);
 for(unsigned fps:{30u,60u,75u,144u})for(unsigned i=0;i<=fps;++i){
  float ease=float(i)/fps;
  assert(std::isfinite(Pose(priority,true,ease,true,1-ease)));
  assert(std::isfinite(Pose(priority,true,1-ease,true,1-ease)));
 }
}

float Bend(Pair& p,unsigned actor){
 float sum=0,bend=0,ease=0;
 for(unsigned gait=0;gait<HorseMotion::GaitCount;++gait)for(unsigned anchor=0;anchor<3;++anchor){
  auto* s=HorseMotion::Sequence(HorseMotion::s_states[0].actors[actor],anchor,gait);
  if(!s||!s->state)continue;
  float e=HorseMotion::EaseLevel(s,p.data[actor].timePassed);
  ease=std::max(ease,e);sum+=s->weight*e;
  bend+=(anchor==1?-1.f:anchor==2?1.f:0.f)*s->weight*e;
 }
 return bend*ease/(sum*ease+1-ease);
}
void CheckMovingBend(){
 for(unsigned fps:{30u,60u,75u,144u})for(float direction:{-1.f,1.f}){
  Pair p;float dt=1.f/fps;
  for(unsigned i=0;i<fps*3;++i)p.Step(HorseMotion::Trot,dt,true,true,direction);
  for(unsigned from=0;from<HorseMotion::Footwork;++from)for(unsigned to=0;to<HorseMotion::Footwork;++to){
   for(unsigned i=0;i<fps;++i)p.Step(from,dt,true,true,direction);
   //the native gait and rider carry aren't ready while the old bend is still visible.
   for(unsigned i=0;i<fps;++i){
    bool ready=i>fps/4;
    for(auto& base:p.bases)base.state=ready?NiControllerSequence::kState_Animating:NiControllerSequence::kState_EaseIn;
    p.Step(to,i==fps/3?.08f:dt,ready,true,direction);
    for(unsigned actor=0;actor<2;++actor)assert(std::fabs(Bend(p,actor)-direction)<.002f);
   }
  }
  for(unsigned i=0;i<fps*2;++i){
   p.Step(i%HorseMotion::Footwork,dt,true,true,direction);
   for(unsigned actor=0;actor<2;++actor)assert(std::fabs(Bend(p,actor)-direction)<.002f);
  }
  //unsafe interruption must release every contributing bank.
  for(unsigned i=0;i<fps*2;++i)p.Step(HorseMotion::Canter,dt,false,false,direction);
  for(auto& d:p.data)for(auto& entry:d.controllerMngr->sequences)assert(!entry.second->state);
 }
}
int main(){
 HorseMotion::RequestSources();while(HorseMotion::PrepareSource()){}
 HorseLife::RequestSources(false);while(HorseLife::PrepareSource()){}
 CheckMovingBend();
 CheckPriorities();
 for(unsigned fps:{30u,60u,144u}){
  Pair p;float dt=1.f/fps;
  for(unsigned gait=0;gait<HorseMotion::Footwork;++gait){
   for(unsigned i=0;i<fps*2;++i)p.Step(gait,dt);
   for(unsigned i=0;i<fps*2;++i)p.Step(HorseMotion::Footwork,dt);
   assert(HorseMotion::FootworkReady(0)&&!HorseLife::PoseActive(0));
   for(unsigned i=0;i<fps*2;++i)p.Step(gait,dt);
   assert(!HorseMotion::FootworkReady(0)&&HorseMotion::s_states[0].gait==gait);
  }
 }

 for(unsigned fps:{30u,60u,75u,144u}){
  Pair p;float dt=1.f/fps;
  for(unsigned i=0;i<fps;++i)p.Step(HorseMotion::GaitCount,dt);
  assert(HorseLife::s_states[0].active&&!HorseMotion::s_states[0].active);
  for(unsigned i=0;i<fps*2;++i)p.Step(HorseMotion::Canter,dt);
  assert(HorseLife::s_states[0].active&&HorseMotion::s_states[0].active);
  for(unsigned cycle=0;cycle<12;++cycle){
   unsigned gait=cycle%2?HorseMotion::Canter:HorseMotion::Gallop;
   for(unsigned i=0;i<fps;++i)p.Step(gait,i==fps/3?.08f:dt);
   assert(HorseMotion::s_states[0].gait==gait&&HorseMotion::s_states[0].active);
   assert(HorseLife::s_states[0].bank==HorseLife::CurveBank(gait==HorseMotion::Canter?HorseLife::Canter:HorseLife::Gallop));
   assert(HorseLife::s_states[0].active);
  }
  for(unsigned i=0;i<fps*2;++i)p.Step(i%2?HorseMotion::Gallop:HorseMotion::Canter,dt);
  for(unsigned i=0;i<fps*2;++i)p.Step(HorseMotion::Canter,dt);
  assert(HorseLife::s_states[0].active&&HorseMotion::s_states[0].active);
  for(unsigned i=0;i<fps;++i)p.Step(HorseMotion::Canter,dt,false);
  assert(!HorseLife::PoseActive(0)&&!HorseMotion::s_states[0].active);
  //interrupt the overlay on its first entered frame, then recover without simultaneous fades.
  unsigned ticks=0;
  do{p.Step(HorseMotion::Canter,dt);assert(++ticks<fps*2);}while(!HorseLife::s_states[0].active);
  assert(HorseLife::Sequence(HorseLife::s_states[0].contexts[1],1,HorseLife::s_states[0].bank,0)->state==NiControllerSequence::kState_EaseIn);
  for(unsigned i=0;i<fps*2;++i)p.Step(HorseMotion::Gallop,dt);
  assert(HorseLife::s_states[0].active&&HorseMotion::s_states[0].gait==HorseMotion::Gallop);
 }
 assert(liveClones==0);
 puts("horse overlay handoff: recorded priority-pop regressions, full bend strength, production layers, 30/60/75/144 Hz, gait reversals, hitches and interruption passed");
}
'''
with TemporaryDirectory() as directory:
    source = Path(directory) / 'handoff.cpp'
    binary = Path(directory) / 'handoff'
    source.write_text(fixture + '\n' + production + '\n' + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
