"""Run production startup and collection with native form/placement boundaries."""
import subprocess
import json
import struct
from CycleQueueHarness import extract, root
src=(root/'drivables/RaceDynamite.cpp').read_text()
start=extract(src,'void Start(').replace('*(UInt8*)kExplosionHitCall','opcode')
manifest=json.loads((root/'tools/esp_manifest.json').read_text())
record=next(r for g in manifest['groups'] if g['signature']=='PROJ' for r in g['records'] if r['editor_id']=='DrvRaceDynamiteProjectile')
payload=bytes.fromhex(next(s['hex'] for s in record['subrecords'] if s['type']=='DATA'))
flags,kind=struct.unpack_from('<HH',payload)
speed=struct.unpack_from('<f',payload,8)[0]
fuse,explosion=struct.unpack_from('<fI',payload,32)
assert flags&4 and kind==2 and speed==1200 and fuse==2.5 and explosion==0xE397F
local_id=int(record['form_id'],16)&0xFFFFFF
assert f'Resolve("New Vegas Drivables.esm", 0x{local_id:X})' in (root/'drivables/Racing.cpp').read_text()
fixture=r'''
#include "dynamics/RaceDynamite.h"
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <string>
using namespace RaceDynamite;using UInt32=unsigned;
constexpr unsigned kWeapon=0xBA0F3,kFormType_TESObjectWEAP=0x28,kFormType_TESObjectSTAT=0x20,kFormType_TESWorldSpace=0x41,kFormType_BGSProjectile=0x33;
struct TESForm {unsigned refID=0,typeID=0;};
struct BGSProjectile:TESForm {enum {eProjType_Lobber=2,kFlags_AltTrigger=4};unsigned type=2,projFlags=0x802;float altTimer=2.5f,speed=1200;TESForm* explosion=nullptr;};
struct TESObjectWEAP:TESForm {BGSProjectile* projectile=nullptr;};
struct TESWorldSpace:TESForm{};struct TESObjectCELL{};struct ExtraDataList{};struct NiVector3{float x,y,z;};
struct TESObjectREFR {unsigned refID=0;};
struct DataHandler {static DataHandler* GetSingleton();} handler;
bool data=true,hook=true,missingWeapon=false,missingPickup=false,missingWorld=false,missingProjectile=false,failSpawn=false,reenter=false;
unsigned opcode=0x90,calls=0,persists=0;
DataHandler* DataHandler::GetSingleton(){return data?&handler:nullptr;}
TESObjectWEAP weapon;TESForm pickup,blast;TESWorldSpace world;BGSProjectile projectile,raceProjectile;
TESObjectREFR refs[kPickups];
TESForm* LookupForm(unsigned id){
 if(id==kWeapon)return missingWeapon?nullptr:&weapon;
 if(id==pickup.refID)return missingPickup?nullptr:&pickup;
 if(id==world.refID)return missingWorld?nullptr:&world;
 if(id==raceProjectile.refID)return missingProjectile?nullptr:&raceProjectile;
 return nullptr;
}
'''+extract(src,'struct Owned {')+r''';
bool s_readyLogged[kPickups]{};Pickup s_pickups[kPickups];Owned s_refs[kPickups];
unsigned s_pickupCount=0,s_generation=1,s_projectile=0,s_explosion=0,s_litBase=0;
bool s_active=false,s_enabled=true,s_laneValid[kRacers]{},s_escapeClear[kRacers]{};
float s_aiPoll[kRacers]{},s_laneAfter[kRacers]{};const char* s_failure=nullptr;
std::string logs;
void Log(const char* format,...){char text[1024];va_list args;va_start(args,format);vsnprintf(text,sizeof text,format,args);va_end(args);logs+=text;logs+='\n';}
void Stop(){s_active=false;s_pickupCount=0;s_failure=nullptr;++s_generation;calls=persists=0;logs.clear();}
bool InitHooks(){return hook;}void Paused(){}
template<class T>T ThisCall(unsigned address,DataHandler* h,TESForm* base,NiVector3* p,NiVector3* rot,
 TESObjectCELL* cell,TESWorldSpace* w,TESObjectREFR* ref,int level,ExtraDataList* extra){
 assert(address==0x4698A0 && h==&handler && base==&pickup && !cell && w==&world && !ref && !level && !extra);
 assert(rot->x==0 && rot->y==0 && rot->z==0 && fabs(p->z-s_pickups[calls].p.z-55)<.001f);
 unsigned slot=calls++;
 if(reenter){++s_generation;s_pickupCount=3;s_active=true;s_refs[0].id=999;}
 refs[slot].refID=100+slot;return failSpawn?nullptr:&refs[slot];
}
template<class T>void ThisCall(unsigned address,TESObjectREFR* ref,bool persist){assert(address==0x565480 && ref && persist);++persists;}
'''+start+r'''
Track track;
void begin(){Start(track,world.refID,pickup.refID,0x55000C19,raceProjectile.refID);}
int main(int argc,char** argv){
 assert(argc==2);FILE* file=fopen(argv[1],"r");assert(file);char line[512];
 while(fgets(line,sizeof line,file)){
  unsigned count;
  if(sscanf(line,"track %u %f %f",&count,&track.length,&track.halfWidth)==3)continue;
  if(!strncmp(line,"point ",6)){auto& p=track.points[track.count++];assert(sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);}
 }
 fclose(file);weapon.refID=kWeapon;weapon.typeID=kFormType_TESObjectWEAP;weapon.projectile=&projectile;
 pickup.refID=0x55000C18;pickup.typeID=kFormType_TESObjectSTAT;world.refID=0x2D000801;world.typeID=kFormType_TESWorldSpace;
 projectile.refID=0xE3F03;projectile.explosion=&blast;blast.refID=0xE397F;
 raceProjectile=projectile;raceProjectile.refID=RACE_ID;raceProjectile.typeID=kFormType_BGSProjectile;
 raceProjectile.projFlags=RACE_FLAGS;raceProjectile.type=RACE_TYPE;raceProjectile.speed=RACE_SPEED;raceProjectile.altTimer=RACE_FUSE;
 begin();assert(s_active && s_projectile==raceProjectile.refID && s_pickupCount==7 && calls==7 && persists==7 && !s_failure);
 assert(logs.find("7/7 stations spawned")!=std::string::npos);
 for(unsigned i=0;i<s_pickupCount;++i){
  assert(s_refs[i].id==100+i && s_refs[i].base==pickup.refID);
  Rider r;r.eligible=r.continuous=true;r.car.id=1;r.car.speed=8;
  const auto& p=s_pickups[i];r.car.heading=atan2(p.forward.x,p.forward.y);r.previous=p.p-p.forward*20;r.car.p=p.p+p.forward*20;
  Hand hand;assert(Collect(s_pickups[i],&r,&hand,1,1,.1f)==0 && hand.phase==Armed);
 }
 for(unsigned flags:{0x802,0x806}){
  projectile.projFlags=flags;begin();assert(s_active && s_projectile==raceProjectile.refID && calls==7);
  assert(weapon.projectile==&projectile && projectile.projFlags==flags && raceProjectile.projFlags==RACE_FLAGS);
 }
 s_enabled=false;begin();assert(!s_active && !calls && logs.find("enabled 0")!=std::string::npos);s_enabled=true;
 hook=false;begin();assert(!s_active && !calls && s_failure && logs.find("opcode 90")!=std::string::npos);hook=true;
 for(bool* missing:{&missingWeapon,&missingPickup,&missingWorld,&missingProjectile}){*missing=true;begin();assert(!s_active && !calls && s_failure && logs.find("FAILED: forms")!=std::string::npos);*missing=false;}
 auto old=raceProjectile;raceProjectile.altTimer=0;begin();assert(!s_active && !calls && s_failure && logs.find("FAILED: projectile")!=std::string::npos);raceProjectile=old;
 raceProjectile.projFlags&=~BGSProjectile::kFlags_AltTrigger;begin();assert(!s_active && !calls && s_failure);raceProjectile=old;
 raceProjectile.typeID=kFormType_TESObjectSTAT;begin();assert(!s_active && !calls && s_failure);raceProjectile=old;
 failSpawn=true;begin();assert(!s_active && calls==7 && !persists && s_failure);failSpawn=false;
 reenter=true;begin();assert(calls==1 && !persists && s_pickupCount==3 && s_active && s_refs[0].id==999);
 puts("production startup: impact/timed vanilla dynamite untouched, private timed projectile from ESP -> 7 native placements -> collections; disabled/missing forms/invalid projectile/hook/placement failures diagnosed; callback reset preserved");
}
'''
for name,value in {'RACE_ID':0x55000000|local_id,'RACE_FLAGS':flags,'RACE_TYPE':kind,'RACE_SPEED':speed,'RACE_FUSE':fuse}.items():
    fixture=fixture.replace(name,str(value))
fixture=fixture.replace('#include <string>','#include <string>\n#include <cstring>')
out=root/'build/cycle_dynamite_trigger_20260916';out.mkdir(parents=True,exist_ok=True)
cpp=out/'startup.cpp';exe=out/'startup';cpp.write_text(fixture)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe),'/mnt/d/plugins/esp-mcp-server/courses/mojave_cycle/config/drivables/races/mojave_cycle.txt'],check=True)
