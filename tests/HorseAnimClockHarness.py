"""Replay IDA's native loop rewind and time accumulator against the production fix."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import argparse

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--clock-source", type=Path, default=root / "drivables/HorseAnimClock.cpp")
args = parser.parse_args()
clock = args.clock_source.read_text()
rider = (root / "drivables/HorseMount.cpp").read_text()


def block(text, name):
    start = text.index(name)
    end, depth = text.index("{", start) + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


fixture = r'''
#include <atomic>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <strings.h>
#define __fastcall
#define __thiscall
#define _strnicmp strncasecmp
#define _stricmp strcasecmp
using UInt32=std::uintptr_t;
struct NiFixedString {const char* value;const char* Get()const{return value;}};
struct NiTextKeyExtraData {struct Key {float m_fTime;NiFixedString m_kText;};unsigned m_uiNumKeys=0;Key* m_pKeys=nullptr;};
struct NiControllerSequence {
 NiTextKeyExtraData* textKeyData=nullptr;
 enum {kCycle_Loop,kCycle_Reverse,kCycle_Clamp};
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};
 unsigned cycleType=kCycle_Loop,state=kState_Animating;
 float frequency=1.2f,beginKeyTime=0,endKeyTime=.6f;
 float lastTime=-FLT_MAX,weightedLastTime=0,lastScaledTime=0,offset=0,destFrame=-FLT_MAX;
 float startTime=0,endTime=.2f;
 NiControllerSequence* partnerSequence=nullptr;
 const char* sequenceName="Drivables\\HAP_Horse\\Locomotion\\mtjumploopforward.kf";
};
struct BSAnimGroupSequence:NiControllerSequence {unsigned groupID=236;};
struct AnimData {enum {kSequence_Movement};NiControllerSequence* animSequence[1]={};};
struct BaseProcess {AnimData* data;AnimData* GetAnimData(){return data;}};
struct Actor {BaseProcess* baseProcess;};
unsigned nativeCalls=0,nextChecks=0,carries=0,installs=0;
void NativeSetTimePassed(BSAnimGroupSequence* s,float time,bool){
 //0xa328b0, false path: offset = begin + argument; accumulators are untouched.
 ++nativeCalls;s->offset=s->beginKeyTime+time;
}
using Hook=void(*)(BSAnimGroupSequence*,void*,float,bool);
Hook hooks[2]={};
UInt32 refusedSite=0;
unsigned siteCalls[2]={};
float lastArgument=0;
bool lastInterpolators=false,destroyOnReturn=false;
void MovementOriginal(BSAnimGroupSequence* s,float time,bool interpolators){
 ++siteCalls[0];lastArgument=time;lastInterpolators=interpolators;
 NativeSetTimePassed(s,time,interpolators);
 if(destroyOnReturn)delete s;
}
void IdleOriginal(BSAnimGroupSequence* s,float time,bool interpolators){
 ++siteCalls[1];lastArgument=time;lastInterpolators=interpolators;
 NativeSetTimePassed(s,time,interpolators);
 if(destroyOnReturn)delete s;
}
struct CallDetour {
 UInt32 original=0;
 bool ReplaceCall(UInt32 at,UInt32 hook){
  assert((at==0x492B02 || at==0x49280A) && hook);++installs;
  if(at==refusedSite)return false;
  unsigned site=at==0x49280A;
  original=reinterpret_cast<UInt32>(site?IdleOriginal:MovementOriginal);
  hooks[site]=reinterpret_cast<Hook>(hook);return true;
 }
 UInt32 GetOverwrittenAddr(){return original;}
};
void NativeRewind(BSAnimGroupSequence* s,float time,bool interpolators=false,bool corrected=true){
 //ida: specialidle group 2 dispatches type 2 at 0x49280a; movement uses 0x492b02.
 unsigned site=s && s->groupID==2;
 unsigned before=siteCalls[site],other=siteCalls[!site];
 if(corrected && hooks[site])hooks[site](s,nullptr,time,interpolators);
 else (site?IdleOriginal:MovementOriginal)(s,time,interpolators);
 assert(siteCalls[site]==before+1 && siteCalls[!site]==other);
}
void Log(const char* format,...){
 if(std::strstr(format,"carry next update"))++nextChecks;
 if(std::strstr(format,"phase carry"))++carries;
}
void ComputeScaledTime(BSAnimGroupSequence& s,float input){
 //0xa30970: +38 is the unwrapped accumulator; +3c is only its loop/clamp result.
 float elapsed=s.lastTime==-FLT_MAX?input:input-s.lastTime;
 float weighted=(s.lastTime==-FLT_MAX?0:s.weightedLastTime)+s.frequency*elapsed;
 float span=s.endKeyTime-s.beginKeyTime;
 float scaled=weighted;
 if(s.cycleType==s.kCycle_Loop){
  if(span==0)scaled=s.beginKeyTime;
  else if(weighted-s.beginKeyTime==span)scaled=s.endKeyTime;
  else {scaled=std::fmod(weighted-s.beginKeyTime,span)+s.beginKeyTime;if(scaled<s.beginKeyTime)scaled+=span;}
 }
 s.weightedLastTime=weighted;s.lastTime=input;
 s.lastScaledTime=std::fmax(s.beginKeyTime,std::fmin(s.endKeyTime,scaled));
}
unsigned tracedCarries=0,eventCursorResets=0;
void NativeUpdate(BSAnimGroupSequence& s,float clock){
 //0xa34ba0, transdest: finish the blend before selecting fixed-frame/local-time input.
 if(s.state==s.kState_TransDest && clock>=s.endTime){
  if(s.destFrame!=-FLT_MAX){s.offset=s.destFrame-clock;s.destFrame=-FLT_MAX;}
  s.state=s.kState_Animating;s.startTime=0;
 }
 float previous=s.lastScaledTime;
 ComputeScaledTime(s,s.destFrame!=-FLT_MAX?s.destFrame:clock+s.offset);
 if(s.lastScaledTime<previous)++eventCursorResets;
}
namespace HorseAnimTrace {void Carry(float,float){++tracedCarries;}}
struct Rider {bool player=true,carryPending=true,carryVerify=false;unsigned currentClip=0;const char* tag="test";};
struct Entry {const char* name;} kEntries[]={{"gallop"}};
'''

production = clock[clock.index("namespace HorseAnimClock"):]
production += "\n" + block(rider, "static void UpdateGaitPhase(")
production += r'''
struct JumpClock {float timePassed;};
void StartJump(BSAnimGroupSequence* animal,BSAnimGroupSequence* riderSeq,
               JumpClock* horseData,JumpClock* riderData,float gatherTrim){
''' + block(rider, "if (gatherTrim > 0") + "\n}\n"

tests = r'''
float Error(float actual,float expected,float span){return std::fabs(std::remainder(actual-expected,span));}
float Run(bool fix,float rate,float span,unsigned hz,bool vary=false,const char* name=nullptr,unsigned group=236){
 BSAnimGroupSequence s;s.frequency=rate;s.endKeyTime=span;
 if(name)s.sequenceName=name;
 s.groupID=group;
 float clock=0,largest=0,dt=1.0f/hz;ComputeScaledTime(s,0);
 for(unsigned i=0;i<hz*24;i++){
  if(vary)s.frequency=.8f+.4f*(.5f+.5f*std::sin(i*dt));
  //animation::update reads the old frame, advances its clock, then rewinds at the end key.
  ComputeScaledTime(s,clock+s.offset);
  float before=s.lastScaledTime;float nextClock=clock+dt;float advance=nextClock-clock;clock=nextClock;
  if(clock+s.offset>=s.endKeyTime){
   float time=s.offset-s.beginKeyTime-span;
   NativeRewind(&s,time,false,fix);
  }
  ComputeScaledTime(s,clock+s.offset);
  float error=Error(s.lastScaledTime-before,advance*s.frequency,span);
  if(error>largest)largest=error;
 }
 return largest;
}
int main(int argc,char** argv){
 if(argc>1)refusedSite=std::strcmp(argv[1],"idle")==0?0x49280A:0x492B02;
 {
  assert(HorseAnimClock::SourcePhaseOffset(nullptr)==0);
  NiControllerSequence sequence;AnimData data;data.animSequence[0]=&sequence;
  BaseProcess process{&data};Actor actor{&process};
  assert(HorseAnimClock::SourcePhaseOffset(&actor)==0);
  NiTextKeyExtraData::Key entry{.46666667f,{"drv:source_phase"}};
  NiTextKeyExtraData keys{1,&entry};sequence.textKeyData=&keys;
  assert(std::fabs(HorseAnimClock::SourcePhaseOffset(&actor)-entry.m_fTime)<.00001f);
  entry.m_fTime=sequence.endKeyTime;assert(HorseAnimClock::SourcePhaseOffset(&actor)==0);
  entry.m_fTime=-1;assert(HorseAnimClock::SourcePhaseOffset(&actor)==0);
  entry.m_fTime=.4f;entry.m_kText.value="unrelated";assert(HorseAnimClock::SourcePhaseOffset(&actor)==0);
  keys.m_uiNumKeys=65;assert(HorseAnimClock::SourcePhaseOffset(&actor)==0);
 }

 using namespace HorseAnimClock;
 InitHooks();InitHooks();
 const char* routeRider="Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_Gallop.kf";
 float routedRider=Run(true,.794953f,.6f,75,false,routeRider,2);
 float routedHorse=Run(true,1.2f,.6f,75);
 std::printf("native routes: rider %.8fs horse %.8fs\n",routedRider,routedHorse);std::fflush(stdout);
 assert(refusedSite==0x49280A?std::fabs(routedRider-.1230282f)<.0001f:routedRider<.0001f);
 assert(refusedSite==0x492B02?std::fabs(routedHorse-.12f)<.0001f:routedHorse<.0001f);
 assert(installs==2);
 if(refusedSite){std::puts("independent hook refusal passed");return 0;}
 for(unsigned group:{236u,2u}){
  BSAnimGroupSequence x;x.groupID=group;x.sequenceName=routeRider;
  auto passthrough=[&](float time,bool update=false){
   unsigned corrections=LoopCorrections();NativeRewind(&x,time,update);
   assert(lastArgument==time && lastInterpolators==update && LoopCorrections()==corrections);
   x.offset=0;
  };
  passthrough(-.2f);passthrough(-.6f,true);
  x.frequency=1;passthrough(-.6f);x.frequency=.8f;
  x.partnerSequence=&x;passthrough(-.6f);x.partnerSequence=nullptr;
  x.destFrame=0;passthrough(-.6f);x.destFrame=-FLT_MAX;
  x.state=x.kState_EaseIn;passthrough(-.6f);x.state=x.kState_Animating;
  x.sequenceName="Other\\SpecialIdle.kf";passthrough(-.6f);
  auto* released=new BSAnimGroupSequence;released->groupID=group;
  released->sequenceName=routeRider;destroyOnReturn=true;
  NativeRewind(released,-.6f);destroyOnReturn=false;
 }
 //the exact logged .496 versus .016 step, with a carried phase near the loop start.
 for(bool fix:{false,true}){
  BSAnimGroupSequence sample;sample.lastTime=.5866667f;sample.weightedLastTime=.66f;sample.lastScaledTime=.06f;
  NativeRewind(&sample,-.6f,false,fix);
  ComputeScaledTime(sample,.6f+sample.offset);
  assert(std::fabs((sample.lastScaledTime-.06f)-(fix?.016f:.496f))<.00001f);
 }
 float broken=Run(false,1.2f,.6f,75);
 assert(std::fabs(broken-.12f)<.0001f);
 unsigned before=nativeCalls;
 float fixed=Run(true,1.2f,.6f,75);
 assert(fixed<.0001f && LoopCorrections()>0 && nativeCalls>before);
 for(unsigned hz:{30u,60u,120u})for(float rate:{.05f,.77f,.89f,1.0f,1.2f,1.5f,3.0f})
  for(float span:{.6f,.666667f,.8f,1.066667f})assert(Run(true,rate,span,hz)<.0001f);
 assert(Run(true,1.2f,.6f,60,true)<.0001f);
 const char* rider="Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_Gallop.kf";
 for(float rate:{.794953f,1.2f}) {
  float oldError=Run(false,rate,.6f,75,false,rider,2);
  float newError=Run(true,rate,.6f,75,false,rider,2);
  assert(std::fabs(oldError-std::fabs(1-rate)*.6f)<.0001f && newError<.0001f);
  std::printf("rider %.6fx rewind: old %.8fs corrected %.8fs\n",rate,oldError,newError);
 }
 for(unsigned hz:{30u,75u,144u}){
  float oldError=Run(false,.858751f,.533333f,hz,false,rider,2);
  float newError=Run(true,.858751f,.533333f,hz,false,rider,2);
  assert(std::fabs(oldError-.0753328f)<.0001f && newError<.0001f);
 }
 for(const char* clip:{"Seated","Standing"})for(const char* prefix:{"Meshes\\", ""}){
  char path[256];std::snprintf(path,sizeof(path),"%scharacters\\_male\\idleanims\\drivables\\cyclist_pack\\SpecialIdle_DrvCy_%s.kf",prefix,clip);
  for(unsigned hz:{30u,60u,144u})for(float rate:{35.f/60,1.f,1.75f,2.f})
   assert(Run(true,rate,1.f,hz,false,path,2)<.0001f);
 }
 for(const char* clip:{"Rest","StartPush_01","StrengthApply_01","SeatedExtra"}){
  char path[256];std::snprintf(path,sizeof(path),"Meshes\\characters\\_male\\idleanims\\drivables\\cyclist_pack\\SpecialIdle_DrvCy_%s.kf",clip);
  BSAnimGroupSequence action;action.sequenceName=path;assert(RewindTime(&action,-.6f,false)==-.6f);
 }
 for(const char* gait:{"Idle","Walk","WalkBack","WalkLeft","WalkRight","Trot","TrotLeft","TrotRight",
   "Canter","CanterLeft","CanterRight","Gallop","GallopLeft","GallopRight","Sprint","SprintLeft","SprintRight"}) {
  char path[256];std::snprintf(path,sizeof(path),"Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_%s.kf",gait);
  for(unsigned hz:{30u,75u,144u})for(float rate:{.794953f,1.2f})
   assert(Run(true,rate,.6f,hz,false,path,2)<.0001f);
 }
 for(const char* name:{
   "Drivables\\HAP_Horse\\Actions\\swim_forward.kf",
   "Meshes\\Drivables\\HAP_Horse\\Actions\\swim_forward.kf",
   "Drivables\\HAP_Horse\\Actions\\swim_idle.kf",
   "Meshes\\Drivables\\HAP_Horse\\Actions\\swim_idle.kf",
   "Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_SwimForward.kf",
   "Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_SwimIdle.kf"}) {
  for(unsigned hz:{30u,60u,144u})for(float rate:{1.0f,1.5f,2.0f})
   for(float span:{32.0f/30.0f,46.0f/30.0f})
    assert(Run(true,rate,span,hz,false,name,2)<.0001f);
  BSAnimGroupSequence clamp;clamp.sequenceName=name;clamp.cycleType=clamp.kCycle_Clamp;
  assert(RewindTime(&clamp,-.6f,false)==-.6f);
 }

 for(const char* name:{
   "Drivables\\HAP_Horse\\Actions\\turn_left.kf", "Meshes\\Drivables\\HAP_Horse\\Actions\\turn_right.kf",
   "Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_TurnLeft.kf",
   "Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_TurnRight.kf"}) {
  for(unsigned hz:{30u,75u,144u})for(float rate:{.05f,.25f,.55f,1.f}) {
   assert(Run(true,rate,32.f/30,hz,false,name,2)<.0001f);
   assert(Run(true,rate,32.f/30,hz,true,name,2)<.0001f);
  }
 }
 BSAnimGroupSequence s;
 for(const char* name:{"Other\\mtjumploopforward.kf","Drivables\\HAP_Horse\\Actions\\jump.kf",
     "Drivables\\HAP_Horse\\LocomotionElse\\clip.kf","Meshes\\characters\\_male\\mtidle.kf",
     "Drivables\\HAP_Horse\\Actions\\swim_back.kf","Meshes\\Drivables\\HAP_Horse\\Actions\\swim_forward_else.kf",
     "Other\\swim_forward.kf","Drivables\\HAP_Horse\\Actions\\turn_left_else.kf",""}){
  s={};s.sequenceName=name;assert(RewindTime(&s,-.6f,false)==-.6f);
 }
 s={};s.sequenceName=nullptr;assert(RewindTime(&s,-.6f,false)==-.6f);
 //a creature gait is foreign until the mount animation drives it, a clamped clip never is.
 s={};s.sequenceName="Creatures\\DrvBrahmin\\mtfastforward.kf";assert(RewindTime(&s,-.6f,false)==-.6f);
 BSAnimGroupSequence moo;moo.sequenceName="Creatures\\DrvBrahmin\\idleanims\\mtspecialidle_lmoo.kf";moo.cycleType=moo.kCycle_Clamp;
 DriveLoop(&moo);DriveLoop(&s);DriveLoop(&s);assert(RewindTime(&s,-.6f,false)!=-.6f);
 moo.cycleType=moo.kCycle_Loop;assert(RewindTime(&moo,-.6f,false)==-.6f);
 for(const char* gait:{"JumpGallop","JumpForward","MountLeft","DismountRight","Pat","SwordRightForward","GallopElse","SwimForwardElse","SwimBack"}) {
  char path[256];std::snprintf(path,sizeof(path),"Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_%s.kf",gait);
  s={};s.sequenceName=path;assert(RewindTime(&s,-.6f,false)==-.6f);
 }
 assert(RewindTime(nullptr,-.6f,false)==-.6f);
 for(float rate:{0.f,-1.f,INFINITY,NAN}){s={};s.frequency=rate;assert(RewindTime(&s,-.6f,false)==-.6f);}
 for(unsigned cycle:{s.kCycle_Reverse,s.kCycle_Clamp}){s={};s.cycleType=cycle;assert(RewindTime(&s,-.6f,false)==-.6f);}
 for(unsigned state:{s.kState_Inactive,s.kState_EaseIn,s.kState_EaseOut,s.kState_TransDest}){
  s={};s.state=state;assert(RewindTime(&s,-.6f,false)==-.6f);
 }
 s={};assert(RewindTime(&s,-.6f,true)==-.6f && RewindTime(&s,-.2f,false)==-.2f);
 assert(RewindTime(&s,.6f,false)==.6f);
 s.beginKeyTime=.2f;s.endKeyTime=.8f;assert(std::fabs(RewindTime(&s,-.8f,false)+.7f)<.0001f);
 //seed both fresh and already-sampled sequences, preserving the next frame's advance.
 for(bool sampled:{false,true}){
  s={};s.offset=-12;
  if(sampled)ComputeScaledTime(s,.04f);
  SeedPhase(&s,.3f,12.04f);
  ComputeScaledTime(s,12.04f+s.offset);
  assert(Error(s.lastScaledTime,.3f,.6f)<.00001f);
  ComputeScaledTime(s,12.06f+s.offset);
  assert(Error(s.lastScaledTime,.324f,.6f)<.00001f);
 }
 //recorded gallop entry, with different actor clocks and a held destination on both trees
 for(unsigned hz:{30u,75u,144u})for(float trim:{.32f,.22f,.25f})for(bool sampled:{false,true}){
  JumpClock mount{41.231f},body{42.723f};
  BSAnimGroupSequence animal,seat;
  auto prepare=[&](BSAnimGroupSequence& seq,JumpClock clock){
   seq.cycleType=seq.kCycle_Clamp;seq.frequency=1;seq.endKeyTime=trim==.25f?1.6f:52.f/30;
   seq.state=seq.kState_TransDest;seq.destFrame=0;seq.endTime=clock.timePassed+.187f;
   if(sampled)NativeUpdate(seq,clock.timePassed);
  };
  prepare(animal,mount);prepare(seat,body);
  StartJump(&animal,&seat,&mount,&body,trim);
  float start=-1;
  for(unsigned frame=0;frame<=hz*1.2f;++frame){
   float elapsed=float(frame)/hz;
   NativeUpdate(animal,mount.timePassed+elapsed);NativeUpdate(seat,body.timePassed+elapsed);
   if(start<0 && elapsed>=.187f)start=elapsed;
   float expected=trim+(start<0?0:elapsed-start);
   assert(std::fabs(animal.lastScaledTime-expected)<.0001f);
   assert(std::fabs(seat.lastScaledTime-expected)<.0001f);
  }
 }
 for(unsigned state:{s.kState_EaseIn,s.kState_Animating}){
  s={};s.cycleType=s.kCycle_Clamp;s.state=state;s.offset=-41;
  ComputeScaledTime(s,.04f);
  SeedJump(&s,.22f,41.04f);NativeUpdate(s,41.06f);
  assert(std::fabs(s.lastScaledTime-.244f)<.00001f);
 }
 s={};s.state=s.kState_TransDest;s.destFrame=0;
 auto skipJump=[&](){
  auto copy=s;SeedJump(&s,.22f,41.23f);assert(std::memcmp(&s,&copy,sizeof(s))==0);
 };
 skipJump();s.cycleType=s.kCycle_Clamp;s.partnerSequence=&s;skipJump();s.partnerSequence=nullptr;
 for(float value:{-FLT_MAX,NAN,INFINITY}){s.destFrame=value;skipJump();}
 s.destFrame=-FLT_MAX;
 for(unsigned state:{s.kState_Inactive,s.kState_EaseOut,s.kState_TransSource}){s.state=state;skipJump();}
 //a long downhill sprint stayed airborne for 1.65 s after the launch
 for(unsigned hz:{30u,75u,144u}){
  BSAnimGroupSequence mount,seat;
  auto prepare=[&](BSAnimGroupSequence& seq,float clock){
   seq.cycleType=seq.kCycle_Clamp;seq.frequency=1;seq.endKeyTime=1.6f;seq.offset=.25f-clock;
   NativeUpdate(seq,clock);
  };
  prepare(mount,64);prepare(seat,66);
  for(unsigned i=1;i<=hz*1.65f;++i){
   float elapsed=float(i)/hz;
   float before=mount.lastScaledTime;
   //0x493800 tests the unscaled local clock for the end of a special idle
   assert(64+elapsed+mount.offset<mount.endKeyTime && 66+elapsed+seat.offset<seat.endKeyTime);
   NativeUpdate(mount,64+elapsed);NativeUpdate(seat,66+elapsed);
   assert(mount.lastScaledTime>before && mount.lastScaledTime<mount.endKeyTime);
   assert(std::fabs(mount.lastScaledTime-seat.lastScaledTime)<.0001f);
   float rate=JumpFlightRate(&mount,&seat,elapsed);
   if(elapsed<=1.04f)assert(rate==1 && std::fabs(mount.lastScaledTime-(.25f+elapsed))<.0001f);
   assert(rate>0 && rate<=mount.frequency+.0001f);
   mount.frequency=seat.frequency=rate;
  }
  assert(mount.lastScaledTime<1.55f);
 }
 {
  BSAnimGroupSequence mount,seat;
  mount.cycleType=mount.kCycle_Clamp;mount.endKeyTime=1.6f;mount.frequency=1;
  ComputeScaledTime(mount,1.42f);mount.lastTime=1.45f;mount.offset=-64;seat=mount;
  auto untouched=[&](float elapsed){
   auto a=mount,b=seat;
   assert(JumpFlightRate(&mount,&seat,elapsed)==1);
   assert(!std::memcmp(&mount,&a,sizeof(a)) && !std::memcmp(&seat,&b,sizeof(b)));
  };
  untouched(1);untouched(NAN);
  seat.partnerSequence=&mount;untouched(1.3f);seat=mount;
  seat.state=seat.kState_EaseOut;untouched(1.3f);seat=mount;
  seat.cycleType=seat.kCycle_Loop;untouched(1.3f);seat=mount;
  seat.lastTime=-FLT_MAX;untouched(1.3f);seat=mount;
  seat.destFrame=0;untouched(1.3f);seat=mount;
  seat.weightedLastTime=NAN;untouched(1.3f);seat=mount;
  assert(JumpFlightRate(&mount,nullptr,1.3f)==1);
  assert(JumpFlightRate(&mount,&seat,1.3f)<1);
  assert(std::fabs((mount.lastTime-mount.offset)-(1.45f+64))<.00001f);
 }
 //writing only +3c reproduces the former fake carry; +38 drives the next update.
 s={};ComputeScaledTime(s,.1f);s.lastScaledTime=.4f;ComputeScaledTime(s,.12f);
 assert(std::fabs(s.lastScaledTime-.144f)<.00001f);
 s={};ComputeScaledTime(s,.1f);float offset=s.offset,local=s.lastTime;
 assert(CarryPhase(&s,.4f) && s.offset==offset && s.lastTime==local);
 ComputeScaledTime(s,.12f);assert(std::fabs(s.lastScaledTime-.424f)<.00001f);
 s={};assert(!CarryPhase(&s,.4f));ComputeScaledTime(s,.1f);
 for(unsigned state:{s.kState_EaseIn,s.kState_TransDest,s.kState_EaseOut,s.kState_Inactive}){
  s.state=state;assert(!CarryPhase(&s,.4f));
 }
 s.state=s.kState_Animating;s.partnerSequence=&s;assert(!CarryPhase(&s,.4f));s.partnerSequence=nullptr;
 s.destFrame=0;assert(!CarryPhase(&s,.4f));s.destFrame=-FLT_MAX;
 assert(!CarryPhase(&s,NAN) && !CarryPhase(&s,-1) && !CarryPhase(&s,1));
 //without a fixed destination, retain the existing wait for both native blends.
 Rider r;BSAnimGroupSequence horse;
 s={};ComputeScaledTime(s,.1f);ComputeScaledTime(horse,.3f);
 s.state=s.kState_TransDest;UpdateGaitPhase(r,&s,&horse);assert(r.carryPending && !carries && !nextChecks);
 s.state=s.kState_Animating;horse.state=horse.kState_EaseIn;UpdateGaitPhase(r,&s,&horse);assert(r.carryPending);
 horse.state=horse.kState_Animating;UpdateGaitPhase(r,&s,&horse);
 assert(!r.carryPending && r.carryVerify && carries==1 && nextChecks==0);
 ComputeScaledTime(s,.12f);ComputeScaledTime(horse,.32f);UpdateGaitPhase(r,&s,&horse);
 assert(!r.carryVerify && carries==1 && nextChecks==1 && Error(s.lastScaledTime,horse.lastScaledTime,.6f)<.00001f);
 UpdateGaitPhase(r,&s,&horse);assert(carries==1 && nextChecks==1);
 //both slots rewind in animation::update; a continuous rider-only clock hid its bug.
 s.sequenceName=rider;s.groupID=2;s.offset=-.2f;
 float clock=.32f,pairError=0;
 for(unsigned i=0;i<3600;i++){
  clock+=1.f/60;
  if(clock+horse.offset>=horse.endKeyTime)
   NativeRewind(&horse,horse.offset-(horse.endKeyTime-horse.beginKeyTime));
  ComputeScaledTime(horse,clock+horse.offset);
  if(clock+s.offset>=s.endKeyTime)
   NativeRewind(&s,s.offset-(s.endKeyTime-s.beginKeyTime));
  ComputeScaledTime(s,clock+s.offset);
  pairError=std::fmax(pairError,Error(s.lastScaledTime,horse.lastScaledTime,.6f));
 }
 //native single-precision accumulators drift slightly; keep the pair within 3 ms over a minute.
 std::printf("60-second pair maximum phase error %.8fs\n",pairError);assert(pairError<.003f);
 //normalised carry also respects nonzero begin times and different clip lengths.
 r={};s.beginKeyTime=.1f;s.endKeyTime=.9f;horse.beginKeyTime=.2f;horse.endKeyTime=.8f;horse.lastScaledTime=.5f;
 UpdateGaitPhase(r,&s,&horse);assert(std::fabs(s.lastScaledTime-.5f)<.00001f);
 assert(tracedCarries==carries);
 unsigned playerCarries=tracedCarries;r={};r.player=false;
 UpdateGaitPhase(r,&s,&horse);assert(tracedCarries==playerCarries && !r.carryPending);
 //a fixed destination is unscaled input, even when frequency changes during blending.
 for(float rate:{.05f,.8f,1.f,1.5f,3.f})for(bool sampled:{false,true}){
  BSAnimGroupSequence blend;blend.state=blend.kState_TransDest;blend.destFrame=0;
  blend.frequency=rate;blend.beginKeyTime=.1f;blend.endKeyTime=.9f;
  if(sampled)NativeUpdate(blend,.05f);
  assert(BlendPhase(&blend,.5f));NativeUpdate(blend,.1f);
  assert(Error(blend.lastScaledTime,.5f,.8f)<.00001f && blend.state==blend.kState_TransDest);
  blend.frequency=rate*1.1f;assert(BlendPhase(&blend,.6f));
  NativeUpdate(blend,blend.endTime);
  assert(blend.state==blend.kState_Animating && blend.destFrame==-FLT_MAX);
  assert(Error(blend.lastScaledTime,.6f,.8f)<.00001f);
  NativeUpdate(blend,blend.endTime+.01f);
  assert(Error(blend.lastScaledTime,.6f+.01f*blend.frequency,.8f)<.00001f);
 }
 //replay the recorded incoming gallop: horse eases in through its loop while rider blends.
 {
  BSAnimGroupSequence blend;blend.state=blend.kState_TransDest;blend.destFrame=0;
  assert(BlendPhase(&blend,.59f));NativeUpdate(blend,.05f);
  unsigned before=eventCursorResets;
  assert(BlendPhase(&blend,.01f) && blend.lastScaledTime==.59f);
  NativeUpdate(blend,.06f);assert(eventCursorResets==before+1);
 }
 for(unsigned hz:{30u,75u,144u})for(bool align:{false,true}){
  Rider transition;BSAnimGroupSequence incoming,mount;
  incoming.state=incoming.kState_TransDest;incoming.destFrame=0;incoming.frequency=.85f;
  mount.state=mount.kState_EaseIn;mount.frequency=.85f;
  float dt=1.f/hz,last=0,correction=0;unsigned frames=0;
  for(float clock=0;clock<.3f;clock+=dt){
   mount.lastScaledTime=std::fmod(.55f+clock*.85f,.6f);
   if(clock>=.2f)mount.state=mount.kState_Animating;
   NativeUpdate(incoming,clock);
   if(transition.carryPending && incoming.state==incoming.kState_Animating){
    correction=Error(mount.lastScaledTime,incoming.lastScaledTime,.6f);
   }
   if(align || incoming.state==incoming.kState_Animating)
    UpdateGaitPhase(transition,&incoming,&mount);
   if(incoming.state==incoming.kState_TransDest && align){
    NativeUpdate(incoming,clock);
    assert(Error(incoming.lastScaledTime,mount.lastScaledTime,.6f)<.00001f);
    assert(transition.carryPending && !transition.carryVerify);
    if(frames)assert(Error(incoming.lastScaledTime-last,.85f*dt,.6f)<.00001f);
   }
   last=incoming.lastScaledTime;++frames;
  }
  assert(!transition.carryPending && !transition.carryVerify);
  assert(align?correction<=.85f*dt+.00001f:correction>.1f);
  std::printf("%u Hz gait completion correction (%s): %.6fs\n",hz,align?"aligned blend":"late carry",correction);
 }
 //foreign partners, non-fixed destinations and non-loop actions are not retimed.
 s={};s.state=s.kState_TransDest;s.destFrame=0;
 auto rejected=[&](){
  auto copy=s;assert(!BlendPhase(&s,.3f));assert(std::memcmp(&s,&copy,sizeof(s))==0);
 };
 s.partnerSequence=&s;rejected();s.partnerSequence=nullptr;
 for(unsigned cycle:{s.kCycle_Reverse,s.kCycle_Clamp}){s.cycleType=cycle;rejected();}s.cycleType=s.kCycle_Loop;
 for(unsigned state:{s.kState_Inactive,s.kState_Animating,s.kState_EaseIn,s.kState_EaseOut}){s.state=state;rejected();}s.state=s.kState_TransDest;
 for(float value:{-FLT_MAX,NAN,INFINITY}){s.destFrame=value;rejected();}s.destFrame=0;
 for(float value:{0.f,-1.f,NAN,INFINITY}){s.frequency=value;rejected();}s.frequency=1;
 assert(!BlendPhase(nullptr,.3f) && !BlendPhase(&s,NAN) && !BlendPhase(&s,-1) && !BlendPhase(&s,1));
 for(float value:{-FLT_MAX,NAN,INFINITY}){
  r={};s={};s.state=s.kState_TransDest;s.destFrame=0;horse={};
  horse.state=horse.kState_EaseIn;horse.lastScaledTime=value;
  UpdateGaitPhase(r,&s,&horse);assert(r.carryPending && s.lastTime==-FLT_MAX && s.destFrame==0);
 }
 std::printf("horse clock: reproduced %.6fs rewind error; corrected maximum %.8fs; all checks passed\n",broken,fixed);
}
'''

with TemporaryDirectory(prefix="horse-clock-") as directory:
    source = Path(directory) / "clock.cpp"
    source.write_text(fixture + production + tests)
    exe = Path(directory) / "clock"
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                    "-fno-omit-frame-pointer", str(source), "-o", str(exe)], check=True)
    for mode in ([], ["idle"], ["movement"]):
        subprocess.run([str(exe), *mode], check=True)
