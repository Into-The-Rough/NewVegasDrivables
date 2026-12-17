"""exercise production pet eligibility and native holster sequencing offline."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HorsePetting.cpp").read_text()
header = (root / "nvse/GameProcess.h").read_text()


def block(text, name):
    start = text.index(name)
    brace = text.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


state = '#include "drivables/HorseAffinity.h"\nnamespace HorseAffinity = Drivables::HorseAffinity;\n' + block(source, "struct HorsePettingState") + ";\n"
reason = block(source, "const char* HorsePettingReason(Actor* horse)")
holster = block(source, "static bool UpdateHorsePetHolster(PlayerCharacter* player, float dt)")
update = block(source, "void UpdateHorsePetting(float dt, InterfaceManager* ui)")
update = update[:update.index('\t\tif (!player->IsThirdPerson())')] + "++strokes;\n}\n"
actions = block(header, "enum AnimAction") + ";\n"

fixture = r'''
#include <cassert>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "drivables/HorsePetApproach.h"
#include "drivables/HorseAffinity.h"
#include "drivables/HorseCoat.h"
#include "drivables/MountNoun.h"
namespace HorseAffinity = Drivables::HorseAffinity;
namespace MountNoun = Drivables::MountNoun;
const char* MountNounOf(const void*){return "horse";}
namespace HorseCoat = Drivables::HorseCoat;
using UInt32 = unsigned int;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3 PS() const { return *this; }
 NiVector3 operator-(NiVector3 b) const { return {x-b.x,y-b.y,z-b.z}; }
};
struct BaseProcess {
 bool drawn=false,wants=false;
 int action=kAnimAction_None;
 bool IsWeaponOut(){return drawn;}
 bool GetWantsWeaponOut(){return wants;}
 int GetCurrentAction(){return action;}
} process;
struct AnimData { bool busy=false; } animation;
namespace IdleHandover { bool Busy(AnimData* data){return data&&data->busy;} }
struct RootNode {struct {float scale=1;} m_transformWorld;};
struct Actor {
 RootNode root;
 UInt32 refID=42;
 NiVector3 position,rotation;
 BaseProcess* baseProcess=&process;
 void* parentCell=(void*)1;
 bool dead=false,combat=false,deleted=false,loaded=true;
 bool IsDeleted(){return deleted;}
 bool GetDead(){return dead;}
 bool IsInCombat(bool){return combat;}
 bool GetSitSleepState(){return false;}
 bool GetHasKnockedState(){return false;}
 RootNode* GetRefNiNode(){return loaded?&root:nullptr;}
} horse;
struct PlayerCharacter : Actor {

 AnimData* GetAnimData(){return &animation;}
 bool third=true,pcInCombat=false;
 static PlayerCharacter* GetSingleton();
 bool IsThirdPerson(){return third;}
 void SetWantsWeaponOut(bool value);
} player;
bool available=true,acceptRequest=true,reenter=false,paused=false;
PlayerCharacter* PlayerCharacter::GetSingleton(){return available?&player:nullptr;}
struct InterfaceManager {int currentMode=1;} ui;
bool s_petIdleStopping=false,s_petStarting=false,s_petFinishing=false,s_driving=false,s_mountPhase=false;
std::atomic<float> s_petStepBudget{-1};
bool HorseCareDriving(){return s_driving;}
bool HorseCareMounting(){return s_mountPhase;}
unsigned requests=0,stops=0,approaches=0,strokes=0;
const char* stoppedReason="";
bool HorseCommandCanUseInventory(Actor* a){return a&&!a->dead;}
bool ActorInWater(Actor*){return false;}
float HorseWhistleDistance(Actor*,Actor*){return 100;}
Actor* ResolveWhistleHorse(UInt32){return &horse;}
bool AnySessionDriving(UInt32){return false;}
bool ConsoleIsOpen(){return paused;}
namespace ConfigMenu {bool IsOpen(){return false;}}
namespace HorseReciprocalCare {
 void Update(float){}
 bool Busy(){return false;}
}
namespace LivingMount {float WrapAngle(float a){return a;}}
void Log(const char*,...){}
void CornerMessage(const char*){}
void UpdateHorsePetApproach(PlayerCharacter*,Actor*,float){++approaches;}
'''

support = r'''
HorsePettingState s_horsePetting;
void StopHorsePetting(bool completed,const char* why){
 assert(!completed);++stops;stoppedReason=why;s_horsePetting={};
}
void PlayerCharacter::SetWantsWeaponOut(bool value){
 assert(!value);++requests;
 if(acceptRequest)baseProcess->wants=false;
 if(reenter){StopHorsePetting(false,"reentry");available=false;baseProcess=nullptr;}
}
void Reset(bool drawn=true){
 process={};process.drawn=process.wants=drawn;
 player={};horse={};ui={};s_horsePetting={};
 s_horsePetting.horseRefID=horse.refID;s_horsePetting.inputGate.sampled=true;
 available=acceptRequest=true;reenter=paused=false;
 s_petIdleStopping=s_driving=s_mountPhase=false;
 requests=stops=approaches=strokes=0;stoppedReason="";
}
'''

tests = r'''
void Step(float dt=.1f){UpdateHorsePetting(dt,&ui);}
int main(){
 Reset();s_horsePetting={};
 assert(HorsePettingReason(&horse)==nullptr);
 animation.busy=true;assert(HorsePettingReason(&horse)!=nullptr);
 animation.busy=false;assert(HorsePettingReason(&horse)==nullptr);
 for(float height:{7.790f,22.833f,4.034f,-5.313f,-4.290f,5.546f,-40.f,40.f}){
  player.position.z=height;assert(HorsePettingReason(&horse)==nullptr);
 }
 player.pcInCombat=true;assert(HorsePettingReason(&horse)!=nullptr);
 Reset();Step();assert(requests==1&&!approaches&&process.drawn&&!process.wants);
 for(int i=0;i<10;++i)Step();
 assert(requests==1&&!stops&&!approaches);
 process.drawn=false;process.action=kAnimAction_Unequip_Weapon;Step();
 assert(!approaches&&!s_horsePetting.walk);
 process.action=kAnimAction_None;Step();assert(approaches==1&&!s_horsePetting.holstering);
 Step();assert(approaches==2&&requests==1);
 process.drawn=process.wants=true;Step();
 assert(stops==1&&requests==1&&!std::strcmp(stoppedReason,"weapon-drawn"));
 Reset(false);Step();assert(!requests&&approaches==1);
 for(auto action:{kAnimAction_Equip_Weapon,kAnimAction_Unequip_Weapon,kAnimAction_Reload,
     kAnimAction_ReloadLoopStart,kAnimAction_ReloadLoopEnd,kAnimAction_ReloadLoop}){
  Reset(false);process.action=action;Step();assert(!requests&&!approaches);
  process.action=kAnimAction_None;Step();assert(approaches==1);
 }
 Reset();process.drawn=false;Step();assert(requests==1&&!approaches);
 Step();assert(approaches==1);
 Reset();process.wants=false;Step();assert(requests==1&&!approaches);
 process.drawn=false;Step();assert(approaches==1);
 Reset();s_horsePetting.inputGate.sampled=false;Step();assert(!requests&&!approaches);
 s_horsePetting.inputGate.sampled=true;player.third=false;Step();assert(!requests);
 player.third=true;Step();assert(requests==1);
 Reset();ui.currentMode=0;Step(10);assert(!requests&&s_horsePetting.holsterSeconds==0);
 ui.currentMode=1;s_horsePetting.inputGate.sampled=true;Step();assert(requests==1);
 paused=true;Step(10);assert(!stops&&s_horsePetting.holsterSeconds<1);
 Reset();acceptRequest=false;
 for(int i=0;i<60;++i)Step();
 assert(requests==1&&stops==1&&!approaches&&!std::strcmp(stoppedReason,"holster-timeout"));
 Reset();s_horsePetting.cancelControl=7;Step();assert(!requests&&stops==1);
 Reset();Step();player.pcInCombat=true;Step();assert(requests==1&&stops==1&&!approaches);
 Reset();Step();horse.loaded=false;Step();assert(stops==1&&!approaches);
 Reset();Step();process.drawn=false;s_horsePetting.approaching=false;Step();
 assert(strokes==1&&!approaches);
 Reset();reenter=true;Step();assert(requests==1&&stops==1&&!approaches&&!available);
 puts("horse pet native holster, completion, cancellation, pause and reentry contracts passed");
}
'''

with TemporaryDirectory(prefix="horse-pet-holster-") as tmp:
    cpp, exe = Path(tmp) / "holster.cpp", Path(tmp) / "holster"
    cpp.write_text(actions + fixture + state + support + reason + holster + update + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-fsanitize=undefined", "-I", str(root),
                    str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
