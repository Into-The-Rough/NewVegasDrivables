"""Run production boot picking against the shipped rigid lid triangles and hit handoff."""

from pathlib import Path
import subprocess
import sys
import tempfile
from ProjectileImpactFixture import read_core

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_vehicle_onebody import load


def main(vehicle='highwayman',node='HighwaymanBoot',profile=0xB03,target_x=-180):
    car=load(ROOT/f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif')
    lid=next(n for n in car.roots[0].tree() if getattr(n,'name',None)==node.encode())
    hinge=lid.translation.as_tuple()
    triangles=[]
    for shape in lid.children:
        if shape.name.startswith(b'DrvDirt'):continue
        assert not shape.skin_instance
        transform=shape.get_transform(lid)
        vertices=[v*transform for v in shape.data.vertices]
        for t in shape.data.get_triangles():
            triangles.append('{'+','.join('{'+','.join(f'{x:.9f}f' for x in vertices[i].as_tuple())+'}' for i in t)+'}')
    source=read_core(ROOT)
    scope=source[source.index('\tstatic bool s_bonnetImpactBusy'):source.index('\tstatic UInt32 CaptureBonnetShot')]
    hook=source[source.index('\tstatic bool __fastcall AddImpactHook'):source.index('\n\tstatic float s_parkedClaimWindow')]
    begin=hook[hook.index('\t\tBonnetImpactScope'):hook.index('\t\tUInt32 hitRefID')]
    finish=hook[hook.index('\t\t//callbacks may replace'):hook.index('\t\tif (r && glassVehicleID')]
    assert hook.index('Boots::CaptureShot')<hook.index('s_origAddImpact[I]')<hook.index('Boots::ApplyShot')
    code=r'''
#define main OtherBootTests
#include "tests/BootsHarness.cpp"
#undef main
#include "tests/BodyDeformationShotStub.h"
namespace Drivables::PlaneDamage { void QueueShot(const BodyDeformation::Shot&){} }
#include "drivables/BonnetShotGate.h"
#include "drivables/RearLights.h"
namespace Drivables::RearLights {
 Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&){return {};}
 void ApplyShot(const Shot&,const char*){}
}
static NiAVObject* lid;
NiVector3 operator+(NiVector3 a,NiVector3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
NiVector3 operator-(NiVector3 a,NiVector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
NiVector3 operator*(NiVector3 a,float b){return {a.x*b,a.y*b,a.z*b};}
float Dot(NiVector3 a,NiVector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
NiVector3 Cross(NiVector3 a,NiVector3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
NiVector3 World(NiVector3 p){auto& m=lid->WorldRotate().cr;return {m[0][0]*p.x+m[0][1]*p.y+m[0][2]*p.z+lid->WorldTranslate().x,
 m[1][0]*p.x+m[1][1]*p.y+m[1][2]*p.z+lid->WorldTranslate().y,m[2][0]*p.x+m[2][1]*p.y+m[2][2]*p.z+lid->WorldTranslate().z};}
struct Triangle {NiVector3 a,b,c;} triangles[]={TRIANGLES};
bool Trace(NiAVObject* node,NiVector3 start,NiVector3 direction,float& distance){
 if(node!=lid)return false;
 distance=1e9f;
 for(auto t:triangles){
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
static TESObjectREFR* target;
static void RepairDuringNative(){Boots::Repair(target);}
int main(){
 using namespace Boots;
 Fixture f(1,PROFILE);NiAVObject panel;panel.name="NODE";f.root.child[0]=&panel;lid=&panel;target=&f.ref;
 trianglePick=Trace;body.motion.linVelocity={0,0,0};body.motion.angVelocity={0,0,0};
 Projectile shot;unsigned admitted=0;
 for(float yaw:{0.f,.7f,1.57f,3.14f})for(float opening:{0.f,.4f,1.04719755f}){
  float c=cosf(yaw),s=sinf(yaw),a=cosf(opening),b=sinf(opening);
  float rotation[9]={c,-s,0,s,c,0,0,0,1};memcpy(f.root.WorldRotate().cr,rotation,sizeof(rotation));
  f.root.WorldTranslate()={66000,117000,-180};
  float hinge[9]={c*a,-s,c*b,s*a,c,s*b,-b,0,a};memcpy(panel.WorldRotate().cr,hinge,sizeof(hinge));
  panel.WorldTranslate()={66000+HINGEX*c,117000+HINGEX*s,-180+HINGEZ};
  for(auto t:triangles){
   auto center=(World(t.a)+World(t.b)+World(t.c))*(1.f/3),normal=Cross(World(t.b)-World(t.a),World(t.c)-World(t.a));
   float length=sqrtf(Dot(normal,normal));if(length<.1f)continue;normal=normal*(1/length);
   shot.position=center+normal*130;
   assert(CaptureShot(&shot,&f.ref,center).refID==1);++admitted;
  }
 }
 f.root.WorldRotate()={};f.root.WorldTranslate()={0,0,0};panel.WorldRotate()={};panel.WorldTranslate()={HINGEX,0,HINGEZ};
 NiVector3 contact{-180,0,110};shot.position={-180,0,230};
 auto picked=CaptureShot(&shot,&f.ref,contact);assert(picked.refID==1);
 shot.sourceWeap=nullptr;assert(!CaptureShot(&shot,&f.ref,contact).refID);shot.sourceWeap=&shot;
 shot.hasImpacted=true;assert(!CaptureShot(&shot,&f.ref,contact).refID);shot.hasImpacted=false;
 shot.projFlags=Projectile::kProjFlag_Bit0FUnk;assert(!CaptureShot(&shot,&f.ref,contact).refID);shot.projFlags=0;
 shot.impactDataList.empty=false;assert(!CaptureShot(&shot,&f.ref,contact).refID);shot.impactDataList.empty=true;
 shot.position={-180,70,230};assert(!CaptureShot(&shot,&f.ref,{-180,70,110}).refID);
 shot.position={-350,0,35};assert(!CaptureShot(&shot,&f.ref,{-240,0,35}).refID);
 shot.position={350,0,80};assert(!CaptureShot(&shot,&f.ref,{200,0,80}).refID);
 shot.position={-180,0,230};assert(!CaptureShot(&shot,nullptr,contact).refID);
 assert(CaptureShot(&shot,nullptr,{-180,0,0}).refID==1);
 NiVector3 melee;
 assert(CaptureMelee(&f.ref,shot.position,{-180,0,90},{-180,0,160},110,melee).refID==1);
 assert(!CaptureMelee(&f.ref,shot.position,{-180,0,90},{-180,0,300},110,melee).refID);
 assert(!CaptureMelee(nullptr,shot.position,contact,{-180,0,160},110,melee).refID);
 assert(!CaptureMelee(&f.ref,shot.position,shot.position,shot.position,110,melee).refID);
 NiAVObject changed;changed.name="NODE";f.ref.root=&changed;ApplyShot(picked);assert(!Find(1));f.ref.root=&f.root;
 Repair(&f.ref);ApplyShot(picked);assert(!Find(1));
 Impact<0>(&shot,&f.ref,&contact,false);assert(!Find(1));
 threadID=2;Impact<0>(&shot,&f.ref,&contact,true);threadID=1;assert(!Find(1));
 Impact<0>(&shot,&f.ref,&contact,true,RepairDuringNative);assert(!Find(1));
 {BonnetDamage::SpawnScope fire(true);Impact<0>(&shot,&f.ref,&contact,true);Impact<0>(&shot,&f.ref,&contact,true);}
 assert(Find(1)->damage==30);
 Impact<4>(&shot,&f.ref,&contact,true);assert(Find(1)->damage==60&&Find(1)->hinge==0);
 Impact<0>(&shot,&f.ref,&contact,true);assert(Find(1)->hinge==0);
 for(unsigned i=0;i<50;++i)Update(.02f);
 picked=CaptureShot(&shot,&f.ref,contact);picked.damage=60;ApplyShot(picked,true);Update(.02f);
 assert(Find(1)->gone&&!CaptureShot(&shot,&f.ref,contact).refID);
 Repair(&f.ref);assert(!(panel.m_flags&1)&&CaptureShot(&shot,&f.ref,contact).refID==1);
 printf("boot shots PASS: %u actual lid mesh rays, opening/yaw/large coordinates, bumper/body misses, obstruction, melee reach, stale/root/reset guards, native result/thread and shotgun handoff, repair\n",admitted);
}
'''.replace('TRIANGLES',','.join(triangles)).replace('SCOPE',scope).replace('BEGIN',begin).replace('FINISH',finish)
    code=code.replace('PROFILE',str(profile)).replace('NODE',node)
    code=code.replace('{-180,',f'{{{target_x},')
    code=code.replace('HINGEX',f'{hinge[0]:.9f}f').replace('HINGEZ',f'{hinge[2]:.9f}f')
    with tempfile.TemporaryDirectory(prefix='boot-shots-') as temp:
        path=Path(temp)/'shots.cpp';path.write_text(code)
        for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']):
            exe=Path(temp)/'shots'
            subprocess.run(['g++','-std=c++17','-Wno-multichar',*flags,'-I',str(ROOT),str(path),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)


if __name__=='__main__':
    main()
    main('old_rusty_car','OldRustyBoot',0xAF3)
    main('hotrod','HotrodBoot',0xADF,-85)
