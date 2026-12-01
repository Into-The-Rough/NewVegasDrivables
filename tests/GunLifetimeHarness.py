"""Exercise the real fixed-gun stage and helper across projectile event reentry."""
from pathlib import Path
import argparse
import subprocess
import tempfile
import sys
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from core_inventory import inventory
parser=argparse.ArgumentParser();parser.add_argument('--native',action='store_true');parser.add_argument('--source',type=Path,default=ROOT/'Drivables.cpp');args=parser.parse_args();source=args.source.read_text()
from DrivingWeaponsFixture import legacy_control_source
source = legacy_control_source(source)
def function(name,text=source):
 f=next(f for f in inventory(text)['functions'] if f['short']==name)
 return '\n'.join(text.splitlines()[f['start']-1:f['end']])+'\n'
def block(text,marker):
 start=text.index(marker);end=text.index('{',start)+1;depth=1
 while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
 return text[start:end]
fixture=r'''
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>
#include <string>
#include <functional>
#ifdef _MSC_VER
using UInt32=unsigned long;
#else
using UInt32=uintptr_t;
#include <strings.h>
#define _stricmp strcasecmp
#endif
#include "drivables/ShipWeapons.h"
#include "drivables/MissileRideAccess.h"
#include "dynamics/VertibirdHardpoints.h"
#include "drivables/RideControlsPolicy.h"
#include "drivables/WeaponCadence.h"
struct NiVector3 {float x=0,y=0,z=0;};
struct TESForm{UInt32 refID=0;int typeID=1;};
struct TESObjectREFR:TESForm{};struct Actor:TESObjectREFR{};
struct PlayerCharacter:Actor{static PlayerCharacter* GetSingleton();};
struct TESObjectWEAP:TESForm{};
PlayerCharacter firstPC,secondPC;PlayerCharacter* currentPC=&firstPC;
PlayerCharacter* PlayerCharacter::GetSingleton(){return currentPC;}
struct SoundHandle{UInt32 soundKey=0xffffffff;};
struct Config{bool rotor=true,fixedWing=false;UInt32 weaponLow=1,weaponTier=0,vertibirdGun=0;float gunInterval=.12f;char sndGunLoop[96]="Data\\\\Sound\\\\fx\\\\drivables\\\\vertibird\\\\gun_fire_lp.wav",sndGunShot[96]="none";};Config s_cfg;
UInt32 SharedVehicleForm(UInt32 low){return low;}
float s_fixedWingTimer=0;NiVector3 s_fixedWingOrigin;
bool FixedWingAim(TESObjectREFR*,const Config&){std::abort();}
struct Session{bool driveActive=true;UInt32 vehRefID=77;float bounce=0;struct{SoundHandle sndGunFire;}audio;};
Session s_playerSession,otherBank;auto* s_cur=&s_playerSession;
#define s_bounceVel (s_cur->bounce)
unsigned s_cycleAPGeneration=0;UInt32 s_vehRefID=77;float s_heading=.3f;
std::map<UInt32,TESForm*> forms;unsigned lookups=0;
TESForm* LookupForm(UInt32 id){++lookups;auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
UInt32 SiblingFormID(TESObjectREFR*,UInt32 id){return id;}
struct PersistState{unsigned tier=1;}persist;
PersistState& Persist(UInt32,const Config&){return persist;}
bool UsesRotorcraftPresentation(const Config& config){return config.rotor;}
bool s_aiDriving=false,s_gunStowed=false,s_gunLoopFed=true,s_barrelValid=true;
float s_fireTimer=0,s_barrelDir[3]={0,1,0};unsigned s_mountPhase=0;
bool armed=false,console=false,inputLive=true,fireHeld=true,creationFails=false;
struct OSInputGlobals{static OSInputGlobals* GetSingleton(){static OSInputGlobals input;return inputLive?&input:nullptr;}};
namespace MountInput{bool MouseHeld(unsigned){return fireHeld;}}
namespace RideControls{using namespace Drivables::RideControls;bool Held(Action action){
 if(action==Action::Fire)return MountInput::MouseHeld(0);
 std::printf("unmapped action %u\n",unsigned(action));std::abort();}}
namespace ConfigMenu{bool open=false;bool IsOpen(){return open;}}
namespace RaceWeapons{bool blocked=false;bool Blocked(PlayerCharacter*){return blocked;}}
namespace MissileCamera{bool active=false;bool Active(){return active;}}
bool DriveByArmed(PlayerCharacter*){return armed;}bool ConsoleIsOpen(){return console;}
std::vector<std::string> events;unsigned flashes=0,sounds=0,shots=0,continuations=0;PlayerCharacter* laterPC=nullptr;TESObjectREFR* laterVehicle=nullptr;
std::function<void()> onFire;
void StartLoopFile(SoundHandle*,const char*,float){}void SetLoopVolDb(SoundHandle,float){}
void PlayAttachedVehicleSound(const char*,float){++sounds;events.push_back("sound");}
namespace ThermalView{void NoteFire(float amount){++flashes;events.push_back("flash");if(amount!=.35f)std::abort();}}
namespace ShipWeapons{Shot Fire(TESObjectREFR*,Actor*,TESObjectWEAP*,const float*,bool,UInt32,const LaunchOptions&){++shots;events.push_back("fire");if(onFire)onFire();return creationFails?Shot{}:Shot{100,1};}}
constexpr int kFormType_TESObjectWEAP=1;
'''
access=block(source,'\tnamespace MissileRideAccess')
fixture+='namespace Drivables::MissileRideAccess {\n'+function('Capture',access)+function('Resolve',access)+'}\nnamespace MissileRideAccess=Drivables::MissileRideAccess;\n'
fixture+=function('FireAimedVehicleWeapon')+block(source,'\tstruct DrivingFrame')+';\n'
weapons=function('UpdateDrivingWeapons');bindings=weapons[weapons.index('{')+1:weapons.index('\t\t//fixed forward gun')]
fixture+='bool Stage(DrivingFrame& frame){'+bindings+block(weapons,'\t\tif (!s_aiDriving && s_cfg.weaponLow && Persist')+'\n++continuations;laterPC=pc;laterVehicle=veh;return true;}\n'
fixture+=r'''
unsigned checks=0,failures=0;
void Check(bool value,const char* name){++checks;if(!value)++failures;std::printf("%s %s\n",value?"PASS":"FAIL",name);}
int main(){
 TESObjectREFR hull,replacement;hull.refID=replacement.refID=77;TESObjectWEAP gun,plasma;gun.refID=1;plasma.refID=VertibirdHardpoints::kPlasmaWeapon;
 auto reset=[&](){s_cur=&s_playerSession;s_playerSession={};otherBank={};s_cfg={};persist={};++s_cycleAPGeneration;currentPC=&firstPC;onFire=nullptr;forms={{77,&hull},{1,&gun},{plasma.refID,&plasma}};lookups=flashes=sounds=shots=continuations=0;laterPC=nullptr;laterVehicle=nullptr;events.clear();s_fireTimer=0;s_gunStowed=s_aiDriving=armed=console=creationFails=ConfigMenu::open=RaceWeapons::blocked=MissileCamera::active=false;s_gunLoopFed=s_barrelValid=inputLive=fireHeld=true;s_mountPhase=0;};
 bool framePointersPropagated=true;
 auto fire=[&](){DrivingFrame frame{.01f,currentPC,&hull};bool ok=Stage(frame);if(ok)framePointersPropagated&=frame.player==laterPC&&frame.vehicle==laterVehicle;return ok;};
 for(unsigned kind=0;kind<2;++kind){
  reset();s_cfg.vertibirdGun=kind;
  Check(fire()&&shots==1&&flashes==1&&sounds==kind&&continuations==1&&s_bounceVel==-(kind?3.f:1.5f),"normal gun effects and continuation retained");
  Check(events==std::vector<std::string>(kind?std::vector<std::string>{"fire","flash","sound"}:std::vector<std::string>{"fire","flash"}),"normal fire thermal and sound order retained");
  for(unsigned failed=0;failed<2;++failed)for(unsigned mutation=0;mutation<6;++mutation){
   reset();s_cfg.vertibirdGun=kind;creationFails=failed!=0;
   onFire=[&](){if(mutation==0)s_playerSession.driveActive=false;if(mutation==1){++s_cycleAPGeneration;s_playerSession={};}if(mutation==2)s_cur=&otherBank;if(mutation==3)s_playerSession.vehRefID=88;if(mutation==4)forms[77]=&replacement;if(mutation==5)forms.erase(77);};
   Check(!fire()&&shots==1&&!flashes&&!sounds&&!continuations&&s_playerSession.bounce==0&&otherBank.bounce==0,"native creation invalidation aborts before thermal recoil audio and later stage");
  }
  reset();s_cfg.vertibirdGun=kind;creationFails=true;
  Check(fire()&&shots==1&&!flashes&&!sounds&&continuations==1,"benign native failure continues without presentation");
  reset();s_cfg.vertibirdGun=kind;onFire=[](){currentPC=&secondPC;};
  Check(fire()&&laterPC==&secondPC&&laterVehicle==&hull&&flashes==1,"successful callback refreshes the current player for later stages");
  reset();s_cfg.vertibirdGun=kind;onFire=[](){currentPC=nullptr;};
  Check(!fire()&&!flashes&&!sounds&&!continuations,"missing player aborts before native-dependent continuation");
 }
 for(unsigned skip=0;skip<5;++skip){reset();if(skip==0)fireHeld=false;if(skip==1)s_fireTimer=1;if(skip==2)s_aiDriving=true;if(skip==3)forms.erase(1);if(skip==4)ConfigMenu::open=true;unsigned expected=skip==3?1:0;Check(fire()&&!shots&&lookups==expected,"no native attempt adds no lifetime lookup");}
 Check(framePointersPropagated,"refreshed pointers propagate through driving frame");
 std::printf("%u checks, %u failures\n",checks,failures);return failures?1:0;
}
'''
work=ROOT/'build/core_to_5000/gun_lifetime';work.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(prefix='gun-lifetime-',dir=work if args.native else None) as folder:
 folder=Path(folder);cpp=folder/'replay.cpp';cpp.write_text(fixture)
 modes=[('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
 for name,flags in modes:
  exe=folder/(name+('.exe' if args.native else ''))
  if args.native:
   def windows(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
   bat=folder/(name+'.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe)])
   bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
   subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=folder,check=True)
  else:subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
  result=subprocess.run([str(exe)],check=False);print(name+': '+str(result.returncode),flush=True)
  if result.returncode:sys.exit(result.returncode)
