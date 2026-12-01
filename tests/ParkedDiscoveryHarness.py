"""Run the complete production seen-vehicle scan against native reference contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import re
import subprocess

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--baseline')
parser.add_argument('--core', type=Path, default=root / 'Drivables.cpp')
args = parser.parse_args()
source = (subprocess.check_output(['git', 'show', args.baseline + ':Drivables.cpp'],
          cwd=root, text=True) if args.baseline else args.core.read_text())
owned = 'namespace ParkedDiscoveryAccess' in source
scan_source = (root / 'drivables/ParkedDiscovery.cpp').read_text() if owned else source


def block(text, signature):
    start = text.index(signature)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


code = r'''
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>
using UInt32=unsigned;using UInt8=unsigned char;
'''
code += block((root / 'nvse/GameForms.h').read_text(), 'enum FormType') + ';\n'
code += r'''
unsigned lookups=0,classifications=0,parks=0,converts=0,applies=0,stops=0;
int cell;
struct TESForm {
 UInt32 refID=0;UInt8 typeID=kFormType_None;
 virtual bool GetIsReference(){++classifications;return false;}
 virtual bool IsActor(){return false;}
};
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;void* parentCell=&cell;
 TESObjectREFR(){typeID=kFormType_TESObjectREFR;}
 bool GetIsReference()override{++classifications;return true;}
};
struct Actor:TESObjectREFR {
 unsigned lifeState=0;
 Actor(){typeID=kFormType_Creature;}
 bool IsActor()override{return true;}
'''
code += block((root / 'nvse/GameObjects.h').read_text(), 'bool GetDead() const') + '\n};\n'
code += block(scan_source, 'struct SeenVehicle') + ';\n'
code += re.search(r'constexpr int kSeenSlots = [^;]+;', scan_source)[0] + '\n'
code += r'''
SeenVehicle s_seenVehicles[kSeenSlots];UInt32 s_seenScanIdx=0;
std::map<UInt32,TESForm*> forms;
std::vector<UInt32> s_vehicleForms;
std::set<UInt32> hulls,occupied;
struct Config {bool oneBody=false,glassShatter=true,doorDamage=true;} profile,s_cfgGlobal;
std::map<UInt32,UInt8> s_vehicleDamageSmoke,s_vehicleFlameContact,s_tyreStateMap,s_glassStateMap,s_hoodStateMap;
TESForm* LookupForm(UInt32 id){++lookups;auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
bool AnySessionDriving(UInt32 id){return occupied.count(id)!=0;}
namespace OneBody {bool IsHull(UInt32 id){return hulls.count(id)!=0;}}
'''
for signature in ['bool IsRegisteredVehicleBase(', 'bool IsRegisteredVehicleActor(']:
    registry = source if signature in source else (root / 'drivables/VehicleProfiles.cpp').read_text()
    code += block(registry, signature) + '\n'
code += r'''
Config* ProfileForForm(UInt32 id){return id==100?&profile:nullptr;}
Config* ProfileForVehicle(TESObjectREFR* ref){return ref->baseForm?ProfileForForm(ref->baseForm->refID):nullptr;}
void StopVehicleDamageSmoke(TESObjectREFR* ref){++stops;s_vehicleDamageSmoke.erase(ref->refID);}
namespace DamageVisuals {
 void StopSmoke(TESObjectREFR* ref){++stops;s_vehicleDamageSmoke.erase(ref->refID);}
 void ForgetSmoke(UInt32 id){s_vehicleDamageSmoke.erase(id);}
}
namespace VehicleFlames {void Forget(UInt32 id){s_vehicleFlameContact.erase(id);}}

void ConvertOneBodySeed(Actor* ref){assert(ref->baseForm->refID==100 && !ref->GetDead());++converts;}
float VehicleHealthFraction(TESObjectREFR*){return 1;}
void UpdateVehicleDamageSmoke(TESObjectREFR*,const Config&,float){++applies;}
void ApplyGlassState(TESObjectREFR*,UInt8){++applies;}
UInt8 LampMaskFor(UInt32){return 0;}
void ApplyLampState(TESObjectREFR*,UInt8){++applies;}
bool HoodDamageEnabled(TESObjectREFR*){return true;}
void ApplyHoodPose(TESObjectREFR*,UInt8,float){++applies;}
void ApplyDoorDamageState(TESObjectREFR*){++applies;}
namespace Bumpers {void Apply(TESObjectREFR*){++applies;}}
namespace Boots {void Apply(TESObjectREFR*){++applies;}}
namespace RearLights {void Apply(TESObjectREFR*){++applies;}}
namespace BucketLoader {void Track(TESObjectREFR*){++applies;}}
void ParkVehicle(Actor* ref){assert(ref && ref->baseForm->refID==100);++parks;}
bool DeflateJobActive(UInt32){return false;}
void ApplyParkedFlats(TESObjectREFR*,UInt8,UInt8){++applies;}
void ParkedConform(Actor*){++applies;}
'''
if 'GlassDamage::Clear' in source:
    code += block((root / 'drivables/GlassDamageRuntime.cpp').read_text(), 'UInt8 VehicleGlassState(') + '\n'
if 'HoodDamage::Clear' in source:
    code += block((root / 'drivables/HoodDamageRuntime.cpp').read_text(), 'UInt8 VehicleHoodState(') + '\n'
if owned:
    code += block(source, 'namespace ParkedDiscoveryAccess') + '\n'
    code += block(scan_source, 'static void ScanOne()').replace('ScanOne()', 'ScanSeenVehicles()') + '\n'
else:
    code += block(source, 'static void ScanSeenVehicles()') + '\n'
code += r'''
void Reset(){
 for(auto& v:s_seenVehicles)v=SeenVehicle();s_seenScanIdx=0;
 forms.clear();hulls.clear();occupied.clear();s_vehicleForms={100};
 s_vehicleDamageSmoke.clear();s_vehicleFlameContact.clear();s_tyreStateMap.clear();
 lookups=classifications=parks=converts=applies=stops=0;profile=Config();
}
void Visit(TESForm* form){
 if(form)forms[10]=form;
 s_seenVehicles[1].refID=10;s_vehicleDamageSmoke[10]=1;s_vehicleFlameContact[10]=1;
 ScanSeenVehicles();
}
void Dropped(){
 assert(!s_seenVehicles[1].refID && !parks && !converts && !applies);
 assert(s_vehicleDamageSmoke.empty() && s_vehicleFlameContact.empty());
 assert(lookups==1);
}
int main(int argc,char**argv){
 assert(argc==2);std::string group=argv[1];
 TESForm base,unknown; base.refID=100;unknown.refID=999;
 Actor actor;actor.refID=10;actor.baseForm=&base;
 TESObjectREFR hull;hull.refID=10;hull.baseForm=&base;
 if(group=="creature"){
  Reset();Visit(&actor);
  assert(s_seenVehicles[1].refID==10 && parks==1 && !converts && applies>0);
  assert(lookups==1 && classifications==1 && actor.typeID!=kFormType_TESObjectREFR);
 }else if(group=="seed"){
  Reset();profile.oneBody=true;Visit(&actor);
  assert(s_seenVehicles[1].refID==10 && converts==1 && !parks && !applies);
 }else if(group=="hull"){
  Reset();hulls.insert(10);Visit(&hull);
  assert(s_seenVehicles[1].refID==10 && !parks && !converts && applies>0);
 }else if(group=="invalid"){
  Reset();Visit(&hull);Dropped();
  Reset();Visit(&base);Dropped();
  Reset();Visit(nullptr);Dropped();
  Reset();actor.parentCell=nullptr;Visit(&actor);Dropped();actor.parentCell=&cell;
  Reset();hulls.insert(10);hull.parentCell=nullptr;Visit(&hull);Dropped();hull.parentCell=&cell;
  for(unsigned dead:{1u,2u}){Reset();actor.lifeState=dead;Visit(&actor);Dropped();}
  actor.lifeState=0;Reset();actor.baseForm=&unknown;Visit(&actor);Dropped();
  Reset();actor.baseForm=nullptr;Visit(&actor);Dropped();actor.baseForm=&base;
 }else if(group=="budget"){
  Reset();hull.refID=11;forms[10]=&actor;forms[11]=&hull;hulls.insert(11);
  s_seenVehicles[1].refID=10;s_seenVehicles[2].refID=11;
  ScanSeenVehicles();assert(parks==1 && lookups==1 && s_seenScanIdx==1);
  ScanSeenVehicles();assert(parks==1 && lookups==2 && s_seenScanIdx==2);
  assert(s_seenVehicles[2].refID==11);
  unsigned before=applies;
  for(int i=0;i<kSeenSlots-2;++i)ScanSeenVehicles();
  assert(lookups==2 && applies==before);
  ScanSeenVehicles();assert(lookups==3 && parks==2);
 }else if(group=="occupied"){
  Reset();occupied.insert(10);Visit(&actor);
  assert(s_seenVehicles[1].refID==10 && s_seenVehicles[1].applied==0xFF);
  assert(!lookups && !classifications && !parks && !converts && !applies);
 }else assert(false);
 std::printf("parked discovery: %s passed\n",argv[1]);
}
'''
with TemporaryDirectory(prefix='parked-discovery-') as directory:
    path = Path(directory)
    cpp = path / 'test.cpp'
    cpp.write_text(code)
    failures = []
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(exe)], check=True)
        for case in ['creature', 'seed', 'hull', 'invalid', 'budget', 'occupied']:
            result = subprocess.run([str(exe), case])
            if result.returncode:
                failures.append(f'{mode}/{case}: {result.returncode}')
    if failures:
        raise SystemExit('parked discovery failures: ' + ', '.join(failures))
