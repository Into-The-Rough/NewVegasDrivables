"""Exercise the complete retirement owner, bounded deletion and callback outcomes."""
from pathlib import Path
import argparse,os,subprocess
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');args=p.parse_args()
WORK=ROOT/'build/core_to_10000/retirement'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)
prefix=r'''
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <tuple>
#include <vector>
#include <string>
#include <functional>
#ifdef _MSC_VER
using UInt32=unsigned long;
#define EDX ,void*
#else
using UInt32=std::uint32_t;
#define __thiscall
#define __fastcall
#define EDX
#endif
using UInt8=unsigned char;
#include "drivables/CombatSurrogatePolicy.h"
#include "drivables/SpawnRetirement.h"
static std::vector<std::string> events;
static void Event(const char* name,UInt32 id=0){events.push_back(std::string(name)+":"+std::to_string(id));}
static std::function<void(const char*,UInt32)> callback;
static void Dispatch(const char* edge,UInt32 id){if(callback)callback(edge,id);}
struct TESForm{UInt32 refID=0,flags=0;bool actor=false;bool IsActor(){return actor;}void MarkAsTemporary();};
struct Process{void* GetAnimData(){return nullptr;}};
struct TESObjectCELL;
struct TESObjectREFR:TESForm{TESForm*baseForm=nullptr;Process*baseProcess=nullptr;TESObjectCELL*parentCell=nullptr;bool disabled=false,deleted=false;bool GetDisabled(){return disabled;}bool IsDeleted(){return deleted;}void*GetRefNiNode(){return nullptr;}bool IsPersistent(){return(flags&0x400)!=0;}};
template<class R>R ThisCall(UInt32 address,TESObjectREFR*ref,bool retain){assert(address==0x565480);Event(retain?"retain":"persist",ref->refID);if(retain)ref->flags|=0x400u;else {ref->flags&=~0x400u;}}
struct Actor:TESObjectREFR{bool isInCombat=false;Actor*combatTarget=nullptr;void StopDialogue(){Event("dialogue",refID);Dispatch("dialogue",refID);}void StopCombat(Actor* target){assert(!target);Event("combat",refID);Dispatch("combat",refID);}};
#include "tests/SpawnRetirementCellFixtures.h"
struct bhkCharacterController{struct Phantom{void*refObject;}*chrPhantom;};
struct BGSSaveLoadGame{char pad[0x244]={};UInt32 flags=0;bool IsLoading()const{return(flags&2)!=0;}static BGSSaveLoadGame*GetSingleton();};
static BGSSaveLoadGame game,*gamePtr=&game;
BGSSaveLoadGame*BGSSaveLoadGame::GetSingleton(){return gamePtr;}
struct NVSESerializationInterface{bool open=true;std::vector<UInt32>words;bool OpenRecord(UInt32 type,UInt32 version){Event("record",type);Event("version",version);return open;}void WriteRecord32(UInt32 value){words.push_back(value);Event("write",value);}};
namespace Drivables{
std::map<UInt32,TESForm*>forms;
TESForm*LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
void Log(const char* fmt,...){events.emplace_back(std::string("log:")+fmt);}
UInt8*GetCharCtrl(Actor*){return nullptr;}
void ForgetVehicleRef(UInt32 id){Event("forget",id);}
namespace MountProxyPair{void Unbind(UInt32 id){Event("unbind",id);}}
void CombatSurrogateDeletionSubmitted(const CombatSurrogatePolicy::Identity&i){Event("submitted",i.id);}
bool talking=false;bool InConversationWith(Actor*){return talking;}
void DeleteTemporaryReference(TESObjectREFR*ref){
 if(ref->actor)assert(ref->disabled&&!ref->baseProcess&&!ref->IsPersistent());
 ref->deleted=true;Event("delete",ref->refID);Dispatch("delete",ref->refID);
}
bool retainProcess=false,refuseDisable=false;
void __fastcall Disable(TESObjectREFR*ref EDX){Event("disable",ref->refID);if(!refuseDisable){ref->disabled=true;if(!retainProcess)ref->baseProcess=nullptr;}Dispatch("disable",ref->refID);}
const uintptr_t kAddr_RefrDisable=(uintptr_t)&Disable;
}
void TESForm::MarkAsTemporary(){assert(!(flags&0x4000));Event("unlink",refID);Drivables::forms.erase(refID);flags|=0x4000;}
OWNER
namespace Drivables{
Actor actors[160];TESForm bases[2];Process process;
void Tick(float dt){UPDATE;}
void Clear(bool loadingSave){RESET;}
void Fresh(){callback={};talking=false;s_doomedActors.clear();s_spawnedActorWorld=1;s_updatingDoomedActors=false;forms.clear();events.clear();retainProcess=false;refuseDisable=false;game.flags=0;gamePtr=&game;bases[0].refID=0xA0;bases[1].refID=0xA1;for(unsigned i=0;i<160;++i){actors[i]={};actors[i].refID=0xFF000001+i;actors[i].actor=true;actors[i].baseForm=&bases[i%2];actors[i].baseProcess=&process;forms[actors[i].refID]=&actors[i];}}
void Dump(unsigned n){printf("case %u world %u busy %u queue %zu\n",n,(unsigned)s_spawnedActorWorld,s_updatingDoomedActors,s_doomedActors.size());for(auto&e:events)printf("%s\n",e.c_str());for(auto&row:s_doomedActors)printf("row %u %u %u %.9g\n",row.second.identity.id,row.second.identity.base,row.second.identity.world,row.second.fuse);for(unsigned i=0;i<160;++i)if(actors[i].deleted||actors[i].disabled||actors[i].flags)printf("actor %u %u %u %u %u\n",i,actors[i].deleted,actors[i].disabled,actors[i].flags,actors[i].baseProcess!=nullptr);}
void Controls(){for(unsigned n=0;n<256;++n){Fresh();Actor& a=actors[0];a.actor=!(n&1);if(n&2)a.baseForm=nullptr;if(n&4)forms.erase(a.refID);if(n&8){actors[1].refID=a.refID;forms[a.refID]=&actors[1];}if(n&16)game.flags=2;if(n&32)gamePtr=nullptr;a.isInCombat=n&64;a.flags=n&128?0x4000:0;bool queued=SafeDeleteSpawnedRef(&a,0.5f);Event("queued",queued);if(queued&&a.actor){auto count=s_doomedActors.size();SafeDeleteSpawnedRef(&a,100);assert(s_doomedActors.size()==count);}Tick(0.25f);Tick(0.25f);game.flags=0;Tick(2);assert(a.deleted==queued);if(a.deleted)assert(!a.IsPersistent());NVSESerializationInterface ser;SaveDoomedSurrogates(&ser,0xA0);Clear(n&1);Dump(n);}}
void Capacity(){Fresh();game.flags=2;for(unsigned i=0;i<140;++i)assert(SafeDeleteSpawnedRef(&actors[i],0));assert(s_doomedActors.size()==140);game.flags=0;Tick(0);unsigned deleted=0;for(auto&a:actors)deleted+=a.deleted;assert(deleted==64);Tick(0);deleted=0;for(auto&a:actors)deleted+=a.deleted;assert(deleted==128);Tick(0);assert(s_doomedActors.empty());Dump(256);}
void Talking(){Fresh();talking=true;assert(SafeDeleteSpawnedRef(&actors[0],0));Tick(0);Tick(1);assert(!actors[0].deleted&&s_doomedActors.size()==1);talking=false;Tick(1);assert(actors[0].deleted&&s_doomedActors.empty());}
void Retry(){Fresh();retainProcess=true;assert(SafeDeleteSpawnedRef(&actors[0],0));Tick(0);assert(!actors[0].deleted&&s_doomedActors.size()==1);retainProcess=false;Tick(1);assert(!actors[0].deleted);Tick(1);assert(actors[0].deleted&&s_doomedActors.empty());Dump(257);Fresh();refuseDisable=true;SafeDeleteSpawnedRef(&actors[0],0);Tick(0);assert(!actors[0].deleted);refuseDisable=false;Tick(2);assert(actors[0].deleted);Dump(258);}
void SaveReset(){for(unsigned n=0;n<8;++n){Fresh();game.flags=2;for(unsigned i=0;i<5;++i)SafeDeleteSpawnedRef(&actors[i],i);actors[0].flags=0x4000;NVSESerializationInterface ser;ser.open=!(n&1);SaveDoomedSurrogates(&ser,(n&2)?0:0xA0);if(ser.open&&!(n&2)){assert(ser.words.size()==7&&ser.words[0]==3);}else assert(ser.words.empty());Clear(n&4);assert(SpawnedActorWorld()==2&&s_doomedActors.empty());assert(((actors[0].flags&0x4000)==0)==bool(n&4));Dump(259+n);}Fresh();s_spawnedActorWorld=UINT32_MAX;Clear(false);assert(SpawnedActorWorld()==1);assert(!SafeDeleteSpawnedRef(nullptr));Dump(267);}
void Reentry(){
 for(unsigned edge=0;edge<2;++edge)for(unsigned action=0;action<7;++action){Fresh();Actor&a=actors[0];a.isInCombat=edge==0;bool fired=false;callback=[&](const char* at,UInt32 id){if(fired||strcmp(at,edge?"disable":"combat"))return;fired=true;Event("callback",action);if(action==0)SafeDeleteSpawnedRef(&a,100);if(action==1)Clear(false);if(action==2)forms.erase(id);if(action==3){actors[1].refID=id;forms[id]=&actors[1];}if(action==4)a.baseForm=&bases[1];if(action==5)Tick(0);if(action==6)SafeDeleteSpawnedRef(&actors[2],0);};SafeDeleteSpawnedRef(&a,0);callback={};Tick(2);assert(fired);if(action>=1&&action<=4)assert(!a.deleted);Dump(268+edge*7+action);}
 for(unsigned action=0;action<6;++action){Fresh();game.flags=2;SafeDeleteSpawnedRef(&actors[0],0);SafeDeleteSpawnedRef(&actors[1],0);game.flags=0;bool fired=false;callback=[&](const char* at,UInt32 id){if(fired||strcmp(at,"disable"))return;fired=true;Event("callback",action);if(action==0)Tick(0);if(action==1)Clear(false);if(action==2)forms.erase(id);if(action==3){actors[2].refID=id;forms[id]=&actors[2];}if(action==4)SafeDeleteSpawnedRef(&actors[3],0);if(action==5)actors[0].baseForm=&bases[1];};Tick(0);callback={};assert(fired&&!s_updatingDoomedActors);if(action==1)assert(SpawnedActorWorld()==2&&!actors[0].deleted&&!actors[1].deleted);Dump(282+action);}
}
}
int main(){Drivables::Controls();Drivables::Capacity();Drivables::Retry();Drivables::Talking();Drivables::SaveReset();Drivables::Reentry();puts("288 complete retirement cases passed");}
'''
def translation():
 owner='\n'.join(x for x in (ROOT/'drivables/SpawnRetirement.cpp').read_text().splitlines()if not x.startswith('#include'))
 return prefix.replace('OWNER',owner).replace('UPDATE','SpawnRetirement::Update(dt)').replace('RESET','SpawnRetirement::Reset(loadingSave)')
def windows(p):return subprocess.check_output(['wslpath','-w',str(p)],text=True).strip()
modes=[('win32',['/O2','/fp:precise']),('rtc',['/Od','/RTC1'])]if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
for mode,flags in modes:
 outputs={}
 for label in ['candidate']:
  cpp=WORK/(label+'.cpp');cpp.write_text(translation());exe=WORK/(label+'-'+mode+('.exe'if args.native else ''))
  if args.native:
   cmd=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe)])
   bat=WORK/(label+'.bat');bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+cmd+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=WORK,check=True)
  else:subprocess.run(['g++','-std=c++17','-Wno-multichar',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
  r=subprocess.run([str(exe)],capture_output=True,text=True,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=1'))
  (WORK/(label+'-'+mode+'.log')).write_text(r.stdout+r.stderr);assert r.returncode==0 and not r.stderr,r.stdout[-3000:]+r.stderr
  outputs[label]=r.stdout
 print(mode,'passed',len(outputs['candidate'].splitlines()),'ordered records; 288 cases',flush=True)
