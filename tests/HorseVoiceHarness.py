"""Test the actual attached voice lane and callback/reset ownership."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
ROOT=Path(__file__).resolve().parents[1]
production='\n'.join(l for l in (ROOT/'drivables/HorseVoice.cpp').read_text().splitlines() if not l.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <functional>
#include <cstdarg>
#include <string>
#include <strings.h>
#include "drivables/HorseVoice.h"
using UInt32=unsigned;
unsigned starts=0,plays=0,stops=0;std::string lastPath;const char* event=nullptr;std::function<void()> callback;
void Dispatch(const char* name){if(event==name){event=nullptr;callback();}}
struct NiVector3{};
struct NiNode{NiVector3 at;NiVector3& WorldTranslate(){return at;}};
struct TempNiRefObject{TempNiRefObject(NiNode*){}};
struct TESForm{bool IsActor(){return true;}};
struct TESObjectREFR:TESForm{};
struct Actor:TESObjectREFR{NiNode root;bool loaded=true;bool IsDeleted(){return false;}bool GetDisabled(){return false;}bool GetDead(){return false;}NiNode* GetRefNiNode(){return loaded?&root:nullptr;}} actor;
struct Sound{unsigned soundKey=0xFFFFFFFF;void SetNiNode(NiNode* n){assert(n==&actor.root);}void Play(){++plays;Dispatch("play");}};
struct BSAudioManager{static BSAudioManager* Get(){static BSAudioManager s;return &s;}void InitSoundPath(Sound& s,const char* path,unsigned){lastPath=path;s.soundKey=++starts;Dispatch("init");}};
struct BSWin32Audio{static bool Get(){return true;}};
struct BSGameSound{enum {kFlag_3D=2,kFlag_UnkBit7=128,kFlag_UnkBit8=256};};
#define _TRUNCATE ((size_t)-1)
int _strnicmp(const char* a,const char* b,size_t n){return strncasecmp(a,b,n);}
int _stricmp(const char* a,const char* b){return strcasecmp(a,b);}
template<size_t N> int _snprintf_s(char(&out)[N],size_t,const char* format,...){va_list args;va_start(args,format);int n=vsnprintf(out,N,format,args);va_end(args);return n<(int)N?n:-1;}
namespace Drivables {
 struct Config{char mountVoice[96]="Data\\Sound\\fx\\drivables\\hap_horse\\";bool livingMount=true,horseAppearance=true,mountOwnVoice=false;};
 namespace MountAbility{bool HorseBody(const Config& c){return c.livingMount&&c.horseAppearance;}bool OwnVoice(const Config& c){return c.livingMount&&c.mountOwnVoice;}}
 enum{kCreatureSound_LeftFoot=0,kCreatureSound_Idle=4,kCreatureSound_Aware=5,kCreatureSound_Hit=7};
 int creatureSlot=-1;bool PlayCreatureSound(TESObjectREFR*,UInt32 slot){creatureSlot=(int)slot;return true;}
 Config* profile=nullptr;
 Config* ProfileForVehicle(TESObjectREFR* ref){return ref?profile:nullptr;}
 TESForm* LookupForm(unsigned id){return id==1?&actor:nullptr;}
 namespace SoundPlayback{void StopLoopHandle(bool,Sound& s){if(s.soundKey!=0xFFFFFFFF){++stops;s={};Dispatch("stop");}}void PlaceSound(Sound&,NiVector3&){}void SetVolume(Sound&,float){}}
}
void Log(const char*,...){}
'''
tests=r'''
using namespace Drivables::HorseVoice;
int main(){
 assert(Play(1,"greeting",1,Friendly,3));assert(plays==1);assert(!Play(1,"recovery",1,Recovery,3));assert(plays==1);
 assert(Play(1,"alarm",1,Alarm,1));assert(stops==1&&plays==2);Reserve(1,Pain,2);assert(stops==2);
 assert(!Play(1,"greeting",1,Friendly,3));Update(2.1f);assert(Play(1,"greeting",1,Friendly,3));Reset();
 for(const char* stage:{"init","play"}){event=stage;callback=[]{Reset();};assert(!Play(1,"greeting",1,Friendly,3));for(auto& s:s_slots)assert(!s.id);}
 event="init";callback=[]{actor.loaded=false;};assert(!Play(1,"greeting",1,Friendly,3));actor.loaded=true;
 assert(Play(1,"greeting",1,Friendly,3));event="stop";callback=[]{Reset();};assert(!Play(1,"alarm",1,Alarm,1));
 for(auto& s:s_slots)assert(!s.id);
 assert(Play(1,"return",1,Greeting,3));
 assert(!Play(1,"recovery",1,Recovery,1));
 assert(Play(1,"whistle",1,Friendly,3));
 assert(!Play(1,"return",1,Greeting,3));
 assert(Play(1,"alarm",1,Alarm,1));
 Reserve(1,Pain,2);assert(!Play(1,"whistle",1,Friendly,3));Reset();
 const char* nicker="Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\nicker.wav";
 Drivables::Config living,ghoul;snprintf(ghoul.mountVoice,sizeof(ghoul.mountVoice),"%s","Data\\Sound\\fx\\drivables\\hap_horse_ghoul\\");
 assert(Play(1,nicker,1,Friendly,3));assert(lastPath==nicker);Update(5);
 Drivables::profile=&living;assert(Play(1,nicker,1,Friendly,3));assert(lastPath==nicker);Update(5);
 Drivables::profile=&ghoul;assert(Play(1,nicker,1,Friendly,3));assert(lastPath=="Data\\Sound\\fx\\drivables\\hap_horse_ghoul\\reactions\\nicker.wav");Update(5);
 char out[260];
 assert(Path(nullptr,nicker,out)==nicker);
 const char* other="Data\\Sound\\fx\\drivables\\skateboard\\grind_loop_rail.wav";assert(Path(&actor,other,out)==other);
 const char* own="Data\\Sound\\fx\\drivables\\hap_horse_ghoul\\idle\\nose.wav";assert(Path(&actor,own,out)==own);
 assert(std::string(Path(&actor,"data\\sound\\FX\\drivables\\hap_horse\\idle\\nose.wav",out))=="Data\\Sound\\fx\\drivables\\hap_horse_ghoul\\idle\\nose.wav");
 Drivables::profile=&living;assert(Path(&actor,nicker,out)==nicker);
 Drivables::Config creature,voiced;creature.horseAppearance=voiced.horseAppearance=false;voiced.mountOwnVoice=true;
 const char* tether="Data\\Sound\\fx\\drivables\\hap_horse\\tether.wav";const char* stroke="Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\stroke.wav";
 Drivables::profile=&creature;assert(Path(&actor,nicker,out)==nullptr);assert(Route(&actor,tether,out)==tether);assert(CreatureSlot(&actor,nicker)==-1);
 Drivables::profile=&voiced;lastPath.clear();assert(Play(1,nicker,1,Friendly,3));assert(Drivables::creatureSlot==Drivables::kCreatureSound_Idle&&lastPath.empty());Update(5);
 assert(Route(&actor,"Data\\Sound\\fx\\drivables\\hap_horse\\pain\\whinny_01.wav",out)==nullptr&&Drivables::creatureSlot==Drivables::kCreatureSound_Hit);
 assert(Route(&actor,stroke,out)==nullptr&&CreatureSlot(&actor,stroke)==-1);assert(Route(&actor,tether,out)==tether);
 Drivables::profile=nullptr;Reset();
 puts("PASS: voice priorities, greeting/whistle arbitration, expiry, reservations, attached source loss, callback resets and profile voice roots");
}
'''
with TemporaryDirectory() as tmp:
 src=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';src.write_text(fixture+production+tests)
 subprocess.run(['g++','-std=c++17','-fsanitize=address,undefined','-g','-I',str(ROOT),str(src),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
