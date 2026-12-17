"""Replay complete explosion ownership, including the actual bank-scoped panic bridge."""
from pathlib import Path
import argparse
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from core_inventory import inventory
BASELINE='c87bcbe1'
def function(source,name):
 f=next(f for f in inventory(source)['functions'] if f['short']==name)
 return '\n'.join(source.splitlines()[f['start']-1:f['end']])+'\n'
def block(source,marker):
 start=source.index(marker);i=source.index('{',start)+1;depth=1
 while depth:depth+=(source[i]=='{')-(source[i]=='}');i+=1
 return source[start:i]
parser=argparse.ArgumentParser();parser.add_argument('--native',action='store_true');parser.add_argument('--core',type=Path,default=ROOT/'Drivables.cpp');args=parser.parse_args()
baseline=subprocess.check_output(['git','show',BASELINE+':Drivables.cpp'],cwd=ROOT,text=True)
current=args.core.read_text();header=(ROOT/'drivables/CoreState.h').read_text()
fixture=r'''
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstddef>
#include <map>
#include <set>
#include <vector>
#include <string>
#include <functional>
#include <limits>
#include <cmath>
#include <cstring>
#include <cassert>
#include <array>
#ifdef _MSC_VER
using UInt32=unsigned long;
#define NATIVE_EDX ,void*
#else
using UInt32=unsigned;
#define NATIVE_EDX
#define __thiscall
#define __fastcall
#define __declspec(x) __attribute__((aligned(16)))
#endif
using UInt8=unsigned char;
void Log(const char* format,...){
 if(!std::strcmp(format,"explosion damage hook installed (chained %08X)")){puts("explosion damage hook installed (chained boundary)");return;}
 va_list args;va_start(args,format);vprintf(format,args);putchar('\n');va_end(args);
}
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiAVObject {};
struct Motion {char prefix[0xCC]={};float bodyMassInv=.04f;};
struct hkpRigidBody {char prefix[0xE0]={};Motion motion;void UpdateMotion();};
static_assert(offsetof(hkpRigidBody,motion)+offsetof(Motion,bodyMassInv)==0x1AC);
constexpr unsigned kFormType_TESObjectREFR=1,kFormType_BGSExplosion=2;
struct TESForm {UInt32 refID=0;unsigned typeID=1;bool reference=false,actor=false;bool GetIsReference(){return reference;}bool IsActor(){return actor;}};
struct TESObjectREFR:TESForm {TESForm* baseForm=nullptr;NiVector3 position;void* parentCell=(void*)1;bool disabled=false,explosion=false;bool GetDisabled(){return disabled;}bool IsExplosion(){return explosion;}};
struct Actor:TESObjectREFR {};
struct Explosion:TESObjectREFR {float radius=500,unk100=100;};
struct BGSExplosion:TESForm {float force=60;};
namespace ShipWeapons {bool FlareAbsorbs(const NiVector3&,UInt32){return false;}}
namespace Drivables::HorseReactions {void Frighten(unsigned,float,int=0){}}
#include "drivables/SessionLimits.h"
#include "drivables/VehicleDamageFx.h"
#include "drivables/HorseExperiencePolicy.h"
#include "drivables/ExplosionDamage.h"
#include "drivables/ExplosionDamageAccess.h"
#include "dynamics/HavokBody.h"
UInt32 threadID=77,tick=1000;UInt32 GetCurrentThreadId(){return threadID;}UInt32 GetTickCount(){Log("tick %u",tick);return tick;}
namespace Drivables {
struct Config {bool combatDamage=true;float combatDamageMult=1;bool livingMount=false,mountGhoul=false,humanPowered=false,bicycle=false,motorcycle=false,damageFx=true,detonatesOnShot=false,critical=false,hangGlider=false;};
Config s_cfgGlobal;
struct VehicleSessionState {bool driving=false;UInt32 vehRefID=0;Config cfg;float heading=0,livingMountPanic=0,livingMountPanicControl=0,livingMountPanicAway=0,livingMountPanicCooldown=0;bool livingMountPanicRear=false;};
VehicleSessionState s_playerSession,s_aiSessions[kMaxAiSessions];VehicleSessionState* s_cur=&s_playerSession;
#define s_cfg (s_cur->cfg)
#define s_driving (s_cur->driving)
#define s_heading (s_cur->heading)
#define s_livingMountPanic (s_cur->livingMountPanic)
#define s_livingMountPanicAway (s_cur->livingMountPanicAway)
#define s_livingMountPanicRear (s_cur->livingMountPanicRear)
#define s_livingMountPanicCooldown (s_cur->livingMountPanicCooldown)
constexpr int kSeenSlots=32;struct Seen {UInt32 refID=0;};Seen s_seenVehicles[kSeenSlots];std::map<UInt32,int> s_parkedMotion;UInt32 s_liveVehicles[16]={};
std::map<UInt32,TESForm*> forms;std::map<UInt32,Config> profiles;std::map<UInt32,float> health;
std::set<UInt32> hulls,blocked,bumpDenied,noBody,noWrapper;std::map<UInt32,float> masses;std::vector<UInt32> damaged,pushed,ignited;
std::function<void()> onOriginal,onAfterOriginal;std::function<void(UInt32)> onBlocked;
UInt32 s_mainThreadId=77;float s_hkImpScale=2;hkpRigidBody nativeBody;UInt8 wrapper;NiAVObject root;UInt32 bodyID=0;
TESForm* LookupForm(UInt32 id){Log("lookup %u",id);auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
Config* ProfileForVehicle(TESObjectREFR* veh){Log("profile %u",veh->refID);auto it=profiles.find(veh->refID);return it==profiles.end()?nullptr:&it->second;}
namespace HorseOwnership {HorseExperiencePolicy::State Experience(UInt32 id){Log("experience %u",id);return HorseExperiencePolicy::Generate(id);}}
namespace OneBody {
 float Health(UInt32 id){Log("health %u %.6f",id,health[id]);return health[id];}
 void Damage(UInt32 id,float amount){Log("damage %u %.6f",id,amount);health[id]-=amount;damaged.push_back(id);}
 bool IsHull(UInt32 id){Log("hull %u",id);return hulls.count(id)!=0;}
 bool Bump(UInt32 id,float launch){Log("bump %u %.6f",id,launch);return !bumpDenied.count(id);}
 UInt32 CopyHullRefsAfter(UInt32 after,UInt32* out,UInt32 cap){UInt32 count=0;for(auto id:hulls)if(id>after&&count<cap)out[count++]=id;Log("page %u %u",after,count);return count;}
}
namespace VehicleFlames {
 bool UsesCriticalFire(const Config& config){Log("critical %u",config.critical);return config.critical;}
 void IgniteBlast(UInt32 id,UInt32 now){Log("ignite %u %u",id,now);ignited.push_back(id);}
}
namespace VehicleFlameAccess {void VisitKnown(void(*visit)(UInt32,void*),void* context);}
namespace Dynamite {
 void ApplyExplosion(Explosion* explosion,void(__thiscall* original)(Explosion*)){Log("dynamite before");original(explosion);if(onAfterOriginal)onAfterOriginal();Log("dynamite after");}
 bool BlastBlocked(Explosion* explosion,unsigned id){Log("blocked %u %u",explosion->refID,id);if(onBlocked)onBlocked(id);return blocked.count(id)!=0;}
}
UInt8* HkResolveBody(TESObjectREFR* veh,UInt8** out,NiAVObject** scene){Log("body %u",veh->refID);bodyID=veh->refID;nativeBody.motion.bodyMassInv=masses[bodyID];*out=noWrapper.count(bodyID)?nullptr:&wrapper;*scene=&root;return noBody.count(bodyID)?nullptr:(UInt8*)&nativeBody;}
void __fastcall Original(Explosion* explosion NATIVE_EDX){Log("original %u",explosion?explosion->refID:0);if(onOriginal)onOriginal();}
void __fastcall Activate(void* body NATIVE_EDX){assert(body==&nativeBody);Log("activate %u",bodyID);}
void __fastcall Linear(void* world NATIVE_EDX,float* value){assert(world==&wrapper);assert(((std::uintptr_t)value%16)==0);Log("linear %u %.6f %.6f %.6f %.1f",bodyID,value[0],value[1],value[2],value[3]);pushed.push_back(bodyID);}
void __fastcall Angular(void* world NATIVE_EDX,float* value){assert(world==&wrapper);assert(((std::uintptr_t)value%16)==0);Log("angular %u %.6f %.6f %.6f %.1f",bodyID,value[0],value[1],value[2],value[3]);}
float __fastcall GetDamage(Explosion* explosion NATIVE_EDX){Log("native damage %u",explosion->refID);explosion->unk100=130;return explosion->unk100;}
const auto kFunc_ActivateEntity=(std::uintptr_t)&Activate,kFunc_ApplyLinearImpulse=(std::uintptr_t)&Linear;
constexpr float kHavokPerGameVel=.0699219f;
bool installOK=true;std::uintptr_t installedHook=0;
struct CallDetour {bool ReplaceCall(UInt32 site,std::uintptr_t hook){Log("install %08X %u",site,installOK);installedHook=hook;return installOK;}std::uintptr_t GetOverwrittenAddr(){return(std::uintptr_t)&Original;}};
}
template<class R> R ThisCall(std::uintptr_t address,void* self){if(address==0x9B0F80)address=(std::uintptr_t)&Drivables::GetDamage;return((R(__thiscall*)(void*))address)(self);}
template<class R,class T> R ThisCall(std::uintptr_t address,void* self,T* value){if(address==0x9B0CF0)address=(std::uintptr_t)&Drivables::Angular;return((R(__thiscall*)(void*,T*))address)(self,value);}
void hkpRigidBody::UpdateMotion(){ThisCall<void>(Drivables::kFunc_ActivateEntity,this);}
'''
common='namespace Drivables {\n'
config=(ROOT/'drivables/Config.h').read_text()
for name in ['IsPedalBike','IsMotorized']:common+=function(config,name)
common+=block(header,'\tstruct BankScope')+';\n'+function(header,'AnySessionDriving')
common+=function(baseline,'VisitKnownVehicleIDs')+function(baseline,'FrightenLivingMount')+'}\n'
old=fixture+common+'namespace Drivables {constexpr UInt32 kIncineratorFireBurst=0x001519F0;\n'+block(baseline,'\tnamespace ExplosionVehicle')+'}\nnamespace Subject=Drivables::ExplosionVehicle;\n'
owner=(ROOT/'drivables/ExplosionDamage.cpp').read_text();owner='\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
new=fixture+common+'namespace Drivables {\n'
# Qualified names are retained by the lexical extractor, while short names identify them.
for name in ['VisitKnown','DamageEnabled','DamageMultiplier','FrightenRiddenMounts']:new+=function(current,name)
new+='}\n'+owner+'\nnamespace Subject=Drivables::ExplosionDamage;\n'
if 'MountTemperament::Frighten(' in current:
 new=new.replace(function(baseline,'FrightenLivingMount'),function(current,'FrightenLivingMount'),1)
 new=new.replace('struct Actor:TESObjectREFR {};', '''struct Actor:TESObjectREFR {struct {float GetActorValue(UInt32){return 100;}}avOwner;};
struct PlayerCharacter:Actor {Actor* GetCombatTarget(){return nullptr;}};
constexpr UInt32 kAVCode_Health=16;
#include "drivables/MountTemperament.h"
#include "drivables/LivingMount.h"''')
 new=new.replace('float heading=0,livingMountPanic=0,livingMountPanicControl=0,livingMountPanicAway=0,livingMountPanicCooldown=0;bool livingMountPanicRear=false;',
     'float heading=0;MountTemperament::State mountTemperament{0};')
 temperament=(ROOT/'drivables/MountTemperament.cpp').read_text()
 new+='\n'+'\n'.join(line for line in temperament.splitlines() if not line.startswith('#include'))+'\n'
# Host pointers are wider; this is only the instrumented detour/log boundary.
if not args.native:
 old=old.replace('(UInt32)ApplyDamageHook','(std::uintptr_t)ApplyDamageHook').replace('(UInt32)s_originalApplyDamage','(std::uintptr_t)s_originalApplyDamage')
 new=new.replace('(UInt32)ApplyDamageHook','(std::uintptr_t)ApplyDamageHook').replace('(UInt32)s_originalApplyDamage','(std::uintptr_t)s_originalApplyDamage')
scenarios=r'''
using namespace Drivables;
Explosion blast,replacement;BGSExplosion base;TESForm bad;TESObjectREFR vehicles[110];std::array<Actor,1+kMaxAiSessions> horses;
void Install(){
#ifdef OWNER
 Subject::InitHooks(77);
#else
 Subject::Install();
#endif
}
void Fire(Explosion* current=&blast){
#ifdef _MSC_VER
 ((void(__thiscall*)(Explosion*))installedHook)(current);
#else
 Subject::ApplyDamageHook(current,nullptr);
#endif
}
void Reset(unsigned label){
 Log("case %u",label);forms.clear();profiles.clear();health.clear();hulls.clear();blocked.clear();bumpDenied.clear();noBody.clear();noWrapper.clear();masses.clear();damaged.clear();pushed.clear();ignited.clear();onOriginal=nullptr;onAfterOriginal=nullptr;onBlocked=nullptr;
 s_cfgGlobal={};s_playerSession={};for(auto& bank:s_aiSessions)bank={};s_cur=&s_playerSession;for(auto& seen:s_seenVehicles)seen={};s_parkedMotion.clear();for(auto& id:s_liveVehicles)id=0;
 threadID=77;s_hkImpScale=2;tick=1000+label;base={};base.refID=500;base.typeID=kFormType_BGSExplosion;
 blast={};blast.refID=800;blast.reference=true;blast.explosion=true;blast.baseForm=&base;forms[800]=&blast;
 replacement=blast;replacement.unk100=77;replacement.position={25,-15,80};
 bad={};bad.refID=800;bad.typeID=99;
 for(unsigned i=0;i<110;++i){auto& v=vehicles[i];v={};v.refID=100+i;v.reference=true;v.position={(float)i*4,20,0};forms[v.refID]=&v;health[v.refID]=100;profiles[v.refID]={};masses[v.refID]=.02f;}
 for(unsigned i=0;i<horses.size();++i){auto& h=horses[i];h={};h.refID=900+i;h.reference=true;h.actor=true;h.position={(float)i*80,15,20};forms[h.refID]=&h;}
}
void Mount(unsigned index,unsigned horse){assert(index<=kMaxAiSessions&&horse<horses.size());auto& b=index?s_aiSessions[index-1]:s_playerSession;b.driving=true;b.vehRefID=horses[horse].refID;b.cfg.livingMount=true;b.heading=.75f;}
void Dump(){Log("state logs %u health %zu pushed %zu ignited %zu",Subject::s_logs,damaged.size(),pushed.size(),ignited.size());for(unsigned i=0;i<1+kMaxAiSessions;++i){auto& b=i?s_aiSessions[i-1]:s_playerSession;Log("panic %u %.6f %.6f %.6f %.6f %u",i,b.livingMountPanic,b.livingMountPanicControl,b.livingMountPanicAway,b.livingMountPanicCooldown,b.livingMountPanicRear);}assert(s_cur==&s_playerSession);}
int main(){
 installOK=false;Install();installOK=true;Install();
 for(unsigned c=0;c<15;++c){Reset(c);hulls.insert(100);Mount(0,0);
  if(c==0)Fire(nullptr);
  else {if(c==1)onOriginal=[](){forms.erase(800);};if(c==2)onOriginal=[](){forms[800]=&bad;};if(c==3)onOriginal=[](){blast.explosion=false;};if(c==4)onAfterOriginal=[](){forms[800]=&replacement;};if(c==5)onAfterOriginal=[](){forms.erase(800);};if(c==6)threadID=88;if(c==7)blast.baseForm=nullptr;if(c==8)base.typeID=99;if(c==9)base.refID=0x001519F0;if(c==10)blast.radius=0;if(c==11)blast.radius=-1;if(c==12)blast.radius=std::numeric_limits<float>::quiet_NaN();if(c==13)blast.radius=std::numeric_limits<float>::infinity();if(c==14)blast.unk100=-1;Fire();}Dump();
 }
 for(unsigned c=0;c<13;++c){Reset(20+c);hulls.insert(100);blast.unk100=200;auto& p=profiles[100];
  if(c==0)p.detonatesOnShot=true;if(c==1)p.damageFx=false;if(c==2)p.livingMount=true;if(c==3)p.humanPowered=true;if(c==4){p.bicycle=true;p.motorcycle=false;}if(c==5){p.bicycle=true;p.motorcycle=true;}if(c==6)p.critical=true;if(c==7)profiles.erase(100);if(c==8)health[100]=0;if(c==9)health[100]=.5f;if(c==10)s_cfgGlobal.combatDamage=false;if(c==11)s_cfgGlobal.combatDamageMult=-1;if(c==12)blast.unk100=std::numeric_limits<float>::quiet_NaN();Fire();Dump();
 }
 for(unsigned c=0;c<12;++c){Reset(40+c);hulls.insert(100);s_cfgGlobal.combatDamage=false;auto& v=vehicles[0];
  if(c==0){s_playerSession.driving=true;s_playerSession.vehRefID=100;}if(c==1)bumpDenied.insert(100);if(c==2)noBody.insert(100);if(c==3)noWrapper.insert(100);if(c==4)masses[100]=0;if(c==5)masses[100]=-1;if(c==6)masses[100]=std::numeric_limits<float>::quiet_NaN();if(c==7)v.position={0,0,0};if(c==8)v.position={20,-40,-100};if(c==9)s_hkImpScale=.125f;if(c==10)base.force=1;if(c==11)base.force=500;Fire();Dump();
 }
 Reset(60);for(UInt32 i=100;i<200;++i)hulls.insert(i);s_seenVehicles[0].refID=101;s_seenVehicles[1].refID=100;s_seenVehicles[2].refID=101;s_seenVehicles[3].refID=777;s_parkedMotion[102]=1;s_liveVehicles[0]=103;s_playerSession.driving=true;s_playerSession.vehRefID=104;s_aiSessions[0].driving=true;s_aiSessions[0].vehRefID=105;
 vehicles[6].parentCell=nullptr;vehicles[7].disabled=true;vehicles[8].actor=true;vehicles[9].typeID=99;vehicles[10].position.x=600;vehicles[11].position.x=std::numeric_limits<float>::quiet_NaN();forms.erase(112);blocked.insert(113);onBlocked=[](UInt32 id){if(id==100){s_cfgGlobal.combatDamage=false;}if(id==103){s_cfgGlobal.combatDamage=true;s_cfgGlobal.combatDamageMult=1.75f;}};Fire();assert(damaged.size()<=32);Dump();
 Reset(61);hulls.insert(100);vehicles[0].position={300,400,-60};Fire();assert(damaged.empty());Dump();
 Reset(62);hulls.insert(100);vehicles[0].position={std::numeric_limits<float>::infinity(),0,0};Fire();assert(damaged.empty());Dump();
 for(unsigned c=0;c<8;++c){Reset(70+c);s_cfgGlobal.combatDamage=false;base.force=0;for(unsigned i=0;i<1+kMaxAiSessions;++i)Mount(i,i);if(c==0)s_aiSessions[1].driving=false;if(c==1)s_aiSessions[1].cfg.livingMount=false;if(c==2)s_aiSessions[1].vehRefID=0;if(c==3)horses[2].actor=false;if(c==4)horses[2].parentCell=nullptr;if(c==5)horses[2].position.x=2000;if(c==6)s_aiSessions[1].livingMountPanicCooldown=2;if(c==7)forms.erase(902);Fire();Dump();}
 Reset(79);s_cfgGlobal.combatDamage=false;base.force=0;Mount(kMaxAiSessions,kMaxAiSessions);horses.back().position={0,15,20};Fire();assert(s_aiSessions[kMaxAiSessions-1].livingMountPanic>0);Dump();
 Reset(80);hulls.insert(100);s_cfgGlobal.combatDamage=false;base.force=0;for(unsigned i=0;i<103;++i)Fire();Dump();UInt32 logs=Subject::s_logs;Install();assert(Subject::s_logs==logs);Fire();Dump();
 Reset(81);hulls.insert(100);onOriginal=[](){s_cfgGlobal.combatDamage=false;base.force=0;};Fire();Dump();
}
'''
work=ROOT/'build/core_to_5000/explosion_damage';work.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(prefix='explosion-',dir=work if args.native else None) as folder:
 folder=Path(folder);modes=[('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
 for mode,flags in modes:
  outputs=[]
  for name,code in [('baseline',old),('owner',new)]:
   cpp=folder/(name+'.cpp');exe=folder/(name+'-'+mode+('.exe' if args.native else ''));cpp.write_text(('#define OWNER\n' if name=='owner' else '')+code+scenarios)
   if name=='owner' and 'MountTemperament::Frighten(' in current:
    candidate=cpp.read_text()
    for before,after in [('livingMountPanicControl','riderControl'),('livingMountPanicAway','away'),('livingMountPanicCooldown','cooldown'),('livingMountPanicRear','rear'),('livingMountPanic','seconds')]:
     candidate=candidate.replace('->'+before,'->mountTemperament.'+after).replace('.'+before,'.mountTemperament.'+after)
    cpp.write_text(candidate)
   if args.native:
    def windows(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
    bat=folder/(name+'-'+mode+'.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe)])
    bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
    subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=folder,check=True)
   else:subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
   outputs.append(subprocess.check_output([str(exe)]))
  if outputs[0]!=outputs[1]:
   import difflib
   raise AssertionError(''.join(difflib.unified_diff(outputs[0].decode().splitlines(True),outputs[1].decode().splitlines(True)))[:12000])
  print(mode+': exact event/state replay matches '+BASELINE+' ('+str(len(outputs[0].splitlines()))+' records)')
