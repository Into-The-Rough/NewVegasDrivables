"""Native-call, ray and installer replay for the complete projectile flame hooks."""
import argparse
import ast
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


def block(source, marker):
    start = source.index(marker)
    end, depth = source.index('{', start) + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


tree = ast.parse((ROOT / 'tests/VehicleFlamesHarness.py').read_text())
fixture = next(ast.literal_eval(node.value) for node in tree.body if isinstance(node, ast.Assign)
               and any(isinstance(t, ast.Name) and t.id == 'fixture' for t in node.targets))
fixture = fixture.replace('#include <cstdio>', '#include <cstdio>\n#include <functional>\n#include <limits>')
fixture = fixture.replace('struct NiVector3 {float x=0,y=0,z=0;};', 'struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};')
fixture = fixture.replace('struct BGSProjectile:TESForm {enum{eProjType_Flame=4};unsigned type=0;};',
                          'struct BGSProjectile:TESForm {enum{eProjType_Flame=4};unsigned type=0;float range=1000;};')
fixture = fixture.replace('struct Projectile:TESObjectREFR {TESObjectWEAP* sourceWeap=nullptr;TESObjectREFR* sourceRef=nullptr;};', r'''
struct Projectile:TESObjectREFR {
 TESObjectWEAP* sourceWeap=nullptr;TESObjectREFR* sourceRef=nullptr;TESForm* baseForm=nullptr;
 NiVector3 rotation;float flt0D4=1000,distTravelled=0;bool noPosition=false;
 NiVector3* GetPos(){return noPosition?nullptr:&position;}float AdjustRot(UInt32){return rotation.z;}
};
''')
fixture = fixture.replace('std::string line=text;', 'std::string line=text;if(line.find("installed (chained")!=std::string::npos){events.push_back(line);return;}')
fixture = fixture.replace('assert(point);auto at=', 'if(!point)return position;auto at=')
fixture += r'''
#ifdef _MSC_VER
#define STUB_THIS __fastcall
#define STUB_EDX ,void*
#else
#define __cdecl
#define __thiscall
#define __fastcall
#define STUB_THIS
#define STUB_EDX
#endif
#include "drivables/BonnetShotGate.h"
#include "drivables/VehicleFlames.h"
#include "drivables/VehicleFlameAccess.h"
#include "drivables/VehicleProjectileAccess.h"
#include "drivables/SceneQueries.h"
UInt32 threadID=42;
UInt32 GetCurrentThreadId(){return threadID;}
std::map<UInt32,UInt32> originalCalls,installed;
unsigned installFailure=0;
class CallDetour {
 UInt32 original=0;
public:
 bool ReplaceCall(UInt32 site,UInt32 hook){Log("install",site);if(installFailure&(site==0x5245BD?1:2))return false;original=originalCalls.at(site);installed[site]=hook;return true;}
 UInt32 GetOverwrittenAddr()const{return original;}
};
UInt32* STUB_THIS ActorFilter(Actor* actor STUB_EDX,UInt32* out){Log("filter",actor->refID,*out);*out=0x12340025;return out;}
namespace Drivables {
static UInt32 s_mainThreadId=42;
const UInt32 kAddr_GetActorFilterInfo=(UInt32)&ActorFilter;
UInt8* s_hkBody=(UInt8*)0x1234;
bool rayHit=false;float rayFraction=1;TESObjectREFR* rayOwner=nullptr;
void ForgetFlame(UInt32){}
float PrepareHullFireDamage(UInt32,UInt32,float,float amount){return amount;}
namespace VehicleFlames {
 TESObjectREFR* Eligible(TESObjectREFR* ref){Log("eligible",ref?ref->refID:0);return ref&&ref->registered&&!ref->disabled&&health[ref->refID]>0?ref:nullptr;}
 UInt32 DamageKind(Projectile* projectile,TESForm* base){Log("kind",projectile?projectile->refID:0,base?base->refID:0);return base&&((BGSProjectile*)base)->type==BGSProjectile::eProjType_Flame?1:0;}
 void Contact(TESObjectREFR* ref,Projectile* projectile,const NiVector3& point,const char* path,const Ray* ray){Log("contact",ref->refID,projectile->refID,Bits(point.x),Bits(point.y),Bits(point.z),path,Bits(ray->origin.x),Bits(ray->direction.y),Bits(ray->range));}
}
namespace SceneQueries {
 bool ProbeRay(const Context& context,const RayRequest& request,const RayOutputs& output){
  assert(context.driveBody==s_hkBody&&context.frame==0&&!context.isVehicleBase);assert(request.skipDriveBody);
  assert(!output.actorRefID&&!output.material&&!output.body&&!output.normal&&!output.complete);
  Log("ray",Bits(request.from.x),Bits(request.from.y),Bits(request.from.z),Bits(request.to.x),Bits(request.to.y),Bits(request.to.z),request.filterInfo);
  *output.fraction=rayFraction;*output.owner=rayOwner;return rayHit;
 }
}
bool ProbeRay(float x,float y,float z,float ex,float ey,float ez,UInt32 filter,float* fraction,UInt32* actor,TESObjectREFR** owner){
 return SceneQueries::ProbeRay({s_hkBody,0,nullptr},{{x,y,z},{ex,ey,ez},filter,true},{fraction,actor,owner});
}
}
namespace ShipWeapons {
bool spawnAvailable=false,alter=false;
void SetSpawnAvailable(bool enabled){spawnAvailable=enabled;Log("available",enabled);}
void* BeginSpawn(TESObjectREFR* source,TESObjectWEAP* weapon,float& yaw,float& pitch,float& sy,float& sp,float& x,float& y,float& z,UInt32& node){
 Log("begin",source?source->refID:0,weapon?weapon->refID:0);if(!alter)return nullptr;yaw=.2f;pitch=.3f;sy=sp=0;x=5;y=6;z=7;node=0;return (void*)1;
}
void EndSpawn(void* capture,Projectile* projectile){Log("end",capture?1:0,projectile?projectile->refID:0);}
}
Projectile shot;
bool failSpawn=false;
std::function<void()> onSpawn;
Projectile* __cdecl NativeSpawn(BGSProjectile* base,TESObjectREFR* source,UInt32 combat,TESObjectWEAP* weapon,
 float x,float y,float z,float yaw,float pitch,UInt32 node,UInt32 grenade,UInt32 hit,UInt32 gravity,float sy,float sp,UInt32 cell){
 Log("native spawn",base?base->refID:0,source?source->refID:0,combat,weapon?weapon->refID:0,Bits(x),Bits(y),Bits(z),Bits(yaw),Bits(pitch),node,grenade,hit,gravity,Bits(sy),Bits(sp),cell);
 if(onSpawn)onSpawn();return failSpawn?nullptr:&shot;
}
int __cdecl NativePick(void* data,Projectile* projectile,UInt32 base,float* distance,UInt32 land,float max){
 Log("native pick",data?1:0,projectile?projectile->refID:0,base,distance?1:0,land,Bits(max));if(distance)*distance=27;return -7;
}
'''

baseline = subprocess.check_output(['git', 'show', BASELINE + ':Drivables.cpp'], cwd=ROOT, text=True)
common = fixture + 'namespace Drivables {\n' + function(baseline, 'VisitKnownVehicleIDs')
common += function(baseline, 'FlameSourceVehicle').replace('static bool FlameSourceVehicle', 'bool VehicleFlameAccess::IsSource') + '}\n'
old = common + 'namespace Drivables {\nusing FlameRay=VehicleFlames::Ray;\n'
old_namespace = block(baseline, '\tnamespace FlameProjectileVehicle\n')
for previous, current in [('FlameVehicleRef', 'VehicleFlames::Eligible'), ('FlameSourceVehicle', 'VehicleFlameAccess::IsSource'),
                          ('FlameDamageKind', 'VehicleFlames::DamageKind'), ('FlameVehicleContact', 'VehicleFlames::Contact')]:
    old_namespace = old_namespace.replace(previous, current)
old += old_namespace + '\n}\nnamespace Hooks=Drivables::FlameProjectileVehicle;\nvoid Init(){Hooks::Install();}\n'

parser = argparse.ArgumentParser()
parser.add_argument('--core', type=Path, default=ROOT / 'Drivables.cpp')
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
core = args.core.read_text()
owner = (ROOT / 'drivables/FlameProjectileHooks.cpp').read_text()
owner = '\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
new = common + 'namespace Drivables {\n' + function(core, 'VisitKnown') + function(core, 'ProbeFlameRay') + '}\n'
new += owner + '\nnamespace Hooks=Drivables::FlameProjectileHooks;\nvoid Init(){Hooks::InitHooks(42);}\n'

scenarios = r'''
using namespace Drivables;
void Dump(){Log("counters",Hooks::s_probeCount,Hooks::s_playerSpawnCount,Hooks::s_flameSpawnCount);for(auto& e:events)std::puts(e.c_str());events.clear();}
void Reset(){
 refs.clear();health.clear();profileIDs.clear();hullIDs.clear();profiles.clear();roots.clear();s_parkedMotion.clear();profiles[1]=Config();
 s_playerSession={};for(auto& s:s_aiSessions)s={};for(auto& s:s_seenVehicles)s={};for(auto& id:s_liveVehicles)id=0;
 rayHit=false;rayFraction=1;rayOwner=nullptr;shot={};shot.refID=900;threadID=42;failSpawn=false;onSpawn={};ShipWeapons::alter=false;
}
Actor& Add(UInt32 id,float x,float y){auto& ref=refs[id];ref.refID=id;ref.position={x,y,0};health[id]=1600;profileIDs[id]=1;hullIDs.push_back(id);return ref;}
int main(){
 originalCalls={{0x5245BD,(UInt32)&NativeSpawn},{0x9B3B4A,(UInt32)&NativePick}};
 for(installFailure=0;installFailure<4;++installFailure){Init();Dump();}installFailure=0;Init();Dump();
 BGSProjectile base;base.refID=700;base.typeID=kFormType_BGSProjectile;base.type=BGSProjectile::eProjType_Flame;
 TESObjectWEAP weapon;weapon.refID=800;weapon.projectile=&base;Actor source;source.refID=600;source.actor=true;
 auto spawn=[&](){return Hooks::SpawnProjectileHook(&base,shot.sourceRef,9,&weapon,1,2,3,.1f,.2f,11,12,13,14,.4f,.5f,15);};
 for(unsigned mode=0;mode<13;++mode){
  Reset();Add(1,0,100);Add(2,0,300);shot.baseForm=&base;shot.sourceWeap=&weapon;shot.sourceRef=mode%2?&source:PlayerCharacter::GetSingleton();
  shot.position={0,0,20};shot.rotation={.02f,0,.03f};base.range=1300;
  if(mode==0)rayHit=true,rayOwner=&refs[1],rayFraction=.15f;
  if(mode==1)rayHit=true,rayOwner=&refs[2],rayFraction=-.5f;
  if(mode==2)rayHit=true,rayOwner=&refs[2],rayFraction=1.5f;
  if(mode==3)rayHit=true,rayOwner=&refs[1],rayFraction=.15f,s_playerSession={true,1};
  if(mode==4)rayHit=true,rayFraction=.01f;
  if(mode==5)shot.flt0D4=0,shot.distTravelled=20;
  if(mode==6)shot.flt0D4=5000;
  if(mode==7)shot.noPosition=true;
  if(mode==8)shot.rotation.x=std::numeric_limits<float>::infinity();
  if(mode==9)shot.flt0D4=shot.distTravelled=1300;
  if(mode==10)threadID=43;
  if(mode==11)ShipWeapons::alter=true;
  if(mode==12)failSpawn=true;
  assert(spawn()==(failSpawn?nullptr:&shot));float distance=0;
  assert(Hooks::TargetPickHook((void*)1,&shot,44,&distance,55,66)==-7&&distance==27);Dump();
 }
 Reset();shot.baseForm=&base;shot.sourceRef=&source;shot.sourceWeap=&weapon;base.type=0;assert(spawn()==&shot);Dump();base.type=BGSProjectile::eProjType_Flame;
 Reset();shot.baseForm=&base;shot.sourceRef=PlayerCharacter::GetSingleton();shot.sourceWeap=&weapon;
 bool nested=false;onSpawn=[&](){
  Log("callback");if(nested)return;nested=true;assert(BonnetDamage::SpawnScope::Admit(10));spawn();assert(!BonnetDamage::SpawnScope::Admit(10));
  refs.clear();hullIDs.clear();s_playerSession={};shot.position={12,13,14};
 };
 spawn();assert(BonnetDamage::SpawnScope::Admit(10));Dump();
 Reset();assert(Hooks::TargetPickHook(nullptr,nullptr,1,nullptr,2,3)==-7);Dump();
 Reset();for(unsigned i=1;i<=130;++i)Add(i,0,float(i)*200);shot.baseForm=&base;shot.sourceRef=&source;shot.flt0D4=4000;
 shot.sourceWeap=&weapon;spawn();Dump();
}
'''

work = ROOT / 'build/core_to_5000/flame_projectile_hooks'
work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='flame-hooks-', dir=work if args.native else None) as folder:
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
        print(mode + ': exact event/state replay matches ' + BASELINE + ' (' + str(len(outputs[0].splitlines())) + ' records)')
