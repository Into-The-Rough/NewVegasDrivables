"""Exercise the native kill-XP filter, chaining and callback lifetimes without the game."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HordeExperience.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <atomic>
#include <cstring>
#include <cstdarg>
#include <string>
#include <vector>
#define __thiscall
#define __fastcall
using UInt32=uintptr_t;
constexpr unsigned kFormType_TESCreature=43,kFormType_Script=17;
constexpr unsigned kAVCode_XP=24;
struct TESForm {unsigned typeID=0;UInt32 refID=0;};
struct Script:TESForm {};
struct TESCreature:TESForm {struct {Script* script=nullptr;} scriptable;};
struct BaseProcess {} process;
struct Actor {TESForm* baseForm=nullptr;UInt32 refID=0xFF123456;};
struct Cell {TESForm* worldSpace=nullptr;};
struct PlayerCharacter {
 Cell* parentCell=nullptr;
 struct AV {int xp=100;int GetActorValueInt(unsigned code){assert(code==kAVCode_XP);return xp;}} avOwner;
 static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* currentPlayer=&player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return currentPlayer;}
constexpr unsigned MAX_PATH=260,GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS=1,GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT=2;
using HMODULE=void*;using LPCSTR=const char*;
bool moduleKnown=true;unsigned stackCount=10;
bool GetModuleHandleExA(unsigned,LPCSTR,HMODULE* out){*out=(void*)0x400000;return moduleKnown;}
unsigned GetModuleFileNameA(HMODULE,char* out,unsigned size){const char* name="D:\\Games\\FalloutNV.exe";snprintf(out,size,"%s",name);return strlen(name);}
unsigned CaptureStackBackTrace(unsigned skip,unsigned max,void** frames,void*){assert(skip==1&&max==10);for(unsigned i=0;i<stackCount;++i)frames[i]=(void*)(uintptr_t)(0x94FD29+i);return stackCount;}
unsigned calls=0,installs=0;bool content=true,accept=true;
unsigned awardInstalls=0,awardCalls=0;bool awardAccept=true;
int lastAmount=0;void* lastLevelData=nullptr;
UInt32 installedHook=0;
std::function<void(Actor*)> callback;
std::function<void(void*,int)> awardCallback;
BaseProcess* Original(Actor* actor){++calls;if(callback)callback(actor);return &process;}
void OriginalAward(void* data,int amount){++awardCalls;lastLevelData=data;lastAmount=amount;if(awardCallback)awardCallback(data,amount);else if(currentPlayer)currentPlayer->avOwner.xp+=amount;}
struct CallDetour {
 UInt32 original=0;
 bool ReplaceCall(UInt32 site,UInt32 hook){if(site==0x94FD24){++awardInstalls;if(!awardAccept)return false;original=(UInt32)OriginalAward;return true;}assert(site==0x89E5BC);++installs;if(!accept)return false;installedHook=hook;original=(UInt32)Original;return true;}
 UInt32 GetOverwrittenAddr(){return original;}
};
Script script;
TESCreature bases[6];
int missingBase=-1;
std::vector<std::string> messages;
namespace Drivables {
 TESForm* LookupForm(UInt32 id){if(!content)return nullptr;if(id==script.refID)return &script;for(int i=0;i<6;++i)if(i!=missingBase&&bases[i].refID==id)return &bases[i];return nullptr;}
 namespace Racing {UInt32 ResolveForm(const char*,UInt32 low){assert(low==0x30090E||(low>=0x300910&&low<=0x300915));return content?(script.refID&0xFF000000)|low:0;}}
 namespace HordeChallenge {bool active=true,results=false;bool Active(){return active;}bool Results(){return results;}}
 void Log(const char* fmt,...){char line[2048];va_list args;va_start(args,fmt);vsnprintf(line,sizeof(line),fmt,args);va_end(args);messages.emplace_back(line);}
}
'''
tests = r'''
using namespace Drivables::HordeExperience;
using namespace Drivables;
int main(){
 script.typeID=kFormType_Script;script.refID=0x2B30090E;
 for(unsigned i=0;i<6;++i){bases[i].typeID=kFormType_TESCreature;bases[i].refID=0x2B300910+i;}
 content=false;assert(!InitHooks()&&installs==0);content=true;
 script.typeID=0;assert(!InitHooks()&&installs==0);script.typeID=kFormType_Script;
 missingBase=1;assert(!InitHooks()&&installs==0);missingBase=-1;
 bases[3].typeID=0;assert(!InitHooks()&&installs==0);bases[3].typeID=kFormType_TESCreature;
 accept=false;assert(!InitHooks()&&installs==1&&!s_script);accept=true;
 //the award trace is diagnostics only, a run starts without it
 awardAccept=false;assert(InitHooks()&&s_script==script.refID&&installs==2&&awardInstalls==1);
 awardAccept=true;assert(InitHooks()&&installs==2&&awardInstalls==2);assert(InitHooks()&&installs==2&&awardInstalls==2);
 //observed runtime contract: the B variants have null scripts despite their source SCRI.
 for(auto& base:bases){Actor victim{&base};assert(Blocked(&victim));assert(KillExperienceProcess(&victim,nullptr)==nullptr);}
 calls=0;
 TESCreature ghoul;ghoul.typeID=kFormType_TESCreature;ghoul.refID=0x2B300910;ghoul.scriptable.script=&script;
 Actor actor{&ghoul};assert(Blocked(&actor));
 assert(KillExperienceProcess(&actor,nullptr)==nullptr&&calls==1);
 ghoul.refID=0xFF123456;assert(Blocked(&actor));assert(KillExperienceProcess(&actor,nullptr)==nullptr&&calls==2);
 Script other;other.refID=0x2C30090E;ghoul.scriptable.script=&other;assert(!Blocked(&actor));assert(KillExperienceProcess(&actor,nullptr)==&process&&calls==3);
 ghoul.scriptable.script=nullptr;assert(!Blocked(&actor));actor.baseForm=nullptr;assert(!Blocked(&actor)&&!Blocked(nullptr));
 ghoul.refID=0x2C300911;actor.baseForm=&ghoul;assert(!Blocked(&actor));
 ghoul.refID=0x2B300916;assert(!Blocked(&actor));
 ghoul.refID=0x2B300911;assert(Blocked(&actor));
 ghoul.typeID=0;assert(!Blocked(&actor));ghoul.typeID=kFormType_TESCreature;ghoul.refID=0xFF123456;
 TESForm unrelated;unrelated.typeID=0;actor.baseForm=&unrelated;assert(!Blocked(&actor));
 actor.baseForm=&ghoul;ghoul.scriptable.script=&script;
 callback=[](Actor* a){a->baseForm=nullptr;};assert(KillExperienceProcess(&actor,nullptr)==nullptr);callback={};
 Actor normal{&unrelated};actor.baseForm=&ghoul;
 callback=[&](Actor*){auto previous=callback;callback={};assert(KillExperienceProcess(&normal,nullptr)==&process);callback=previous;};
 unsigned before=calls;assert(KillExperienceProcess(&actor,nullptr)==nullptr&&calls==before+2);callback={};
 auto doomed=new Actor{&ghoul};callback=[](Actor* a){delete a;};assert(KillExperienceProcess(doomed,nullptr)==nullptr);callback={};
 //the null process branch skips RewardXP completely, including perk/pop-up dispatch.
 unsigned xpCalls=0;auto kill=[&](Actor* a){if(KillExperienceProcess(a,nullptr))++xpCalls;};
 kill(&actor);kill(&normal);assert(xpCalls==1);
 unsigned blocked=s_blocked.load(),passed=s_passed.load();messages.clear();
 for(unsigned i=0;i<256;++i)KillExperienceProcess(&actor,nullptr);
 assert(s_blocked==blocked+256&&s_passed==passed&&messages.size()<=16);
 messages.clear();void* level=(void*)0x1234;RewardExperience(level,nullptr,20);
 assert(awardCalls==1&&lastAmount==20&&lastLevelData==level&&player.avOwner.xp==120);
 assert(messages.size()==2&&messages[0].find("request 20 before 100")!=std::string::npos);
 assert(messages[0].find("FalloutNV.exe+0x54FD29")!=std::string::npos&&messages[1].find("delta 20")!=std::string::npos);
 //the captured original may modify, defer, reject or recursively award xp.
 awardCallback=[](void*,int amount){currentPlayer->avOwner.xp+=amount*2;};messages.clear();RewardExperience(level,nullptr,10);assert(player.avOwner.xp==140&&messages.back().find("delta 20")!=std::string::npos);
 awardCallback=[](void*,int){};RewardExperience(level,nullptr,10);assert(player.avOwner.xp==140&&messages.back().find("delta 0")!=std::string::npos);
 awardCallback=[](void* data,int amount){auto save=awardCallback;awardCallback={};RewardExperience(data,nullptr,amount+1);awardCallback=save;};
 messages.clear();RewardExperience(level,nullptr,5);assert(player.avOwner.xp==146&&messages.size()==4);awardCallback={};
 HordeChallenge::active=false;HordeChallenge::results=true;moduleKnown=false;stackCount=0;RewardExperience(level,nullptr,-2);assert(player.avOwner.xp==144&&lastAmount==-2);
 auto temporaryPlayer=new PlayerCharacter;currentPlayer=temporaryPlayer;
 awardCallback=[](void*,int){delete currentPlayer;currentPlayer=nullptr;};RewardExperience(level,nullptr,5);assert(messages.back().find("player 0")!=std::string::npos);awardCallback={};
 Trace("result");assert(messages.back().find("checkpoint result")!=std::string::npos);
 assert(messages.back().find("results 1")!=std::string::npos);currentPlayer=&player;
 puts("horde xp: kill decisions, sampled counters, award arguments/deltas, chaining, nested awards, player deletion and partial installs passed");
}
'''
with TemporaryDirectory(prefix='horde-xp-') as tmp:
    path=Path(tmp)/'xp.cpp';path.write_text(fixture+source+tests);exe=Path(tmp)/'xp'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
