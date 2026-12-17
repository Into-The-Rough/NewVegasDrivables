"""Exercise production rear-door passenger poses, damage and scene replacement."""
from pathlib import Path
import argparse
import subprocess
import sys
import tempfile
import re

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from core_inventory import inventory

source=(ROOT/'drivables/DoorDamageRuntime.cpp').read_text()
def function(name, path='drivables/DoorDamageRuntime.cpp'):
    source=(ROOT/path).read_text()
    f=next(f for f in inventory(source)['functions'] if f['short']==name)
    return '\n'.join(source.splitlines()[f['start']-1:f['end']])+'\n'

fixture=r'''
#include <cassert>
#include "drivables/IdleQueue.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <map>
#include <vector>
#include <string>
#include "drivables/DoorDamage.h"
#include "drivables/DoorAnimation.h"
#include <limits>
using UInt32=unsigned;using UInt8=unsigned char;using namespace Drivables;
constexpr unsigned kFormType_TESObjectREFR=1;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiFixedString {const char* value;static NiFixedString Intern(const char* s){return {s};}};
struct NiMatrix33 {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiAVObject {
 struct Transform {NiMatrix33 rotate;NiVector3 translate;float scale=1;} m_transformLocal,m_transformWorld;
 std::map<std::string,NiAVObject*> children;
 NiAVObject* GetObjectByName(NiFixedString* key){auto i=children.find(key->value);return i==children.end()?nullptr:i->second;}
 NiMatrix33& LocalRotate(){return m_transformLocal.rotate;}
};
struct TESForm {unsigned refID=0,typeID=kFormType_TESObjectREFR;bool IsActor(){return false;}};
struct TESObjectREFR:TESForm {TESForm* baseForm=nullptr;NiAVObject* root=nullptr;};
struct Actor:TESObjectREFR {bool GetDead(){return false;}};
TESForm base{0xC8C};TESObjectREFR vehicle;TESForm* current=&vehicle;
TESForm* LookupForm(unsigned id){return current&&current->refID==id?current:nullptr;}
void* GetVehicleNode(TESObjectREFR* v){return v->root;}
unsigned DoorProfileID(TESObjectREFR*){return base.refID;}
unsigned BuiltinVehicleLow(unsigned id){return id;}
namespace OneBody {bool IsHull(unsigned){return true;}}
const GeneratedDoorProfiles::Profile* DoorProfile(TESObjectREFR*){return GeneratedDoorProfiles::Find(0xC8C);}
namespace VehicleAddonParts {
const GeneratedDoorProfiles::Profile* FindDoorProfile(unsigned id){return GeneratedDoorProfiles::Find(id);}
const char* DoorNode(unsigned,unsigned side){static const char* names[]={"DoorFL","DoorFR","DoorRL","DoorRR"};return names[side];}
unsigned DoorProp(unsigned,unsigned side){return side<2?0:DoorProfile(&vehicle)->rearProps[side-2];}
}
std::map<unsigned,DoorDamage::State> s_doorDamageMap;

void Log(const char*,...){}
void (*onUpdate)()=nullptr;unsigned updates=0;
void UpdateSceneObject(UInt8*){++updates;if(onUpdate)onUpdate();}
struct Config {bool doorDamage=true,animatedDoors=true,qualifiedForms=false;float doorHealth=45;unsigned doorLeftLow=1,doorRightLow=2;char sndDoorTear[96]="tear";} config;
Config* ProfileForForm(unsigned){return &config;}
Config* ProfileForVehicle(TESObjectREFR*){return &config;}
namespace CarTransitionProfile {struct Profile {unsigned char authoredDoors=3;};}
namespace CarAnim {bool GetTransitionProfile(unsigned,const Config&,CarTransitionProfile::Profile&){return true;}}
namespace Boarding {unsigned lastMask=0,lastPresent=0;void DoorPose(TESObjectREFR*,float,unsigned mask,unsigned present){lastMask=mask;lastPresent=present;}}
struct VehicleSessionState;
bool IsRegisteredVehicleActor(TESObjectREFR*){return false;}
@SEATS@
bool HasVisibleCompanionPassenger(unsigned){return SeatOccupancy::s_passengers[0].active;}
bool DoorDamageEnabled(){return true;}bool DoorDamagePlayerDriving(unsigned){return false;}
struct PlayerCharacter {static TESObjectREFR* GetSingleton(){return nullptr;}};
struct Projectile {TESObjectREFR* sourceRef=&vehicle;float hitDamage=45;};
NiVector3 WorldDeltaToLocal(NiAVObject*,NiVector3 point){return point;}
void NoteSeenVehicle(unsigned){}void PlayVehicleSound(const char*,float){}
#ifndef _MSC_VER
template<size_t N>void strcpy_s(char(&out)[N],const char* in){std::strncpy(out,in,N);}
#endif
bool spawnResult=true;unsigned spawned=0,lastSide=0;
bool SpawnDetachedDoor(TESObjectREFR*,const Config&,const GeneratedDoorProfiles::Profile&,unsigned side){++spawned;lastSide=side;return spawnResult;}
'''
code=fixture+'\n'.join(function(n) for n in ('MissingDoorMask','PoseDoors','ApplyDoorDamageState',
    'RestoreDoorDamageState','ApplyLoadedDoorDamage','DoorHitCheck'))
occupancy=(ROOT/'drivables/SeatOccupancy.cpp').read_text()
def definition(name,text,struct=False):
    pattern=(r'\b(?:struct|enum)\s+'+name+r'[^{};]*\{' if struct else r'\b(?:static\s+)?[\w:*&<>]+\s+'+name+r'\([^;{}]*\)\s*\{')
    match=re.search(pattern,text);assert match,name;depth=1
    for pos in range(match.end(),len(text)):
        depth+=(text[pos]=='{')-(text[pos]=='}')
        if not depth:return text[match.start():pos+1]+(';' if struct else '')
seats='''constexpr UInt32 kPassengerCapacity=3,kPassengerIdle=0x3BCB;
namespace SeatClone {struct Visual {NiAVObject* seatRoot=nullptr;NiAVObject* sequence=nullptr;float time=0;UInt32 updateFrame=0;bool advanceLogged=false;};bool Visible(const Visual&){return false;}}
namespace OccupantSway {struct State {};}
namespace SeatedBody {struct Pose {};bool Shown(const Pose&){return false;}}
namespace SeatOccupancy {
'''+definition('Kind',(ROOT/'drivables/SeatOccupancy.h').read_text(),True)+definition('OccupantInfo',(ROOT/'drivables/SeatOccupancy.h').read_text(),True)+'\n'
seats+='\n'.join(re.findall(r'constexpr UInt32 k(?:SeatVehicle|Occupant)Capacity = [^;]*;',occupancy))+'\n'
seats+='\n'.join(definition(n,occupancy,True) for n in ('PassengerPresentationState','OccupantView','PassengerState','SeatVehicle'))
seats+='\nPassengerState s_passengers[kOccupantCapacity];SeatVehicle s_vehicles[kSeatVehicleCapacity];SeatedBody::Pose s_bodies[kOccupantCapacity];\n'
seats+='\n'.join(definition(n,occupancy) for n in ('OccupantIndex','BodyOf','SeatsOf','FindVehicle','OpenRecord','ResolvePassengerVehicle','ResolveVehicle','Inspect'))+'\n}\n'
seats+='void seat(unsigned i,NiVector3 at){auto& s=SeatOccupancy::s_passengers[i];s={};s.active=true;s.vehicleRefID=19;s.seatLocal=at;}\n'
code=code.replace('@SEATS@',seats)
code+=function('CompanionSeat','drivables/CompanionPassenger.cpp')
code+=function('CompanionPassengerDoorMask','drivables/CompanionPassenger.cpp')
code+='namespace RideTransition {struct State {unsigned vehicleID=19;UInt8 doorMask=1;};\n'
code+=function('PresentDoors','drivables/RideTransition.cpp')+function('ApplyDoorPose','drivables/RideTransition.cpp')+'}\n'
code+=r'''
NiAVObject root,frontLeft,frontRight,rearLeft,rearRight,replacement;
void ReplaceRight(){root.children["DoorRR"]=&replacement;onUpdate=nullptr;}
void RemoveVehicle(){current=nullptr;onUpdate=nullptr;}
void ClearLoadedMap(){s_doorDamageMap.clear();onUpdate=nullptr;}
int main(){
 vehicle.refID=19;vehicle.baseForm=&base;vehicle.root=&root;
 root.children={{"DoorFL",&frontLeft},{"DoorFR",&frontRight},{"DoorRL",&rearLeft},{"DoorRR",&rearRight}};
 const auto& profile=*GeneratedDoorProfiles::Find(0xC8C);
 assert(DoorAnimation::SeatDoor(profile,-10,33)==1);
 assert(DoorAnimation::SeatDoor(profile,-10,-33)==2);
 assert(DoorAnimation::SeatDoor(profile,-75,33)==4);
 assert(DoorAnimation::SeatDoor(profile,-75,-33)==8);
 assert(!DoorAnimation::SeatDoor(profile,std::numeric_limits<float>::quiet_NaN(),33));
 SeatOccupancy::s_vehicles[0].refID=19;SeatOccupancy::s_vehicles[0].open=true;using SeatOccupancy::s_passengers;
 assert(!CompanionPassengerDoorMask(19));
 seat(0,{-10,-33,14});assert(CompanionPassengerDoorMask(19)==2);
 seat(1,{-75,33,14});assert(CompanionPassengerDoorMask(19)==6);
 seat(2,{-75,-33,14});assert(CompanionPassengerDoorMask(19)==14);
 s_passengers[1].suspended=true;assert(CompanionPassengerDoorMask(19)==10);s_passengers[1].suspended=false;
 s_passengers[2].enclosed=true;assert(CompanionPassengerDoorMask(19)==6);s_passengers[2].enclosed=false;
 assert(!CompanionPassengerDoorMask(20));SeatOccupancy::s_vehicles[0].open=false;assert(!CompanionPassengerDoorMask(19));SeatOccupancy::s_vehicles[0].open=true;
 base.refID=0xC8A;assert(CompanionPassengerDoorMask(19)==3);base.refID=0xC8C;
 RideTransition::State transition;transition.doorMask|=CompanionPassengerDoorMask(19);
 assert(transition.doorMask==15&&RideTransition::PresentDoors(&vehicle,15)==15);
 RideTransition::ApplyDoorPose(transition,1);
 assert(rearLeft.LocalRotate().cr[1][0]<-.9f&&rearRight.LocalRotate().cr[1][0]>.9f&&Boarding::lastMask==15&&Boarding::lastPresent==15);
 ApplyDoorDamageState(&vehicle);assert(rearLeft.LocalRotate().cr[1][0]<-.9f);
 RideTransition::ApplyDoorPose(transition,0);assert(rearLeft.LocalRotate().cr[1][0]==0&&rearRight.LocalRotate().cr[1][0]==0);
 base.refID=0xC8A;assert(RideTransition::PresentDoors(&vehicle,15)==3);base.refID=0xC8C;
 Projectile bullet;
 assert(DoorHitCheck(&vehicle,{-75,83,60},&bullet)&&lastSide==2&&spawned==1);
 assert(MissingDoorMask(19)==4&&rearLeft.m_transformLocal.scale<.01f&&frontLeft.m_transformLocal.scale==1);
 assert(RideTransition::PresentDoors(&vehicle,15)==11);
 RideTransition::ApplyDoorPose(transition,1);assert(rearLeft.LocalRotate().cr[1][0]==0&&rearLeft.m_transformLocal.scale<.01f&&Boarding::lastMask==11&&Boarding::lastPresent==11);
 RestoreDoorDamageState(&vehicle);assert(!MissingDoorMask(19)&&rearLeft.m_transformLocal.scale==1);
 spawnResult=false;assert(DoorHitCheck(&vehicle,{-75,-83,60},&bullet));assert(!MissingDoorMask(19));spawnResult=true;
 s_doorDamageMap[19].missingMask=8;onUpdate=ReplaceRight;ApplyDoorDamageState(&vehicle);
 assert(replacement.m_transformLocal.scale<.01f&&rearRight.m_transformLocal.scale==1);
 root.children["DoorRR"]=&rearRight;onUpdate=ReplaceRight;RideTransition::ApplyDoorPose(transition,1);assert(replacement.LocalRotate().cr[1][0]==0);
 s_doorDamageMap.clear();onUpdate=ReplaceRight;RideTransition::ApplyDoorPose(transition,1);assert(replacement.LocalRotate().cr[1][0]>.9f);
 unsigned before=updates;onUpdate=RemoveVehicle;RideTransition::ApplyDoorPose(transition,1);assert(updates==before+1);current=&vehicle;
 before=updates;onUpdate=RemoveVehicle;ApplyDoorDamageState(&vehicle);assert(updates==before+1);
 current=&vehicle;s_doorDamageMap[19].missingMask=4;s_doorDamageMap[20].missingMask=8;
 onUpdate=ClearLoadedMap;ApplyLoadedDoorDamage();assert(s_doorDamageMap.empty());
 puts("rear doors: independent hits, failed spawn rollback, seat routing, passenger open/close, missing-door exclusion, repair and scene replacement passed");
}
'''
parser=argparse.ArgumentParser();parser.add_argument('--native',action='store_true');args=parser.parse_args()
work=ROOT/'build/desoto_rear_parts';work.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(dir=work if args.native else None) as folder:
    folder=Path(folder);cpp=folder/'rear.cpp';cpp.write_text(code)
    modes=[['/O2'],['/Od','/RTC1']] if args.native else [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']]
    for flags in modes:
        exe=folder/('rear.exe' if args.native else 'rear')
        if args.native:
            def windows(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
            bat=folder/'run.bat'
            command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe)])
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=folder,check=True)
        else:subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)

assert 's_mountDoorMask |= CompanionPassengerDoorMask(s_vehRefID)' in (ROOT/'Drivables.cpp').read_text()
assert 'DriverDoor(ResolveVehicleRef(state.vehicleID)) | CompanionPassengerDoorMask(state.vehicleID)' in (ROOT/'drivables/RideTransition.cpp').read_text()
for name in ('HorseCommandMenu.cpp','VehicleServiceRuntime.cpp'):
    assert 'Doors & Boot' not in (ROOT/'drivables'/name).read_text()
