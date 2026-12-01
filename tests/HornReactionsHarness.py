"""Replay production horn reactions against the pre-extraction implementation."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
old = subprocess.check_output(['git', 'show', '734a6704:Drivables.cpp'], cwd=root, text=True)
a = old.index('\tnamespace HornReactions\n')
b = old.index('\n\tvoid PlayerMessage', a)
before = old[a:b].replace('namespace HornReactions', 'namespace Before', 1)
new = (root / 'drivables/HornReactions.cpp').read_text()
after = new[new.index('namespace Drivables::HornReactions'):].replace('namespace Drivables::HornReactions', 'namespace After', 1)
fixture = r'''
#include <cstdint>
#include <cassert>
#include <cmath>
#include <cstring>
#include <vector>
#include <string>
#include <cstdio>
#include <limits>
using UInt32=uint32_t;using DWORD=uint32_t;
struct Config { bool hornNpcReactions=true;float hornNpcReactionRadius=1000,hornNpcReactionCooldown=2; };
enum {kFormType_Character=1,kFormType_TESTopic=2,kKeyState_Pressed=1,kAVCode_Confidence=1,kAVCode_Aggression=2};
struct NiVector3{float x=0,y=0,z=0;};
struct Sound{UInt32 soundKey=0xFFFFFFFF;};
struct TESObjectCELL{bool interior=false;void* worldSpace=this;bool IsInterior(){return interior;}};
struct TESForm{UInt32 refID=0,typeID=kFormType_Character;};
struct TESObjectREFR:TESForm{TESObjectCELL*parentCell=nullptr;NiVector3 position;};
struct HighProcess{int processLevel=0;bool greetingFlag=false,isDoingSayTo=false,dialogHeadTrack=false,subtitle=false;Sound playedSounds[2];void*GetSubtitleItem(){return subtitle?this:nullptr;}};
struct AV{float confidence=2,aggression=1;float GetActorValue(int code){return code==kAVCode_Confidence?confidence:aggression;}};
struct Render{void*rootNode=this;};
struct Actor:TESObjectREFR{
 enum{kLifeState_Alive=0};int lifeState=0;bool isTeammate=false,isInCombat=false,isTalking=false;
 void*combatTarget=nullptr;void*talkedToActor=nullptr;float voiceTimer=0;HighProcess*baseProcess=nullptr;Render*renderState=nullptr;AV avOwner;
 bool valid=true,disabled=false,ghost=false,knocked=false,combat=false;int sit=0;
 void*GetRefNiNode(){return renderState?renderState->rootNode:nullptr;}
 bool GetDisabled(){return disabled;}bool GetIsGhost(){return ghost;}bool GetHasKnockedState(){return knocked;}
 int GetSitSleepState(){return sit;}void*GetCombatController(){return combat?this:nullptr;}
 void SpeakSoundFunction(const char*,Sound&,UInt32,UInt32,int,void*,void*,void*,bool,bool,bool,bool,bool);
};
struct PlayerCharacter:Actor{};using MobileObject=Actor;
struct ProcessManager{
 struct{MobileObject**data=nullptr;UInt32 firstFreeEntry=0,capacity=0;}objects;
 UInt32 beginOffsets[4]={},endOffsets[4]={};static ProcessManager*Get();
};
static DWORD tick=1000;static int scenario=0,created=0,destroyed=0,voices=0;
static ProcessManager manager;static Actor actors[40];static HighProcess processes[40];static Render render;
static Actor* entries[44];static TESObjectCELL cell;static TESObjectREFR origin;static PlayerCharacter player;
static std::vector<std::string> calls;static bool present=true;
static DWORD GetTickCount(){return tick;}
ProcessManager*ProcessManager::Get(){return present?&manager:nullptr;}
static void Log(const char*format,...){calls.emplace_back(format);}
struct Text{const char*m_data="voice.wav";int m_dataLen=12;};
struct DialogueResponse{Text voiceFileName,responseText;UInt32 emotionType=2,emotionValue=3;};
struct DialogueItem{
 DialogueResponse response;bool first=true;
 bool FirstResponse(){calls.emplace_back("first");return first;}
 DialogueResponse*GetCurrentResponse(){calls.emplace_back("response");return &response;}
 void Destroy(){destroyed++;calls.emplace_back("destroy");}
};
static DialogueItem item;
struct TESTopic:TESForm{
 DialogueItem*CreateDialogueItem(TESObjectREFR*speaker,PlayerCharacter*target,void*a,void*b,bool scripts){
  assert(target==&player&&!a&&!b&&!scripts);calls.push_back("create:"+std::to_string(refID)+":"+std::to_string(speaker->refID));
  if(scenario==1)return nullptr;
  created++;item={};item.first=scenario!=2;
  if(scenario==3)item.response.voiceFileName.m_data="";
  return &item;
 }
};
static TESTopic topics[6];
static TESForm*LookupForm(UInt32 id){
 calls.push_back("lookup:"+std::to_string(id));
 for(auto&t:topics)if(t.refID==id)return &t;
 return id>=100&&id<140&&actors[id-100].valid?&actors[id-100]:nullptr;
}
void Actor::SpeakSoundFunction(const char*path,Sound&sound,UInt32 emotion,UInt32 value,int length,void*a,void*b,void*c,bool e,bool d,bool q,bool lip,bool force){
 assert(path&&*path&&emotion==2&&value==3&&length==12&&!a&&!b&&!c&&e&&!d&&!q&&lip&&force);
 calls.push_back("speak:"+std::to_string(refID));
 if(scenario!=4){sound.soundKey=1;voices++;}
 if(scenario==5){actors[1].valid=false;entries[2]=nullptr;manager.objects.data=nullptr;}
}
'''
tests = r'''
struct State{std::vector<UInt32>values;std::vector<std::string>events;bool operator==(const State&o)const{return values==o.values&&events==o.events;}};
static State Capture(bool after){
 State s;s.events=calls;calls.clear();s.values={UInt32(created),UInt32(destroyed),UInt32(voices),after?After::s_rng:Before::s_rng,after?After::s_lastHornTick:Before::s_lastHornTick};
 for(unsigned i=0;i<64;i++){s.values.push_back(after?After::s_cooldowns[i].refID:Before::s_cooldowns[i].refID);s.values.push_back(after?After::s_cooldowns[i].tick:Before::s_cooldowns[i].tick);}
 assert(created==destroyed);return s;
}
static std::vector<State> Replay(bool after,unsigned seed){
 auto init=after?After::Init:Before::Init;auto reset=after?After::Reset:Before::Reset;auto horn=after?After::OnHorn:Before::OnHorn;
 tick=1000;present=true;created=destroyed=voices=0;calls.clear();cell={};origin={};player={};
 origin.parentCell=player.parentCell=&cell;
 const UInt32 ids[]={0xCB,0xD2,0xDD,0xED,0xF4,0x104};for(unsigned i=0;i<6;i++){topics[i]={};topics[i].refID=ids[i];topics[i].typeID=kFormType_TESTopic;}
 reset();init();if(after)After::s_rng=seed;else Before::s_rng=seed;
 Config cfg;std::vector<State> result;
 for(unsigned step=0;step<200;step++){
  seed=seed*1664525u+1013904223u;scenario=step%6;
  tick+=(seed&1023);if(step==100)tick=0xFFFFFF00;if(step==101)tick=20;
  created=destroyed=voices=0;present=(step%19)!=0;
  manager={};manager.objects={entries,44,44};manager.beginOffsets[0]=1;manager.endOffsets[0]=44;
  if(step%17==0)manager.endOffsets[0]=100;
  if(step%23==0)manager.beginOffsets[0]=100;
  for(unsigned i=0;i<40;i++){
   actors[i]={};processes[i]={};auto&a=actors[i];a.refID=100+i;a.parentCell=&cell;a.baseProcess=&processes[i];a.renderState=&render;
   a.position={float((i*113+step*79)%1900)-950,float(i*7),0};a.avOwner={float(i%5),float(i%4)};
   if(i%7==step%7)a.isTalking=true;if(i%11==step%11)a.isTeammate=true;
   if(i%13==step%13)processes[i].playedSounds[0].soundKey=2;
   if(i%9==step%9)a.ghost=true;
   entries[i+1]=&a;
  }
  entries[0]=&player;entries[41]=nullptr;entries[42]=&player;entries[43]=nullptr;
  cfg.hornNpcReactionRadius=step%31?1000:std::numeric_limits<float>::quiet_NaN();
  cfg.hornNpcReactionCooldown=step%5?2:0;
  horn(&origin,&player,cfg);assert(voices<=2);result.push_back(Capture(after));
  int before=voices;horn(&origin,&player,cfg);assert(voices==before);result.push_back(Capture(after));
  if(step%37==0)reset();
 }
 return result;
}
int main(){
 for(unsigned seed=1;seed<=30;seed++)assert(Replay(false,seed)==Replay(true,seed));
 After::Candidate candidates[16]={};UInt32 count=0;
 for(UInt32 i=100;i>0;i--)After::AddCandidate(candidates,count,i,float(i));
 assert(count==16);for(unsigned i=0;i<16;i++)assert(candidates[i].refID==i+1);
 After::Reset();After::StartCooldown(1,0xFFFFFF00);assert(After::CoolingDown(1,20,1000));assert(!After::CoolingDown(1,2000,1000));
 puts("horn reactions: 12000 baseline calls, state/RNG/effect order, sparse ranges, response cleanup, callback mutation, ranking and cooldown wrap passed");
}
'''
with TemporaryDirectory(prefix='horn-reactions-') as directory:
    work = Path(directory)
    cpp = work / 'test.cpp'
    cpp.write_text(fixture + before + after + tests)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']]:
        subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(work / 'test')], check=True)
        subprocess.run([str(work / 'test')], check=True)
