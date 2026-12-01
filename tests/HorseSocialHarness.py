"""Run the production social coordinator through arrival, interruption and callback cases."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
production = '\n'.join(line for line in (ROOT/'drivables/HorseSocial.cpp').read_text().splitlines()
                       if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include "drivables/HorseSocial.h"
#include "drivables/HorseJourney.h"
#include "drivables/HorsePersonality.h"
#include "drivables/HorseSocialPolicy.h"
#include "drivables/HorseOwnershipPolicy.h"
#include "drivables/HorseAffinity.h"
#include "drivables/HorseReactionClips.h"
#include "drivables/HorseVoice.h"
using UInt32 = unsigned;
struct Pos { float x=0,y=0,z=0; };
struct Cell { unsigned refID=2; void* worldSpace=this; bool interior=false; bool IsInterior(){return interior;} } cell;
struct TESForm { unsigned refID=0; bool actor=true; bool IsActor(){return actor;} } base{42};
struct Actor : TESForm {
 bool dead=false,deleted=false,disabled=false,combat=false,knocked=false,sitting=false;
 TESForm* baseForm=&base; Cell* parentCell=&cell; Pos position,rotation;
 void* root=this;
 bool GetDead(){return dead;} bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;}
 bool IsInCombat(bool){return combat;} bool GetHasKnockedState(){return knocked;} bool GetSitSleepState(){return sitting;}
 void* GetRefNiNode(){return root;}
} horse;
struct PlayerCharacter : Actor { bool pcInCombat=false; static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
HorseOwnershipPolicy::State saved;
bool present=true,owned=true,grounded=true,still=true,idle=true,pet=false,crap=false,reaction=false,quiet=true,sight=true,voice=true;
bool mounting=false,dismounting=false;
unsigned active=1,ridden=0,starts=0,stops=0,vocals=0,rays=0,voiceAttempts=0;
float phase=0;
bool playing=false;
Drivables::HorseReactionAnimation::Clip clip=Drivables::HorseReactionAnimation::Count;
Drivables::HorseVoice::Priority priority=Drivables::HorseVoice::Recovery;
std::function<void()> onStart,onStop,onVoice,onSight;
void Call(std::function<void()>& fn){auto copy=fn; fn={}; if(copy)copy();}
template<class T> T ThisCall(unsigned address,Actor* actor,bool force,PlayerCharacter* target,bool high,std::nullptr_t,bool skipFov){
 assert(address==0x88B880 && actor==&horse && target==&player && force && !high && skipFov);
 ++rays; Call(onSight); return sight;
}
void Log(const char*,...){}
namespace HorseMount {
 bool Active(){return ridden||mounting||dismounting;}bool DismountClipActive(){return dismounting;}
 struct Ride {unsigned rider=0; bool safe=false,still=false;};
 Ride ReactionState(unsigned){return {ridden,grounded,::still};}
 bool CanCrap(Actor*){return idle && grounded;}
}
namespace Drivables {
 struct Config {bool horseSocialInteractions=true,horseGreetings=true;} s_cfgGlobal;
 TESForm* LookupForm(unsigned id){return id==1 && present ? &horse : nullptr;}
 bool HorsePettingActive(unsigned){return pet;}
 bool HorseCareDriving(){return ridden!=0;}bool HorseCareMounting(){return mounting;}
 unsigned GetPlayerVehicle(){return ridden;}
 bool VehicleBusy(unsigned){return ridden!=0;}
 namespace HorseAppearance {bool IsBase(unsigned id){return id==42;}}
 namespace HorseCrap {bool Busy(unsigned){return crap;}}
 namespace HorseReactions {bool Busy(unsigned){return reaction;} bool SocialReady(unsigned){return quiet;}}
 namespace HorseAffinity {
 View Get(unsigned id){auto* e=saved.Find(id);return e?View{true,saved.Clock()<e->affinity.waryUntil,
 e->experience.bond,e->affinity.stage,0,e->affinity.socialAt>saved.Clock()?e->affinity.socialAt-saved.Clock():0}:View{};}
 }
 namespace HorseOwnership {
 HorseExperiencePolicy::State Experience(unsigned id){auto*e=saved.Find(id);return e?e->experience:HorseExperiencePolicy::State{};}
 unsigned ActiveHorseRefID(){return active;} bool IsOwned(Actor*){return owned;}
 bool ReserveSocial(unsigned id,HorseAffinityPolicy::Clock length){return saved.ReserveSocial(id,length);}
 }
 namespace HorseVoice {
 bool Play(unsigned id,const char*,float,Priority p,float){assert(id==1);++voiceAttempts;priority=p;if(voice)++vocals;Call(onVoice);return voice;}
 }
 namespace HorseReactionAnimation {
 bool Start(unsigned id,Clip c){assert(id==1);if(playing)return false;playing=true;clip=c;phase=0;++starts;Call(onStart);return true;}
 bool Playing(unsigned id,Clip c){return id==1 && playing && clip==c;}
 float Progress(unsigned,Lane){return playing?phase:-1;}
 void StopClip(unsigned id,Clip c,float){if(Playing(id,c)){playing=false;++stops;Call(onStop);}}
 }
}
'''
tests = r'''
using namespace Drivables;
using namespace Drivables::HorseSocial;
using namespace Drivables::HorseReactionAnimation;
unsigned checks=0;
#define Check(value) do { ++checks; if (!(value)) { fprintf(stderr,"check %u: %s\n",checks,#value); abort(); } } while (0)
void Fresh(unsigned bond=6300){
 onStart=onStop=onVoice=onSight={};HorseSocial::Reset();
 horse={};horse.refID=1;player={};player.refID=20;player.position={-100,150,0};
 present=owned=grounded=still=idle=quiet=sight=voice=true;pet=crap=reaction=false;
 mounting=dismounting=false;active=1;ridden=starts=stops=vocals=rays=voiceAttempts=0;playing=false;phase=0;
 saved.Clear();saved.RegisterStable(1,0,HorseOwnershipPolicy::kOwned);
 auto experience=HorseExperiencePolicy::Generate(1);experience.bond=bond;saved.SetExperience(1,experience);
 s_cfgGlobal={};
}
void Tick(float seconds,bool gameplay=true){
 for(unsigned i=0;i<unsigned(seconds*20+.5f);++i){
  if(gameplay){saved.AdvanceClock(50000);if(playing){phase+=.05f;if(phase>=HorseReactionClips::Get(clip)->nominalDuration)playing=false;}}
  Update(.05f,gameplay);
 }
}
void Away(float seconds=11){player.position={-100,1400,0};Tick(seconds);}
void Near(){player.position={-100,150,0};Tick(1);}
void Ride(float seconds=31){
 ridden=1;HorseAffinityTravel::Sample sample;
 sample.horse=1;sample.cell=cell.refID;sample.root=reinterpret_cast<std::uintptr_t>(horse.root);
 sample.safe=sample.intent=true;sample.speed=100;sample.walkCap=100;sample.topSpeed=600;
 for(unsigned n=0;n<unsigned(seconds*20);++n){
  horse.position.x+=5;player.position=horse.position;sample.x=horse.position.x;
  HorseJourney::Travel(sample,50000);Tick(.05f);
 }
 ridden=0;player.position={horse.position.x-130,horse.position.y-.0005f,horse.position.z+20};
}
int main(){
 Fresh();Tick(2);Check(starts==0 && vocals==0 && rays==0);Away(11);Near();
 Check(starts==1 && clip==ReturnLeft && vocals==0);
 Check(saved.Find(1)->experience.bond==6300 && HorseAffinity::Get(1).socialRemaining>0);
 Tick(8);Check(starts==1 && vocals==0);Away(31);Near();
 Check(starts==2 && vocals==1 && priority==HorseVoice::Greeting);
 Tick(10);Check(vocals==1 && starts==2);Away(31);Near();Check(starts==2 && vocals==1);
 Fresh(0);Away();Near();Check(starts==1 && clip==AttendLeft && vocals==0);
 Fresh();player.position={100,600,0};Tick(11);player.position={100,150,0};Tick(1);
 Check(starts==1 && clip==ReturnRight);
 player.position={-100,150,0};Tick(.2f);Check(clip==ReturnRight);
 Fresh();Tick(1);Away(31);player.position={-100,150,0};Tick(.35f);
 Check(starts==1 && vocals==0);Tick(.7f);Check(vocals==1);
 Fresh(2499);Tick(1);Away(31);Near();Tick(4);Check(starts==0 && vocals==0);
 for(unsigned fault=0;fault<12;++fault){
  Fresh();Tick(1);Away(31);
  if(fault==0)owned=false;if(fault==1)grounded=false;if(fault==2)still=false;
  if(fault==3)idle=false;if(fault==4)pet=true;if(fault==5)crap=true;
  if(fault==6)reaction=true;if(fault==7)quiet=false;if(fault==8)sight=false;
  if(fault==9)player.pcInCombat=true;if(fault==10)horse.combat=true;
  if(fault==11)s_cfgGlobal.horseSocialInteractions=false;
  Near();Check(starts==0 && vocals==0);
  owned=grounded=still=idle=quiet=sight=true;pet=crap=reaction=false;
  player.pcInCombat=horse.combat=false;s_cfgGlobal.horseSocialInteractions=true;
  Tick(4);Check(starts==0 && vocals==0);
 }
 Fresh();Away();Near();Check(playing);reaction=true;Tick(.05f);Check(!playing && stops==1);
 Fresh();Away();Near();Check(playing);ridden=1;Tick(.05f);Check(!playing);
 Fresh();Away();Near();Check(playing);horse.root=nullptr;Tick(.05f);Check(!playing);
 Fresh();Away();Near();active=2;Tick(.05f);Check(!playing);
 Fresh();Away();Near();auto clock=saved.Clock();auto elapsed=s_active.elapsed;
 Tick(10,false);Check(saved.Clock()==clock && s_active.elapsed==elapsed);
 for(unsigned callback=0;callback<5;++callback){
  Fresh();Away();
  if(callback==0)onStart=[]{HorseSocial::Reset();};
  if(callback==1)onStart=[]{horse.root=nullptr;};
  if(callback==2)onSight=[]{HorseSocial::Reset();};
  if(callback==3)onSight=[]{present=false;};
  if(callback==4)onStart=[]{active=2;};
  Near();Check(!playing && !s_active.id && !vocals);
 }
 Fresh();still=false;Whistle(1);Check(vocals==1 && starts==1 && clip==WhistleEars && priority==HorseVoice::Friendly);
 Tick(.5f);Check(playing && vocals==1);Tick(4);Check(!playing && vocals==1);
 Fresh();s_cfgGlobal.horseSocialInteractions=false;Whistle(1);Check(vocals==1);
 Fresh();voice=false;Whistle(1);Check(voiceAttempts==1 && vocals==0);
 Fresh();onVoice=[]{HorseSocial::Reset();};Whistle(1);Check(vocals==1 && starts==0 && !s_active.id);
 Fresh();onVoice=[]{present=false;};Whistle(1);Check(starts==0);
 Fresh();Away();Whistle(1);Tick(20);Near();Tick(4);Check(vocals==1 && starts==1);
 Fresh();Tick(1);Away(31);player.position={-100,150,0};onVoice=[]{HorseSocial::Reset();};Tick(2);
 Check(vocals==1 && !s_active.id && !playing);
 Fresh();Away();Near();onStop=[]{HorseSocial::Reset();};reaction=true;Tick(.05f);Check(!s_active.id && !playing);
 Fresh();Away();Near();phase=0;for(unsigned i=0;i<110;++i)Update(.05f,true);Check(!playing && stops==1);
 Fresh();Tick(1);Away(31);player.position={-100,150,0};Tick(.35f);
 s_cfgGlobal.horseGreetings=false;Tick(.1f);Check(!playing && vocals==0);
 Fresh();Ride();Check(HorseJourney::Pending(1));Tick(2.1f);
 Check(starts==1&&vocals==0&&s_active.afterRide&&playing);
 Tick(.4f);Check(playing);Tick(6);Check(starts==1&&!HorseJourney::Pending(1));
 Fresh();Ride(29);Tick(4);Check(starts==0);
 Fresh(999);Ride();Tick(4);Check(starts==0&&!HorseJourney::Pending(1));
 Fresh();Ride();player.position.y-=20;Tick(2.1f);Check(starts==1&&playing);
 Fresh();Ride();
 for(unsigned n=0;n<30;++n){player.position.x+=3;Tick(.1f);}
 Check(starts==0);Tick(2);Check(starts==1);
 Fresh();Ride();pet=true;Tick(.5f);pet=false;Tick(4);Check(starts==0);
 Fresh();Ride();player.position.x+=1000;Tick(.5f);player.position.x-=1000;Tick(4);Check(starts==0);
 Fresh();Ride();Tick(.5f);Tick(10,false);Tick(4);Check(starts==0);
 Fresh();Ride();sight=false;Tick(4);Check(starts==0);sight=true;Tick(2);Check(starts==0);
 Fresh();Ride();sight=false;Tick(9);sight=true;Tick(3);Check(starts==0);
 Fresh();Ride();onStart=[]{player.position.y-=500;};Tick(3);Check(!playing);
 for(unsigned change=0;change<4;++change){
  Fresh();Away();
  onSight=[change]{if(change==0)horse.position.x+=200;
   else if(change==1)player.position.y=-500;
   else if(change==2)cell.worldSpace=nullptr;
   else cell.refID++;};
  Near();Check(!playing);cell={};
 }
 Fresh();Away();onSight=[]{active=2;};Near();
 Check(!playing&&HorseAffinity::Get(1).socialRemaining==0);
 std::printf("horse social runtime: %u checks passed\n",checks);
}
'''
with TemporaryDirectory(prefix='horse-social-') as temp:
    source = Path(temp)/'test.cpp'
    journey = "\n".join(line for line in (ROOT/"drivables/HorseJourney.cpp").read_text().splitlines() if not line.startswith("#include"))
    source.write_text(fixture+journey+production+tests)
    exe = source.with_suffix('')
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined',
                    '-I',str(ROOT),str(source),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
