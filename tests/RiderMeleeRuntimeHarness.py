"""Replay the complete melee owner, native hook contracts and actual core bridge."""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser()
p.add_argument('--core', type=Path, default=ROOT/'Drivables.cpp')
p.add_argument('--native', action='store_true')
args = p.parse_args()
current = args.core.read_text()
assert 'namespace RiderMeleeAccess' in current, 'candidate must be integrated; use explicit --core for a preview'
baseline = subprocess.check_output(['git', 'show', '50e2887f:Drivables.cpp'], cwd=ROOT, text=True)


def block(text, marker):
    start = text.index(marker)
    first = text.index('{', start)
    depth = 1
    for end in range(first + 1, len(text)):
        depth += (text[end] == '{') - (text[end] == '}')
        if not depth:
            return text[start:end + 1]
    raise AssertionError(marker)


def strip(text):
    return '\n'.join(line for line in text.splitlines() if not line.startswith(('#include', '#pragma once')))


query = block((ROOT/'drivables/SceneQueries.cpp').read_text(), '\tstatic bool ProbeRayPass(')
assert set(re.findall(r'context\.(\w+)', query)) == {'driveBody', 'looseBody', 'up'}
assert re.search(r'bool pass = !supportRay && skipDriveBody && context\.driveBody && collidable - 0x10 == context\.driveBody;', query)
assert re.search(r'if \(!supportRay && !pass && context\.looseBody\)', query)
assert re.search(r'if \(outSupport\)\s*\*outSupport = StruckFaceSupports\(\(hkCdBody\*\)collidable, context\.up,', query)
owner = (ROOT/'drivables/RiderMelee.cpp').read_text()
assert '{ rayOrigin, rayEnd, filterInfo, false }' in owner

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <vector>
#ifdef _MSC_VER
#include <Windows.h>
#include <immintrin.h>
#include "internal/base_defs.h"
#define GetCurrentThreadId TestGetCurrentThreadId
#else
#define __cdecl
#define __thiscall
#define __fastcall
SDK_TYPES
#endif
#ifdef _MSC_VER
static_assert(sizeof(UInt32)==4);
#endif
struct NiVector3 {float x,y,z;NiVector3(){}NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
#include "drivables/Bumpers.h"
#include "drivables/Boots.h"
#include "drivables/RearLights.h"
#include "drivables/BodyDeformation.h"
#include "drivables/SceneQueries.h"
#include "drivables/SessionLimits.h"
ACCESS_HEADER
std::vector<unsigned> events;
void Word(unsigned value){events.push_back(value);}
void Event(unsigned value){Word(0xE0000000|value);}
void Float(float value){unsigned bits;std::memcpy(&bits,&value,4);Word(bits);}
void Vec(const NiVector3& v){Float(v.x);Float(v.y);Float(v.z);}
unsigned Hash(const char* s){unsigned v=2166136261u;for(;s&&*s;++s)v=(v^(unsigned char)*s)*16777619u;return v;}
void Log(const char* fmt,...){Event(1);Word(Hash(fmt));}
struct TESForm {UInt32 refID=0;UInt8 typeID=58;bool actor=false;bool IsActor(){Event(2);Word(refID);return actor;}};
class TESObjectREFR:public TESForm {public:TESForm* baseForm=nullptr;void* parentCell=(void*)1;
 NiVector3 position={0,0,0},rotation={0,0,0};bool deleted=false,disabled=false;
 bool IsDeleted(){Event(3);Word(refID);return deleted;}bool GetDisabled(){Event(4);Word(refID);return disabled;}};
struct NiNode {struct {NiVector3 translate={0,0,0};}m_transformWorld;};
struct BipedAnim {} biped;
struct BaseProcess {NiNode* node=nullptr;NiNode* GetWeaponNode(BipedAnim* p){Event(5);Word(p!=nullptr);return node;}};
class Actor:public TESObjectREFR {public:BaseProcess* baseProcess=nullptr;bool dead=false;
 bool GetDead(){return dead;}};
class PlayerCharacter:public Actor {public:
 struct {float height=120,radius=24;float GetHeight(){Event(6);Float(height);return height;}
  float GetRadius(){Event(7);Float(radius);return radius;}}cvOwner;
 NiNode* projectile=nullptr;bool hasBiped=true;
 BipedAnim* GetBipedAnim(){Event(8);return hasBiped?&biped:nullptr;}
 NiNode* GetProjectileNode(){Event(9);return projectile;}
 static PlayerCharacter* GetSingleton();};
PlayerCharacter player,replacement;PlayerCharacter* livePlayer=&player;
PlayerCharacter* PlayerCharacter::GetSingleton(){Event(10);Word(livePlayer==&player?1:livePlayer==&replacement?2:0);return livePlayer;}
BaseProcess process;NiNode weaponNode,fireNode;
Actor nativeActor,riders[Drivables::kMaxAiSessions];TESObjectREFR hull,replacedHull,vehicles[Drivables::kMaxAiSessions];TESForm base,replacedBase;
std::map<UInt32,TESForm*> forms;
UInt32 threadID=1;
UInt32 GetCurrentThreadId(){Event(11);return threadID;}
namespace Drivables {
struct Driver {UInt32 id=0;UInt32 RefID()const{return id;}};
struct VehicleSessionState {bool driving=false;Driver aiNpc;UInt32 vehRefID=0;float heading=0;
 struct {float seatFwdOffset=0,seatZOffset=0;}cfg;}s_aiSessions[kMaxAiSessions],s_playerSession;
UInt32 s_mainThreadId=1;UInt8* s_hkBody=(UInt8*)0xABCD;
constexpr UInt8 kFormType_TESObjectREFR=58;
TESForm* LookupForm(UInt32 id){Event(12);Word(id);auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
}
unsigned scenario=0,stage=0;
bool own=false,outerSite=true,innerSite=true,innerInstalled=false,outerInstalled=false;
bool nested=false,effectNested=false;
UInt32 outerHook=0,innerHook=0;
float reach=140,fraction=.02f,damage=12,rawDamage=40;
NiVector3 camera={0,0,50},direction={0,1,0};
bool cameraOkay=true,rayHit=true,isHull=true;
TESObjectREFR* obstruction=&hull;
Actor* nativeTarget=nullptr;Actor* finalTarget=nullptr;
unsigned nativeCalls=0,rayCalls=0,damageCalls=0,kicks=0,impacts=0,queues=0;
unsigned bumperID=0,bootID=0,lampID=0;
float bumperDistance=20,bootDistance=20,lampDistance=20;
float NativeReach(){return reach;}
Actor* __cdecl NativeFacing(Actor* attacker,float value);
Actor* __fastcall NativeMelee(Actor* attacker,void*);
class CallDetour {UInt32 original=0;public:
 bool ReplaceCall(UInt32 site,UInt32 target){Event(13);Word(site);Word(target!=0);assert(target);
  if(site==0x8997BC){if(!outerSite)return false;outerHook=target;outerInstalled=true;original=(UInt32)NativeMelee;}
  else{assert(site==0x8991E2);if(!innerSite)return false;innerHook=target;innerInstalled=true;original=(UInt32)NativeFacing;}
  return true;}
 UInt32 GetOverwrittenAddr(){Event(14);Word(original==(UInt32)NativeMelee?1:2);return original;}
};
namespace Drivables {
bool CameraAimRay(NiVector3& a,NiVector3& b){Event(15);a=camera;b=direction;Vec(a);Vec(b);return cameraOkay;}
UInt32* __fastcall FilterInfo(Actor* actor,void*,UInt32* out){Event(16);Word(actor->refID);*out=0x12345678;return out;}
#ifdef _MSC_VER
const UInt32 kAddr_GetActorFilterInfo=(UInt32)FilterInfo;
#else
UInt32* FilterInfoHost(Actor* actor,UInt32* out){return FilterInfo(actor,nullptr,out);}
const UInt32 kAddr_GetActorFilterInfo=(UInt32)FilterInfoHost;
#endif
namespace SceneQueries {
 bool ProbeRay(const Context& c,const RayRequest& r,const RayOutputs& o){Event(17);++rayCalls;
  assert(!r.skipDriveBody&&!c.frame&&!c.isVehicleBase&&!c.looseBody&&!r.ignoreA&&!r.ignoreB&&!r.ignoreActors);
  assert(!o.actorRefID&&!o.material&&!o.body&&!o.normal&&!o.complete&&!o.support&&!o.ownerRefID);
  Vec(r.from);Vec(r.to);Word(r.filterInfo);*o.fraction=fraction;*o.owner=obstruction;return rayHit;}
}
namespace OneBody {bool IsHull(UInt32 id){Event(18);Word(id);return isHull&&id==hull.refID;}}
namespace Bumpers {
 Shot CaptureMelee(TESObjectREFR* ref,const NiVector3& from,const NiVector3& to,const NiVector3& attack,float range,NiVector3& contact){
  Event(19);Word(ref?ref->refID:0);Vec(from);Vec(to);Vec(attack);Float(range);contact.x+=1;
  Shot out;out.refID=bumperID;out.baseID=base.refID;out.distance=bumperDistance;return out;}
 void ApplyMelee(const Shot& shot){Event(20);Word(shot.refID);Float(shot.damage);}
}
namespace Boots {
 Shot CaptureMelee(TESObjectREFR* ref,const NiVector3& from,const NiVector3& to,const NiVector3& attack,float range,NiVector3& contact){
  Event(21);Word(ref?ref->refID:0);Vec(from);Vec(to);Vec(attack);Float(range);contact.y+=2;
  Shot out;out.refID=bootID;out.baseID=base.refID;out.distance=bootDistance;return out;}
 void ApplyShot(const Shot& shot,bool melee){Event(22);Word(shot.refID);Float(shot.damage);Word(melee);}
}
namespace RearLights {
 Shot CaptureMelee(TESObjectREFR* ref,const NiVector3& from,const NiVector3& to,const NiVector3& attack,float range,NiVector3& contact){
  Event(23);Word(ref?ref->refID:0);Vec(from);Vec(to);Vec(attack);Float(range);contact.z+=3;
  Shot out;out.refID=lampID;out.baseID=base.refID;out.distance=lampDistance;return out;}
 void ApplyShot(const Shot& shot,const char* why){Event(24);Word(shot.refID);Float(shot.damage);Word(Hash(why));}
}
namespace BodyDeformation {
 MeleeHit CaptureMelee(TESObjectREFR* ref,const NiVector3& from,const NiVector3& to,const NiVector3& attack,float range){
  Event(25);Word(ref->refID);Vec(from);Vec(to);Vec(attack);Float(range);MeleeHit hit;hit.id=ref->refID;return hit;}
 void QueueMelee(const MeleeHit& hit,float amount){Event(26);++queues;Word(hit.id);Float(amount);}
}
float CombatHullMeleeDamage(TESObjectREFR*,Actor*,float*);
namespace ParkedKickFx {float Strength(float value){Event(27);Float(value);return value/40;}
 void Hit(TESObjectREFR* ref,const NiVector3& point,float value){Event(28);++kicks;Word(ref->refID);Vec(point);Float(value);}}
namespace ExposedEngineFx {void Impact(TESObjectREFR* ref,const NiVector3& point,float value){Event(29);++impacts;Word(ref->refID);Vec(point);Float(value);}}
'''
types = (ROOT/'internal/base_defs.h').read_text()
types = types[types.index('typedef unsigned char'):types.index('#define CALL_EAX')]
fixture = fixture.replace('SDK_TYPES', types).replace('ACCESS_HEADER', strip((ROOT/'drivables/RiderMeleeAccess.h').read_text()))
fixture += block(baseline, '\tbool ProbeRay(float x0,').replace('bool* outComplete)', 'bool* outComplete = nullptr)') + '\n'
fixture += block(baseline, '\tnamespace RiderMelee\n').replace('namespace RiderMelee\n', 'namespace FrozenMelee\n', 1) + '\n'
fixture += block(current, re.search(r'\tnamespace RiderMeleeAccess\s*\{', current).group()) + '\n}\n'
fixture += strip(owner) + '\n'
fixture += r'''
Actor* __cdecl NativeFacing(Actor* attacker,float value){Event(30);Word(attacker?attacker->refID:0);Float(value);
 if(stage==1){Drivables::s_playerSession.driving=true;}
 return nativeTarget;}
Actor* CallFacing(Actor* attacker,float value){
 if(innerInstalled)return ((Actor*(__cdecl*)(Actor*,float))innerHook)(attacker,value);
 return NativeFacing(attacker,value);
}
Actor* CallOuter(Actor* attacker){return ((Actor*(__fastcall*)(Actor*,void*))outerHook)(attacker,nullptr);}
Actor* __fastcall NativeMelee(Actor* attacker,void*){Event(31);++nativeCalls;Word(attacker?attacker->refID:0);
 Actor* target=stage==2?nullptr:CallFacing(attacker,reach);
 if(stage==3&&!nested){nested=true;float saved=reach;reach=321;CallOuter(attacker);CallFacing(attacker,654);reach=saved;nested=false;}
 if(stage==4)livePlayer=&replacement;
 if(stage==5)player.disabled=true;
 if(stage==6)player.deleted=true;
 if(stage==7)Drivables::s_playerSession.driving=true;
 return finalTarget?finalTarget:target;
}
namespace Drivables {
float CombatHullMeleeDamage(TESObjectREFR* ref,Actor* actor,float* part){Event(32);++damageCalls;Word(ref->refID);Word(actor->refID);*part=rawDamage;
 if(stage==8&&!effectNested){effectNested=true;CallOuter(actor);CallFacing(actor,456);effectNested=false;}
 if(stage==9)hull.disabled=true;
 if(stage==10)hull.deleted=true;
 if(stage==11)forms.erase(hull.refID);
 if(stage==12)hull.baseForm=&replacedBase;
 if(stage==13)isHull=false;
 if(stage==14)forms[hull.refID]=&replacedHull;
 return damage;
}
void Configure(unsigned test,bool candidate){
 own=candidate;scenario=test;stage=(test/24)%15;
 events.clear();forms.clear();nativeCalls=rayCalls=damageCalls=kicks=impacts=queues=0;
 player=PlayerCharacter();replacement=PlayerCharacter();player.refID=20;replacement.refID=21;player.actor=replacement.actor=true;
 livePlayer=&player;player.baseProcess=&process;player.projectile=&fireNode;process.node=&weaponNode;
 weaponNode.m_transformWorld.translate={0,0,65};fireNode.m_transformWorld.translate={0,0,75};
 player.position={0,0,0};player.rotation={0,0,0};nativeActor=Actor();nativeActor.refID=40;nativeActor.actor=true;
 base=TESForm();base.refID=600;replacedBase=TESForm();replacedBase.refID=601;
 hull=TESObjectREFR();hull.refID=77;hull.baseForm=&base;replacedHull=hull;replacedHull.baseForm=&replacedBase;forms[77]=&hull;
 s_playerSession={};s_mainThreadId=1;threadID=1;outerHook=innerHook=0;outerInstalled=innerInstalled=false;
 outerSite=innerSite=true;nested=effectNested=false;nativeTarget=finalTarget=nullptr;
 reach=140;fraction=.02f;damage=12;rawDamage=40;camera={0,0,50};direction={0,1,0};cameraOkay=rayHit=isHull=true;obstruction=&hull;
 bumperID=bootID=lampID=0;bumperDistance=20;bootDistance=20;lampDistance=20;
 for(unsigned i=0;i<kMaxAiSessions;++i){
  s_aiSessions[i]={};s_aiSessions[i].vehRefID=100+i;s_aiSessions[i].aiNpc.id=200+i;
  vehicles[i]=TESObjectREFR();vehicles[i].refID=100+i;vehicles[i].position={float(i%3)*15,50.f+float(i)*10,float(i%2)*20};
  riders[i]=Actor();riders[i].refID=200+i;riders[i].actor=true;riders[i].baseProcess=&process;
  forms[100+i]=&vehicles[i];forms[200+i]=&riders[i];
  s_aiSessions[i].heading=float(i%4)*.5f;s_aiSessions[i].cfg.seatFwdOffset=10+float(i);s_aiSessions[i].cfg.seatZOffset=40;
 }
 switch(test%24){
 case 0:break;case 1:for(auto& b:s_aiSessions)b.driving=true;break;
 case 2:s_aiSessions[7].driving=true;break;
 case 3:for(auto& b:s_aiSessions)b.driving=true;vehicles[3].position=vehicles[0].position;break;
 case 4:s_aiSessions[0].driving=true;vehicles[0].parentCell=nullptr;break;
 case 5:s_aiSessions[0].driving=true;vehicles[0].typeID=59;break;
 case 6:s_aiSessions[0].driving=true;forms.erase(200);break;
 case 7:s_aiSessions[0].driving=true;riders[0].actor=false;break;
 case 8:s_aiSessions[0].driving=true;riders[0].dead=true;break;
 case 9:s_aiSessions[0].driving=true;riders[0].baseProcess=nullptr;break;
 case 10:s_aiSessions[0].driving=true;vehicles[0].position={0,500,0};break;
 case 11:s_aiSessions[0].driving=true;vehicles[0].position={0,-50,0};break;
 case 12:s_aiSessions[0].driving=true;vehicles[0].position={0,50,250};break;
 case 13:s_aiSessions[0].driving=true;vehicles[0].position={0,50,-200};break;
 case 14:nativeTarget=&nativeActor;break;case 15:finalTarget=&nativeActor;break;
 case 16:threadID=2;break;case 17:s_playerSession.driving=true;break;
 case 18:reach=std::numeric_limits<float>::quiet_NaN();break;
 case 19:reach=-1;break;case 20:reach=5000;break;
 case 21:player.baseProcess=nullptr;break;case 22:outerSite=false;break;case 23:innerSite=false;break;
 }
 unsigned variant=(test/360)%20;
 switch(variant){
 case 1:process.node=nullptr;break;case 2:process.node=nullptr;player.projectile=nullptr;break;
 case 3:weaponNode.m_transformWorld.translate.z=1000;break;
 case 4:weaponNode.m_transformWorld.translate.z=std::numeric_limits<float>::quiet_NaN();break;
 case 5:process.node=nullptr;player.projectile=nullptr;player.cvOwner.height=1;break;
 case 6:process.node=nullptr;player.projectile=nullptr;player.cvOwner.height=400;break;
 case 7:player.cvOwner.radius=std::numeric_limits<float>::quiet_NaN();break;
 case 8:player.cvOwner.radius=-2;break;case 9:player.cvOwner.radius=65;break;
 case 10:cameraOkay=false;break;case 11:direction={0,0,0};break;
 case 12:rayHit=false;break;case 13:fraction=1.1f;break;
 case 14:bumperID=77;break;case 15:bootID=77;break;case 16:lampID=77;break;
 case 17:bumperID=bootID=lampID=77;bootDistance=10;lampDistance=5;break;
 case 18:bumperID=bootID=77;bootDistance=10;break;case 19:damage=0;rawDamage=0;break;
 }
 if(own){RiderMelee::s_originalMeleeTarget=nullptr;RiderMelee::s_originalFacingTarget=nullptr;
  RiderMelee::s_logs=test%56;RiderMelee::s_hullRangeLogs=test%24;assert(!RiderMelee::s_hitContext);}
 else{FrozenMelee::s_originalMeleeTarget=nullptr;FrozenMelee::s_originalFacingTarget=nullptr;
  FrozenMelee::s_logs=test%56;FrozenMelee::s_hullRangeLogs=test%24;assert(!FrozenMelee::s_hitContext);}
 events.clear();
}
void Snapshot(){Event(33);Word(nativeCalls);Word(rayCalls);Word(damageCalls);Word(kicks);Word(impacts);Word(queues);
 Word(outerInstalled);Word(innerInstalled);Word(s_playerSession.driving);Word(player.disabled);Word(player.deleted);
 if(own){Word(RiderMelee::s_logs);Word(RiderMelee::s_hullRangeLogs);Word(RiderMelee::s_hitContext!=nullptr);}
 else{Word(FrozenMelee::s_logs);Word(FrozenMelee::s_hullRangeLogs);Word(FrozenMelee::s_hitContext!=nullptr);}
}
void Run(unsigned test,bool candidate){
 Configure(test,candidate);if(own)RiderMelee::Install();else FrozenMelee::Install();
 if(outerSite){
  if(own){assert((UInt32)RiderMelee::s_originalMeleeTarget==(UInt32)NativeMelee);assert((UInt32)RiderMelee::s_originalFacingTarget==(innerSite?(UInt32)NativeFacing:0));}
  else{assert((UInt32)FrozenMelee::s_originalMeleeTarget==(UInt32)NativeMelee);assert((UInt32)FrozenMelee::s_originalFacingTarget==(innerSite?(UInt32)NativeFacing:0));}
  if(innerInstalled){Actor* p=CallFacing(&player,reach);Word(p?p->refID:0);assert(!damageCalls);}
  Actor* result=CallOuter(&player);Word(result?result->refID:0);
  if(innerInstalled){Actor* p=CallFacing(&player,reach);Word(p?p->refID:0);}
  if(stage==0){Word(CallOuter(nullptr)!=nullptr);Word(CallOuter(&nativeActor)!=nullptr);}
 }
 NiVector3 origin={-1,-2,-3};bool found=own?RiderMelee::AttackOrigin(&player,origin):FrozenMelee::AttackOrigin(&player,origin);Word(found);Vec(origin);
 Actor* rider=own?RiderMelee::RiderInReach(&player,140):FrozenMelee::RiderInReach(&player,140);Word(rider?rider->refID:0);
 Snapshot();
}
void RunEdges(unsigned test,bool candidate){
 Configure(0,candidate);stage=0;
 if(own)RiderMelee::Install();else FrozenMelee::Install();
 for(unsigned i:{0u,7u}){s_aiSessions[i].driving=true;s_aiSessions[i].cfg={0,0};vehicles[i].position={0,70,0};}
 s_aiSessions[7].driving=false;
 switch(test){
 case 0:s_aiSessions[7].driving=true;vehicles[7].position.y=30;break;
 case 1:s_aiSessions[7].driving=true;break;
 case 2:vehicles[0].position.y=180;break;case 3:vehicles[0].position.y=180.001f;break;
 case 4:vehicles[0].position.z=220;break;case 5:vehicles[0].position.z=220.001f;break;
 case 6:vehicles[0].position.z=-120;break;case 7:vehicles[0].position.z=-120.001f;break;
 case 8:vehicles[0].position={0,-1,0};break;case 9:vehicles[0].position={0,-1.001f,0};break;
 case 10:vehicles[0].position={86.6025f,50,0};break;
 case 11:vehicles[0].position={86.603f,50,0};break;
 case 12:forms.erase(100);break;case 13:s_aiSessions[0].aiNpc.id=0;break;
 case 14:weaponNode.m_transformWorld.translate.z=512;break;
 case 15:weaponNode.m_transformWorld.translate.z=511.999f;break;
 case 16:process.node=nullptr;player.projectile=nullptr;player.cvOwner.height=20;break;
 case 17:process.node=nullptr;player.projectile=nullptr;player.cvOwner.height=300;break;
 case 18:process.node=nullptr;player.projectile=nullptr;player.cvOwner.height=std::numeric_limits<float>::quiet_NaN();break;
 case 19:player.cvOwner.radius=0;break;case 20:player.cvOwner.radius=64;break;
 case 21:fraction=std::numeric_limits<float>::quiet_NaN();break;
 case 22:fraction=-.001f;break;case 23:fraction=0;break;
 case 24:direction={0,std::numeric_limits<float>::infinity(),0};break;
 case 25:direction={0,.001f,0};break;case 26:direction={0,.00101f,0};break;
 case 27:obstruction=nullptr;break;case 28:isHull=false;break;
 case 29:bumperID=bootID=lampID=77;break;
 case 30:bumperID=bootID=77;bumperDistance=1;bootDistance=2;break;
 case 31:livePlayer=nullptr;break;
 }
 Actor* rider=own?RiderMelee::RiderInReach(&player,140):FrozenMelee::RiderInReach(&player,140);
 Word(rider?rider->refID:0);
 if(test==0)assert(rider==&riders[7]);
 if(test==1||test==2||test==4||test==6||test==8)assert(rider==&riders[0]);
 if(test==3||test==5||test==7||test==9||test==12||test==13)assert(!rider);
 for(auto& bank:s_aiSessions)bank.driving=false;
 Actor* target=CallOuter(&player);Word(target?target->refID:0);
 NiVector3 origin={-1,-2,-3};Word(own?RiderMelee::AttackOrigin(&player,origin):FrozenMelee::AttackOrigin(&player,origin));Vec(origin);
 Word(own?RiderMelee::AttackOrigin(nullptr,origin):FrozenMelee::AttackOrigin(nullptr,origin));Vec(origin);
 Snapshot();
}
}
int main(){using namespace Drivables;unsigned long long words=0;
 for(unsigned test=0;test<7200;++test){Run(test,false);auto expected=events;Run(test,true);
  if(events!=expected){size_t at=0;while(at<events.size()&&at<expected.size()&&events[at]==expected[at])++at;
   printf("FAIL case %u record %zu expected %08X got %08X sizes %zu/%zu\n",test,at,at<expected.size()?expected[at]:0,at<events.size()?events[at]:0,expected.size(),events.size());return 1;}
  words+=events.size();
 }
 for(unsigned test=0;test<32;++test){RunEdges(test,false);auto expected=events;RunEdges(test,true);
  if(events!=expected){printf("FAIL boundary case %u\n",test);return 1;}words+=events.size();}
 printf("rider melee: 7232 complete owner/bridge cases, %llu exact ordered words; install/chain/part/seat/getter/lifetime coverage\n",words);
}
'''
work = ROOT/'build/core_to_10000/rider_melee/replay'/('native' if args.native else 'host')
work.mkdir(parents=True, exist_ok=True)
(work/'replay.cpp').write_text(fixture)
with tempfile.TemporaryDirectory(prefix='run-', dir=work if args.native else None) as folder:
    directory = Path(folder)
    cpp = directory/'replay.cpp'
    cpp.write_text(fixture)
    if not args.native:
        for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
            exe = directory/name
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
    else:
        def windows(path):
            return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
        for name, flags in [('optimized', ['/O2', '/fp:precise']), ('rtc', ['/Od', '/RTC1', '/fp:precise'])]:
            exe = directory/(name+'.exe')
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags, '/I'+windows(ROOT), windows(cpp), '/Fe:'+windows(exe)])
            bat = directory/(name+'.bat')
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=directory, check=True)
            subprocess.run([str(exe)], check=True)
