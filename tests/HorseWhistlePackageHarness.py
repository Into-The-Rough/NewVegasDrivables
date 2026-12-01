"""Compare production whistle package ownership and scheduling before/after extraction."""
from pathlib import Path
import subprocess
import re
import tempfile

root = Path(__file__).resolve().parents[1]
baseline = subprocess.check_output(['git', 'show', 'd6c63f31:Drivables.cpp'], cwd=root, text=True)
current = (root / 'drivables/HorseWhistle.cpp').read_text()

def block(text, marker):
    start = text.index(marker)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>
#include "drivables/RideControlsPolicy.h"
using UInt32=unsigned;
struct TESPackage { unsigned refID=91,type=0x27; } own,foreign;
using BackUpPackage=TESPackage;
struct Cell { bool interior=false; bool IsInterior(){return interior;} } cell;
struct Process {
 unsigned processLevel=0; TESPackage* package=nullptr;
 TESPackage* GetInterruptPackage(){return package;}
 void StopInterruptPackage();
} process,replacement;
struct Actor {
 unsigned refID=42; Process* baseProcess=&process;
 Cell* parentCell=&cell; bool dead=false,deleted=false,loaded=true,combat=false,tethered=false;
 bool GetDead(){return dead;} bool IsDeleted(){return deleted;}
 bool IsInCombat(bool){return combat;} void* GetRefNiNode(){return loaded?this:nullptr;}
 BackUpPackage* AddBackUpPackage(Actor*,void*,unsigned);
} horse;
struct PlayerCharacter:Actor { static PlayerCharacter* GetSingleton(); } player;
struct InterfaceManager { int currentMode=1; } ui;
constexpr float kHorseWhistleTimeout=30,kHorseWhistleLoadTimeout=3,kHorseWhistleArriveDistance=192;
constexpr unsigned kPackageFlag_AllowSwimming=1u<<18,kPackageFlag_AllowFalls=1u<<19,
 kPackageFlag_ContinueDuringCombat=1u<<26,kPackageFlag_AlwaysRun=1u<<13,kCreatureSound_Auxiliary1=7;
bool available=true,playerAvailable=true,sameSpace=true,hostile=false,held=false;
bool console=false,menu=false,s_driving=false,s_mountPhase=false,care=false,careMounts=false,ridden=false;
bool s_horseWhistleKeyDown=false,s_whistleIdleStopping=false;
unsigned s_whistleRequest=0;
namespace RideContinuation { struct Token {}; Token Capture(){return {};} bool Current(const Token&){return true;} }
struct {unsigned horseRefID=0;} s_horseWhistleGesture;
struct {unsigned keyHorseWhistle=35;} s_cfgGlobal;
int createMode=0,stops=0,creates=0,answers=0,starts=0,gestureUpdates=0,careCalls=0;
float distance=1000;
std::vector<unsigned> events;
PlayerCharacter* PlayerCharacter::GetSingleton(){return playerAvailable?&player:nullptr;}
Actor* ResolveWhistleHorse(unsigned id){return available&&id==42?&horse:nullptr;}
bool HorseWhistlePlayerOutdoors(PlayerCharacter* p){return p&&p->parentCell&&!p->parentCell->interior;}
bool HorseWhistleSameSpace(PlayerCharacter*,Actor*){return sameSpace;}
float HorseWhistleDistance(PlayerCharacter*,Actor*){return distance;}
bool LivingMountHostile(Actor*){return hostile;}
bool HorseIsTethered(Actor* h){return h&&h->tethered;}
namespace HorseTethers { bool Contains(unsigned id){return id==42&&horse.tethered;} }
namespace HorseOwnership {unsigned active=42;unsigned ActiveHorseRefID(){return active;} }
namespace ConfigMenu {bool IsOpen(){return menu;} }
bool ConsoleIsOpen(){return console;}
bool KeyHeld(unsigned key){assert(key==35);return held;}
namespace RideControls=Drivables::RideControls;
namespace Drivables::RideControls {bool Held(Action action){assert(action==Action::HorseCare);return KeyHeld(s_cfgGlobal.keyHorseWhistle);}}
bool AnySessionDriving(unsigned id){assert(id==42);return ridden;}
bool HorseWhistleRidden(unsigned id){return AnySessionDriving(id);}
bool HorseWhistleDriving(){return s_driving;}
bool HorseWhistleMounting(){return s_mountPhase;}
bool TryHorseCareKey(){++careCalls;events.push_back(10);if(careMounts)s_driving=true;return care;}
void UpdateHorseWhistleGesture(float,bool){++gestureUpdates;events.push_back(11);}
void StopHorseWhistleGesture(const char*){s_horseWhistleGesture.horseRefID=0;events.push_back(12);}
void WhistleHorseMessage(Actor*,const char* s){for(;*s;++s)events.push_back((unsigned char)*s);}
void Log(const char*,...){}
void PlayCreatureSound(Actor* h,unsigned slot,bool spatial,bool report){
 assert(h==&horse&&slot==kCreatureSound_Auxiliary1&&spatial&&report);++answers;events.push_back(13);
}
namespace HorseSocial { void Whistle(unsigned id){assert(id==42);PlayCreatureSound(&horse,kCreatureSound_Auxiliary1,true,true);} }
void StartHorseWhistle(bool=true){++starts;events.push_back(14);}
'''
checks = r'''
void Process::StopInterruptPackage(){
 assert(!s_horseWhistle.horseRefID&&!s_horseWhistle.package);++stops;events.push_back(15);
 package=nullptr; ClearHorseWhistle(true,"reentry");
}
BackUpPackage* Actor::AddBackUpPackage(Actor* target,void* targetCell,unsigned flags){
 assert(target==&player&&!targetCell&&flags==((1u<<18)|(1u<<19)|(1u<<26)|(1u<<13)));++creates;events.push_back(16);
 if(createMode==1)return nullptr;
 if(createMode==2){baseProcess->package=&foreign;return &own;}
 if(createMode==3){available=false;return &own;}
 if(createMode==4){replacement.package=&own;baseProcess=&replacement;return &own;}
#ifdef CURRENT_REQUESTS
 if(createMode==5){ClearHorseWhistle(false,"cancelled-during-retry");s_horseWhistle.horseRefID=77;return &own;}
#endif
 baseProcess->package=&own;return &own;
}
void Reset(){
 horse=Actor();player=PlayerCharacter();process=Process();replacement=Process();cell=Cell();
 available=playerAvailable=sameSpace=true;hostile=held=console=menu=s_driving=s_mountPhase=false;
 care=careMounts=ridden=s_horseWhistleKeyDown=s_whistleIdleStopping=false;
 s_horseWhistle=HorseWhistleState();s_horseWhistleGesture.horseRefID=0;HorseOwnership::active=42;
 createMode=stops=creates=answers=starts=gestureUpdates=careCalls=0;distance=1000;ui.currentMode=1;
 own={91,0x27};foreign={92,0x27};events.clear();
}
void Arm(){s_horseWhistle.horseRefID=42;}
float ExpectedTime(){
#ifdef CURRENT_REQUESTS
 return HorseWhistleTravelTime(distance);
#else
 return kHorseWhistleTimeout;
#endif
}
int main(){
 Reset();Arm();assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);
 assert(OwnsWhistlePackage(&horse)&&s_horseWhistle.remaining==ExpectedTime()&&!s_horseWhistle.waitingForLoad);
 assert(creates==1&&answers==1);assert((events==std::vector<unsigned>{16,13}));
 ClearHorseWhistle(true,"arrived");assert(stops==1&&!process.package);
 assert((events==std::vector<unsigned>{16,13,15}));
 for(int mode:{1,2,3,4}){
  Reset();Arm();createMode=mode;auto result=StartHorseWhistlePackage(42);
  #ifdef CURRENT_REQUESTS
  assert(result==(mode==3?kHorseWhistlePackageCancelled:mode==4?kHorseWhistlePackageStarted:kHorseWhistlePackageRejected));
#else
  assert(result==(mode==4?kHorseWhistlePackageStarted:kHorseWhistlePackageRejected));
#endif
  assert(creates==1&&answers==(mode==4));
  if(mode==4){assert(s_horseWhistle.package==replacement.package);ClearHorseWhistle(true,"new-process");assert(stops==1);}
 }
 for(int gate=0;gate<6;++gate){
  Reset();Arm();if(gate==0)available=false;if(gate==1)cell.interior=true;
  if(gate==2)sameSpace=false;if(gate==3)horse.loaded=false;
  if(gate==4)horse.baseProcess=nullptr;if(gate==5)process.processLevel=1;
  assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageWaiting&&!creates);
 }
 Reset();Arm();process.package=&foreign;
 assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageRejected&&!creates);
 Reset();Arm();assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);
 process.package=&foreign;ClearHorseWhistle(true,"replaced");assert(!stops&&process.package==&foreign);
 Reset();Arm();assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);
 ++own.refID;assert(!OwnsWhistlePackage(&horse));ClearHorseWhistle(true,"reused-pointer");assert(!stops);
 Reset();held=true;Step(.1f);assert(starts==1&&gestureUpdates==1&&careCalls==1);
 assert((events==std::vector<unsigned>{11,10,14}));
 Step(.1f);assert(starts==1);held=false;Step(.1f);held=true;Step(.1f);assert(starts==2);
 Reset();held=true;careMounts=true;Step(.1f);assert(s_driving&&careCalls==1&&!starts);
 Reset();held=true;menu=true;Step(.1f);menu=false;Step(.1f);assert(!starts);
 held=false;Step(.1f);held=true;Step(.1f);assert(starts==1);
 Reset();Arm();assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);
 Step(ExpectedTime()-1);assert(s_horseWhistle.horseRefID&&s_horseWhistle.remaining==1);
 Step(1);assert(!s_horseWhistle.horseRefID&&stops==1);
#ifdef CURRENT_REQUESTS
 assert(HorseWhistleTravelTime(200)<HorseWhistleTravelTime(2600));
 assert(HorseWhistleTravelTime(2600)<HorseWhistleTravelTime(6360));
 assert(std::isfinite(HorseWhistleTravelTime(INFINITY))&&HorseWhistleTravelTime(-100)>=30);
 assert(HorseWhistleTravelTime(1000000)<=180);
 Reset();distance=6360;Arm();assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);
 Step(31);assert(s_horseWhistle.horseRefID&&s_horseWhistle.remaining>60);
 float remaining=s_horseWhistle.remaining;process.package=nullptr;distance=7000;
 Step(.01f);assert(creates==2&&answers==1&&s_horseWhistle.attempts==2);
 assert(s_horseWhistle.remaining<remaining&&s_horseWhistle.remaining>remaining-.02f);
 process.package=nullptr;Step(kHorseWhistleRetryDelay*.5f);assert(creates==2);
 Step(kHorseWhistleRetryDelay*.5f);assert(creates==3&&answers==1);
 remaining=s_horseWhistle.remaining;process.package=nullptr;process.processLevel=2;
 Step(kHorseWhistleRetryDelay);assert(creates==3&&s_horseWhistle.remaining<remaining);
 process.processLevel=0;Step(kHorseWhistleRetryDelay);assert(creates==4);
 process.package=nullptr;createMode=5;Step(kHorseWhistleRetryDelay);
 assert(s_horseWhistle.horseRefID==77&&!s_horseWhistle.package&&!s_horseWhistle.attempts);
 Reset();Arm();assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);
 process.package=nullptr;Step(ExpectedTime());assert(!s_horseWhistle.horseRefID&&!stops&&creates==1);
#endif
 Reset();Arm();s_horseWhistle.waitingForLoad=true;s_horseWhistle.remaining=3;horse.loaded=false;
 Step(2);assert(s_horseWhistle.remaining==1);Step(1);assert(!s_horseWhistle.horseRefID&&!stops);
 Reset();Arm();s_horseWhistle.waitingForLoad=true;s_horseWhistle.remaining=1;
 Step(.1f);assert(!s_horseWhistle.waitingForLoad&&s_horseWhistle.remaining==ExpectedTime()&&creates==1);
 for(int reason=0;reason<11;++reason){
  Reset();Arm();assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);
  switch(reason){case 0:HorseOwnership::active=0;break;case 1:playerAvailable=false;break;
   case 2:cell.interior=true;break;case 3:s_driving=true;break;case 4:horse.tethered=true;break;
   case 5:horse.dead=true;break;case 6:horse.loaded=false;break;case 7:hostile=true;break;
   case 8:distance=100;break;case 9:process.package=&foreign;break;case 10:s_mountPhase=true;break;}
  Step(.01f);assert(!s_horseWhistle.horseRefID);
  assert(stops==((reason==1||reason==5||reason==9)?0:1));
 }
 Reset();Arm();assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);
 s_horseWhistleKeyDown=true;s_horseWhistleGesture.horseRefID=42;
 events.clear();ResetHorseWhistle();assert(!s_horseWhistleKeyDown&&!s_horseWhistleGesture.horseRefID&&stops==1);
 assert((events==std::vector<unsigned>{12,15}));
 puts("whistle package identity, live gates, reentry, timeout, input precedence and cancellation passed");
}
'''
with tempfile.TemporaryDirectory(prefix='whistle-package-') as tmp:
    outputs = []
    for label, source in [('baseline', baseline), ('extracted', current)]:
        production = block(source, 'struct HorseWhistleState') + ';\nHorseWhistleState s_horseWhistle;\n'
        production += block(source, 'enum HorseWhistlePackageResult') + ';\n'
        if label == 'extracted':
            production += '#define CURRENT_REQUESTS\n' + block(source, 'static bool RefreshWhistleRequest(') + '\n'
            production += '\n'.join(re.findall(r'constexpr float kHorseWhistle(?:RetryDelay|TravelSpeed|MaxTime)[^;]+;', source)) + '\n'
            production += block(source, 'static float HorseWhistleTravelTime(') + '\n'
        for name in ['OwnsWhistlePackage', 'ClearHorseWhistle', 'StartHorseWhistlePackage',
                     'UpdateHorseWhistle', 'ResetHorseWhistle']:
            # the gesture function has a different name before its opening parenthesis
            marker = re.search(r'^\t(?:static )?(?:bool|void|HorseWhistlePackageResult) '+name+r'\(', source, re.M).group()
            production += block(source, marker) + '\n'
        production += 'void Step(float dt){UpdateHorseWhistle(dt,&ui);}\n'
        cpp = Path(tmp, label + '.cpp')
        cpp.write_text(fixture + production + checks)
        for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
            exe = Path(tmp, label + '-' + mode)
            subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
            outputs.append(subprocess.check_output([str(exe)], text=True))
            print(label, mode, outputs[-1].strip())
    assert len(set(outputs)) == 1
