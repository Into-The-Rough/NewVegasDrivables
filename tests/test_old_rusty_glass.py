#!/usr/bin/env python3
"""Run the production glass picker and callback handoff against the shipped NIF."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from ProjectileImpactFixture import read_core

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_old_rusty_bonnet import MODEL, load, N, name


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--sanitize',action='store_true')
    parser.add_argument('--vehicle',choices=('old_rusty_car','patrol_car','interceptor'),default='old_rusty_car');args=parser.parse_args()
    model=ROOT/f'mod/meshes/drivables/{args.vehicle}/{args.vehicle}_onebody.nif'
    root=load(model).roots[0]
    parents={id(c):n for n in root.tree() if isinstance(n,N.NiNode) for c in n.children if c}
    shapes=[];triangles=[]
    vec=lambda p:'{'+','.join(f'{v:.9f}f' for v in p)+'}'
    for shape in root.tree():
        if not isinstance(shape,N.NiTriShape):continue
        matrix=shape.get_transform(root);node=shape;hidden=False;door=0
        while node:
            if getattr(node,'name',b'') in (b'DoorFL',b'DoorFR'):
                door=1 if node.name==b'DoorFL' else 2
            hidden|=bool(node.flags&1);node=parents.get(id(node))
        index=len(shapes);skinned=bool(shape.skin_instance)
        assert not skinned or shape.name.startswith(b'Wheel'), 'opaque rigid surfaces must be triangle-pickable'
        shapes.append('{'+','.join((json.dumps(name(shape)),str(int(hidden)),str(int(skinned)),
            vec((shape.data.center*matrix).as_tuple()),f'{shape.data.radius*matrix.get_scale_rotation_translation()[0]:.9f}f',str(door)))+'}')
        for t in shape.data.get_triangles():
            triangles.append('{'+str(index)+','+','.join(vec((shape.data.vertices[v]*matrix).as_tuple()) for v in t)+'}')
    code=read_core(ROOT)
    scope=code[code.index('\tstatic bool s_bonnetImpactBusy'):code.index('\tstatic UInt32 CaptureBonnetShot')]
    capture=code[code.index('\tstatic UInt32 CaptureGlassShot'):code.index('\n\n\t//projectile impacts carry')]
    hook=code[code.index('\tstatic bool __fastcall AddImpactHook'):code.index('\n\tstatic float s_parkedClaimWindow')]
    begin=hook[hook.index('\t\tBonnetImpactScope'):hook.index('\t\tUInt32 hitRefID')]
    finish=hook[hook.index('\t\t//callbacks may replace'):hook.index('\t\tif (r && bonnetVehicleID')]
    combat=(ROOT/'drivables/VehicleCombat.cpp').read_text()
    if '\tbool GlassHitCheck(' not in combat:
        combat=(ROOT/'drivables/GlassDamageRuntime.cpp').read_text()
    fallback=combat[combat.index('\tbool GlassHitCheck('):combat.index('\tbool GlassHitCheckNearby(')]
    assert fallback.index('VehicleAddonParts::GlassUsesMeshPicking')<fallback.index('CollectGlassPanels')
    source=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>
#include "drivables/BonnetDamage.h"
#include "drivables/BonnetShotGate.h"
#include "drivables/VehicleGlass.h"
using namespace Drivables;
using UInt32=unsigned;using UInt8=unsigned char;
struct NiVector3 {float x=0,y=0,z=0;constexpr NiVector3()=default;constexpr NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
NiVector3 operator+(NiVector3 a,NiVector3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
NiVector3 operator-(NiVector3 a,NiVector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
NiVector3 operator*(NiVector3 a,float b){return {a.x*b,a.y*b,a.z*b};}
float dot(NiVector3 a,NiVector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
NiVector3 cross(NiVector3 a,NiVector3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float yaw=0,pitch=0,doorAngle=0;
NiVector3 doorPoint(NiVector3 v,unsigned side){
    if(!side||!doorAngle)return v;
    NiVector3 hinge{48,side==1?75.f:-75.f,60};v=v-hinge;
    float angle=side==1?-doorAngle:doorAngle;
    return hinge+NiVector3{cosf(angle)*v.x-sinf(angle)*v.y,sinf(angle)*v.x+cosf(angle)*v.y,v.z};
}
NiVector3 world(NiVector3 v){
    NiVector3 p{cosf(pitch)*v.x+sinf(pitch)*v.z,v.y,-sinf(pitch)*v.x+cosf(pitch)*v.z};
    return {cosf(yaw)*p.x-sinf(yaw)*p.y+66000,sinf(yaw)*p.x+cosf(yaw)*p.y+117000,p.z-180};
}
struct NiBound {float radius=300;} bound;
struct NiAVObject {
    const char* name;bool hidden,skin;NiVector3 center;float radius;unsigned door=0;
    NiBound* m_kWorldBound=&bound;
    const char* GetName(){return name;}
} root{"root",false,false,{},300},geometries[]={SHAPES};
NiAVObject beam{"HeadlightConeL",false,false,{},1};
NiAVObject tint{"KitTint_KitGlass_Left",false,false,{},1};
bool syntheticResults=false;
struct Triangle {unsigned shape;NiVector3 a,b,c;} triangles[]={TRIANGLES};
constexpr unsigned kFormType_TESObjectREFR=1;
struct TESForm {unsigned typeID=kFormType_TESObjectREFR;} base;
struct TESObjectREFR:TESForm {TESForm* baseForm=&base;unsigned refID=19,profile=VehicleGlass::kOldRustyProfile;} vehicle;
bool present=true,nodePresent=true;float health=100;
struct Config {bool glassShatter=true;} config;
Config* ProfileForVehicle(TESObjectREFR*){return &config;}
unsigned DoorProfileID(TESObjectREFR* v){return v->profile;}
void* GetVehicleNode(TESObjectREFR*){return nodePresent?&root:nullptr;}
TESForm* LookupForm(unsigned id){return present&&id==vehicle.refID?&vehicle:nullptr;}
namespace OneBody {bool IsHull(unsigned){return true;}float Health(unsigned){return health;}}
struct Projectile:TESObjectREFR {
    static constexpr unsigned kProjFlag_Bit0FUnk=0x8000;
    void* sourceRef=&base;void* sourceWeap=&base;bool hasImpacted=false;unsigned projFlags=0;
    struct List {bool empty=true;bool Empty(){return empty;}} impactDataList;
    NiVector3 position,vector104;
};
unsigned shatters=0,mainThread=1,s_mainThreadId=1,picks=0;UInt8 expectedPanel=VehicleGlass::kPrimary;
unsigned GetCurrentThreadId(){return mainThread;}
bool ShatterGlassPanel(TESObjectREFR*,UInt8 panel,const char*){
    assert(panel==expectedPanel);
    for(auto& g:geometries)if(VehicleGlass::BitForShape(g.name)==panel){
        if(g.hidden)return false;g.hidden=true;++shatters;return true;
    }
    assert(false);return false;
}
unsigned CaptureBonnetShot(Projectile*,TESObjectREFR*,const NiVector3&){return 0;}
#include "tests/BodyDeformationShotStub.h"
namespace Drivables::PlaneDamage { void QueueShot(const BodyDeformation::Shot&){} }
namespace Drivables::VehicleAddonParts {
 bool GlassUsesMeshPicking(unsigned id){return VehicleGlass::UsesMeshPicking(id);}
 UInt8 GlassBitForShape(unsigned,const char* name){return VehicleGlass::BitForShape(name);}
}
#include "drivables/RearLights.h"
namespace Drivables::RearLights {
 Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&){return {};}
 void ApplyShot(const Shot&,const char*){}
}
namespace Drivables::Bumpers { struct Shot { unsigned refID=0; float distance=0; }; Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&){return {};} void ApplyShot(const Shot&){} }
namespace Drivables::Boots { struct Shot { unsigned refID=0; float distance=0; }; Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&){return {};} void ApplyShot(const Shot&){} }
struct NiPick {
    enum {PICK_ALL=0,SORT_NO=1,INTERSECT_TRIANGLE=1,COORDS_WORLD=1};
    int pickType=-1,sortType=-1,intersectType=-1,coordType=-1;
    bool bFrontOnly=true,observeCull=false;unsigned numResults=0;
    struct Result {NiAVObject* result;float distance;};
    struct Results:std::vector<Result*> {unsigned Size(){return size();}} results;
    std::vector<Result> storage;
    explicit NiPick(NiAVObject* n){assert(n==&root);}
    bool Pick(NiVector3 origin,NiVector3 direction){
        ++picks;
        assert(pickType==PICK_ALL&&sortType==SORT_NO&&intersectType==INTERSECT_TRIANGLE&&coordType==COORDS_WORLD);
        assert(!bFrontOnly&&observeCull&&fabsf(dot(direction,direction)-1)<.0001f);
        for(unsigned i=0;i<sizeof(geometries)/sizeof(geometries[0]);++i){
            auto& g=geometries[i];if(g.hidden)continue;float nearest=1e20f;
            //IDA 0xe9b4f0 uses bounds for skins even when triangle intersection is requested
            if(g.skin){
                auto offset=origin-world(g.center);float b=dot(offset,direction),c=dot(offset,offset)-g.radius*g.radius;
                if(b<0&&(c<=0||b*b>=c))nearest=sqrtf(dot(offset,offset));
            }else for(auto t:triangles){
                if(t.shape!=i)continue;
                auto a=world(doorPoint(t.a,g.door)),b=world(doorPoint(t.b,g.door)),c=world(doorPoint(t.c,g.door)),e1=b-a,e2=c-a,p=cross(direction,e2);
                float det=dot(e1,p);if(fabsf(det)<.000001f)continue;
                auto s=origin-a;float u=dot(s,p)/det;if(u<0||u>1)continue;
                auto q=cross(s,e1);float v=dot(direction,q)/det;if(v<0||u+v>1)continue;
                float d=dot(e2,q)/det;if(d>=0&&d<nearest)nearest=d;
            }
            if(nearest<1e20f)storage.push_back({&g,nearest});
        }
        if(syntheticResults){
            storage.push_back({&tint,0.5f});storage.push_back({&beam,1});storage.push_back({nullptr,0});
            storage.push_back({&beam,std::numeric_limits<float>::quiet_NaN()});
        }
        for(auto& r:storage)results.push_back(&r);
        if(syntheticResults)results.push_back(nullptr);
        numResults=results.size();return numResults!=0;
    }
};
SCOPE
CAPTURE
template<int I=4> void impact(Projectile* projectile,NiVector3 contact,int callback=0){
    void* proj=projectile;TESObjectREFR* ref=&vehicle;NiVector3* pos=&contact;
BEGIN
    if(callback==1)++s_bonnetImpactGeneration;
    if(callback==2)present=false;
    if(callback==3)health=0;
    if(callback==4)impact(projectile,contact);
    if(callback==6)config.glassShatter=false;
    if(callback==7)vehicle.profile=99;
    projectile->impactDataList.empty=false;
    //captured scene/projectile pointers must not survive arbitrary original/event callbacks
    projectile->sourceRef=projectile->sourceWeap=nullptr;
    bool r=callback!=5;
FINISH
}
void reset(){
    present=nodePresent=true;health=100;config.glassShatter=true;shatters=0;syntheticResults=false;
    vehicle.profile=VehicleGlass::kOldRustyProfile;vehicle.baseForm=&base;bound.radius=300;root.m_kWorldBound=&bound;
    for(auto& g:geometries)if(VehicleGlass::BitForShape(g.name))g.hidden=false;
}
Projectile shot(NiVector3 origin,NiVector3 contact){Projectile p;p.position=world(origin);p.vector104=world(contact)-p.position;return p;}
int main(){
    constexpr bool reachesRear=REACHES_REAR;
    for(float y:{0.f,1.5707963f,2.565634f})for(float t:{-.17f,0.f,.17f}){
        yaw=y;pitch=t;reset();auto p=shot({300,10,110},{188,10,110});
        impact(&p,world({188,10,110}));assert(shatters==1);
        impact(&p,world({188,10,110}));assert(shatters==1);
        //a fresh impact through the missing windscreen can reach the rear pane
        expectedPanel=VehicleGlass::kRear;
        p=shot({300,10,110},{188,10,110});impact(&p,world({188,10,110}));
        assert(shatters==(reachesRear?2:1));
        for(auto& g:geometries){
            auto bit=VehicleGlass::BitForShape(g.name);
            if(bit)assert(g.hidden==(bit==VehicleGlass::kPrimary||(reachesRear&&bit==VehicleGlass::kRear)));
        }
        p=shot({300,10,110},{188,10,110});impact(&p,world({188,10,110}));
        assert(shatters==(reachesRear?2:1));
        expectedPanel=VehicleGlass::kPrimary;
        reset();p=shot({300,10,110},{188,10,110});impact(&p,world({188,10,110}));assert(shatters==1);
    }
    yaw=pitch=0;
    reset();syntheticResults=true;auto beamShot=shot({300,10,110},{188,10,110});
    impact(&beamShot,world({188,10,110}));assert(shatters==1);
    for(unsigned profile:{HighwaymanBonnet::kProfileLow,DeathCarBonnet::kProfileLow,CorvegaBonnet::kProfileLow,
                          TruckBonnet::kProfileLow,TruckArmyBonnet::kProfileLow,TruckFireBonnet::kProfileLow}){
        reset();syntheticResults=true;vehicle.profile=profile|0x2D000000;
        auto coated=shot({300,10,110},{188,10,110});
        impact(&coated,world({188,10,110}));assert(shatters==1);
    }
    for(auto target:{NiVector3(115,25,96),NiVector3(65,10,94),NiVector3(-25,10,145),NiVector3(170,25,70)}){
        reset();auto p=shot(target+NiVector3(0,0,200),target);impact(&p,world(target));assert(shatters==0);
    }
    for(int callback:{1,2,3,5,6,7}){
        reset();auto p=shot({300,10,110},{188,10,110});impact(&p,world({188,10,110}),callback);assert(shatters==0);
    }
    reset();auto p=shot({300,10,110},{188,10,110});unsigned before=picks;
    impact(&p,world({188,10,110}),4);assert(shatters==1&&picks==before+1);
    reset();p=shot({300,10,110},{188,10,110});impact<0>(&p,world({188,10,110}));assert(shatters==1);
    reset();p=shot({300,10,110},{188,10,110});impact<2>(&p,world({188,10,110}));assert(shatters==0);
    for(int i=0;i<14;i++){
        reset();p=shot({300,10,110},{188,10,110});
        if(i==0)p.sourceRef=nullptr;if(i==1)p.sourceWeap=nullptr;if(i==2)p.hasImpacted=true;
        if(i==3)p.impactDataList.empty=false;if(i==4)p.projFlags=0x8000;if(i==5)vehicle.profile=99;
        if(i==6)config.glassShatter=false;if(i==7)nodePresent=false;if(i==8)mainThread=2;
        if(i==9)p.position.x=std::numeric_limits<float>::quiet_NaN();if(i==10)bound.radius=0;
        if(i==11)bound.radius=std::numeric_limits<float>::infinity();if(i==12)root.m_kWorldBound=nullptr;
        if(i==13)vehicle.baseForm=nullptr;
        impact(&p,world({188,10,110}));assert(shatters==0);mainThread=1;
    }
    EXTRA_WINDOWS
    puts("Old Rusty glass: shipped triangles, skin bounds, bonnet/roof occlusion, yaw/pitch, shatter/repair, effects and callback lifetime PASS");
}
'''
    source=source.replace('REACHES_REAR', 'true' if args.vehicle in ('old_rusty_car','patrol_car') else 'false')
    if args.vehicle=='patrol_car':
        source=source.replace('VehicleGlass::kOldRustyProfile','VehicleGlass::kPatrolProfile').replace('Old Rusty glass','Patrol glass')
    if args.vehicle=='interceptor':
        source=source.replace('VehicleGlass::kOldRustyProfile','VehicleGlass::kInterceptorProfile').replace('Old Rusty glass','Interceptor glass')
        source=source.replace('NiVector3(115,25,96),NiVector3(65,10,94),NiVector3(-25,10,145),NiVector3(170,25,70)',
            'NiVector3(170,25,80),NiVector3(130,0,95),NiVector3(-25,10,145),NiVector3(200,53,57)')
        source=source.replace('EXTRA_WINDOWS',r'''
    for(float y:{0.f,1.1f})for(float t:{0.f,.17f})for(int side:{1,2})for(bool quarter:{false,true}){
        yaw=y;pitch=t;float sign=side==1?1.f:-1.f;
        for(float angle:{0.f,1.08f}){
            reset();doorAngle=angle;
            expectedPanel=quarter?(side==1?VehicleGlass::kRearLeft:VehicleGlass::kRearRight):(side==1?VehicleGlass::kSecondary:VehicleGlass::kBody);
            auto origin=NiVector3{quarter?-67.f:0.f,sign*200,100};
            auto contact=NiVector3{quarter?-67.f:0.f,sign*80,100};
            if(!quarter){origin=doorPoint(origin,side);contact=doorPoint(contact,side);}
            auto p=shot(origin,contact);impact(&p,world(contact));assert(shatters==1);
            for(auto& g:geometries)if(VehicleGlass::BitForShape(g.name))assert(g.hidden==(VehicleGlass::BitForShape(g.name)==expectedPanel));
        }
    }
    doorAngle=yaw=pitch=0;
    ''')
    source=source.replace('EXTRA_WINDOWS','')
    for marker,value in [('SHAPES',',\n'.join(shapes)),('TRIANGLES',',\n'.join(triangles)),
                         ('SCOPE',scope),('CAPTURE',capture),('BEGIN',begin),('FINISH',finish)]:source=source.replace(marker,value)
    with tempfile.TemporaryDirectory(prefix='old-rusty-glass-') as temp:
        path=Path(temp)/'test.cpp';binary=Path(temp)/'test';path.write_text(source)
        flags=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'] if args.sanitize else ['-O2']
        subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(path),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)


if __name__=='__main__':main()
