#!/usr/bin/env python3
"""Run the actual melee aim/hit adapters against the production bumper module."""

import subprocess
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]


def main():
    source=(ROOT/'drivables/RiderMelee.cpp').read_text()
    start=source.index('\tstatic TESObjectREFR* HullAtAim(')
    adapters=source[start:source.index('\tstatic Actor* RiderInReach(',start)]
    code=r'''
#define BUMPER_MESH_TEST
#define VEHICLE_ADDON_PARTS_LINKED
#define __thiscall
#define main OtherBootTests
#include "tests/BootsHarness.cpp"
#undef main
#include "drivables/RearLights.h"
namespace Drivables {static void PlayVehicleSound(const char*,float=1){}}
#define REAR_LIGHTS_TEST
#include "drivables/RearLights.cpp"
#include "drivables/BodyDeformation.h"
namespace Drivables::BodyDeformation {
 static unsigned captures=0,queued=0;static float raw=0;
 MeleeHit CaptureMelee(TESObjectREFR* ref,const NiVector3&,const NiVector3&,const NiVector3&,float){
  ++captures;MeleeHit hit;hit.id=ref->refID;return hit;
 }
 void QueueMelee(const MeleeHit& hit,float damage){if(hit.id){++queued;raw=damage;}}
}
#include <cstdint>
class Actor:public TESObjectREFR {};
class PlayerCharacter:public Actor {
public:struct CV {float radius=24;float GetRadius(){return radius;}} cvOwner;
};
static NiVector3 camera{320,0,34},aim{-1,0,0},attacker{320,0,34};
static TESObjectREFR* obstruction;
static bool rayHit=true;
static float rayDistance=116;
static unsigned chassisHits=0,kicks=0,heat=0;
static void(*duringDamage)()=nullptr;
static bool CameraAimRay(NiVector3& o,NiVector3& d){o=camera;d=aim;return true;}
static bool AttackOrigin(PlayerCharacter*,NiVector3& o){o=attacker;return true;}
static UInt32* FilterInfo(Actor*,UInt32* info){*info=37;return info;}
#define kAddr_GetActorFilterInfo ((uintptr_t)&FilterInfo)
static bool ProbeRay(float,float,float,float,float,float,unsigned,float* f,void*,
 TESObjectREFR** o,void*,void*,void*,bool){*f=rayDistance/4096;*o=obstruction;return rayHit;}
using SInt32 = int;
#include "drivables/SceneQueries.h"
namespace Drivables::SceneQueries {
 bool ProbeRay(const Context& c,const RayRequest& r,const RayOutputs& o){
  assert(!c.driveBody&&!c.frame&&!c.isVehicleBase&&!r.skipDriveBody);
  return ::ProbeRay(r.from.x,r.from.y,r.from.z,r.to.x,r.to.y,r.to.z,r.filterInfo,
   o.fraction,nullptr,o.owner,nullptr,nullptr,nullptr,r.skipDriveBody);
 }
}
static float CombatHullMeleeDamage(TESObjectREFR*,Actor*,float* part){
 ++chassisHits;*part=30;if(duringDamage)duringDamage();return 3;
}
namespace ParkedKickFx {float Strength(float d){return d;}void Hit(TESObjectREFR*,const NiVector3&,float){++kicks;}}
namespace ExposedEngineFx {void Impact(TESObjectREFR*,const NiVector3&,float){++heat;}}
static bool SoundDisabled(const char*){return true;}
static void PlayRandomFromFolder(const char*,float,const NiVector3*){}
static void PlayOneShotVol(const char*,float,const NiVector3*){}
static unsigned s_hullRangeLogs=0;
ADAPTERS
static PlayerCharacter pc;
static Bumpers::Shot pending;
static Boots::Shot bootPending;
static NiVector3 contact;
static TESObjectREFR* hull;
static void ReenterHit(){HitHull(&pc,hull,contact,pending,bootPending);}
static void Invalidate(){hull->disabled=true;}
int main(){
 using namespace Bumpers;
 Fixture f(1,0xB17);hull=&f.ref;obstruction=hull;Apply(hull);
 assert(HullAtAim(&pc,110,contact,pending,bootPending)==hull&&pending.side==0);
 assert(fabsf(contact.x-220)<.01f);
 duringDamage=ReenterHit;HitHull(&pc,hull,contact,pending,bootPending);duringDamage=nullptr;
 assert(chassisHits==1&&kicks==1&&heat==1);
 assert(Find(1,0xB17)->damage[0]==30);
 for(int i=0;i<2;++i){assert(HullAtAim(&pc,110,contact,pending,bootPending)==hull);HitHull(&pc,hull,contact,pending,bootPending);}
 assert(spawns==1&&(f.front.m_flags&1));
 Repair(hull);Apply(hull);
 obstruction=nullptr;rayDistance=200;
 assert(HullAtAim(&pc,110,contact,pending,bootPending)==hull&&pending.refID==1);
 rayDistance=50;assert(!HullAtAim(&pc,110,contact,pending,bootPending));
 rayDistance=200;attacker={500,0,34};assert(!HullAtAim(&pc,110,contact,pending,bootPending));
 attacker={320,0,34};obstruction=hull;rayDistance=116;pickSuccess=false;
 assert(HullAtAim(&pc,110,contact,pending,bootPending)==hull&&!pending.refID);
 pickSuccess=true;
 pc.cvOwner.radius=std::numeric_limits<float>::quiet_NaN();
 assert(HullAtAim(&pc,110,contact,pending,bootPending)==hull);
 assert(!HullAtAim(&pc,0,contact,pending,bootPending));
 assert(!HullAtAim(&pc,std::numeric_limits<float>::infinity(),contact,pending,bootPending));
 assert(!CaptureMelee(hull,camera,camera,attacker,130,contact).refID);
 auto stale=pending;Reset();stale.damage=90;ApplyMelee(stale);assert(!(f.front.m_flags&1));
 Apply(hull);assert(HullAtAim(&pc,110,contact,pending,bootPending)==hull);
 unsigned prior=kicks;duringDamage=Invalidate;HitHull(&pc,hull,contact,pending,bootPending);duringDamage=nullptr;
 assert(kicks==prior&&!Find(1,0xB17));
 Fixture highway(20,0xB03);NiAVObject lid;lid.name="HighwaymanBoot";highway.root.child[0]=&lid;
 hull=&highway.ref;obstruction=hull;camera={-180,0,210};aim={0,0,-1};attacker={-180,0,170};rayDistance=110;
 assert(HullAtAim(&pc,110,contact,pending,bootPending)==hull&&bootPending.refID==20&&!pending.refID);
 HitHull(&pc,hull,contact,pending,bootPending);
 assert(Boots::Find(20)->damage==30&&!Bumpers::Find(20,0xB03));
 assert(HullAtAim(&pc,110,contact,pending,bootPending)==hull);
 duringDamage=ReenterHit;HitHull(&pc,hull,contact,pending,bootPending);duringDamage=nullptr;
 assert(Boots::Find(20)->damage==60&&Boots::Find(20)->hinge==0);
 Fixture lampCar(21,0xB03);NiAVObject lens,broken;
 lens.name="RearLampBrakeGlowL";broken.name="RearLampDead0Brake";broken.m_flags|=1;
 lampCar.root.child[0]=&lens;lampCar.root.child[1]=&broken;
 hull=&lampCar.ref;obstruction=hull;camera={-340,64,70};aim={1,0,0};attacker={-310,64,70};rayDistance=96;
 RearLights::Shot lamp;
 assert(HullAtAim(&pc,110,contact,pending,bootPending,&lamp)==hull&&lamp.refID==21&&lamp.mask==1);
 assert(!pending.refID&&!bootPending.refID);
 HitHull(&pc,hull,contact,pending,bootPending,lamp);
 assert(RearLights::Mask(21)==1&&(lens.m_flags&1)&&!(broken.m_flags&1));
 BodyDeformation::MeleeHit body;
 hull=&f.ref;hull->disabled=false;obstruction=hull;camera={320,0,34};aim={-1,0,0};attacker=camera;rayDistance=116;
 pickSuccess=false;
 assert(HullAtAim(&pc,110,contact,pending,bootPending,&lamp,&body)==hull && body.id==hull->refID);
 duringDamage=ReenterHit;HitHull(&pc,hull,contact,pending,bootPending,lamp,body);duringDamage=nullptr;
 assert(BodyDeformation::captures==1&&BodyDeformation::queued==1&&BodyDeformation::raw==30);
 pickSuccess=true;Bumpers::Repair(hull);Bumpers::Apply(hull);
 assert(HullAtAim(&pc,110,contact,pending,bootPending,&lamp,&body)==hull && pending.refID && !body.id);
 puts("melee adapters PASS: native hit-frame integration, exposed steel, obstruction, reach, raw damage, reentry, stale identity");
}
'''.replace('ADAPTERS',adapters)
    with tempfile.TemporaryDirectory(prefix='bumper-melee-') as temp:
        path=Path(temp)/'melee.cpp';path.write_text(code)
        #asan global instrumentation discards the header-local boot constants that kProfiles points at when two units share it
        parts=[]
        for source in ('drivables/VehicleAddonParts.cpp','tests/VehicleAddonPartsLegacyFixtures.cpp'):
            parts.append(str(Path(temp)/(Path(source).stem+'.o')))
            subprocess.run(['g++','-std=c++17','-O2','-I',str(ROOT),'-c',str(ROOT/source),'-o',parts[-1]],check=True)
        for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']):
            exe=Path(temp)/'melee'
            subprocess.run(['g++','-std=c++17','-Wno-multichar',*flags,'-I',str(ROOT),str(path),*parts,'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
