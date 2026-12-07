"""Replay the complete flame owner against its frozen core implementation."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BASELINE = '4377c7ce'
sys.path.insert(0, str(ROOT / 'tools'))
from core_inventory import inventory


def function(source, name):
    span = next(f for f in inventory(source)['functions'] if f['short'] == name)
    return '\n'.join(source.splitlines()[span['start'] - 1:span['end']]) + '\n'


fixture = r'''
#include "drivables/Config.h"
#include "drivables/VehicleDamageFx.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <cstdio>
#include <type_traits>
struct NiVector3 {float x=0,y=0,z=0;};
struct NiAVObject {struct {NiVector3 translate;} m_transformWorld;};
constexpr unsigned kFormType_TESObjectREFR=1,kFormType_BGSProjectile=2,kAVCode_FireResist=3;
struct TESForm {unsigned typeID=kFormType_TESObjectREFR;UInt32 refID=0;};
struct TESObjectREFR:TESForm {
 NiVector3 position;void* parentCell=this;bool disabled=false,actor=false,registered=true,node=true;
 bool GetDisabled(){return disabled;}bool IsActor(){return actor;}
};
struct Actor:TESObjectREFR {unsigned lifeState=0;bool GetDead(){return lifeState==1||lifeState==2;}};
struct PlayerCharacter:Actor {static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}};
struct EffectSetting {unsigned resistType=0;};
struct EffectItem {EffectSetting* setting=nullptr;};
struct EffectNode {EffectItem* data=nullptr;EffectNode* next=nullptr;};
struct EffectList {EffectNode head;EffectNode* Head(){return &head;}};
struct EnchantmentItem {struct {struct {EffectList list;} list;} magicItem;};
struct BGSProjectile:TESForm {enum{eProjType_Flame=4};unsigned type=0;};
struct TESObjectWEAP:TESForm {BGSProjectile* projectile=nullptr;struct {EnchantmentItem* enchantItem=nullptr;} enchantable;};
struct Projectile:TESObjectREFR {TESObjectWEAP* sourceWeap=nullptr;TESObjectREFR* sourceRef=nullptr;};
std::vector<std::string> events;
std::string Value(const char* value){return value;}
template<class T> std::string Value(T value){return std::to_string(value);}
template<class... T> void Log(const char* text,T... args){std::string line=text;((line+='|'+Value(args)),...);events.push_back(line);}
unsigned now=1000;
UInt32 GetTickCount(){return now;}
std::uint32_t Bits(float value){std::uint32_t bits;std::memcpy(&bits,&value,4);return bits;}
#include "drivables/VehicleDamageFrame.h"
namespace Drivables {
namespace TankFlameStream { bool IsSource(UInt32, Projectile*) { return false; } }
std::map<UInt32,Actor> refs;
std::map<UInt32,Config> profiles;
std::map<UInt32,float> health;
std::map<UInt32,UInt32> profileIDs;
std::map<UInt32,NiAVObject> roots;
struct Session {bool driving=false;UInt32 vehRefID=0;};
Session s_playerSession,s_aiSessions[3];constexpr unsigned kMaxAiSessions=3;
struct Seen {UInt32 refID=0;};Seen s_seenVehicles[4];constexpr unsigned kSeenSlots=4;
std::map<UInt32,unsigned> s_parkedMotion;
UInt32 s_liveVehicles[16]={};
std::vector<UInt32> hullIDs;
bool effectsAvailable=true;unsigned evictOnDamage=0,evictOnTyre=0,frameNumber=20;
void ForgetFlame(UInt32);
float PrepareHullFireDamage(UInt32,UInt32,float,float);
TESForm* LookupForm(UInt32 id){Log("lookup",id);auto it=refs.find(id);return it==refs.end()?nullptr:&it->second;}
Config* ProfileForForm(UInt32 id){Log("profile form",id);auto it=profiles.find(id);return it==profiles.end()?nullptr:&it->second;}
Config* ProfileForVehicle(TESObjectREFR* ref){Log("profile ref",ref->refID);auto it=profileIDs.find(ref->refID);return it==profileIDs.end()?nullptr:ProfileForForm(it->second);}
bool IsRegisteredVehicleActor(TESObjectREFR* ref){Log("registered",ref->refID);return ref->registered;}
namespace OneBody {
float MaxHealth(UInt32 = 0){return 1600;}
float Health(UInt32 id){auto it=health.find(id);return it==health.end()?0:it->second;}
bool IsHull(UInt32 id){return health.count(id)!=0;}
UInt32 ProfileFormForHull(UInt32 id){auto it=profileIDs.find(id);return it==profileIDs.end()?0:it->second;}
UInt32 ProfileFormForRef(TESObjectREFR* ref){return profileIDs.count(ref->refID)?profileIDs[ref->refID]:0;}
UInt32 CopyHullRefsAfter(UInt32 after,UInt32* output,UInt32 capacity){
 UInt32 count=0;for(UInt32 id:hullIDs)if(id>after&&count<capacity)output[count++]=id;return count;
}
float Damage(UInt32 id,float amount,bool allowFire=true){
 Log("damage",id,Bits(amount),allowFire);auto it=health.find(id);if(it==health.end()||amount<=0)return Health(id);
 if(allowFire)amount=PrepareHullFireDamage(id,profileIDs[id],it->second,amount);
 float before=it->second;it->second=std::max(0.0f,before-amount);if(before>0&&it->second<=0)Log("queue wreck",id);return it->second;
}
}
bool BuildDamageFrame(TESObjectREFR* ref,DamageFrame& frame){
 Log("frame",ref->refID);if(!ref->node)return false;
 auto& node=roots[ref->refID];node.m_transformWorld.translate=ref->position;frame.root=&node;
 frame.box={-50,50,-100,100,-20,100};return true;
}
NiVector3 DamageFrameLocal(const DamageFrame& frame,const NiVector3& position,bool point){
 assert(point);auto at=frame.root->m_transformWorld.translate;return {position.x-at.x,position.y-at.y,position.z-at.z};
}
namespace DamageVisuals {
 bool PlayFlames(TESObjectREFR* ref,float duration){Log("flames",ref->refID,Bits(duration));return effectsAvailable;}
 void StopFlames(TESObjectREFR* ref){Log("stop flames",ref->refID);}
 void UpdateSmoke(TESObjectREFR* ref,bool enabled,float fraction,bool engine,UInt32 frame){Log("smoke",ref?ref->refID:0,enabled,Bits(fraction),engine,frame);}
}
namespace ExposedEngineFx {void Impact(TESObjectREFR* ref,const NiVector3& point,float strength){Log("impact",ref->refID,Bits(point.x),Bits(strength));}}
bool CombatHullFlameDamage(TESObjectREFR* ref,Projectile*){
 Log("contact damage",ref->refID);if(evictOnDamage){ForgetFlame(ref->refID);evictOnDamage=0;}
 return OneBody::Damage(ref->refID,12)<1600;
}
bool TyreHitCheck(TESObjectREFR* ref,const NiVector3& point){
 Log("tyre point",ref->refID,Bits(point.x));if(evictOnTyre){ForgetFlame(ref->refID);evictOnTyre=0;}return ref->registered;
}
bool TyreRayHitCheck(TESObjectREFR* ref,const NiVector3& origin,const NiVector3& direction,float range){
 Log("tyre ray",ref->refID,Bits(origin.x),Bits(direction.y),Bits(range));if(evictOnTyre){ForgetFlame(ref->refID);evictOnTyre=0;}return ref->registered;
}
UInt32 s_updateFrame=20;
}
'''

names = ['VisitKnownVehicleIDs', 'UsesCriticalVehicleFire', 'PrepareHullFireDamage',
         'UpdateVehicleDamageSmoke', 'FlameVehicleRef', 'FlameSourceVehicle',
         'FlameDamageKind', 'VehicleAtFlamePoint', 'FlameVehicleContact',
         'FlameImpactVehicle', 'FlameBoxHalfReach', 'FlameSpread', 'FlameBurnUpdate']
baseline = subprocess.check_output(['git', 'show', BASELINE + ':Drivables.cpp'], cwd=ROOT, text=True)
old = fixture + r'''
namespace Drivables {
struct FlameRay {NiVector3 origin,direction;float range;};
static std::map<UInt32,VehicleDamageFx::FlameContactState> s_vehicleFlameContact;
static UInt32 s_flameContactLogs=0,s_flameBurnLogs=0;
'''
old += '\n'.join(function(baseline, name) for name in names)
# Burning hulls now read their profile even before the critical threshold.
old = old.replace('state.criticalFire ? ProfileForVehicle(veh) : nullptr',
                  'state.criticalFire ? ProfileForVehicle(veh) : hull ? ProfileForForm(OneBody::ProfileFormForHull(refID)) : nullptr')
old += r'''
void ForgetFlame(UInt32 id){s_vehicleFlameContact.erase(id);}
void ResetFlame(){s_vehicleFlameContact.clear();}
void IgniteBlast(UInt32 id,UInt32 tick){auto& state=s_vehicleFlameContact[id];VehicleDamageFx::IgniteFlame(state,tick);state.cookOffTick=tick+VehicleDamageFx::BlastCookOffDelay(id);Log("blast: %08X gutted, cook-off at %u",id,state.cookOffTick);}
auto& Contacts(){return s_vehicleFlameContact;}
UInt32 ContactLogs(){return s_flameContactLogs;}
UInt32 BurnLogs(){return s_flameBurnLogs;}
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--core', type=Path, default=ROOT / 'Drivables.cpp')
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
core = args.core.read_text()
assert 'void VehicleFlameAccess::VisitKnown' in core, 'select integrated core or integration preview'
owner = (ROOT / 'drivables/VehicleFlames.cpp').read_text()
owner = '\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
new = fixture + '#include "drivables/VehicleFlames.h"\n#include "drivables/VehicleFlameAccess.h"\n'
if 'ParkedDiscovery::Visit(' in core:
    new += 'namespace Drivables::ParkedDiscovery {\n' + function((ROOT / 'drivables/ParkedDiscovery.cpp').read_text(), 'Visit') + '}\n'
new += 'namespace Drivables {\n' + '\n'.join(function(core, name) for name in
        ['VisitKnownVehicleIDs', 'VisitKnown', 'IsSource', 'PrepareHullFireDamage', 'UpdateVehicleDamageSmoke']) + '}\n'
new += owner + r'''
namespace Drivables {
using FlameRay=VehicleFlames::Ray;
void ForgetFlame(UInt32 id){VehicleFlames::Forget(id);}
void ResetFlame(){VehicleFlames::Reset();}
void IgniteBlast(UInt32 id,UInt32 tick){VehicleFlames::IgniteBlast(id,tick);}
auto& Contacts(){return VehicleFlames::s_contacts;}
UInt32 ContactLogs(){return VehicleFlames::s_flameContactLogs;}
UInt32 BurnLogs(){return VehicleFlames::s_flameBurnLogs;}
auto FlameVehicleRef(TESObjectREFR* ref){return VehicleFlames::Eligible(ref);}
auto FlameDamageKind(Projectile* proj,TESForm* form){return VehicleFlames::DamageKind(proj,form);}
auto FlameImpactVehicle(TESObjectREFR* ref,const NiVector3& pos,Projectile* proj){return VehicleFlames::ImpactVehicle(ref,pos,proj);}
void FlameVehicleContact(TESObjectREFR* ref,Projectile* proj,const NiVector3& point,const char* path,const FlameRay* ray){VehicleFlames::Contact(ref,proj,point,path,ray);}
void FlameBurnUpdate(float dt){VehicleFlames::Update(dt);}
}
'''

scenarios = r'''
using namespace Drivables;
void Dump(){
 Log("snapshot",now,ContactLogs(),BurnLogs(),Contacts().size());
 for(auto& entry:Contacts()){
  auto& s=entry.second;Log("state",entry.first,s.lastContactTick,s.exposureMs,s.gapMs,s.nextDamageTick,s.nextTyreTick,s.burnUntilTick,s.shaderUntilTick,s.shaderRetryTick,s.cookOffTick,s.nextChainTick,s.active,s.burning,s.criticalFire,Bits(s.criticalSeconds));
 }
 for(auto& entry:health)Log("health",entry.first,Bits(entry.second));
 for(auto& event:events)std::puts(event.c_str());events.clear();
}
Actor& Add(UInt32 id,float x=0,float hp=1600){
 Actor& ref=refs[id];ref={};ref.refID=id;ref.position={x,0,0};health[id]=hp;profileIDs[id]=1;hullIDs.push_back(id);std::sort(hullIDs.begin(),hullIDs.end());return ref;
}
void Reset(){
 ResetFlame();refs.clear();profiles.clear();health.clear();profileIDs.clear();roots.clear();hullIDs.clear();s_parkedMotion.clear();
 s_playerSession={};for(auto& s:s_aiSessions)s={};for(auto& s:s_seenVehicles)s={};for(auto& id:s_liveVehicles)id=0;
 profiles[1]=Config();profiles[1].damageFx=true;effectsAvailable=true;evictOnDamage=evictOnTyre=0;now=1000;
}
int main(){
 Reset();BGSProjectile base;TESObjectWEAP weapon;Projectile projectile;EnchantmentItem enchantment;
 base.typeID=kFormType_BGSProjectile;base.type=BGSProjectile::eProjType_Flame;
 assert(FlameDamageKind(nullptr,&base)==1);base.type=0;assert(FlameDamageKind(nullptr,&base)==0);
 projectile.sourceWeap=&weapon;weapon.projectile=&base;base.type=BGSProjectile::eProjType_Flame;
 assert(FlameDamageKind(&projectile,nullptr)==2);base.type=0;assert(FlameDamageKind(&projectile,nullptr)==0);
 weapon.enchantable.enchantItem=&enchantment;EffectSetting setting;EffectItem item{&setting};EffectNode nodes[34];
 auto& head=enchantment.magicItem.list.list.head;head=nodes[0];EffectNode* previous=&head;
 for(unsigned i=0;i<34;++i){nodes[i]={nullptr,nullptr};previous->next=&nodes[i];previous=&nodes[i];}
 nodes[31].data=&item;setting.resistType=kAVCode_FireResist;assert(FlameDamageKind(&projectile,nullptr)==0);
 nodes[30].data=&item;assert(FlameDamageKind(&projectile,nullptr)==3);nodes[30].data=nullptr;
 nodes[5].data=&item;item.setting=nullptr;assert(FlameDamageKind(&projectile,nullptr)==0);item.setting=&setting;
 nodes[33].next=&nodes[0];assert(FlameDamageKind(&projectile,nullptr)==3);nodes[5].data=nullptr;assert(FlameDamageKind(&projectile,nullptr)==0);nodes[33].next=nullptr;
 Log("classification passed");
 auto& a=Add(1);assert(FlameVehicleRef(&a)==&a);a.disabled=true;assert(!FlameVehicleRef(&a));a.disabled=false;
 a.actor=true;for(unsigned dead=0;dead<4;++dead){a.lifeState=dead;assert(bool(FlameVehicleRef(&a))==(dead!=1&&dead!=2));}
 a.lifeState=0;a.registered=false;assert(!FlameVehicleRef(&a));a.registered=true;a.actor=false;health[1]=0;assert(!FlameVehicleRef(&a));Dump();
 for(unsigned mode=0;mode<6;++mode){
  Reset();auto& target=Add(100);Add(101,400);projectile.sourceRef=mode==0?PlayerCharacter::GetSingleton():nullptr;
  s_playerSession={true,100};if(mode==1)profiles[1].damageFx=false;if(mode==2)profiles[1].livingMount=true;
  FlameRay ray{{1,2,3},{0,1,0},1000};
  for(unsigned contact=0;contact<20;++contact){now=1000+contact*125;if(mode==3&&contact==4)evictOnDamage=1;if(mode==4&&contact==6)evictOnTyre=1;
   FlameVehicleContact(&target,&projectile,{20,0,0},contact%2?"impact":"ray",contact%2?nullptr:&ray);FlameBurnUpdate(.125f);}
  FlameVehicleContact(nullptr,&projectile,{},"null",nullptr);FlameVehicleContact(&target,nullptr,{},"null",nullptr);Dump();
 }
 Reset();projectile.sourceRef=PlayerCharacter::GetSingleton();Add(100);Add(200,30);Add(300,3000);Add(400,10);
 s_playerSession={true,100};s_aiSessions[0]={true,200};s_seenVehicles[1]={200};s_parkedMotion[400]=1;s_liveVehicles[1]=300;
 auto found=FlameImpactVehicle(nullptr,{},&projectile);assert(found&&found->refID==400);Log("nearest",found->refID);
 assert(FlameImpactVehicle(&refs[100],{},&projectile)==&refs[100]);refs[400].node=false;
 found=FlameImpactVehicle(nullptr,{},&projectile);assert(found&&found->refID==200);refs[200].parentCell=nullptr;
 assert(!FlameImpactVehicle(nullptr,{},&projectile));Dump();
 for(unsigned mode=0;mode<8;++mode){
  Reset();auto& target=Add(100);Config& config=profiles[1];
  if(mode==0)config.damageFx=false;if(mode==1)config.boat=true;if(mode==2)config.livingMount=true;if(mode==3)config.detonatesOnShot=true;if(mode==4)profileIDs[100]=99;
  OneBody::Damage(100,1360);OneBody::Damage(100,5000);UpdateVehicleDamageSmoke(&target,config,OneBody::Health(100)/1600,true);
  for(unsigned i=0;i<10;++i){now+=1000;FlameBurnUpdate(1);}
  Dump();
 }
 Reset();auto& restored=Add(100,0,240);UpdateVehicleDamageSmoke(&restored,profiles[1],.15f);assert(Contacts()[100].criticalFire);
 UpdateVehicleDamageSmoke(&restored,profiles[1],.15f);profiles[1].damageFx=false;FlameBurnUpdate(.1f);assert(!Contacts()[100].burning);Dump();
 for(unsigned mode=0;mode<7;++mode){
  Reset();Add(100,0,700);Add(200,80,900);Add(300,170,1000);s_seenVehicles[0]={200};s_liveVehicles[0]=300;
  VehicleDamageFx::IgniteFlame(Contacts()[100],now);if(mode==0)effectsAvailable=false;
  if(mode==1)refs[100].disabled=true;if(mode==2)refs[100].parentCell=nullptr;if(mode==3)refs.erase(100);
  if(mode==4)IgniteBlast(100,now);if(mode==5)profiles[1].damageFx=false;
  for(unsigned i=0;i<15;++i){now+=1000;FlameBurnUpdate(.5f);}Dump();
 }
 Reset();for(unsigned i=1;i<=130;++i)Add(i,float(i)*10000);s_playerSession={true,1};s_aiSessions[1]={true,2};s_seenVehicles[0]={3};s_parkedMotion[4]=1;s_liveVehicles[0]=5;
 auto distant=FlameImpactVehicle(nullptr,{1300000,0,0},nullptr);assert(distant&&distant->refID==130);Dump();
 Reset();Add(100);Add(200,1000);now=0xFFFFFF00u;VehicleDamageFx::IgniteFlame(Contacts()[100],now);IgniteBlast(200,now);
 for(unsigned i=0;i<30;++i){now+=250;FlameBurnUpdate(.25f);}Dump();
 Reset();Add(100);Contacts()[100].active=true;Contacts()[100].lastContactTick=now;FlameBurnUpdate(.1f);assert(Contacts().size()==1);
 now+=451;FlameBurnUpdate(.1f);assert(Contacts().empty());IgniteBlast(100,now);ForgetFlame(100);assert(Contacts().empty());ResetFlame();Dump();
}
'''

work = ROOT / 'build/core_to_5000/vehicle_flames'
work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='flames-', dir=work if args.native else None) as folder:
    folder = Path(folder)
    modes = ([('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])] if args.native else
             [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])])
    for mode, flags in modes:
        outputs = []
        for name, code in [('baseline', old), ('owner', new)]:
            cpp = folder / (name + '.cpp')
            exe = folder / (name + '-' + mode + ('.exe' if args.native else ''))
            cpp.write_text(code + scenarios)
            if args.native:
                def windows(path):
                    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
                bat = folder / (name + '-' + mode + '.bat')
                command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
                                                 '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
                bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community'
                               '\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
                subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=folder, check=True)
            else:
                subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
            outputs.append(subprocess.check_output([str(exe)]))
        if outputs[0] != outputs[1]:
            import difflib
            diff = ''.join(difflib.unified_diff(outputs[0].decode().splitlines(True), outputs[1].decode().splitlines(True), fromfile='baseline', tofile='owner'))
            raise AssertionError(diff[:12000])
        print(mode + ': default-rate event/state replay matches ' + BASELINE + ' with hull profile reads (' + str(len(outputs[0].splitlines())) + ' records)')
