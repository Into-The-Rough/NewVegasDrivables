"""Exercise the production fire update and hull-damage boundary with native effects stubbed."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import re
import subprocess

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--core', type=Path, default=root / 'Drivables.cpp')
args = parser.parse_args()
core = args.core.read_text()
onebody = (root / "drivables/OneBody.cpp").read_text()


def function(source, name):
    match = re.search(r"(?:static )?(?:void|float|bool) " + name + r"\([^;{}]*\)\s*\{", source)
    assert match, name
    depth = 1
    for end in range(match.end(), len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if not depth:
            return source[match.start():end + 1]
    raise AssertionError(name)


fixture = r'''
#include "drivables/Config.h"
#include "drivables/VehicleDamageFx.h"
#include <map>
#include <vector>
#include <cassert>
#include <cstdio>
#include <cmath>
using namespace Drivables;
constexpr unsigned kFormType_TESObjectREFR=1;
constexpr unsigned kVehicleWreckFlames=0x5F9B6;
struct TESForm {unsigned typeID=kFormType_TESObjectREFR;UInt32 refID=0;};
struct TESObjectREFR : TESForm {
 void* parentCell=this;bool disabled=false;
 bool GetDisabled(){return disabled;}
};
static std::map<UInt32,TESObjectREFR> refs;
static std::map<UInt32,Config> profiles;
static std::map<UInt32,VehicleDamageFx::FlameContactState> s_vehicleFlameContact;
static std::map<UInt32,unsigned> wrecks,plays,stops,spreads;
static unsigned now=1000,s_flameBurnLogs=0;
static UInt32 GetTickCount(){return now;}
static TESForm* LookupForm(UInt32 id){auto it=refs.find(id);return it==refs.end()?nullptr:&it->second;}
static Config* ProfileForForm(UInt32 id){auto it=profiles.find(id);return it==profiles.end()?nullptr:&it->second;}
namespace KitFits {float DamageScale(UInt32 id){return id==999?0.85f:1.0f;}}
namespace OneBody {
 constexpr float kMaxHealth=1600;
 struct Hull{float hp=1600;UInt32 profileForm=1;bool destroyPending=false;};
 static std::map<UInt32,Hull> s_hulls;
 static unsigned s_destroyPending=0;static bool s_destroyPoll=false;
 static float ProfileHealth(UInt32);
 static float MaxHealth(UInt32 id=0){auto it=s_hulls.find(id);return ProfileHealth(it==s_hulls.end()?0:it->second.profileForm);}
 static float Health(UInt32 id){auto it=s_hulls.find(id);return it==s_hulls.end()?0:it->second.hp;}
 static bool IsHull(UInt32 id){return s_hulls.count(id)!=0;}
 static UInt32 ProfileFormForHull(UInt32 id){auto it=s_hulls.find(id);return it==s_hulls.end()?0:it->second.profileForm;}
 static float Damage(UInt32 id,float amount,bool allowFire=true);
}
namespace BodyDeformation {
 struct Shot{UInt32 id;bool valid=true;};
 static TESObjectREFR* ResolveFuelCapShot(const Shot& shot){
  auto it=refs.find(shot.id);return shot.valid&&it!=refs.end()?&it->second:nullptr;
 }
}
static Config* ProfileForVehicle(TESObjectREFR* ref){
 auto it=OneBody::s_hulls.find(ref->refID);
 return it==OneBody::s_hulls.end()?nullptr:ProfileForForm(it->second.profileForm);
}
template<class... A> void Log(const char*,A...){}
static void QueueVehicleEvent(UInt32 id,UInt32 attacker,UInt32 event){assert(!attacker&&event==2);++wrecks[id];}
static bool effectsAvailable=true;
static bool PlayVehicleEffectShader(TESObjectREFR* ref,UInt32 shader,float seconds){
 assert(ref&&shader==kVehicleWreckFlames&&seconds>=2.5f&&seconds<=8);++plays[ref->refID];return effectsAvailable;
}
static void StopVehicleEffectShader(TESObjectREFR* ref,UInt32 shader){assert(ref&&shader==kVehicleWreckFlames);++stops[ref->refID];}
namespace DamageVisuals {
 bool PlayFlames(TESObjectREFR* ref,float seconds){return PlayVehicleEffectShader(ref,kVehicleWreckFlames,seconds);}
 void StopFlames(TESObjectREFR* ref){StopVehicleEffectShader(ref,kVehicleWreckFlames);}
}
struct DamageFrame{};
static bool BuildDamageFrame(TESObjectREFR* ref,DamageFrame&){return ref!=nullptr;}
static UInt32 igniteDuringSpread=0;
static void FlameSpread(TESObjectREFR* ref,const DamageFrame&,UInt32 tick){
 assert(ref&&tick==now);++spreads[ref->refID];
 if(igniteDuringSpread){VehicleDamageFx::IgniteCriticalFire(s_vehicleFlameContact[igniteDuringSpread],now);igniteDuringSpread=0;}
}
'''

if 'VehicleFlames::PrepareDamage' in core:
    owner = (root / 'drivables/VehicleFlames.cpp').read_text()
    production = '\nnamespace VehicleFlames {\n'
    production += 'static auto& s_contacts = ::s_vehicleFlameContact;\n'
    production += '\n'.join(function(owner, name) for name in ['UsesCriticalFire', 'PrepareDamage', 'Update'])
    production = production.replace('Spread(veh, frame, now)', '::FlameSpread(veh, frame, now)')
    production += '\n}\n' + function(core, 'PrepareHullFireDamage')
    production += '\nvoid FlameBurnUpdate(float dt){VehicleFlames::Update(dt);}\n'
else:
    production = "\n".join(function(core, name) for name in
                           ["UsesCriticalVehicleFire", "PrepareHullFireDamage"])
    production += function(core, "FlameBurnUpdate")
production += "\nnamespace OneBody {\n" + (function(onebody, "ProfileHealth") + "\n" + function(onebody, "Damage")) + "\n}\n"
impact = (root / "drivables/ProjectileImpactHooks.cpp").read_text() if "ProjectileImpactHooks::InitHooks" in core else core
production += "\n" + function(impact, "ApplyFuelCapShot")

tests = r'''
static unsigned total(const std::map<UInt32,unsigned>& values){unsigned n=0;for(auto& v:values)n+=v.second;return n;}
static void reset(){
 refs.clear();profiles.clear();s_vehicleFlameContact.clear();OneBody::s_hulls.clear();
 wrecks.clear();plays.clear();stops.clear();spreads.clear();profiles[1]=Config();profiles[1].damageFx=1;
 OneBody::s_destroyPending=0;OneBody::s_destroyPoll=false;effectsAvailable=true;igniteDuringSpread=0;now=1000;
}
static void add(UInt32 id,bool ignite=true){
 auto& ref=refs[id];ref.refID=id;OneBody::s_hulls[id]={};
 if(ignite){assert(OneBody::Damage(id,1360,true)==240);assert(s_vehicleFlameContact[id].criticalFire);}
}
static float flameSurvival(float maxHealth, float burnRate, unsigned periodMs){
 reset();
 add(100,false);
 profiles[1].hullHealth=maxHealth;
 profiles[1].hullBurnRate=burnRate;
 OneBody::s_hulls[100].hp=maxHealth;
 for(unsigned ms=0;ms<200000;ms+=20){
  now=1000+ms;
  if(ms%periodMs<1000){
   auto contact=VehicleDamageFx::RegisterFlameContact(s_vehicleFlameContact[100],now);
   if(contact.damage)
    OneBody::Damage(100,VehicleDamageFx::FlamePulseDamage(OneBody::Health(100),0,23,1,false));
  }
  FlameBurnUpdate(.02f);
  if(wrecks[100])return ms*.001f;
 }
 return -1;
}
int main(){
 reset();
 add(999,false);
 assert(OneBody::Damage(999,100)==1515);
 assert(OneBody::Damage(999,100,false)==1415);
 reset();
 for (unsigned id=1;id<=4;++id) {
  add(id,false);
  if (id%2==0) {
   profiles[2]=profiles[1];
   profiles[2].hullBurnRate=.005f;
   OneBody::s_hulls[id].profileForm=2;
  }
  if (id<=2) VehicleDamageFx::IgniteFlame(s_vehicleFlameContact[id],now);
  else assert(OneBody::Damage(id,1360)==240);
 }
 now+=100;FlameBurnUpdate(.1f);
 assert(std::fabs(OneBody::Health(1)-1595.2f)<.001f);
 assert(std::fabs(OneBody::Health(2)-1599.2f)<.001f);
 assert(std::fabs(OneBody::Health(3)-235.2f)<.001f);
 assert(std::fabs(OneBody::Health(4)-239.2f)<.001f);
 assert(s_vehicleFlameContact[3].criticalSeconds==s_vehicleFlameContact[4].criticalSeconds);
 float oldContinuous=flameSurvival(1600,.03f,1000), oldBursts=flameSurvival(1600,.03f,4000);
 float apcContinuous=flameSurvival(9600,.005f,1000), apcBursts=flameSurvival(9600,.005f,4000);
 assert(oldContinuous>21 && oldContinuous<22 && oldBursts>31 && oldBursts<33);
 assert(apcContinuous>85 && apcContinuous<86 && apcBursts>139 && apcBursts<141);
 printf("23-damage flame, sustained / 1s per 4s: old APC %.1fs / %.1fs, armoured APC %.1fs / %.1fs\n",
        oldContinuous,oldBursts,apcContinuous,apcBursts);
 reset(); add(100,false); profiles[1].hullHealth=16000; OneBody::s_hulls[100].hp=-1;
 assert(OneBody::Damage(100,13599,true)==2401 && s_vehicleFlameContact.empty());
 assert(OneBody::Damage(100,1,true)==2400 && s_vehicleFlameContact[100].criticalFire);
 now+=10; FlameBurnUpdate(.1f);
 assert(OneBody::Health(100)<2400 && OneBody::Health(100)>2300);
 reset();add(101,false);
 assert(OneBody::Damage(101,1359,true)==241&&s_vehicleFlameContact.empty());
 assert(OneBody::Damage(101,1,true)==240&&s_vehicleFlameContact[101].criticalFire);
 assert(OneBody::Damage(101,5000,true)==1&&wrecks.empty());
 s_vehicleFlameContact[101].criticalSeconds=2;
 assert(OneBody::Damage(101,5000,true)==1&&s_vehicleFlameContact[101].criticalSeconds==2);
 assert(OneBody::Damage(101,1600,false)==0&&wrecks[101]==1);
 OneBody::Damage(101,1600,false);assert(wrecks[101]==1);
 add(102,false);assert(OneBody::Damage(102,1600,false)==0&&!s_vehicleFlameContact.count(102));
 for(unsigned mode=0;mode<5;++mode){
  UInt32 id=200+mode;add(id,false);profiles[1]=Config();profiles[1].damageFx=1;
  if(mode==0)profiles[1].damageFx=0;
  if(mode==1)profiles[1].boat=1;
  if(mode==2)profiles[1].livingMount=1;
  if(mode==3)profiles[1].detonatesOnShot=1;
  if(mode==4)OneBody::s_hulls[id].profileForm=999;
  assert(OneBody::Damage(id,1600,true)==0&&!s_vehicleFlameContact.count(id));
 }
 assert(OneBody::Damage(999,1600,true)==0&&!s_vehicleFlameContact.count(999));

 reset();add(501,false);
 ApplyFuelCapShot({501,false});ApplyFuelCapShot({999});
 assert(OneBody::Health(501)==1600&&s_vehicleFlameContact.empty());
 profiles[1].combatDamage=false;ApplyFuelCapShot({501});
 assert(OneBody::Health(501)==1600&&s_vehicleFlameContact.empty());
 profiles[1].combatDamage=true;profiles[1].damageFx=false;ApplyFuelCapShot({501});
 assert(OneBody::Health(501)==1600&&s_vehicleFlameContact.empty());
 profiles[1].damageFx=true;ApplyFuelCapShot({501});
 assert(OneBody::Health(501)==1&&s_vehicleFlameContact[501].criticalFire&&wrecks.empty());
 assert(s_vehicleFlameContact[501].criticalSeconds==8);
 FlameBurnUpdate(.1f);float remaining=s_vehicleFlameContact[501].criticalSeconds;
 ApplyFuelCapShot({501});
 assert(OneBody::Health(501)==1&&s_vehicleFlameContact[501].criticalSeconds==remaining&&wrecks.empty());
 for(unsigned frame=0;frame<81;++frame){now+=100;FlameBurnUpdate(.1f);}
 assert(OneBody::Health(501)==0&&wrecks[501]==1);
 ApplyFuelCapShot({501});assert(wrecks[501]==1);

 reset();for(UInt32 id=1;id<=40;++id){add(id);s_vehicleFlameContact[id].nextChainTick=now;}
 for(unsigned cycle=0;cycle<2;++cycle){
  if(cycle){now+=2000;for(auto& entry:s_vehicleFlameContact)entry.second.nextChainTick=now;}
  for(unsigned frame=0;frame<40;++frame){
   unsigned before=total(spreads);now+=10;FlameBurnUpdate(.01f);assert(total(spreads)==before+1);
   for(UInt32 id=1;id<=40;++id){
    assert(std::fabs(s_vehicleFlameContact[id].criticalSeconds-(8-.01f*(cycle*40+frame+1)))<.0001f);
    assert(OneBody::Health(id)<240&&OneBody::Health(id)>=1);
   }
  }
  for(UInt32 id=1;id<=40;++id)assert(spreads[id]==cycle+1);
 }
 for(unsigned frame=0;frame<730;++frame){
  unsigned before=total(spreads);now+=10;FlameBurnUpdate(.01f);assert(total(spreads)<=before+1);
 }
 for(UInt32 id=1;id<=40;++id)assert(OneBody::Health(id)==0&&wrecks[id]==1&&plays[id]>0);
 FlameBurnUpdate(.01f);assert(s_vehicleFlameContact.empty());

 reset();for(UInt32 id=101;id<=104;++id)add(id);
 refs[101].disabled=true;refs.erase(102);refs[103].parentCell=nullptr;refs[104].typeID=2;
 s_vehicleFlameContact[105]={};
 s_vehicleFlameContact[106].active=true;s_vehicleFlameContact[106].lastContactTick=now;
 FlameBurnUpdate(.01f);assert(s_vehicleFlameContact.size()==1&&s_vehicleFlameContact.count(106));
 now+=VehicleDamageFx::kFlameContinuousGapMs+1;FlameBurnUpdate(.01f);assert(s_vehicleFlameContact.empty());

 reset();add(201);OneBody::s_hulls[201].hp=1600;
 FlameBurnUpdate(.01f);assert(!s_vehicleFlameContact[201].burning&&stops[201]==1&&wrecks.empty());
 FlameBurnUpdate(.01f);assert(s_vehicleFlameContact.empty());
 add(202);profiles[1].damageFx=0;
 FlameBurnUpdate(.01f);assert(!s_vehicleFlameContact[202].burning&&stops[202]==1);
 FlameBurnUpdate(.01f);assert(s_vehicleFlameContact.empty());

 reset();add(301);effectsAvailable=false;
 for(unsigned frame=0;frame<200;++frame){now+=17;FlameBurnUpdate(1.f/60);}
 assert(plays[301]>=3&&plays[301]<=4&&OneBody::Health(301)>=1);
 effectsAvailable=true;now+=1100;FlameBurnUpdate(.01f);unsigned played=plays[301];
 now+=17;FlameBurnUpdate(.01f);assert(plays[301]==played);

 reset();add(401);add(402,false);OneBody::s_hulls[402].hp=240;
 s_vehicleFlameContact[401].nextChainTick=now;igniteDuringSpread=402;
 FlameBurnUpdate(.01f);assert(s_vehicleFlameContact[402].criticalSeconds==8&&OneBody::Health(402)==240);
 now+=10;FlameBurnUpdate(.01f);assert(s_vehicleFlameContact[402].criticalSeconds<8&&OneBody::Health(402)<240);
 puts("PASS production critical fire: hull damage gates and bypass; fuel-cap ignition/config/resolution gates and repeated-hit countdown; 40 simultaneous eight-second timers; one spread/frame and two fair cycles; single cookoffs; repair/disabled/deleted/expired cleanup; shader retry; newly spread fire deferred to next update");
}
'''

with TemporaryDirectory(prefix="critical-fire-runtime-") as directory:
    path = Path(directory)
    cpp = path / "test.cpp"
    cpp.write_text(fixture + production + tests)
    for name, flags in [("release", ["-O2"]),
                        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])]:
        binary = path / name
        subprocess.run(["g++", "-std=c++17", "-I" + str(root), *flags,
                        str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
