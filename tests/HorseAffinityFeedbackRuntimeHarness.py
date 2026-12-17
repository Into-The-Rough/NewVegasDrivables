"""Exercise the production presenter with controlled engine and renderer boundaries."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = '\n'.join(line for line in (ROOT/'drivables/HorseAffinityFeedback.cpp').read_text().splitlines()
                   if not line.startswith('#include'))
source = source.replace('*(UInt8*)0x118C6F0', 'menusEnabled')
fixture = r'''
#include "drivables/HorseAffinityFeedback.h"
#include "drivables/HorseAffinityFeedbackPolicy.h"
#include "drivables/MountNoun.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <vector>
#include <string>
#include <cctype>
using UInt8 = unsigned char;
using SRWLOCK = std::mutex;
#define SRWLOCK_INIT {}
void AcquireSRWLockExclusive(SRWLOCK* lock){lock->lock();}
void ReleaseSRWLockExclusive(SRWLOCK* lock){lock->unlock();}
void AcquireSRWLockShared(SRWLOCK* lock){lock->lock();}
void ReleaseSRWLockShared(SRWLOCK* lock){lock->unlock();}
constexpr unsigned _TRUNCATE = 0;
template<size_t N> void strncpy_s(char(&out)[N],const char* in,unsigned){snprintf(out,N,"%s",in);}
template<size_t N> void strcpy_s(char(&out)[N],const char* in){snprintf(out,N,"%s",in);}
template<size_t N> void _strupr_s(char(&out)[N]){for(auto& c:out)c=std::toupper((unsigned char)c);}
template<size_t N,class... A> void sprintf_s(char(&out)[N],const char* f,A... a){snprintf(out,N,f,a...);}
void Log(const char*,...){}
struct InterfaceManager {unsigned currentMode=1,pipBoyMode=0;static InterfaceManager* GetSingleton();} ui;
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
struct PlayerCharacter {bool pcInCombat=false,dead=false;bool GetDead(){return dead;}static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
bool menusEnabled=true,console=false,config=false,wheel=false,showtime=false,hints=false;
bool menus[4]={};
#define MENU_VISIBILITY menus
enum {kMenuType_Loading,kMenuType_Dialog,kMenuType_VATS,kMenuType_Message};
bool IsMenuMode(unsigned id){return menus[id];}
bool ConsoleIsOpen(){return console;}
std::function<void()> onName,onSound;
std::vector<std::string> sounds;
unsigned names=0;
float lastVolume=0;
namespace Drivables {
struct Config {bool ridePopups=true,horseAffinity=true,horseAffinityMilestones=true,horseAffinityReducedMotion=false;unsigned horseAffinityFeedback=2;float horseAffinityVolume=.8f;} s_cfgGlobal;
namespace ConfigMenu {bool IsOpen(){return config;}}
namespace HorseCommandMenu {bool IsOpen(){return wheel;}}
namespace Showtime {bool HasCard(){return showtime;}}
namespace Hints {bool HasPriorityAlert(){return hints;}}
struct TESForm{bool GetIsReference(){return true;}};struct TESObjectREFR:TESForm{};
TESForm* LookupForm(unsigned){return nullptr;}
const char* MountNounOf(TESObjectREFR*){return "horse";}
namespace HorseOwnership {
HorseAffinityPolicy::Clock clock=0;
struct StableHorseInfo {struct {char displayName[64]={};}name;bool stabled=true,dead=false;};
bool GetHorseInfo(unsigned id,StableHorseInfo& info){++names;snprintf(info.name.displayName,64,"Horse %u",id);auto call=onName;if(call)call();return id<10;}
HorseAffinityPolicy::Clock AffinityClock(){return clock;}
}
void PlayOneShotVol(const char* file,float volume,const void* at){assert(!at);sounds.emplace_back(file);lastVolume=volume;auto call=onSound;if(call)call();}
}
'''
checks = r'''
using namespace Drivables;
using namespace HorseAffinityFeedback;
using namespace HorseAffinityPolicy;
void Fresh(){Reset();s_cfgGlobal={};ui={};player={};menusEnabled=true;console=config=wheel=showtime=hints=false;for(auto& m:menus)m=false;onName=onSound={};sounds.clear();names=0;HorseOwnership::clock=0;Update(.1f,true);}
Card Read(){Card card;assert(CurrentCard(card));return card;}
void Gain(unsigned id=1,bool milestone=false){Report(id,{milestone?4900u:2000u,milestone?5000u:2100u,milestone,milestone?Trusted:Familiar},false);}
int main(){
 Fresh();Gain();Update(.1f,true);auto card=Read();assert(sounds.empty()&&names==1);
 assert(std::string(card.name)=="HORSE 1"&&std::string(card.detail).find("21%")!=std::string::npos);
 for(unsigned i=0;i<50;++i)Update(.1f,true);
 assert(Read().age==card.age&&sounds.empty()&&names==1);
 Rendered(card.serial);Update(.1f,true);assert(sounds.size()==1&&sounds[0].find("gain.wav")!=std::string::npos);
 assert(lastVolume==.8f);
 for(unsigned i=0;i<50;++i){Rendered(card.serial);Update(.1f,true);}
 assert(!CurrentCard(card)&&sounds.size()==1&&names==1);
 Fresh();Gain(2,true);Update(.1f,true);card=Read();assert(card.milestone&&std::string(card.detail)=="You've earned Horse 2's trust.");
 Rendered(card.serial);onSound=[](){Reset();Update(.1f,true);};Update(.1f,true);
 assert(sounds.size()==1&&!CurrentCard(card));
 Rendered(card.serial);Update(.1f,true);assert(sounds.size()==1);
 Fresh();Gain();onName=[](){Reset();};Update(.1f,true);assert(!CurrentCard(card)&&sounds.empty());
 for(unsigned reason=0;reason<11;++reason){
  Fresh();Gain();Update(.1f,true);card=Read();Rendered(card.serial);
  if(reason==0)ui.currentMode=2;if(reason==1)ui.pipBoyMode=1;if(reason==2)console=true;
  if(reason==3)config=true;if(reason==4)wheel=true;if(reason==5)menusEnabled=false;
  if(reason==6)player.pcInCombat=true;if(reason>=7)menus[reason-7]=true;
  assert(!CurrentCard(card));Update(.1f,true);assert(sounds.empty());
  ui={};console=config=wheel=false;menusEnabled=true;player={};for(auto& m:menus)m=false;
  Update(.1f,true);card=Read();Rendered(card.serial);Update(.1f,true);assert(sounds.size()==1);
 }
 Fresh();Gain();showtime=true;Update(.1f,true);assert(!CurrentCard(card)&&sounds.empty());
 showtime=false;hints=true;Update(.1f,true);assert(!CurrentCard(card));
 hints=false;Update(.1f,true);card=Read();Rendered(card.serial);Update(.1f,false);assert(sounds.empty()&&!CurrentCard(card));
 Update(.1f,true);card=Read();Rendered(card.serial);s_cfgGlobal.horseAffinityVolume=0;Update(.1f,true);
 assert(sounds.empty()&&CurrentCard(card));s_cfgGlobal.horseAffinityVolume=1;Rendered(card.serial);Update(.1f,true);assert(sounds.empty());
 Fresh();Gain(1);Gain(2,true);Forget(1);Update(.1f,true);card=Read();assert(std::string(card.name)=="HORSE 2");
 Forget(2);Rendered(card.serial);Update(.1f,true);assert(sounds.empty()&&!CurrentCard(card));
 Fresh();s_cfgGlobal.horseAffinityFeedback=1;Gain();Update(.1f,true);assert(!CurrentCard(card));
 Gain(1,true);Update(.1f,true);card=Read();Rendered(card.serial);s_cfgGlobal.horseAffinityFeedback=0;Update(.1f,true);assert(sounds.empty()&&!CurrentCard(card));
 s_cfgGlobal.horseAffinityFeedback=2;Update(.1f,true);assert(!CurrentCard(card));
 Fresh();Gain();Update(.1f,true);card=Read();Rendered(card.serial);
 s_cfgGlobal.ridePopups=false;Update(.1f,true);Gain(2,true);assert(!CurrentCard(card)&&sounds.empty());
 s_cfgGlobal.ridePopups=true;Update(.1f,true);assert(!CurrentCard(card)&&sounds.empty());
 Gain(3,true);Update(.1f,true);assert(std::string(Read().name)=="HORSE 3");
 Fresh();Gain(99);Update(.1f,true);assert(!CurrentCard(card)&&sounds.empty());
 puts("affinity feedback runtime: render-gated audio, copied names, reset/reentry, 11 native hide states, overlay arbitration, mute and settings passed");
}
'''
with TemporaryDirectory(prefix='horse-affinity-feedback-') as tmp:
    cpp, exe = Path(tmp)/'presenter.cpp', Path(tmp)/'presenter'
    cpp.write_text(fixture+source+checks)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
