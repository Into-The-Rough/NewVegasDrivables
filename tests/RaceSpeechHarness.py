"""Exercise the production speech gate with inert engine adapters; never starts FNV."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/Racing.cpp').read_text()
def extract(name):
    a=source.index(name); b=source.index('{',a); depth=1
    for end in range(b+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth: return source[a:end+1]
    raise AssertionError(name)
fixture=r'''
#include "dynamics/RaceFinish.h"
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <functional>
using namespace RaceCore;
using UInt32=std::uint32_t;
constexpr unsigned kEntrants=kRacers;
constexpr unsigned kFormType_TESTopic=70;
struct Sound {UInt32 soundKey=0xFFFFFFFF;};
struct TESForm {UInt32 refID=0,typeID=0;};
struct TESObjectREFR;
struct DialogueItem;
struct TESTopic:TESForm {DialogueItem* CreateDialogueItem(TESObjectREFR*,TESObjectREFR*,TESTopic*,void*,bool);};
struct TESIdleForm {};
struct PlayerCharacter;
unsigned calls=0;bool talking=false,invalidate=false,eligible=true;
unsigned selections=0,allocated=0,destroyed=0,results=0;
bool responseExists=true,pathExists=true,playerExists=true;
unsigned pathLength=0;
std::function<void()> onSelection,onResult,onSpeak;
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;Point p;bool actor=true,deleted=false;
 bool IsActor(){return actor;}
};
struct Actor:TESObjectREFR {
 void* baseProcess=(void*)1;bool dead=false,node=true;
 bool GetDead(){return dead;}
 void* GetRefNiNode(){return node?(void*)1:nullptr;}
 float SpeakSoundFunction(const char*,Sound&,unsigned,unsigned,int,TESIdleForm*,TESIdleForm*,TESObjectREFR*,bool,bool,bool,bool,bool);
};
struct PlayerCharacter:Actor {static PlayerCharacter* GetSingleton();};
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return playerExists?&player:nullptr;}
Actor actor;
TESForm base;TESTopic topic;
UInt32 received=0,contact=0;
float Actor::SpeakSoundFunction(const char* path,Sound& sound,unsigned emotion,unsigned intensity,int length,TESIdleForm* speakerIdle,TESIdleForm* listenerIdle,TESObjectREFR* listener,bool setEmotion,bool twoD,bool queue,bool lips,bool forceIdle) {
 assert(!speakerIdle && !listenerIdle && !listener && setEmotion && !twoD && !queue && lips && !forceIdle);
 assert(emotion==2 && intensity==75 && length==4 && allocated==destroyed);
 assert(!std::strcmp(path,"Sound\\Voice\\pain.ogg"));
 ++calls;sound.soundKey=17;talking=true;
 if(invalidate){deleted=true;baseForm=nullptr;}
 if(onSpeak)onSpeak();
 return .75f;
}
struct String {const char* m_data=nullptr;unsigned m_dataLen=0;};
struct DialogueResponse {String voiceFileName,responseText;unsigned emotionType=2;int emotionValue=75;};
struct DialogueItem {
 TESForm info;TESForm* currentTopicInfo=&info;DialogueResponse response;
 char path[32]="Sound\\Voice\\pain.ogg";
 DialogueItem(){++allocated;info.refID=42;response.voiceFileName={pathExists?path:nullptr,pathLength?pathLength:unsigned(std::strlen(path))};response.responseText={"Oof!",4};}
 bool FirstResponse(){return responseExists;}
 DialogueResponse* GetCurrentResponse(){return responseExists?&response:nullptr;}
 void RunResult(unsigned end){assert(!end);++results;if(onResult)onResult();}
 void Destroy(){++destroyed;delete this;}
};
DialogueItem* TESTopic::CreateDialogueItem(TESObjectREFR* speaker,TESObjectREFR* target,TESTopic* extra,void* items,bool run){
 assert(speaker==&actor && target==&player && !extra && !items && run);++selections;received=refID;
 if(!eligible)return nullptr;
 auto* item=new DialogueItem;if(onSelection)onSelection();return item;
}
TESObjectREFR* Ref(UInt32 id){return id==actor.refID&&!actor.deleted?&actor:nullptr;}
TESForm* LookupForm(UInt32 id){topic.refID=id;return &topic;}
Point Position(TESObjectREFR* ref){assert(!ref->deleted);return ref->p;}
template<class R> R ThisCall(UInt32 address,Actor* speaker){assert(address==0x8A67F0 && speaker==&actor);return talking;}
template<class... A>void Log(const char*,A...){}
UInt32 HkRecentPlayerContact(){return contact;}
struct Racer {
 UInt32 vehicle=0,driver=0,driverBase=0;
 Car car;Progress progress;RaceFinish::Pass pass;
 float speechAfter=0;bool mounted=true,remote=false,returning=false;
};
Racer s_racers[kEntrants];Track s_track;
unsigned s_entrants=8;
float s_time=10,s_speechPoll=0,s_speechAfter=0;
UInt32 s_speechVehicle=0,s_speechTopic=0;
unsigned s_kickGeneration=0;
std::uint32_t s_rng=8;
enum {Running,Results};unsigned s_phase=Running;
'''
tests=r'''
void Reset(){
 calls=received=contact=0;talking=invalidate=false;eligible=true;
 assert(allocated==destroyed);selections=allocated=destroyed=results=0;
 responseExists=pathExists=playerExists=true;pathLength=0;onSelection={};onResult={};onSpeak={};++s_kickGeneration;
 s_time=10;s_speechPoll=s_speechAfter=0;s_speechVehicle=s_speechTopic=0;s_phase=Running;
 actor=Actor{};actor.refID=101;actor.baseForm=&base;base.refID=201;topic.typeID=kFormType_TESTopic;player.p={};
 s_track.length=20000;s_track.gateCount=4;
 for(unsigned i=0;i<4;++i)s_track.gates[i].distance=i*5000;
 for(unsigned i=0;i<kEntrants;++i){
  auto& r=s_racers[i];r=Racer{};r.vehicle=300+i;r.driver=101;r.driverBase=201;
  r.car.present=true;r.car.speed=20;r.car.p.x=i*3000.0f;
  r.progress.started=true;r.progress.next=1;r.progress.distance=1000;
 }
 s_racers[1].car.p.x=500;
}
void Queue(){s_speechVehicle=301;s_speechTopic=0;}
int main(){
 Reset();Queue();DispatchSpeech();assert(calls==1&&received==0xDD&&!s_speechVehicle);
 DispatchSpeech();assert(calls==1);
 Reset();Queue();talking=true;DispatchSpeech();assert(!calls);
 Reset();Queue();actor.dead=true;DispatchSpeech();assert(!calls);
 Reset();Queue();actor.node=false;DispatchSpeech();assert(!calls);
 Reset();Queue();actor.baseProcess=nullptr;DispatchSpeech();assert(!calls);
 Reset();Queue();base.refID=202;DispatchSpeech();assert(!calls);
 Reset();Queue();actor.actor=false;DispatchSpeech();assert(!calls);
 Reset();Queue();actor.deleted=true;DispatchSpeech();assert(!calls);
 Reset();Queue();actor.p.x=3000;DispatchSpeech();assert(!calls);
 Reset();Queue();topic.typeID=1;DispatchSpeech();assert(!calls);
 Reset();Queue();s_speechTopic=100;DispatchSpeech();assert(!calls);
 Reset();Queue();s_phase=Results;DispatchSpeech();assert(!calls);
 Reset();Queue();invalidate=true;DispatchSpeech();assert(calls==1 && actor.deleted);
 Reset();Queue();eligible=false;DispatchSpeech();assert(!calls && selections==1 && received==0xDD);
 for(unsigned stage=0;stage<2;++stage)for(unsigned mode=0;mode<11;++mode){
  Reset();Queue();
  auto mutation=[mode](){
   switch(mode){
    case 0:++s_kickGeneration;break;case 1:s_phase=Results;break;
    case 2:actor.deleted=true;break;case 3:actor.baseForm=nullptr;break;
    case 4:s_racers[1].vehicle=999;break;case 5:s_racers[1].driver=999;break;
    case 6:actor.dead=true;break;case 7:actor.node=false;break;case 8:talking=true;break;
    case 9:s_entrants=1;break;case 10:playerExists=false;break;
   }
  };
  if(stage)onResult=mutation;else onSelection=mutation;
  DispatchSpeech();assert(!calls && selections==1 && allocated==1 && destroyed==1);
  s_entrants=kEntrants;
 }
 for(unsigned mode=0;mode<7;++mode){
  Reset();Queue();
  if(mode==0)responseExists=false;if(mode==1)pathExists=false;if(mode==2)pathLength=512;
  if(mode==3)s_racers[1].remote=true;if(mode==4)s_racers[1].returning=true;
  if(mode==5)s_racers[1].progress.dnf=true;if(mode==6)s_racers[1].progress.finished=true;
  DispatchSpeech();assert(!calls && allocated==destroyed);
 }
 Reset();Queue();onSpeak=[](){++s_kickGeneration;s_phase=Results;actor.deleted=true;};DispatchSpeech();assert(calls==1 && allocated==destroyed);
 Reset();s_racers[1].mounted=false;SpeakRaceTopic(1,kSpeechHit);assert(calls==1 && received==0xDD);
 Reset();Queue();s_speechTopic=kSpeechPassed;SpeakRaceTopic(1,kSpeechHit);DispatchSpeech();assert(calls==1 && received==0xDD && !s_speechVehicle);
 Reset();SpeakRaceTopic(0,kSpeechHit);SpeakRaceTopic(kEntrants,kSpeechHit);assert(!calls && !selections);
 Reset();UpdateSpeech(.1f);assert(!s_speechVehicle);
 contact=301;UpdateSpeech(.1f);assert(s_speechVehicle==301);DispatchSpeech();assert(calls==1);
 for(unsigned i=0;i<30;++i){s_time+=.1f;UpdateSpeech(.1f);DispatchSpeech();}assert(calls==1);
 Reset();s_racers[0].progress.distance=500;UpdateSpeech(.1f);assert(!s_speechVehicle);
 s_racers[0].progress.distance=1500;UpdateSpeech(.1f);assert(s_speechVehicle==301&&s_speechTopic==2);
 DispatchSpeech();assert(calls==1&&received==0xF7);
 Reset();contact=301;s_racers[1].remote=true;UpdateSpeech(.1f);assert(!s_speechVehicle);
 Reset();contact=301;s_racers[0].progress.finished=true;UpdateSpeech(.1f);assert(!s_speechVehicle);
 puts("PASS native topic selection and actor speech without riding-idle interruption, owned response cleanup, selection/result/playback callback invalidation, remounting speakers, missing voices, contacts and overtakes");
}
'''
with TemporaryDirectory(prefix='race-speech-') as tmp:
    cpp=Path(tmp)/'speech.cpp';exe=Path(tmp)/'speech'
    topics=re.search(r'enum SpeechTopic \{[^}]+\};',source).group()
    cpp.write_text(fixture+topics+extract('static void UpdateSpeech(')+extract('static void SpeakRaceTopic(unsigned index, unsigned topicIndex)\n\t{')+extract('static void DispatchSpeech(')+tests)
    subprocess.run(['g++','-std=c++17','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
