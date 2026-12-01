#!/usr/bin/env python3
"""Exercise the production bonnet admission against the shipped panel triangles."""

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile
from ProjectileImpactFixture import read_core

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_highwayman_bonnet import MODEL, NODE
from build_vehicle_onebody import load


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--sanitize', action='store_true')
    parser.add_argument('--vehicle', choices=('highwayman','corvega','old_rusty_car','patrol_car','truck_flatbed','death_car'), default='highwayman')
    args = parser.parse_args()
    model = MODEL if args.vehicle == 'highwayman' else ROOT/f'mod/meshes/drivables/{args.vehicle}/{args.vehicle}_onebody.nif'
    node = NODE if args.vehicle == 'highwayman' else b'Hood'
    car = load(model)
    hood = next(n for n in car.roots[0].tree() if getattr(n, 'name', b'') == node)
    triangles = []
    for shape in hood.children:
        assert not shape.skin_instance
        transform = shape.get_transform(car.roots[0])
        vertices = [v * transform for v in shape.data.vertices]
        for triangle in shape.data.get_triangles():
            triangles.append('{' + ','.join('{' + ','.join(f'{x:.9f}f' for x in vertices[i].as_tuple()) + '}' for i in triangle) + '}')
    code = read_core(ROOT)
    last_helper = '\t\treturn admitted ? veh->refID : 0;\n\t}'
    helpers = code[code.index('\tstatic void ApplyHoodShot('):code.index(last_helper) + len(last_helper)]
    hook = code[code.index('\tstatic bool __fastcall AddImpactHook('):code.index('\n\tstatic float s_parkedClaimWindow')]
    begin = hook[hook.index('\t\tBonnetImpactScope'):hook.index('\t\tUInt32 hitRefID')]
    finish = hook[hook.index('\t\t//callbacks may replace'):hook.index('\n\t\treturn r;')]
    assert hook.index('CaptureBonnetShot') < hook.index('s_origAddImpact[I]') < hook.index('ApplyHoodShot(veh)')
    world_reset = code[code.index('void OnWorldReset('):]
    assert ('ProjectileImpactHooks::InvalidateWorld();' if 'ProjectileImpactHooks::InitHooks' in code
            else '++s_bonnetImpactGeneration;') in world_reset
    spawn_code = (ROOT / 'drivables/FlameProjectileHooks.cpp').read_text()
    spawn = spawn_code[spawn_code.index('static Projectile* __cdecl SpawnProjectileHook('):spawn_code.index('static int __cdecl TargetPickHook(')]
    assert spawn.index('BonnetDamage::SpawnScope') < spawn.index('s_originalSpawnProjectile(')
    if 'ShipWeapons::BeginSpawn' in spawn:
        assert spawn.index('BonnetDamage::SpawnScope') < spawn.index('ShipWeapons::BeginSpawn') < spawn.index('s_originalSpawnProjectile(') < spawn.index('ShipWeapons::EndSpawn')
    markers = (('HoodDamage::Forget(refID);', 'HoodDamage::Forget(vehRefID);',
                'HoodDamage::Transfer(source, destination);', 'HoodDamage::ResetLatches();')
               if 'HoodDamage::Update' in code else
               ('s_bonnetLatchOpened.erase(refID);','s_bonnetLatchOpened.erase(vehRefID);',
                'MoveVehicleState(s_bonnetLatchOpened, source, destination);','s_bonnetLatchOpened.clear();'))
    service = (ROOT / 'drivables/VehicleServiceTransactions.cpp').read_text()
    for marker in markers:
        assert marker in code + service, marker
    prelude = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include "drivables/BonnetDamage.h"
#include "drivables/BonnetProfiles.h"
#include "drivables/BonnetShotGate.h"
#include "drivables/VehicleGlass.h"
#include "drivables/VehicleAddonParts.h"
using UInt32=unsigned; using UInt8=unsigned char;
using namespace Drivables;
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float a,float b,float c):x(a),y(b),z(c){} };
NiVector3 operator+(NiVector3 a,NiVector3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
NiVector3 operator-(NiVector3 a,NiVector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
NiVector3 operator*(NiVector3 a,float b){return {a.x*b,a.y*b,a.z*b};}
float dot(NiVector3 a,NiVector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
NiVector3 cross(NiVector3 a,NiVector3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float yaw=0, pitch=0, opening=0;
NiVector3 rotateY(NiVector3 v,float a){return {cosf(a)*v.x+sinf(a)*v.z,v.y,-sinf(a)*v.x+cosf(a)*v.z};}
NiVector3 rotateZ(NiVector3 v,float a){return {cosf(a)*v.x-sinf(a)*v.y,sinf(a)*v.x+cosf(a)*v.y,v.z};}
NiVector3 translation{66000,117000,-180};
NiVector3 world(NiVector3 v){return rotateZ(rotateY(v,pitch),yaw)+translation;}
NiVector3 panel(NiVector3 v){return rotateY(v-NiVector3(78,0,85),-opening)+NiVector3(78,0,85);}
struct NiAVObject { NiVector3& WorldTranslate(){return translation;} } root,hoodNode,geometry;
NiVector3 WorldDeltaToLocal(NiAVObject*,NiVector3 v){return rotateY(rotateZ(v,-yaw),-pitch);}
constexpr unsigned kFormType_TESObjectREFR=1;
struct TESForm { unsigned typeID=kFormType_TESObjectREFR; } base;
struct TESObjectREFR:TESForm { TESForm* baseForm=&base; unsigned refID=19; bool enabled=true; unsigned profile=HighwaymanBonnet::kProfileLow; } vehicle;
bool present=true, nodePresent=true; float health=100;
bool HoodDamageEnabled(TESObjectREFR* v){return v&&v->enabled;}
unsigned DoorProfileID(TESObjectREFR* v){return v->profile;}
void* FindHoodBone(TESObjectREFR*){return nodePresent?&hoodNode:nullptr;}
void* GetVehicleNode(TESObjectREFR*){return nodePresent?&root:nullptr;}
TESForm* LookupForm(unsigned id){return present&&id==vehicle.refID?&vehicle:nullptr;}
namespace OneBody { bool IsHull(unsigned){return true;} float Health(unsigned){return health;} }
struct Projectile:TESObjectREFR {
    static constexpr unsigned kProjFlag_Bit0FUnk=0x8000;
    void* sourceRef=&base; void* sourceWeap=&base; bool hasImpacted=false; unsigned projFlags=0;
    struct List { bool empty=true; bool Empty(){return empty;} } impactDataList;
    NiVector3 position, vector104;
};
#include "tests/BodyDeformationShotStub.h"
namespace Drivables::PlaneDamage { void QueueShot(const BodyDeformation::Shot&){} }
#include "drivables/RearLights.h"
namespace Drivables::RearLights {
 Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&){return {};}
 void ApplyShot(const Shot&,const char*){}
}
struct Config { bool glassShatter=false; } config;
Config* ProfileForVehicle(TESObjectREFR*){return &config;}
UInt32 CaptureGlassShot(Projectile*,TESObjectREFR*,const NiVector3&,UInt8&){return 0;}
namespace Drivables::Bumpers { struct Shot { unsigned refID=0; float distance=0; }; Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&){return {};} void ApplyShot(const Shot&){} }
namespace Drivables::Boots { struct Shot { unsigned refID=0; float distance=0; }; Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&){return {};} void ApplyShot(const Shot&){} }
bool ShatterGlassPanel(TESObjectREFR*,UInt8,const char*){return false;}
std::map<unsigned,unsigned char> s_hoodStateMap;
std::map<unsigned,unsigned> s_bonnetLatchOpened;
unsigned now=1000;
unsigned GetTickCount(){return now;}
struct VehicleSessionState { bool driving=false; float hoodTearTimer=0,fvWX=0,fvWY=0; } bank;
VehicleSessionState* SessionForVehicle(unsigned){return &bank;}
namespace HoodDamageAccess {
 struct Ride {bool driving;float velocityX,velocityY;};
 Ride RideFor(UInt32 id){auto b=SessionForVehicle(id);return b?Ride{b->driving,b->fvWX,b->fvWY}:Ride{};}
 void ResetTearTimer(UInt32 id){if(auto b=SessionForVehicle(id))b->hoodTearTimer=0;}
}

void NoteSeenVehicle(unsigned){} void Log(const char*,...);
void ApplyHoodPose(TESObjectREFR*,unsigned,float a){opening=a;}
void TearHood(TESObjectREFR* v,float,float){s_hoodStateMap[v->refID]=2;}
unsigned mainThread=1, s_mainThreadId=1;
unsigned GetCurrentThreadId(){return mainThread;}
unsigned picks=0;
struct Triangle { NiVector3 a,b,c; };
static const Triangle triangles[]={TRIANGLES};
struct NiPick {
    enum {PICK_FIRST=1,SORT_YES=0,INTERSECT_TRIANGLE=1,COORDS_WORLD=1};
    int pickType=-1,sortType=-1,intersectType=-1,coordType=-1;
    bool bFrontOnly=true,observeCull=false; unsigned numResults=0;
    struct Result { NiAVObject* result=&geometry; float distance=0; } record;
    struct Results { Result* value=nullptr; unsigned Size(){return value?1:0;} Result* operator[](unsigned){return value;} } results;
    explicit NiPick(NiAVObject* n){assert(n==&hoodNode);}
    bool Pick(NiVector3 origin,NiVector3 direction){
        ++picks;
        assert(pickType==PICK_FIRST&&sortType==SORT_YES&&intersectType==INTERSECT_TRIANGLE&&coordType==COORDS_WORLD);
        assert(!bFrontOnly&&observeCull&&fabsf(dot(direction,direction)-1)<.0001f);
        float nearest=1e20f;
        //offline oracle for the IDA-proven native world-space, two-sided triangle contract
        for(auto t:triangles){
            auto a=world(panel(t.a)), b=world(panel(t.b)), c=world(panel(t.c));
            auto e1=b-a,e2=c-a,p=cross(direction,e2);float det=dot(e1,p);
            if(fabsf(det)<.000001f)continue;
            auto s=origin-a;float u=dot(s,p)/det;if(u<0||u>1)continue;
            auto q=cross(s,e1);float v=dot(direction,q)/det;if(v<0||u+v>1)continue;
            float distance=dot(e2,q)/det;if(distance>=0&&distance<nearest)nearest=distance;
        }
        if(nearest==1e20f)return false;
        record.distance=nearest;numResults=1;results.value=&record;return true;
    }
};
'''.replace('TRIANGLES', ',\n'.join(triangles))
    fixtures = r'''
void reset(){s_hoodStateMap.clear();s_bonnetLatchOpened.clear();now=1000;opening=0;health=100;present=nodePresent=true;vehicle.enabled=true;vehicle.profile=HighwaymanBonnet::kProfileLow;}
template<int I=4> void impact(Projectile* projectile,NiVector3 contact,int callback=0){
    void* proj=projectile; TESObjectREFR* ref=&vehicle; NiVector3* pos=&contact;
BEGIN
    if(callback==1)++s_bonnetImpactGeneration;
    if(callback==2)present=false;
    if(callback==3)health=0;
    if(callback==4)impact(projectile,contact);
    projectile->impactDataList.empty=false;
    bool r=callback!=5;
FINISH
}
Projectile shot(NiVector3 origin,NiVector3 contact){Projectile p;p.position=world(origin);p.vector104=world(contact)-p.position;return p;}
void expectHit(NiVector3 origin,NiVector3 contact){
    auto p=shot(origin,contact);unsigned before=picks;
    impact(&p,world(contact));assert(s_hoodStateMap[vehicle.refID]==1&&picks==before+1);
    impact(&p,world(contact));assert(s_hoodStateMap[vehicle.refID]==1&&picks==before+1);
}
int main(){
    for(float y:{0.f,1.5707963f,2.565634f})for(float p:{-.17f,0.f,.17f}){
        yaw=y;pitch=p;
        reset();expectHit({400,25,160},{182,25,96.58f});
        reset();expectHit({125,300,200},{125,87.375f,107.22f});
        reset();expectHit({125,-300,200},{125,-87.375f,107.22f});
        reset();expectHit({125,25,300},{125,25,122.1425f});
        now+=1000;
        auto p2=shot({125,25,300},{125,25,122.1425f});impact(&p2,world({125,25,122.1425f}));assert(s_hoodStateMap[vehicle.refID]==2);
        reset();opening=.45f;expectHit({125,25,300},{125,25,122.1425f});
    }
    yaw=pitch=0;
    for(auto target:{NiVector3(180,25,45),NiVector3(180,90,85),NiVector3(-200,25,120),NiVector3(125,25,250)}){
        reset();auto p=shot(target+NiVector3(0,0,100),target);impact(&p,world(target));assert(s_hoodStateMap.empty());
    }
    for(int i=0;i<10;i++){
        reset();auto p=shot({125,25,300},{125,25,122.1425f});
        if(i==0)p.sourceRef=nullptr;if(i==1)p.sourceWeap=nullptr;if(i==2)p.hasImpacted=true;
        if(i==3)p.impactDataList.empty=false;if(i==4)p.projFlags=0x8000;
        if(i==5)vehicle.enabled=false;if(i==6)vehicle.profile=99;if(i==7)nodePresent=false;
        if(i==8)p.position.x=std::numeric_limits<float>::quiet_NaN();if(i==9)mainThread=2;
        impact(&p,world({125,25,122.1425f}));assert(s_hoodStateMap.empty());mainThread=1;
    }
    for(int callback:{1,2,3,5}){
        reset();auto p=shot({125,25,300},{125,25,122.1425f});impact(&p,world({125,25,122.1425f}),callback);assert(s_hoodStateMap.empty());
    }
    reset();auto p=shot({125,25,300},{125,25,122.1425f});impact(&p,world({125,25,122.1425f}),4);assert(s_hoodStateMap[vehicle.refID]==1);
    reset();p=shot({125,25,300},{125,25,122.1425f});impact<0>(&p,world({125,25,122.1425f}));assert(s_hoodStateMap[vehicle.refID]==1);
    reset();p=shot({125,25,300},{125,25,122.1425f});impact<2>(&p,world({125,25,122.1425f}));assert(s_hoodStateMap.empty());
    reset();p=shot({125,25,300},{125,25,122.1425f});p.position=world({125,25,122.1425f});impact(&p,p.position);assert(s_hoodStateMap[vehicle.refID]==1);
    reset();p.vector104={0,0,0};impact(&p,p.position);assert(s_hoodStateMap.empty());
    BonnetDamage::ShotRay ray;float o[]={0,0,100},c[]={0,0,0},d[]={0,0,-1};
    assert(BonnetDamage::MakeShotRay(o,c,d,ray)&&ray.limit==192);
    assert(!BonnetDamage::PanelInReach(-1,ray)&&!BonnetDamage::PanelInReach(193,ray));
    assert(!BonnetDamage::PanelInReach(std::numeric_limits<float>::quiet_NaN(),ray));
    assert(!HoodHitCheck(&vehicle,world({125,25,80})));
    reset();
    {
        BonnetDamage::SpawnScope spawn(true);
        p=shot({125,25,300},{125,25,122.1425f});impact(&p,world({125,25,122.1425f}));
        assert(s_hoodStateMap[vehicle.refID]==1);
        now+=1000;
        //the second projectile identity from the same native spawn must not tear it off
        p=shot({125,25,300},{125,25,122.1425f});p.refID=27;
        { BonnetDamage::SpawnScope nested(true);impact(&p,world({125,25,122.1425f})); }
        impact(&p,world({125,25,122.1425f}));assert(s_hoodStateMap[vehicle.refID]==1);
    }
    {
        BonnetDamage::SpawnScope spawn(true);
        p=shot({125,25,300},{125,25,122.1425f});impact(&p,world({125,25,122.1425f}));
        assert(s_hoodStateMap[vehicle.refID]==2);
    }
    if(BonnetProfiles::Find(vehicle.profile)->latchGraceMs){
        reset();now=0xFFFFFF00;
        p=shot({125,25,300},{125,25,122.1425f});impact(&p,world({125,25,122.1425f}));
        now+=749;
        p=shot({125,25,300},{125,25,122.1425f});impact(&p,world({125,25,122.1425f}));
        assert(s_hoodStateMap[vehicle.refID]==1);
        now+=1;
        p=shot({125,25,300},{125,25,122.1425f});impact(&p,world({125,25,122.1425f}));
        assert(s_hoodStateMap[vehicle.refID]==2);
    }
    { BonnetDamage::SpawnScope outer(true);
      assert(BonnetDamage::SpawnScope::Admit(100));
      { BonnetDamage::SpawnScope nested(true);assert(BonnetDamage::SpawnScope::Admit(101)); }
      assert(!BonnetDamage::SpawnScope::Admit(101));
      for(unsigned i=102;i<108;i++)assert(BonnetDamage::SpawnScope::Admit(i));
      assert(!BonnetDamage::SpawnScope::Admit(108));
    }
    assert(BonnetDamage::SpawnScope::Admit(100));
    for(int callback:{0,1,4,5}) {
        reset();p=shot({125,25,300},{125,25,122.1425f});
        BodyDeformation::capturedShot.surface.id=vehicle.refID;BodyDeformation::capturedShot.fuelCap=true;
        BodyDeformation::queuedShots=BodyDeformation::appliedFuelCaps=0;
        impact(&p,world({125,25,122.1425f}),callback);
        unsigned expected=callback==0||callback==4 ? 1 : 0;
        assert(BodyDeformation::queuedShots==expected&&BodyDeformation::appliedFuelCaps==expected);
    }
    reset();p=shot({125,25,300},{125,25,122.1425f});
    BodyDeformation::queuedShots=BodyDeformation::appliedFuelCaps=0;
    impact<0>(&p,world({125,25,122.1425f}));
    assert(!BodyDeformation::queuedShots&&!BodyDeformation::appliedFuelCaps);
    BodyDeformation::capturedShot={};
    puts("bonnet shot admission: shipped triangles, yaw/pitch, open panel, misses, effects, duplicates, callbacks PASS");
}
'''.replace('BEGIN', begin).replace('FINISH', finish)
    if args.vehicle == 'corvega':
        prelude = prelude.replace('HighwaymanBonnet::kProfileLow','CorvegaBonnet::kProfileLow')
        prelude = prelude.replace('NiVector3(78,0,85)','NiVector3(125.308647f,0,78.774437f)')
        fixtures = fixtures.replace('HighwaymanBonnet::kProfileLow','CorvegaBonnet::kProfileLow')
        for old,new in [('182,25,96.58f','214.245f,25,85'),('125,87.375f,107.22f','165,96.779f,105'),
                        ('125,-87.375f,107.22f','165,-96.779f,105'),('125,300,200','165,300,200'),
                        ('125,-300,200','165,-300,200'),('125,25,122.1425f','165,25,106.835f'),
                        ('125,25,300','165,25,300'),('180,25,45','210,25,25'),
                        ('180,90,85','165,95,85'),('125,25,250','165,25,250')]:
            fixtures = fixtures.replace(old,new)
    if args.vehicle == 'old_rusty_car':
        prelude = prelude.replace('HighwaymanBonnet::kProfileLow','OldRustyBonnet::kProfileLow')
        prelude = prelude.replace('NiVector3(78,0,85)','NiVector3(58.66f,0,96.35f)')
        fixtures = fixtures.replace('HighwaymanBonnet::kProfileLow','OldRustyBonnet::kProfileLow')
        for old,new in [('182,25,96.58f','183.5f,25,85'),('125,87.375f,107.22f','115,80.092f,115'),
                        ('125,-87.375f,107.22f','115,-80.092f,115'),('125,300,200','115,300,200'),
                        ('125,-300,200','115,-300,200'),('125,25,122.1425f','115,25,133.049f'),
                        ('125,25,300','115,25,300'),('180,25,45','185,25,35'),
                        ('180,90,85','110,78,85'),('125,25,250','115,25,250')]:
            fixtures = fixtures.replace(old,new)
    if args.vehicle == 'patrol_car':
        prelude = prelude.replace('HighwaymanBonnet::kProfileLow','PatrolBonnet::kProfileLow')
        prelude = prelude.replace('NiVector3(78,0,85)','NiVector3(64,0,104)')
        fixtures = fixtures.replace('HighwaymanBonnet::kProfileLow','PatrolBonnet::kProfileLow')
        for old,new in [('400,25,160','400,25,190'),('182,25,96.58f','186,25,117'),('125,87.375f,107.22f','115,90,119'),
                        ('125,-87.375f,107.22f','115,-90,119'),('125,300,200','115,300,200'),
                        ('125,-300,200','115,-300,200'),('125,25,122.1425f','115,25,140'),
                        ('125,25,300','115,25,300'),('180,25,45','187,25,35'),
                        ('180,90,85','110,95,85'),('125,25,250','115,25,250')]:
            fixtures = fixtures.replace(old,new)
    if args.vehicle in ('truck_flatbed','death_car'):
        truck=args.vehicle=='truck_flatbed'
        namespace='TruckBonnet' if truck else 'DeathCarBonnet'
        prelude=prelude.replace('HighwaymanBonnet::kProfileLow',namespace+'::kProfileLow')
        prelude=prelude.replace('NiVector3(78,0,85)','NiVector3(178,0,210)' if truck else 'NiVector3(51.5f,0,125.5f)')
        fixtures=fixtures.replace('HighwaymanBonnet::kProfileLow',namespace+'::kProfileLow')
        values=[('400,25,160','400,25,300' if truck else '400,25,220'),
            ('182,25,96.58f','300,25,220' if truck else '224,25,135'),
            ('125,87.375f,107.22f','220,123,210' if truck else '115,94,151'),
            ('125,-87.375f,107.22f','220,-123,210' if truck else '115,-94,151'),
            ('125,300,200','220,300,300' if truck else '115,300,300'),
            ('125,-300,200','220,-300,300' if truck else '115,-300,300'),
            ('125,25,122.1425f','220,25,242.587f' if truck else '115,25,173.38232f'),
            ('125,25,300','220,25,400' if truck else '115,25,300'),
            ('180,25,45','290,25,70' if truck else '210,25,40'),
            ('180,90,85','220,120,85' if truck else '110,90,85'),
            ('125,25,250','220,25,400' if truck else '115,25,350')]
        for old,new in values:fixtures=fixtures.replace(old,new)
    with tempfile.TemporaryDirectory(prefix='bonnet-shots-') as temp:
        source = Path(temp) / 'shots.cpp'
        binary = Path(temp) / 'shots'
        source.write_text(prelude + helpers + fixtures)
        flags = ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'] if args.sanitize else ['-O2']
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(source), str(ROOT / 'drivables/VehicleAddonParts.cpp'), str(ROOT / 'tests/VehicleAddonPartsLegacyFixtures.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
    print(f'{len(triangles)} shipped bonnet triangles exercised; native pick itself still needs user gameplay confirmation')


if __name__ == '__main__':
    main()
