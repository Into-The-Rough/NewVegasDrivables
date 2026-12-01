"""Exercise production picking/handoff on every authored rear lamp triangle."""
import subprocess
import sys
import tempfile
from ProjectileImpactFixture import read_core
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_fleet_rear_lights import SPECS,GLOWS,path
from build_vehicle_onebody import load

def main():
    rows=[];profiles=[]
    for index,(vehicle,profile) in enumerate(SPECS.items()):
        profiles.append(str(profile))
        model=load(path(vehicle))
        for s in model.roots[0].tree():
            label=getattr(s,'name',b'').decode()
            if label not in [name+side for name in GLOWS for side in ('L','R')]:continue
            assert not s.skin_instance
            slot=(4 if label.endswith('R') else 0)+(2 if 'Reverse' in label else 0)
            points=[v*s.get_transform(model.roots[0]) for v in s.data.vertices]
            for t in s.data.get_triangles():
                xyz=['{'+','.join(f'{v:.9f}f' for v in points[i].as_tuple())+'}' for i in t]
                rows.append('{'+f'{index},{slot},'+','.join(xyz)+'}')
    source=read_core(ROOT)
    scope=source[source.index('\tstatic bool s_bonnetImpactBusy'):source.index('\tstatic UInt32 CaptureBonnetShot')]
    hook=source[source.index('\tstatic bool __fastcall AddImpactHook'):source.index('\n\tstatic float s_parkedClaimWindow')]
    begin=hook[hook.index('\t\tBonnetImpactScope'):hook.index('\t\tUInt32 hitRefID')]
    finish=hook[hook.index('\t\t//callbacks may replace'):hook.index('\t\tif (r && glassVehicleID')]
    code=r'''
#define REAR_LIGHT_MESH_TEST
#include "tests/RearLightsHarness.cpp"
#include "tests/BodyDeformationShotStub.h"
namespace Drivables::PlaneDamage { void QueueShot(const BodyDeformation::Shot&){} }
#include "drivables/BonnetShotGate.h"
#include "drivables/Boots.h"
namespace Drivables::Boots {
 Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&){return {};}
 void ApplyShot(const Shot&,bool){}
}
static LampFixture* car;
static unsigned active;
NiVector3 operator+(NiVector3 a,NiVector3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
NiVector3 operator-(NiVector3 a,NiVector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
NiVector3 operator*(NiVector3 a,float b){return {a.x*b,a.y*b,a.z*b};}
float Dot(NiVector3 a,NiVector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
NiVector3 Cross(NiVector3 a,NiVector3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
NiVector3 World(NiVector3 p){auto& m=car->root.WorldRotate().cr;float s=car->root.m_transformWorld.scale;
 return {s*(m[0][0]*p.x+m[0][1]*p.y+m[0][2]*p.z)+car->root.WorldTranslate().x,
 s*(m[1][0]*p.x+m[1][1]*p.y+m[1][2]*p.z)+car->root.WorldTranslate().y,
 s*(m[2][0]*p.x+m[2][1]*p.y+m[2][2]*p.z)+car->root.WorldTranslate().z};}
struct Triangle {unsigned model,slot;NiVector3 a,b,c;} triangles[]={TRIANGLES};
bool Trace(NiAVObject* node,NiVector3 start,NiVector3 direction,float& distance){
 distance=1e9f;
 for(auto t:triangles){
  if(t.model!=active||node!=&car->lamps[t.slot])continue;
  auto a=World(t.a),e1=World(t.b)-a,e2=World(t.c)-a,p=Cross(direction,e2);
  float det=Dot(e1,p);if(fabsf(det)<.00001f)continue;
  auto offset=start-a;float u=Dot(offset,p)/det;if(u<-.0001f||u>1.0001f)continue;
  auto q=Cross(offset,e1);float v=Dot(direction,q)/det;if(v<-.0001f||u+v>1.0001f)continue;
  float d=Dot(e2,q)/det;if(d>=0&&d<distance)distance=d;
 }
 return distance<1e8f;
}
static unsigned s_mainThreadId=1,threadID=1;
unsigned GetCurrentThreadId(){return threadID;}
unsigned CaptureBonnetShot(Projectile*,TESObjectREFR*,const NiVector3&){return 0;}
unsigned CaptureGlassShot(Projectile*,TESObjectREFR*,const NiVector3&,UInt8&){return 0;}
SCOPE
template<int I> void Impact(Projectile* proj,TESObjectREFR* ref,NiVector3* pos,bool r,void(*native)()=nullptr){
 BEGIN
 if(native)native();
 FINISH
}
static void RepairDuringNative(){RearLights::Repair(&car->ref);}
int main(){
 using namespace RearLights;
 unsigned profiles[]={PROFILES};trianglePick=Trace;unsigned admitted=0;
 for(active=0;active<sizeof(profiles)/sizeof(*profiles);++active){
  LampFixture f(1,profiles[active]);car=&f;Projectile shot;
  for(float scale:{.7f,1.f,1.3f})for(float yaw:{0.f,.7f,1.57f,3.14f})for(float pitch:{-.3f,0.f,.3f}){
   f.root.m_transformWorld.scale=scale;
   float c=cosf(yaw),s=sinf(yaw),a=cosf(pitch),b=sinf(pitch);
   float m[9]={c*a,-s,c*b,s*a,c,s*b,-b,0,a};memcpy(f.root.WorldRotate().cr,m,sizeof(m));
   f.root.WorldTranslate()={66000,117000,-180};
   for(auto t:triangles)if(t.model==active){
    auto center=(World(t.a)+World(t.b)+World(t.c))*(1.f/3),normal=Cross(World(t.b)-World(t.a),World(t.c)-World(t.a));
    float length=sqrtf(Dot(normal,normal));if(length<.05f)continue;normal=normal*(1/length);
    shot.position=center+normal*130;
    auto picked=CaptureShot(&shot,&f.ref,center);
    assert(picked.refID==1&&picked.mask==(1u<<(t.slot/4)));++admitted;
    //a hidden glow still owns real lamp triangles while braking/reversing is off
    f.lamps[t.slot].m_flags|=1;assert(CaptureShot(&shot,&f.ref,center).refID==1);f.lamps[t.slot].m_flags&=~1u;
    NiVector3 melee,end=center-normal*4;
    assert(CaptureMelee(&f.ref,shot.position,end,center+normal*70,110,melee).mask==picked.mask);
    assert(!CaptureMelee(&f.ref,shot.position,end,center+normal*250,110,melee).refID);
    assert(!CaptureShot(&shot,nullptr,center+normal*60).refID);
   }
  }
  f.root.WorldRotate()={};f.root.WorldTranslate()={};f.root.m_transformWorld.scale=1;
  auto t=*std::find_if(std::begin(triangles),std::end(triangles),[](auto t){return t.model==active;});
  auto center=(t.a+t.b+t.c)*(1.f/3),normal=Cross(t.b-t.a,t.c-t.a);normal=normal*(1/sqrtf(Dot(normal,normal)));
  shot.position=center+normal*130;
  auto captured=CaptureShot(&shot,&f.ref,center);assert(captured.refID);
  Impact<0>(&shot,&f.ref,&center,false);assert(!Mask(1));
  threadID=2;Impact<0>(&shot,&f.ref,&center,true);threadID=1;assert(!Mask(1));
  Impact<0>(&shot,&f.ref,&center,true,RepairDuringNative);assert(!Mask(1));
  Impact<0>(&shot,&f.ref,&center,true);assert(Mask(1)==captured.mask);
  assert(!CaptureShot(&shot,&f.ref,center).refID);Repair(&f.ref);
  captured=CaptureShot(&shot,&f.ref,center);Forget(1);ApplyShot(captured);assert(!Mask(1));
 }
 printf("rear light shots PASS: %u fleet mesh rays, yaw/pitch/large coords, lights off, melee reach, obstruction, native reject/thread/callback handoff, repair\n",admitted);
}
'''.replace('TRIANGLES',','.join(rows)).replace('PROFILES',','.join(profiles)).replace('SCOPE',scope).replace('BEGIN',begin).replace('FINISH',finish)
    code='#include <algorithm>\n'+code
    with tempfile.TemporaryDirectory(prefix='rear-light-shots-') as temp:
        cpp=Path(temp)/'shots.cpp';cpp.write_text(code)
        for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']):
            exe=Path(temp)/'shots'
            subprocess.run(['g++','-std=c++17','-Wno-multichar',*flags,'-I',str(ROOT),str(cpp),str(ROOT/'drivables/VehicleAddonParts.cpp'),str(ROOT/'tests/VehicleAddonPartsLegacyFixtures.cpp'),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

if __name__=='__main__':main()
