"""Exercise production cadence and phase carry against the verified native time contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def function(text, marker):
    start = text.index(marker)
    end, depth = text.index('{', start) + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


clock = (ROOT / 'drivables/CycleClock.cpp').read_text()
horse = (ROOT / 'drivables/HorseAnimClock.cpp').read_text()
fixture = r'''
#include "drivables/CycleClock.h"
#include "dynamics/CycleCadence.h"
#include <cassert>
#include <cfloat>
#include <cstdio>
#include <initializer_list>
struct NiControllerManager {};
struct TESIdleForm {};
struct NiControllerSequence {
 enum {kCycle_Loop,kCycle_Reverse,kCycle_Clamp};
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};
 unsigned state=kState_Animating,cycleType=kCycle_Loop;
 float beginKeyTime=0,endKeyTime=1,frequency=1,lastTime=0,weightedLastTime=0,lastScaledTime=0;
 float offset=0,destFrame=-FLT_MAX;
 NiControllerManager* manager=nullptr;NiControllerSequence* partnerSequence=nullptr;
};
struct BSAnimGroupSequence:NiControllerSequence {};
struct AnimIdle {TESIdleForm* idleForm=nullptr;BSAnimGroupSequence* agSequence=nullptr;};
struct AnimData {
 enum {kSequence_SpecialIdle=7};
 void* nSceneRoot=this;NiControllerManager* controllerMngr=nullptr;
 AnimIdle* idleAnim=nullptr;BSAnimGroupSequence* animSequence[8]={};float timePassed=0;
};
namespace Drivables {void SetSequenceFrequency(BSAnimGroupSequence* s,float f){s->frequency=f;}}
namespace HorseAnimClock {
bool ready=true;
bool RiderLoopReady(){return ready;}
'''
fixture += '\n'.join(function(horse, marker) for marker in (
    'void SeedPhase(', 'static bool SetBlendFrame(', 'bool BlendPhase(', 'bool CarryPhase(')) + '\n}\n'
fixture += clock[clock.index('namespace CycleClock {'):]
fixture += r'''
float distance(float a,float b){float d=std::fabs(a-b);return d>.5f?1-d:d;}
void sample(BSAnimGroupSequence& s,float clock){
 //0xa30970 accumulates frequency times the input delta, then wraps to the authored range
 float input=s.destFrame==-FLT_MAX?clock+s.offset:s.destFrame;
 if(s.lastTime==-FLT_MAX)s.weightedLastTime=s.frequency*input;
 else s.weightedLastTime+=s.frequency*(input-s.lastTime);
 s.lastTime=input;
 s.lastScaledTime=std::fmod(s.weightedLastTime,s.endKeyTime);
 if(s.lastScaledTime<0)s.lastScaledTime+=s.endKeyTime;
}
int main(){
 for(float hz:{30.f,60.f,144.f}){
  float rpm=35;
  for(int i=0;i<int(hz);++i)rpm=CycleCadence::Advance(rpm,105,false,1/hz);
  assert(std::fabs(rpm-(105-70*std::exp(-1/.22f)))<.001f);
 }
 assert(CycleCadence::Advance(80,100,false,-1)==80);
 assert(std::isfinite(CycleCadence::Advance(60,NAN,false,.1f)));
 assert(CycleCadence::Coast(90,.24f)<5&&CycleCadence::Coast(90,.24f)>0&&CycleCadence::Coast(90,-1)==90&&CycleCadence::Coast(90,NAN)==90);
 for(float duration:{.6f,1.f,1.2f})for(float rpm:{35.f,60.f,105.f,120.f}){
  NiControllerManager manager;TESIdleForm ours,foreign;BSAnimGroupSequence sequence;
  sequence.manager=&manager;sequence.endKeyTime=duration;
  AnimIdle idle{&ours,&sequence};AnimData data;data.idleAnim=&idle;data.controllerMngr=&manager;data.animSequence[7]=&sequence;
  CycleClock::State state;state.phase=.81f;state.rpm=rpm;
  CycleClock::Request(state,&data,true);
  data.idleAnim=nullptr;
  for(int i=0;i<6;++i){data.timePassed+=.05f;CycleClock::Update(state,&data,&ours,rpm,rpm>105,.05f);}
  assert(state.carry && distance(state.phase,CycleCadence::Phase(.81f+.3f*rpm/60))<.0001f);
  data.idleAnim=&idle;sequence.state=NiControllerSequence::kState_TransDest;sequence.destFrame=0;
  for(int i=0;i<12;++i){
   data.timePassed+=1.f/60;CycleClock::Update(state,&data,&ours,rpm,rpm>105,1.f/60);
   float target=state.phase*duration;sample(sequence,data.timePassed);
   assert(std::fabs(sequence.lastScaledTime-target)<.0001f && state.carry);
   assert(distance(CycleClock::Phase(state,&data,&ours),target/duration)<.0001f);
  }
  sequence.offset=sequence.destFrame-data.timePassed;sequence.destFrame=-FLT_MAX;sequence.state=NiControllerSequence::kState_Animating;
  CycleClock::Update(state,&data,&ours,rpm,rpm>105,0);
  assert(!state.carry);
  float phase=state.phase;
  for(int i=0;i<120;++i){
   data.timePassed+=1.f/60;sample(sequence,data.timePassed);
   CycleClock::Update(state,&data,&ours,rpm,rpm>105,1.f/60);
   float expected=CycleCadence::Phase(phase+(i+1)*rpm/3600);
   assert(distance(state.phase,expected)<.0001f);
  }
  float held=state.phase;CycleClock::Request(state,&data,false);
  for(int i=0;i<120;++i){data.timePassed+=1.f/60;sample(sequence,data.timePassed);CycleClock::Update(state,&data,&ours,rpm,false,1.f/60);}
  assert(state.phase==held && distance(CycleClock::Phase(state,&data,&ours),CycleCadence::Phase(held+rpm/60*.12f))<.0001f && sequence.frequency==1);
  CycleClock::Request(state,&data,true);sequence.frequency=.123f;
  idle.idleForm=&foreign;CycleClock::Update(state,&data,&ours,100,false,.1f);assert(sequence.frequency==.123f);
  idle.idleForm=&ours;sequence.manager=nullptr;CycleClock::Update(state,&data,&ours,100,false,.1f);assert(sequence.frequency==.123f);
  sequence.manager=&manager;data.nSceneRoot=nullptr;CycleClock::Update(state,&data,&ours,100,false,.1f);assert(sequence.frequency==.123f);
  data.nSceneRoot=&data;sequence.partnerSequence=&sequence;CycleClock::Update(state,&data,&ours,100,false,.1f);assert(sequence.frequency==.123f);
  sequence.partnerSequence=nullptr;sequence.cycleType=NiControllerSequence::kCycle_Clamp;CycleClock::Update(state,&data,&ours,100,false,.1f);assert(sequence.frequency==.123f);
 }
 for(bool unsampled:{false,true}){
  NiControllerManager manager;TESIdleForm ours;BSAnimGroupSequence sequence;
  sequence.manager=&manager;sequence.state=NiControllerSequence::kState_EaseIn;
  sequence.lastTime=unsampled?-FLT_MAX:4.f;sequence.offset=-3.f;
  sequence.weightedLastTime=sequence.lastScaledTime=.2f;
  AnimIdle idle{&ours,&sequence};AnimData data;data.idleAnim=&idle;data.controllerMngr=&manager;data.animSequence[7]=&sequence;data.timePassed=7;
  CycleClock::State state;state.phase=.73f;state.rpm=90;CycleClock::Request(state,&data,true);
  CycleClock::Update(state,&data,&ours,90,false,0);
  assert(!state.carry && distance(state.phase,.73f)<.0001f);
  sample(sequence,data.timePassed+1.f/60);
  assert(distance(sequence.lastScaledTime,.755f)<.0001f);
  data.nSceneRoot=&sequence;state.phase=.45f;
  CycleClock::Update(state,&data,&ours,90,false,0);
  assert(state.root==reinterpret_cast<std::uintptr_t>(&sequence) && distance(state.phase,.45f)<.0001f);
  CycleClock::Request(state,&data,false);data.timePassed+=.1f;
  CycleClock::Update(state,&data,&ours,90,false,.1f);
  float held=CycleClock::Phase(state,&data,&ours);
  assert(distance(CycleClock::Phase(state,nullptr,&ours),held)<.0001f);
  data.timePassed=0;
  assert(distance(CycleClock::Phase(state,&data,&ours),held)<.0001f);
  CycleClock::Update(state,&data,&ours,90,false,.1f);
  assert(state.coastRate==0 && distance(state.phase,held)<.0001f);
  HorseAnimClock::ready=false;CycleClock::Request(state,&data,true);
  CycleClock::Update(state,&data,&ours,90,false,.1f);
  assert(sequence.frequency==1 && state.rpm==60);
  HorseAnimClock::ready=true;
 }
 puts("PASS cadence at 30/60/144 Hz, asynchronous activation, native blend/ease-in/carry, coasting, clock/root reset and foreign/manager/partner/action guards, hook fallback");
}
'''
with TemporaryDirectory(prefix='cycle-clock-') as work:
    source, executable = Path(work) / 'test.cpp', Path(work) / 'test'
    source.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(ROOT), str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
