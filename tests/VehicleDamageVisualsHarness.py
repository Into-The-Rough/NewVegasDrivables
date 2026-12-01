"""Compare visual lifecycle state and side-effect order across the extraction."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
old = subprocess.check_output(['git', 'show', '8dcfd243:Drivables.cpp'], cwd=root, text=True)
new = (root / 'drivables/VehicleDamageVisuals.cpp').read_text()


def block(source, signature, offset=0):
    start = source.index(signature, offset)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def lifecycle(source, baseline):
    exposed = block(source, '\tnamespace ExposedEngineFx\n', source.index('static void ScaleNodeToward') if baseline else 0)
    result = exposed + '\n' + block(source, '\tstruct VehicleDamageSmokeState') + ';\n'
    result += 'static std::map<UInt32, VehicleDamageSmokeState> s_vehicleDamageSmoke;\n'
    result += block(source, '\tstatic void StopVehicleDamageSmoke(') + '\n'
    if baseline:
        update = block(source, '\tstatic void UpdateVehicleDamageSmoke(')
        # critical-fire damage admission stays in core and is independently compared below
        body = update[update.index('\t\tUInt8 desired ='):]
        result += 'void UpdateSmoke(TESObjectREFR* veh,bool enabled,float healthFraction,bool engineOn,UInt32) {\n' + body
    else:
        result += block(source, '\tvoid UpdateSmoke(')
    result += '\n' + block(source, '\tstatic void StopAllVehicleDamageSmoke(')
    result += '\n' + block(source, '\tstruct PendingWreckFlames') + ';\n'
    result += 'static std::vector<PendingWreckFlames> s_pendingWreckFlames;\n'
    result += block(source, '\tstatic void UpdatePendingWreckFlames(')
    return result


core = (root / 'Drivables.cpp').read_text()
original_admission = block(old, '\tstatic void UpdateVehicleDamageSmoke(')
original_admission = original_admission[:original_admission.index('\t\tUInt8 desired =')]
current_admission = block(core, '\tstatic void UpdateVehicleDamageSmoke(')
#the critical-fire admission is owned by VehicleFlames, compared there with its renames
fire_start = original_admission.index('\t\tif (veh && OneBody::IsHull(')
original_fire = block(original_admission, '\t\tif (veh && OneBody::IsHull(')
assert current_admission.startswith(original_admission[:fire_start])
assert current_admission[fire_start:].lstrip().startswith('VehicleFlames::RestoreCritical(veh, config, healthFraction);')
assert original_admission[fire_start + len(original_fire):].strip() == ''
flames = (root / 'drivables/VehicleFlames.cpp').read_text()
restore = block(flames, '\tvoid RestoreCritical(')
squash = lambda text: ''.join(text.split())
assert squash(restore[restore.index('{') + 1:restore.rindex('}')]) == squash(
    original_fire.replace('s_vehicleFlameContact[', 's_contacts[').replace('UsesCriticalVehicleFire(', 'UsesCriticalFire('))
uses = block(flames, '\tbool UsesCriticalFire(')
assert squash(uses[uses.index('{'):]) == squash(block(old, '\tstatic bool UsesCriticalVehicleFire(').split('\n', 1)[1])

fixture = r'''
#include "drivables/VehicleDamageFx.h"
#include <cstdint>
#include <cmath>
#include <map>
#include <vector>
#include <string>
#include <cassert>
#include <cstdio>
#define __cdecl
using UInt32=uint32_t;using UInt8=uint8_t;
struct NiVector3{float x=0,y=0,z=0;};
struct Transform{NiVector3 translate;float scale=1;};
struct NiAVObject{Transform m_transformLocal,m_transformWorld;UInt32 id=0;NiAVObject* child=nullptr;};
using NiNode=NiAVObject;
struct Config{bool damageFx=true,motorized=true;};
static bool IsMotorized(const Config&c){return c.motorized;}
constexpr UInt32 kFormType_TESObjectREFR=1,kVehicleSmokeLight=0x5F9B8,kVehicleSmokeHeavy=0x5B145;
struct TESForm{UInt32 refID=0,typeID=kFormType_TESObjectREFR;bool actor=false;bool IsActor(){return actor;}};
struct TESObjectREFR:TESForm{NiNode*root=nullptr;Config config;float health=.4f;bool present=true;NiNode*GetRefNiNode(){return root;}};
static TESObjectREFR refs[8];static NiNode roots[16],anchors[16],emitters[16];
static UInt32 s_updateFrame=1;static bool failLight=false,failHeavy=false,failFlames=false;
static std::vector<std::string> calls;
static void Record(const char*kind,UInt32 id){calls.push_back(std::string(kind)+":"+std::to_string(id));}
static void Log(const char*fmt,...){calls.emplace_back(fmt);}
static TESForm*LookupForm(UInt32 id){Record("lookup",id);return id&&id<=8&&refs[id-1].present?&refs[id-1]:nullptr;}
static UInt8*GetVehicleNode(TESObjectREFR*v){if(v)Record("root",v->refID);return v?(UInt8*)v->root:nullptr;}
static Config*ProfileForVehicle(TESObjectREFR*v){Record("profile",v->refID);return &v->config;}
static float VehicleHealthFraction(TESObjectREFR*v){Record("health",v->refID);return v->health;}
static NiVector3 WorldDeltaToLocal(NiAVObject*,const NiVector3&v){return v;}
static void UpdateSceneObject(UInt8*p){Record("update",((NiAVObject*)p)->id);}
namespace OneBody{static bool IsHull(UInt32 id){return id%2==0;}static UInt32 HullFor(UInt32){return 0;}}
static NiAVObject*FindNode(UInt8*p,const char*name){auto*n=(NiAVObject*)p;calls.emplace_back(name);return n?n->child:nullptr;}
static uintptr_t kAddr_GetObjectByName=(uintptr_t)&FindNode;
static bool PlayVehicleEffectShader(TESObjectREFR*v,UInt32 shader,float){Record(shader==kVehicleSmokeLight?"light":"heavy",v->refID);return shader==kVehicleSmokeLight?!failLight:!failHeavy;}
static void StopVehicleEffectShader(TESObjectREFR*v,UInt32 shader){Record(shader==kVehicleSmokeLight?"stop-light":"stop-heavy",v->refID);}
static bool PlayVehicleWreckFlames(TESObjectREFR*v){Record("flames",v->refID);return !failFlames;}
struct ImpactAccess{Config*(*profile)(TESObjectREFR*);float(*healthFraction)(TESObjectREFR*);};
static const ImpactAccess access{ProfileForVehicle,VehicleHealthFraction};
'''
tests = r'''
static void ResetFixture(){
 calls.clear();s_updateFrame=1;failLight=failHeavy=failFlames=false;
 for(unsigned i=0;i<16;i++){
  roots[i]={};anchors[i]={};emitters[i]={};roots[i].id=i;anchors[i].id=100+i;emitters[i].id=200+i;
  roots[i].child=i%3?&anchors[i]:nullptr;anchors[i].child=&emitters[i];emitters[i].m_transformLocal.scale=0;
 }
 for(unsigned i=0;i<8;i++){refs[i]={};refs[i].refID=i+1;refs[i].root=&roots[i];}
}
struct Snapshot{
 std::vector<double> values;std::vector<std::string> events;
 bool operator==(const Snapshot&o)const{return values==o.values&&events==o.events;}
};
template<class Engines,class Smoke,class Pending>
static Snapshot Capture(const Engines&engines,const Smoke&smoke,const Pending&pending){
 Snapshot out;out.events=calls;calls.clear();
 for(auto&[id,s]:engines){auto&p=s.presentation;
  out.values.insert(out.values.end(),{double(id),double(s.root?s.root->id:999),double(s.capable),double(s.enabled),double(s.engineOn),s.healthFraction,double(s.touchedFrame),p.scale,p.impact,p.impactHold,p.wispPhase,double(p.wasEngineOn)});
 }
 out.values.push_back(-1);
 for(auto&[id,s]:smoke)out.values.insert(out.values.end(),{double(id),double(s.root->id),double(s.stage)});
 out.values.push_back(-2);
 for(auto&s:pending)out.values.insert(out.values.end(),{double(s.refID),double(s.attempts)});
 out.values.push_back(-3);for(auto&e:emitters)out.values.push_back(e.m_transformLocal.scale);
 return out;
}
static std::vector<Snapshot> Replay(bool after,unsigned seed){
 ResetFixture();Before::ExposedEngineFx::s_states.clear();After::ExposedEngineFx::s_states.clear();
 Before::s_vehicleDamageSmoke.clear();After::s_vehicleDamageSmoke.clear();Before::s_pendingWreckFlames.clear();After::s_pendingWreckFlames.clear();
 std::vector<Snapshot> result;
 for(unsigned i=0;i<1000;i++){
  seed=seed*1664525u+1013904223u;s_updateFrame+=seed%9+1;
  auto*v=&refs[(seed>>10)%8];float health=((seed>>16)%120)*.01f;v->health=health;
  bool enabled=(seed&7)!=0,on=(seed&3)!=0;float dt=(seed%15)*.01f;
  failLight=(seed&15)==0;failHeavy=(seed&31)==1;failFlames=(seed&3)==0;
  switch(i%11){
  case 0:case 1:case 2:if(after)After::UpdateSmoke(v,enabled,health,on,s_updateFrame);else Before::UpdateSmoke(v,enabled,health,on,s_updateFrame);break;
  case 3:if(after)After::ExposedEngineFx::Update(dt,s_updateFrame);else Before::ExposedEngineFx::Update(dt);break;
  case 4:if(after)After::ExposedEngineFx::Impact(v,{0,0,0},.8f,s_updateFrame,access);else Before::ExposedEngineFx::Impact(v,{0,0,0},.8f);break;
  case 5:v->root=(seed&1)?nullptr:&roots[8+(v->refID-1)];break;
  case 6:if(after)After::ExposedEngineFx::Clear(v);else Before::ExposedEngineFx::Clear(v);break;
  case 7:if(after)After::s_pendingWreckFlames.push_back({v->refID,0});else Before::s_pendingWreckFlames.push_back({v->refID,0});break;
  case 8:v->present=(seed&1)!=0;if(after)After::UpdatePendingWreckFlames();else Before::UpdatePendingWreckFlames();break;
  case 9:if(after)After::StopVehicleDamageSmoke(v);else Before::StopVehicleDamageSmoke(v);break;
  case 10:if(after)After::StopAllVehicleDamageSmoke();else Before::StopAllVehicleDamageSmoke();break;
  }
  result.push_back(after?Capture(After::ExposedEngineFx::s_states,After::s_vehicleDamageSmoke,After::s_pendingWreckFlames):Capture(Before::ExposedEngineFx::s_states,Before::s_vehicleDamageSmoke,Before::s_pendingWreckFlames));
 }
 if(after)After::ExposedEngineFx::Reset();else Before::ExposedEngineFx::Reset();
 result.push_back(after?Capture(After::ExposedEngineFx::s_states,After::s_vehicleDamageSmoke,After::s_pendingWreckFlames):Capture(Before::ExposedEngineFx::s_states,Before::s_vehicleDamageSmoke,Before::s_pendingWreckFlames));
 return result;
}
int main(){
 for(unsigned seed=1;seed<=12;seed++)assert(Replay(false,seed)==Replay(true,seed));
 ResetFixture();After::s_pendingWreckFlames={{1,0}};failFlames=true;
 for(unsigned i=0;i<119;i++){After::UpdatePendingWreckFlames();assert(After::s_pendingWreckFlames.size()==1);}
 After::UpdatePendingWreckFlames();assert(After::s_pendingWreckFlames.empty());
 puts("damage visuals: 12000 baseline steps, smoke/emitter/retry state and effect order, scene replacement/reset, failure caching and 120-attempt expiry passed");
}
'''
with TemporaryDirectory(prefix='vehicle-damage-visuals-') as directory:
    work = Path(directory)
    cpp = work / 'test.cpp'
    cpp.write_text(fixture + '\nnamespace Before {\n' + lifecycle(old, True)
                   + '\n}\nnamespace After {\n' + lifecycle(new, False) + '\n}\n' + tests)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']]:
        subprocess.run(['g++', '-std=c++17', *flags, '-I' + str(root), str(cpp), '-o', str(work / 'test')], check=True)
        subprocess.run([str(work / 'test')], check=True)
