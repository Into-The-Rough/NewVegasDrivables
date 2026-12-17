"""Exercise production ride evidence, pause wiring and useful-feed callback boundaries."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'drivables/HorseCommandRuntime.cpp').read_text()

def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start)+1
    depth = 1
    while depth:
        depth += (source[end] == '{')-(source[end] == '}')
        end += 1
    return source[start:end]

access = '\n'.join(line for line in (ROOT/'drivables/HorseAffinityAccess.cpp').read_text().splitlines()
                   if not line.startswith('#include'))
production = block(source, 'void UpdateHorseCommands(')+block(source, 'static bool UseHorseFeed(')
fixture = r'''
#include "drivables/HorseAffinity.h"
#include "drivables/MountNoun.h"
#include <cassert>
#include "audio/ContextActionAudio.h"
namespace Drivables::ContextActionAudio {void Play(std::uint32_t,Cue){}}
namespace ContextActionAudio=Drivables::ContextActionAudio;
#include <cmath>
#include <cstdio>
#include <functional>
using UInt32 = unsigned;
using SInt32 = int;
using UInt8 = unsigned char;
using namespace Drivables;
template<size_t N, class... A> int sprintf_s(char (&b)[N], const char* f, A... a) { return snprintf(b,N,f,a...); }
void Log(const char*, ...) {}
struct TESForm { unsigned refID = 0; bool actor = true; bool IsActor(){return actor;} } base{10}, feed{3,false}, cell{4};
struct Position {float x=0,y=0,z=0;};
std::function<void()> onRemove, onHealth, onStamina, onWait, onFollow, onStop, onIdle;
void Call(std::function<void()>& f) { auto copy=f; if(copy)copy(); }
unsigned generation=0, removals=0, restores=0, awards=0, idles=0, samples=0, cancelled=0;
int count=5;
bool removeWorks=true, restoreWorks=true, canUse=true, need=true, known=true;
bool pause=false, console=false, wheel=false;
struct Actor : TESForm {
 bool dead=false,deleted=false,disabled=false,inWater=false,isSwimming=false;
 TESForm* baseForm=&base; TESForm* parentCell=&cell;
 Position position; void* root=this; float health=20,stamina=20;
 bool GetDead(){return dead;} bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;}
 void* GetRefNiNode(){return root;}
 void DamageActorValue(unsigned,float amount,void*) { ++restores;if(restoreWorks)health+=amount;Call(onHealth); }
} horse;
using TESObjectREFR = Actor;
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct bhkCharacterController {struct {unsigned hkState=0;} chrContext;} controller;
namespace hkpCharacterState {constexpr unsigned kState_OnGround=0;}
namespace HorseGaitPolicy {constexpr unsigned kRungs=4; template<class C> void Caps(const C& c,float* out){out[0]=c.walk;} }
namespace Drivables {
struct Session {
 bool driving=true,driveActive=true;
 unsigned vehRefID=1;
 struct {bool livingMount=true,mountStamina=true;float topSpeed=800,reverseMax=300,walk=91.875f;} cfg;
 struct {unsigned phase=0;} transition;
 struct {float speed=100;} planarMotion;
 struct {float throttle=1,reverse=0;} actions;
 struct {bool livingMountSwimming=false;} mountSwimming;
 struct {bool falling=false;} livingMountFallPresentation;
 struct {float seconds=0;} mountTemperament;
 struct {bool exhausted=false;} livingMountStamina;
} s_playerSession;
TESForm* LookupForm(unsigned id){return id==1?&horse:id==3?&feed:nullptr;}
UInt8* GetCharCtrl(Actor*){return reinterpret_cast<UInt8*>(&controller);}
namespace HorseAppearance {bool IsBase(unsigned id){return id==10;}}
struct Config {bool livingMount=true;} mountProfile;
Config* ProfileForVehicle(Actor* ref){return ref&&ref->baseForm->refID==10?&mountProfile:nullptr;}
namespace MountAbility {bool Bond(const Config& c){return c.livingMount;}}
namespace HorseOwnership {
 HorseExperiencePolicy::State Experience(unsigned){auto value=HorseExperiencePolicy::Generate(1);value.speed=5;return value;}
 bool IsStabled(unsigned id){return known&&id==1;}
 unsigned ActiveHorseRefID(){return 1;}
 const char* DisplayName(Actor*){return "Horse";}
}
namespace HorseAffinity {
 Token live=0;
 Token BeginCare(unsigned,Care kind){assert(kind==Care::Feed);return ++live;}
 bool CompleteCare(unsigned,Token token,bool completed,bool restored){
  if(token!=live)return false;if(!completed)++cancelled;if(completed&&restored)++awards;return completed&&restored;
 }
 bool gameplay=false;
 void Update(float,bool active){gameplay=active;++samples;}
}
}
namespace HorseMount {
 bool jump=false,dismount=false,active=true;
 bool Active(){return active;} bool JumpActionActive(){return jump;} bool DismountClipActive(){return dismount;}
 bool PlayFeedIdle(Actor*){++idles;Call(onIdle);return true;}
 float FeedIdleSeconds(){return 5;}
}
namespace RideContinuation {
struct Token {unsigned generation;};
Token Capture(Actor*){return {generation};}
bool Current(Token t){return t.generation==generation;}
}
bool HorseCommandCanUseInventory(Actor*){return canUse;}
TESForm* HorseFeedForm(){return &feed;}
bool HorseCareMountedRidden(unsigned id){return id==horse.refID&&HorseMount::active;}
const char* HorseCareMountedBlockReason(unsigned,bool){return canUse?nullptr:"busy";}
int bags=0;
int RefItemCount(TESObjectREFR* source,TESForm*){return source==&horse?bags:count;}
void RefRemoveItem(TESObjectREFR* source,TESForm*,int){++removals;if(removeWorks)--(source==&horse?bags:count);Call(onRemove);}
float HorseCareRestingStamina(Actor*){return horse.stamina;}
bool HorseNeedsFeed(Actor*,float){return need;}
float VehicleBaseHealth(Actor*){return 100;}
float VehicleCurrentHealth(Actor*){return horse.health;}
float HorseCareFeedStamina(Actor*,float amount){if(restoreWorks)horse.stamina+=amount;Call(onStamina);return horse.stamina;}
bool HorseCareStaminaEnabled(){return true;}
void CornerMessage(const char*){}
const char* MountNounOf(const void*){return "horse";}
void ReleaseHorseWaitForInteraction(unsigned){Call(onWait);}
struct {unsigned horseRefID=1;} s_horseFollow;
struct {unsigned horseRefID=1;float remaining=0;} s_horseFeeding;
void ClearHorseFollowPackage(bool,const char*){Call(onFollow);}
void StopHorseFeeding(bool,const char*){Call(onStop);}
constexpr float kHorseFeedHealth=70,kHorseFeedStamina=35,kHorseStaminaCapacity=100,kHorseCommandUpdateSeconds=.25f;
constexpr unsigned kAVCode_Health=16;
float s_horseCommandTimer=0;
struct InterfaceManager{int currentMode=1;bool pipBoyMode=false;} ui;
namespace HorseCommandMenu{bool IsOpen(){return wheel;}}
namespace ConfigMenu{bool IsOpen(){return pause;}}
bool ConsoleIsOpen(){return console;}
unsigned HorseCareMovingHorse(){return 1;}
void UpdateHorseTemperament(unsigned){}
void UpdateHorseFeeding(float){} void UpdateWaitingHorses(float){} void UpdateFollowingHorse(){}
'''
tests = r'''
unsigned checks=0;
void Check(bool value){++checks;assert(value);}
void Fresh(){
 generation=removals=restores=awards=idles=cancelled=0;count=5;bags=0;removeWorks=restoreWorks=canUse=need=known=true;
 onRemove=onHealth=onStamina=onWait=onFollow=onStop=onIdle={};
 horse={};horse.refID=1;player={};player.refID=2;s_playerSession={};controller={};
 HorseMount::jump=HorseMount::dismount=false;HorseMount::active=true;s_horseFollow.horseRefID=s_horseFeeding.horseRefID=1;
}
int main(){
 Fresh();Check(HorseAffinity::ReadCareScene(1).horse != 0);Check(HorseAffinity::ReadRide().safe);Check(HorseAffinity::ReadRide().topSpeed > 879);
 for(unsigned failure=0;failure<17;++failure){
  Fresh();
  if(failure==0)s_playerSession.driving=false;
  if(failure==1)s_playerSession.driveActive=false;
  if(failure==2)s_playerSession.cfg.livingMount=false;
  if(failure==3)s_playerSession.transition.phase=1;
  if(failure==4)known=false;
  if(failure==5)horse.dead=true;
  if(failure==6)horse.root=nullptr;
  if(failure==7)horse.inWater=true;
  if(failure==8)horse.isSwimming=true;
  if(failure==9)controller.chrContext.hkState=2;
  if(failure==10)s_playerSession.livingMountFallPresentation.falling=true;
  if(failure==11)s_playerSession.mountTemperament.seconds=1;
  if(failure==12)s_playerSession.livingMountStamina.exhausted=true;
  if(failure==13)HorseMount::jump=true;
  if(failure==14)HorseMount::dismount=true;
  if(failure==15)player.dead=true;
  if(failure==16)player.root=nullptr;
  Check(!HorseAffinity::ReadRide().safe);
 }
 Fresh();s_playerSession.cfg.mountStamina=false;s_playerSession.livingMountStamina.exhausted=true;
 Check(HorseAffinity::ReadRide().safe);
 for(unsigned mode=0;mode<6;++mode){
  ui={};console=pause=wheel=false;
  if(mode==1)ui.currentMode=2;if(mode==2)ui.pipBoyMode=true;if(mode==3)console=true;if(mode==4)pause=true;if(mode==5)wheel=true;
  UpdateHorseCommands(.25f,&ui);Check(HorseAffinity::gameplay==(mode==0));
 }
 Fresh();Check(UseHorseFeed(&horse)&&removals==1&&awards==1&&idles==1&&horse.health==90&&horse.stamina==55);
 Fresh();bags=2;Check(UseHorseFeed(&horse,true)&&bags==1&&count==5&&awards==1);
 Fresh();canUse=false;Check(!UseHorseFeed(&horse,true)&&!removals);
 Fresh();removeWorks=false;Check(!UseHorseFeed(&horse)&&!awards&&!restores&&!idles&&cancelled==1);
 Fresh();restoreWorks=false;Check(UseHorseFeed(&horse)&&!awards&&count==4);
 Fresh();need=false;Check(!UseHorseFeed(&horse)&&!removals&&!awards);
 Fresh();onRemove=[](){Check(!UseHorseFeed(&horse));};Check(UseHorseFeed(&horse)&&removals==1&&awards==1);
 for(auto* callback:{&onRemove,&onHealth,&onStamina,&onWait,&onFollow,&onStop,&onIdle}){
  Fresh();*callback=[](){++generation;};UseHorseFeed(&horse);
  bool afterCommit=callback==&onWait||callback==&onFollow||callback==&onStop||callback==&onIdle;
  Check(awards==(afterCommit?1u:0u));
  if(!afterCommit)Check(cancelled==1);
 }
 printf("affinity wiring: %u checks passed\n",checks);
}
'''
with TemporaryDirectory(prefix='horse-affinity-wiring-') as tmp:
    cpp, exe = Path(tmp)/'wiring.cpp', Path(tmp)/'wiring'
    cpp.write_text(fixture+access+production+tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
