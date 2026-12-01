"""Exercise the native instance-copy contract with the production masking and selection code."""
from pathlib import Path
import subprocess
root=Path(__file__).resolve().parents[1]
work=root/'build/grass_fleet_20260913';work.mkdir(parents=True,exist_ok=True)
source=(root/'drivables/GrassShield.cpp').read_text()
def function(name,text=source):
 start=text.index(name);start=text.rfind('\n',0,start)+1
 body=text.index('{',start);depth=1;end=body+1
 while depth:
  depth+=(text[end]=='{')-(text[end]=='}');end+=1
 return text[start:end]
prefix=r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <xmmintrin.h>
#include "dynamics/VehiclePresentation.h"
#include "dynamics/GrassMask.h"
#include "drivables/GrassShieldProfiles.h"
#include "dynamics/FoliageCabin.h"
#define __fastcall
#define __thiscall
#define _countof(a) (sizeof(a)/sizeof((a)[0]))
using UInt32=uint32_t;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default; NiVector3(float x,float y,float z):x(x),y(y),z(z){}
 explicit NiVector3(__m128 v){float a[4];_mm_storeu_ps(a,v);x=a[0];y=a[1];z=a[2];}
 operator const float*() const {return &x;}
};
struct NiVector4 {float x,y,z,w;};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 operator const float*() const{return &cr[0][0];}
 __m128 MultiplyVector(__m128 v)const{float a[4],o[3]{};_mm_storeu_ps(a,v);for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)o[i]+=cr[i][j]*a[j];return _mm_set_ps(0,o[2],o[1],o[0]);}
};
struct NiTransform {
 NiMatrix33 rotate;NiVector3 translate;float scale=1;
 void GetInverse(NiTransform& out)const{
  out.scale=1/scale;for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)out.rotate.cr[i][j]=rotate.cr[j][i];
  out.translate=NiVector3(out.rotate.MultiplyVector(_mm_set_ps(0,-translate.z/scale,-translate.y/scale,-translate.x/scale)));
 }
};
struct NiBound {NiVector3 center;float radius;};
struct NiAVObject {enum{kNiFlag_Hidden=1};unsigned m_flags=0;NiTransform m_transformWorld;NiBound* m_kWorldBound=nullptr;const NiVector3& WorldTranslate()const{return m_transformWorld.translate;}};
struct NiGeometry:NiAVObject {};
struct TESObjectREFR {UInt32 refID=0;bool loaded=true;NiAVObject root;NiAVObject* GetRefNiNode(){return &root;}};
struct GrassInstanceView {NiGeometry* geometry;void* boundNode;void* cachedGeometry;void* property;uint16_t capacity,count;const NiVector4* source;};
struct GrassPropertyView {GrassInstanceView* instance;};
struct TallGrassView {NiVector4* instances;uint16_t capacity;};
struct Frame {unsigned count=0,generation=0;GrassMask::Volume volumes[GrassMask::kCapacity]{};};
std::mutex s_frameMutex;Frame s_frame;
std::atomic_uint s_generation{1},s_batches{0},s_hidden{0};std::atomic_bool s_patchHealthy{true};
constexpr unsigned kMaxGrassInstances=228;
bool resetInOriginal=false;
int Original(TallGrassView* self,NiGeometry*,GrassPropertyView* prop){
 if(self&&prop&&prop->instance&&self->instances&&prop->instance->source)
  std::memmove(self->instances,prop->instance->source,sizeof(NiVector4)*prop->instance->capacity);
 if(resetInOriginal)++s_generation;
 return 1234;
}
using InstanceDataFn=int(*)(TallGrassView*,NiGeometry*,GrassPropertyView*);
struct Detour {uintptr_t GetOverwrittenAddr(){return (uintptr_t)Original;}}s_instanceDetour;
struct Candidate {UInt32 id=0;const GrassMask::Profile* profile=nullptr;float distance=0;};
Candidate s_nearby[GrassMask::kCapacity];unsigned s_nearbyCount=0,s_lastCount=~0u;
UInt32 s_lastVehicle=0;float s_scanWait=0,s_logWait=0;NiVector3 s_scanOrigin;
bool s_installed=true;
std::map<UInt32,TESObjectREFR> refs;
constexpr UInt32 s_builtinModBits=0;
UInt32 BuiltinVehicleLow(UInt32 id){return (id&0xFF000000)==s_builtinModBits?id&0x00FFFFFF:0;}
TESObjectREFR* Resolve(UInt32 id){auto i=refs.find(id);return i==refs.end()||!i->second.loaded?nullptr:&i->second;}
namespace OneBody {
 struct Hull {UInt32 profileForm;float hp;};std::map<UInt32,Hull>s_hulls;
 UInt32 ProfileFormForRef(TESObjectREFR* ref){return s_hulls.at(ref->refID).profileForm;}
 float Health(UInt32 id){return s_hulls.at(id).hp;}
}
struct PlayerCharacter {NiVector3 position;static PlayerCharacter* GetSingleton(){static PlayerCharacter player;return &player;}};
struct TimeGlobal {float secondsPassed=.1f;static TimeGlobal* Get(){static TimeGlobal time;return &time;}};
UInt32 playerVehicle=0;
UInt32 GetPlayerVehicle(){return playerVehicle;}
template<class... T> void Log(const char*,T...){}
void Reset();
'''
tests=r'''
int main(){
 TESObjectREFR car;
 float angle=.72f,c=std::cos(angle),s=std::sin(angle);
 car.root.m_transformWorld.rotate={{{c,-s,0},{s,c,0},{0,0,1}}};
 car.root.m_transformWorld.scale=1.4f;car.root.m_transformWorld.translate={450,-600,90};
 const auto& profile=GrassMask::kProfiles[2];
 GrassMask::Volume volume;assert(MakeVolume(&car,profile,volume));
 for(unsigned a=0;a<3;++a){
  for(unsigned side=0;side<2;++side){
   float local[3]={0,0,0};local[a]=side?profile.maximum[a]-1:profile.minimum[a]+1;
   NiVector3 w(car.root.m_transformWorld.rotate.MultiplyVector(_mm_set_ps(0,local[2],local[1],local[0])));
   w.x=w.x*1.4f+450;w.y=w.y*1.4f-600;w.z=w.z*1.4f+90;
   assert(GrassMask::Contains(volume,w));
  }
 }
 s_frame.count=2;s_frame.generation=1;s_frame.volumes[0]=volume;
 TESObjectREFR second;second.root.m_transformWorld.translate={-400,0,0};assert(MakeVolume(&second,profile,s_frame.volumes[1]));
 NiVector4 source[6]={{450,-600,90,-25},{-400,0,0,12},{5000,5000,0,-15},{450,-600,500,9},{450,-600,90,20},{0,0,0,99}},copy[6];
 NiVector4 backup[6];std::memcpy(backup,source,sizeof source);
 GrassInstanceView instance{nullptr,nullptr,nullptr,nullptr,6,4,source};GrassPropertyView property{&instance};TallGrassView shader{copy,228};NiGeometry geometry;
 assert(InstanceDataHook(&shader,nullptr,&geometry,&property)==1234);
 assert(copy[0].w==GrassMask::kHiddenScale&&copy[1].w==GrassMask::kHiddenScale);
 assert(copy[2].w==-15&&copy[3].w==9&&copy[4].w==20&&copy[5].w==99);
 assert(std::memcmp(source,backup,sizeof source)==0);
 for(unsigned i=0;i<6;++i)assert(!std::memcmp(&copy[i],&source[i],sizeof(float)*3));
 s_frame.count=0;InstanceDataHook(&shader,nullptr,&geometry,&property);assert(!std::memcmp(copy,source,sizeof source));
 s_frame.count=2;resetInOriginal=true;InstanceDataHook(&shader,nullptr,&geometry,&property);assert(!std::memcmp(copy,source,sizeof source));resetInOriginal=false;s_frame.generation=s_generation.load();
 s_patchHealthy=false;InstanceDataHook(&shader,nullptr,&geometry,&property);assert(!std::memcmp(copy,source,sizeof source));s_patchHealthy=true;
 instance.count=0;InstanceDataHook(&shader,nullptr,&geometry,&property);assert(!std::memcmp(copy,source,sizeof source));instance.count=4;
 instance.count=7;InstanceDataHook(&shader,nullptr,&geometry,&property);assert(!std::memcmp(copy,source,sizeof source));instance.count=4;
 shader.capacity=229;InstanceDataHook(&shader,nullptr,&geometry,&property);assert(!std::memcmp(copy,source,sizeof source));shader.capacity=228;
 shader.instances=source;InstanceDataHook(&shader,nullptr,&geometry,&property);assert(!std::memcmp(source,backup,sizeof source));shader.instances=copy;
 NiBound far{{9000,9000,0},50};geometry.m_kWorldBound=&far;InstanceDataHook(&shader,nullptr,&geometry,&property);assert(!std::memcmp(copy,source,sizeof source));geometry.m_kWorldBound=nullptr;
 car.root.m_transformWorld.scale=0;assert(!MakeVolume(&car,profile,volume));car.root.m_transformWorld.scale=1;car.root.m_flags=1;assert(!MakeVolume(&car,profile,volume));
 car.root.m_flags=0;car.root.m_transformWorld.rotate.cr[0][0]=std::numeric_limits<float>::quiet_NaN();assert(!MakeVolume(&car,profile,volume));
 for(const auto& fitted:GrassMask::kProfiles){
  TESObjectREFR slope;float pitch=.3f,cp=std::cos(pitch),sp=std::sin(pitch);
  slope.root.m_transformWorld.rotate={{{c*cp,-s,c*sp},{s*cp,c,s*sp},{-sp,0,cp}}};
  slope.root.m_transformWorld.scale=.7f;slope.root.m_transformWorld.translate={1000,-300,150};
  assert(MakeVolume(&slope,fitted,volume));
  for(unsigned axis=0;axis<3;++axis)for(unsigned side=0;side<2;++side)for(unsigned outside=0;outside<2;++outside){
   float local[3];for(unsigned a=0;a<3;++a)local[a]=(fitted.minimum[a]+fitted.maximum[a])*.5f;
   local[axis]=side?fitted.maximum[axis]+(outside?2:-2):fitted.minimum[axis]+(outside?-2:2);
   NiVector3 world(slope.root.m_transformWorld.rotate.MultiplyVector(_mm_set_ps(0,local[2],local[1],local[0])));
   world.x=world.x*.7f+1000;world.y=world.y*.7f-300;world.z=world.z*.7f+150;
   assert(GrassMask::Contains(volume,world)==!outside);
  }
 }
 //the native geometry transform must put local grass roots into the same world frame
 Reset();TESObjectREFR parked;parked.root.m_transformWorld.translate={1000,2000,30};
 s_frame.count=1;s_frame.generation=s_generation.load();assert(MakeVolume(&parked,profile,s_frame.volumes[0]));
 geometry.m_transformWorld.rotate={{{c,-s,0},{s,c,0},{0,0,1}}};geometry.m_transformWorld.scale=2;geometry.m_transformWorld.translate={1000,2000,30};
 source[0]={0,0,0,10};source[1]={3000,0,0,-20};instance.count=2;
 InstanceDataHook(&shader,nullptr,&geometry,&property);assert(copy[0].w==GrassMask::kHiddenScale&&copy[1].w==-20);
 //more than one page of registry ids; closest cars deliberately have the largest ids
 Reset();
 for(UInt32 id=1;id<=300;++id){
  OneBody::s_hulls[id]={GrassMask::kProfiles[id%11].low,100};
  auto& ref=refs[id];ref.refID=id;ref.root.m_transformWorld.translate={float(300-id),0,0};
 }
 OneBody::s_hulls[300].hp=0;refs[299].loaded=false;OneBody::s_hulls[298].profileForm=0xFFFFFF;
 refs[297].root.m_transformWorld.translate={9000,0,0};
 UInt32 page[128];assert(OneBody::CopyHullRefsAfter(0,nullptr,128)==0);assert(OneBody::CopyHullRefsAfter(0,page,0)==0);
 assert(OneBody::CopyHullRefsAfter(0,page,128)==128&&page[127]==128);
 assert(OneBody::CopyHullRefsAfter(128,page,128)==128&&page[0]==129&&page[127]==256);
 assert(OneBody::CopyHullRefsAfter(256,page,128)==43&&page[42]==299);
 assert(OneBody::CopyHullRefsAfter(256,page,128,true)==44&&page[43]==300);
 Scan({0,0,0},1);assert(s_nearbyCount==16&&s_nearby[0].id==1&&s_nearby[1].id==296&&s_nearby[15].id==282);
 //on-foot main-loop updates publish parked cars, follow movement, and drop unloaded/dead refs
 Reset();Update();assert(s_frame.count==16&&s_nearby[0].id==296);
 s_installed=false;s_patchHealthy=false;Reset();Update();assert(s_frame.count==16);
 GrassMask::Volume exported[1];assert(CopyVolumes(exported,1)==1&&CopyVolumes(nullptr,1)==0&&CopyVolumes(exported,0)==0);
 s_installed=true;s_patchHealthy=true;
 auto before=s_frame.volumes[0].worldMinimum[0];refs[296].root.m_transformWorld.translate.x+=40;
 Update();assert(std::abs(s_frame.volumes[0].worldMinimum[0]-before-40)<.01f);
 refs[296].loaded=false;OneBody::s_hulls[295].hp=0;OneBody::s_hulls[294].profileForm=0xFFFFFF;
 Update();assert(s_frame.count==13);
 PlayerCharacter::GetSingleton()->position={20000,0,0};Update();assert(s_frame.count==0);
 Reset();assert(s_frame.count==0&&s_nearbyCount==0&&CopyVolumes(exported,1)==0);
 //cabin export selects only live old rusties and never changes the grass footprint
 refs.clear();OneBody::s_hulls.clear();PlayerCharacter::GetSingleton()->position={0,0,0};
 for(UInt32 id=1;id<=3;++id){refs[id].refID=id;OneBody::s_hulls[id]={id==2?0x000ADBu:0x000AF3u,100};}
 Update();Frame grass=s_frame;GrassMask::Volume cabins[3];const auto& cabin=FoliageCabin::kOldRusty;
 assert(CopyFittedVolumes(cabin,cabins,3)==2&&CopyFittedVolumes(cabin,cabins,1)==1);
 assert(FitVolume(1,cabin,cabins[0])&&!FitVolume(2,cabin,cabins[0])&&!FitVolume(999,cabin,cabins[0]));
 assert(!CopyFittedVolumes(cabin,nullptr,3)&&!CopyFittedVolumes(cabin,cabins,0));
 assert(!std::memcmp(&grass,&s_frame,sizeof grass));
 auto& pose=refs[1].root.m_transformWorld;
 float pitch=.3f,cp=std::cos(pitch),sp=std::sin(pitch);
 pose.rotate={{{c*cp,-s,c*sp},{s*cp,c,s*sp},{-sp,0,cp}}};pose.scale=.7f;pose.translate={1000,-300,150};
 assert(CopyFittedVolumes(cabin,cabins,3)==2);
 auto planes=FoliageCabin::MakeBox(cabins[0]);
 auto inside=[&](float x,float y,float z){
  NiVector3 w(pose.rotate.MultiplyVector(_mm_set_ps(0,z,y,x)));w.x=w.x*pose.scale+pose.translate.x;w.y=w.y*pose.scale+pose.translate.y;w.z=w.z*pose.scale+pose.translate.z;
  for(auto& p:planes.planes)if(p[0]*w.x+p[1]*w.y+p[2]*w.z+p[3]<0)return false;
  return true;
 };
 assert(inside(-15,30,60)&&inside(-75,-30,90)&&inside(45,0,35));
 assert(!inside(120,0,70)&&!inside(-170,0,70)&&!inside(0,0,20)&&!inside(0,0,135));
 assert(!inside(0,70,70)&&!inside(45,0,120)&&!inside(-120,0,120)&&!inside(0,55,120));
 refs[1].loaded=false;assert(CopyFittedVolumes(cabin,cabins,3)==1);refs[1].loaded=true;
 OneBody::s_hulls[1].hp=0;assert(CopyFittedVolumes(cabin,cabins,3)==1);OneBody::s_hulls[1].hp=100;
 OneBody::s_hulls[1].profileForm=0x000ADB;assert(CopyFittedVolumes(cabin,cabins,3)==1);OneBody::s_hulls[1].profileForm=0x000AF3;
 refs[1].root.m_flags=1;assert(CopyFittedVolumes(cabin,cabins,3)==1);refs[1].root.m_flags=0;
 pose.scale=0;assert(CopyFittedVolumes(cabin,cabins,3)==1);
 Reset();assert(!CopyFittedVolumes(cabin,cabins,3));
 puts("PASS: old rusty cabin selection, tapered contact, yaw/pitch/scale, bonnet/boot/sides/floor/roof exclusion, independent grass and unload/reset");
 puts("PASS: all 12 profiles, yaw/pitch/scale, grass geometry transforms, scratch-only edits, signed scales, next-draw restoration, resets, invalid counts, 300-reference paging, nearest-16 selection and on-foot movement/lifetime");
}
'''
text=prefix+'\nnamespace OneBody {\nUInt32 CopyHullRefsAfter(UInt32,UInt32*,UInt32,bool=false);\n'+function('UInt32 CopyHullRefsAfter(',(root/'drivables/OneBody.cpp').read_text())+'\n}\n'
text+='\n'.join(function(n) for n in ['Frame ReadFrame()','int __fastcall InstanceDataHook(','const GrassMask::Profile* Profile(','void Scan(','bool MakeVolume(','void Update()','unsigned CopyVolumes(','bool FitVolume(','unsigned CopyFittedVolumes(','void Reset()'])+tests
path=work/'grass-harness.cpp';path.write_text(text)
subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-I',str(root),str(path),'-o',str(work/'grass-harness')],check=True)
subprocess.run([str(work/'grass-harness')],check=True)
