#!/usr/bin/env python3
"""Replay complete public inspection owner and actual core value adapters."""
from pathlib import Path
import argparse,subprocess,re
ROOT=Path(__file__).resolve().parents[1];BASE='ae03a0c2'
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');p.add_argument('--core',type=Path,default=ROOT/'Drivables.cpp');args=p.parse_args()
WORK=ROOT/'build/core_to_10000/inspection_queries'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)
def block(s,n):
 m=re.search(r'^\t(?:static )?(?:const )?[^\n]+\b'+n+r'\([^;]*?\n\t\{',s,re.M);assert m,n;a=m.start();b=s.index('{',a)+1;d=1
 while d:d+=(s[b]=='{')-(s[b]=='}');b+=1
 return s[a:b]
old=subprocess.check_output(['git','show',BASE+':Drivables.cpp'],cwd=ROOT,text=True)
core=args.core.read_text()
assert 'namespace VehicleInspectionAccess' in core, 'select an integrated core or explicitly pass --core <preview/Drivables.cpp>'
def scope(s,marker):
 a=s.index(marker);b=s.index('{',a)+1;d=1
 while d:d+=(s[b]=='{')-(s[b]=='}');b+=1
 return s[a:b]
prefix=r'''
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include <xmmintrin.h>
#include <type_traits>
#include "internal/base_defs.h"
#else
#include <strings.h>
#define _stricmp strcasecmp
#endif
#include "drivables/Config.h"
#include "drivables/VehicleInspectionAccess.h"
#include "drivables/VehicleServicePolicy.h"
#include "drivables/HorseStaminaRuntime.h"
#include "dynamics/HavokBody.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>
#include <string>
static std::vector<std::string> events;
void Event(const char* name,UInt32 id){events.emplace_back(std::string(name)+":"+std::to_string(id));}
struct TESForm {UInt32 refID=0;UInt8 typeID=0;bool actor=false;bool IsActor(){Event("actor",refID);return actor;}};
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;void* parentCell=nullptr;
 bool deleted=false,dead=false,loaded=false,profile=false,hull=false,bumped=false;
 float baseHealth=100,health=100;
 bool IsDeleted(){Event("deleted",refID);return deleted;}
 bool GetDead(){Event("dead",refID);return dead;}
};
struct Actor:TESObjectREFR {
 struct Values {Actor* owner=nullptr;float GetBaseActorValue(UInt32 id){Event("base-av",id);return owner->baseHealth;}float GetActorValue(UInt32 id){Event("av",id);return owner->health;}}avOwner;
};
constexpr UInt8 kFormType_TESObjectREFR=61;constexpr UInt32 kAVCode_Health=16;
struct NiVector3;
#include "drivables/RideApi.h"
namespace Drivables {
Actor refs[32];Config profiles[32];
struct State {
 bool driving=false,driveActive=false;UInt32 vehRefID=0;
 struct{UInt32 id=0;UInt32 RefID()const{return id;}}aiNpc;
 Config cfg;
 struct{float speed=0,fvWX=0,fvWY=0;}planarMotion;
 struct{bool running=false;}engineDemand;
 HorseStamina::State livingMountStamina;
 struct{float seconds=0;bool rear=false;}mountTemperament;
};
using VehicleSessionState=State;
constexpr UInt32 kMaxAiSessions=8;
State s_playerSession,s_aiSessions[kMaxAiSessions],coast;
bool coastExists=false,nodeMutation=false;
UInt32 passenger[32]={};float resting[32]={},fuel[32]={};
TESForm* LookupForm(UInt32 id){Event("lookup",id);return id>0&&id<32?&refs[id]:nullptr;}
Config* ProfileForVehicle(TESObjectREFR* ref){Event("profile",ref->refID);return ref->profile?&profiles[ref->refID]:nullptr;}
void* GetVehicleNode(TESObjectREFR* ref){Event("node",ref->refID);if(nodeMutation)s_playerSession.planarMotion.speed+=13;return ref->loaded?ref:nullptr;}
const State* SessionForVehicle(UInt32 id){Event("session",id);if(s_playerSession.driveActive&&s_playerSession.vehRefID==id)return &s_playerSession;for(const State& s:s_aiSessions)if(s.driveActive&&s.vehRefID==id)return &s;return nullptr;}
const State* UnoccupiedCoastBank(UInt32 id){Event("coast",id);return coastExists&&coast.vehRefID==id?&coast:nullptr;}
UInt32 CompanionPassengerVehicle(UInt32 id){Event("passenger",id);return id<32?passenger[id]:0;}
namespace SeatOccupancy {UInt32 OccupantVehicle(UInt32 id){Event("passenger",id);return id<32?passenger[id]:0;}}
namespace OneBody {
 bool IsHull(UInt32 id){Event("hull",id);return id<32&&refs[id].hull;}
 bool IsBumped(UInt32 id){Event("bumped",id);return id<32&&refs[id].bumped;}
 float Health(UInt32 id){Event("hull-health",id);return refs[id].health;}
 float MaxHealth(UInt32 = 0){Event("max-health",0);return 160;}
}
struct VehPersist{float fuel=0;UInt8 tier=0;};VehPersist persisted[32];
VehPersist& Persist(UInt32 id,const Config&){Event("persist",id);return persisted[id];}
namespace HorseStaminaRuntime {float Resting(Actor* horse,const Config&,float*){Event("resting",horse->refID);return resting[horse->refID];}}
float RestingHorseStaminaNow(Actor* horse,float*,const Config* profile){return HorseStaminaRuntime::Resting(horse,*profile);}
'''
footer=r'''
float Number(unsigned n){switch(n%11){case 0:return -70;case 1:return 0;case 2:return 35;case 3:return 100;case 4:return 140;case 5:return std::numeric_limits<float>::infinity();case 6:return -std::numeric_limits<float>::infinity();case 7:return std::numeric_limits<float>::quiet_NaN();default:return float(n%1000)/7;}}
void Seed(unsigned n){
 s_playerSession={};for(auto& s:s_aiSessions)s={};coast={};coastExists=n%3==0;nodeMutation=n%5==0;
 for(UInt32 id=0;id<32;++id){
  refs[id]={};auto& r=refs[id];r.refID=id;r.actor=(n+id)%3==0;r.typeID=(n+id)%3==1?kFormType_TESObjectREFR:99;r.baseForm=(n+id)%7?&r:nullptr;r.parentCell=(n+id)%5?&r:nullptr;
  r.deleted=(n+id)%13==0;r.dead=(n+id)%9==0;r.loaded=(n+id)%4!=0;r.profile=(n+id)%6!=0;r.hull=(n+id)%8==0;r.bumped=(n+id)%3==0;
  r.baseHealth=Number(n+id);r.health=Number(n*3+id);r.avOwner.owner=&r;
  auto& c=profiles[id];c={};c.livingMount=(n+id)%4==0;c.mountStamina=(n+id)%5!=0;c.fuelOn=(n+id)%3!=0;c.fuelCap=Number(n+id*2);
  c.bicycle=(n+id)%7==0;c.motorcycle=(n+id)%7==1;c.hoverBike=(n+id)%7==2;c.fixedWing=(n+id)%7==3;c.boat=(n+id)%7==4;c.hoverRigidFlight=(n+id)%7==5;
  if((n+id)%2)std::strcpy(c.promptText,"Fly aircraft");
  passenger[id]=(id+n)%32;resting[id]=Number(n+id);persisted[id].fuel=Number(n*2+id);
 }
 for(unsigned i=0;i<10;++i){State& s=i==0?s_playerSession:i==9?coast:s_aiSessions[i-1];
  s.driving=(n+i)%3!=0;s.driveActive=(n+i)%4!=0;s.vehRefID=(n+i)%5==0?0:(n+i)%32;s.aiNpc.id=(n+i*3)%32;
  s.cfg.livingMount=(n+i)%3==0;s.cfg.havokDrive=(n+i)%3==1;s.planarMotion.speed=Number(n+i);s.planarMotion.fvWX=Number(n+i*2);s.planarMotion.fvWY=Number(n+i*3);s.engineDemand.running=(n+i)%2;
  s.livingMountStamina.initialized=(n+i)%3!=0;s.livingMountStamina.current=Number(n+i);s.mountTemperament.seconds=Number(n+i);s.mountTemperament.rear=(n+i)%7==0;
 }
 //Duplicate identities exercise first-slot precedence independently of driveActive.
 if(n%7==0)s_aiSessions[3].vehRefID=s_aiSessions[0].vehRefID;
 if(n%11==0)s_aiSessions[4].aiNpc.id=s_aiSessions[1].aiNpc.id;
 events.clear();
}
void Emit(float f){if(std::isnan(f))puts("value nan");else printf("value %.9g\n",f);}
void Check(unsigned n,UInt32 id){
 printf("case %u %lu\n",n,id);
 auto* raw=ApiResolveVehicle(id);printf("raw %lu\n",raw?raw->refID:0);
 auto* ref=ResolveDrivable(id);printf("ref %lu\n",ref?ref->refID:0);
 printf("identity %d %d %d %lu %lu %u\n",IsDrivableRef(id),ActorIsDriving(id),ActorIsRiding(id),ActorVehicle(id),VehicleDriver(id),unsigned(VehicleTypeForRef(id)));
 Emit(VehicleSpeed(id));printf("engine %d wreck %d panic %d\n",VehicleEngineRunning(id),VehicleWrecked(id),HorsePanicking(id));
 Emit(VehicleCondition(id));Emit(VehicleFuelCapacity(id));Emit(HorseStaminaForRef(id));Emit(MountStaminaFraction(id));Emit(VehicleHealth(id));Emit(VehicleFuel(id));
 Emit(VehicleBaseHealth(id<32?&refs[id]:nullptr));Emit(VehicleCurrentHealth(id<32?&refs[id]:nullptr));
 for(const auto& e:events)puts(e.c_str());
}
void Run(){for(unsigned n=0;n<256;++n)for(UInt32 id:{0UL,1UL,5UL,14UL,20UL,31UL,99UL}){Seed(n);Check(n,id);}puts("1792 complete query/caller cases passed");}
}
int main(){Drivables::Run();}
'''
classification=scope((ROOT/'drivables/VehicleServiceSnapshot.cpp').read_text(),'VehicleServicePolicy::VehicleClass VehicleClassFor(')
files={}
for label in ['before','after']:
 code=prefix+classification+'\n'
 if label=='before':
  names=['VehicleBaseHealth','VehicleCurrentHealth','ApiResolveVehicle','RideSessionForActor','ActorIsDriving','ActorIsRiding','ResolveDrivable','IsDrivableRef','ActorVehicle','VehicleDriver','VehicleMotionSession','VehicleSpeed','VehicleEngineRunning','VehicleWrecked','VehicleCondition','VehicleFuelCapacity','HorseStaminaForRef','HorsePanicking','VehicleHealth','MountStaminaFraction','VehicleFuel','VehicleTypeForRef']
  code+='\n'.join(block(old,n) for n in names)
 else:
  code+=scope(core,'namespace VehicleInspectionAccess')+'\n'
  s=(ROOT/'drivables/VehicleInspection.cpp').read_text();code+=s[s.index('namespace Drivables')+len('namespace Drivables'):].strip()[1:-1]
 cpp=WORK/(label+'.cpp');cpp.write_text(code+'\n'+footer);files[label]=cpp
modes=[('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
if args.native:modes=[('win32',['/O2','/fp:precise']),('rtc',['/Od','/RTC1'])]
def win(p):return subprocess.check_output(['wslpath','-w',str(p)],text=True).strip()
for mode,flags in modes:
 outputs=[]
 for label,cpp in files.items():
  exe=WORK/(label+'_'+mode+('.exe' if args.native else ''))
  if args.native:
   bat=WORK/(label+'_'+mode+'.bat');cmd=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
   bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+cmd+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True)
  else:subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
  output=subprocess.check_output([str(exe)]);(WORK/(label+'_'+mode+'.out')).write_bytes(output);outputs.append(output)
 assert outputs[0]==outputs[1],mode+' inspection query order/result differs'
 print(mode+': 1792 complete query/caller cases matched '+str(len(outputs[0]))+' bytes',flush=True)
