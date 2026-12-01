"""Execute the crush lifecycle and baked asset contract under ASan/UBSan without FNV."""
from pathlib import Path
import re
import struct
import subprocess
import json
import sys
from pyffi.formats.nif import NifFormat
ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/creosote_crush_trial'

def native_fixture(suffix):
    path=ROOT/f'mod/meshes/clutter/creosotebush/creosotebush{suffix}.nif'
    model=NifFormat.Data()
    with path.open('rb') as stream:model.read(stream)
    offset=model.header.get_size(data=model)
    for block,size in zip(model.blocks,model.header.block_size):
        if isinstance(block,NifFormat.NiTriStripsData):break
        offset+=size
    else:raise AssertionError('no strip data')
    raw=path.read_bytes()[offset:offset+size];cursor=0
    def take(size):
        nonlocal cursor
        value=raw[cursor:cursor+size];cursor+=size;assert len(value)==size
        return value
    def read(fmt):return struct.unpack(fmt,take(struct.calcsize(fmt)))
    #IDA A67EA0 reads each array straight from this block; no pose-builder arrays are used
    read('<I');vertices,keep,compress,has_positions=read('<HBBB')
    assert keep==63 and has_positions==1
    positions=take(vertices*12)
    flags,has_normals=read('<HB');assert flags==0x1001 and has_normals==1
    shading=take(vertices*36)
    bound=take(16)
    assert read('<B')==(0,)
    uv=take(vertices*8)
    read('<H');assert read('<i')==(-1,)
    triangles,strips=read('<HH');assert strips==1
    lengths=take(strips*2);assert read('<B')==(1,)
    indices=take((triangles+2*strips)*2);assert cursor==len(raw)
    out=WORK/f'creosote_{suffix}.native'
    out.write_bytes(struct.pack('<4I',vertices,triangles,strips,flags)+bound+positions+shading+uv+lengths+indices)
    return out

source=(ROOT/'drivables/CreosoteCrush.cpp').read_text()
source=source[source.index('namespace Drivables::CreosoteCrush'):]
a=source.index('\tbool Init()');b=source.index('\tstatic TESObjectREFR* Resolve',a)
source=source[:a]+source[b:]
prefix=r'''

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <limits>
#include <vector>
#include <xmmintrin.h>
#include "dynamics/VehiclePresentation.h"
#include "dynamics/GrassMask.h"
#include "dynamics/CreosoteBend.h"
#include "dynamics/CreosoteCrushPose.h"
#include "drivables/CreosoteCrush.h"
#include "drivables/CreosoteCrushProfiles.h"
using UInt32=uint32_t;using UInt16=uint16_t;using UInt8=uint8_t;
#define _countof(x) (sizeof(x)/sizeof((x)[0]))
int allocations=0,dataCount=0,cellLocks=0,publications=0,failAllocation=-1,failCreate=-1,attachments=0;
template<class T>T* Ni_Alloc(unsigned n=1){if(failAllocation>=0 && failAllocation--==0)return nullptr;++allocations;return new T[n];}
template<class T>void Ni_Free(T* p,unsigned){if(p){--allocations;delete[]p;}}
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;NiVector3(float x,float y,float z):x(x),y(y),z(z){}
 explicit NiVector3(__m128 v){float a[4];_mm_storeu_ps(a,v);x=a[0];y=a[1];z=a[2];}
};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 operator const float*()const{return &cr[0][0];}
 __m128 MultiplyVector(__m128 v)const{float a[4],o[3]{};_mm_storeu_ps(a,v);for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)o[i]+=cr[i][j]*a[j];return _mm_set_ps(0,o[2],o[1],o[0]);}
};
struct NiTransform {
 NiMatrix33 rotate;NiVector3 translate;float scale=1;
 void GetInverse(NiTransform& o)const{o.scale=1/scale;for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)o.rotate.cr[i][j]=rotate.cr[j][i];o.translate=NiVector3(o.rotate.MultiplyVector(_mm_set_ps(0,-translate.z/scale,-translate.y/scale,-translate.x/scale)));}
};
struct NiBound {NiVector3 center;float radius=100;};
struct NiPoint2 {float x=0,y=0;};struct NiColorAlpha {float r=1,g=1,b=1,a=1;};
struct NiRefObject {int refs=0;virtual ~NiRefObject()=default;};
void NiReplaceObject(void* slot,NiRefObject* next){auto p=(NiRefObject**)slot;auto old=*p;if(old==next)return;if(next)++next->refs;*p=next;if(old&&!--old->refs)delete old;}
struct NiTriStripsData;
struct NiGeometryData:NiRefObject {
 enum {eData_UVSet=1,eData_NBT=0x1000,eKeep_All=63,eConsistency_Mutable=0,eDirty_Vertices=1,eDirty_Normals=2};
 unsigned numVertices=0,numTriangles=0,pad42=0xA55A,numStrips=0,dataFlags=0,keepFlags=0,dirtyFlags=0x4000;
 NiBound bounds;NiVector3* vertices=nullptr;NiVector3* normals=nullptr;NiPoint2* uvCoords=nullptr;NiColorAlpha* vertexColors=nullptr;
 void* additionalData=nullptr;UInt16* stripLengths=nullptr;UInt16* strips=nullptr;
 virtual NiTriStripsData* GetStripsData()=0;
 void SetConsistency(UInt16 flags){dirtyFlags=(dirtyFlags&0x8fff)|flags;}
 void MarkAsChanged(UInt16 flags){assert((dirtyFlags&0x7000)==0);dirtyFlags|=flags&0xfff;++publications;}
};
struct NiTriStripsData:NiGeometryData {
 NiTriStripsData(){++dataCount;}
 ~NiTriStripsData(){--dataCount;Ni_Free(vertices,numVertices);Ni_Free(normals,numVertices*((dataFlags&eData_NBT)?3:1));Ni_Free(uvCoords,numVertices);Ni_Free(vertexColors,numVertices);Ni_Free(stripLengths,numStrips);Ni_Free(strips,0);}
 NiTriStripsData* GetStripsData()override{return this;}
 static NiTriStripsData* Create(unsigned n,NiVector3* v,NiVector3* normals,NiColorAlpha* c,NiPoint2* uv,unsigned triangles,unsigned strips,UInt16* lengths,UInt16* indices,UInt16 uvSets,UInt16 nbt){
  if(failCreate>=0&&failCreate--==0)return nullptr;
  auto d=new NiTriStripsData;d->numVertices=n;d->vertices=v;d->normals=normals;d->vertexColors=c;d->uvCoords=uv;d->numTriangles=triangles;d->numStrips=strips;d->stripLengths=lengths;d->strips=indices;d->dataFlags=uvSets|nbt;return d;
 }
};
struct NiFixedString {const char* text;static NiFixedString Intern(const char* s){return {s};}};
struct NiTriStrips;
struct NiAVObject:NiRefObject {
 NiAVObject(){refs=1;}
 const NiVector3& WorldTranslate()const{return m_transformWorld.translate;}
 enum {kNiFlag_Hidden=1,kNiFlag_FixedBound=0x2000};unsigned m_flags=0;void* m_collisionObject=nullptr;void* m_controller=nullptr;NiTransform m_transformWorld;NiBound* m_kWorldBound=nullptr;
 virtual ~NiAVObject()=default;virtual NiTriStrips* GetTriStrips(){return nullptr;}
 void UpdateWorldBound(){assert(!cellLocks);}
};
struct NiTriStrips:NiAVObject {
 void* skinInstance=nullptr;NiGeometryData* geometryData=nullptr;
 ~NiTriStrips(){NiReplaceObject(&geometryData,nullptr);}
 NiTriStrips* GetTriStrips()override{return this;}
 void SetGeometryData(NiGeometryData* d){assert(!cellLocks&&d);++attachments;NiReplaceObject(&geometryData,d);}
};
struct NiNode:NiAVObject {
 NiTriStrips* shape=nullptr;NiTriStrips* canopy=nullptr;bool prepared=true;
 NiAVObject* GetObjectByName(NiFixedString* name){assert(!cellLocks);return !prepared?nullptr:!std::strcmp(name->text,"DrvSagebrush1")?canopy:shape;}
 void UpdateUpwardPass(){assert(!cellLocks);}
};
struct TESForm {UInt32 refID=0;virtual ~TESForm()=default;virtual bool GetIsReference(){return false;}};
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;NiNode* root=nullptr;NiVector3 position;bool disabled=false,deleted=false;
 bool GetIsReference()override{return true;}bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}NiNode* GetRefNiNode(){return root;}
};
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
struct RefList {
 std::vector<TESObjectREFR*> refs;
 struct Iterator {RefList* list;unsigned i=0;explicit operator bool()const{return i<list->refs.size();}void operator++(){++i;}TESObjectREFR* operator*(){return list->refs[i];}};
 Iterator Begin(){return {this};}
};
struct Coord {int x=0,y=0;};
struct TESObjectCELL {RefList objectList;Coord* exteriorCoords=nullptr;bool IsAttached(){return true;}};
struct GridCellArray {
 unsigned gridSize=0;TESObjectCELL** gridCells=nullptr;
 struct Iterator {GridCellArray* grid;unsigned i=0;explicit operator bool()const{return i<grid->gridSize*grid->gridSize;}void operator++(){++i;}TESObjectCELL* operator*(){return grid->gridCells[i];}};
 Iterator Begin(){return {this};}
};
struct TES {TESObjectCELL* currentInterior=nullptr;GridCellArray* gridCellArray=nullptr;static TES* GetSingleton(){static TES tes;return &tes;}};
template<class T> T ThisCall(unsigned address,TESObjectCELL*){if(address==0x541AC0)++cellLocks;else {assert(address==0x541AE0&&cellLocks);--cellLocks;}}
struct PlayerCharacter {NiVector3 position;static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
struct TimeGlobal {float secondsPassed=1.f/60;static TimeGlobal* Get(){static TimeGlobal t;return &t;}};
void Log(const char*,...){}
UInt32 vehicle=1;bool fitEnabled=true;
UInt32 GetPlayerVehicle(){return vehicle;}
namespace Drivables::OneBody {
 UInt32 profileForm=0x54000AF3;
 UInt32 ProfileFormForHull(UInt32 id){assert(id==vehicle);return profileForm;}
}
namespace Drivables {UInt32 BuiltinVehicleLow(UInt32 id){return (id&0xFF000000)==0x54000000?id&0x00FFFFFF:0;}}
NiNode carRoot;TESObjectREFR carRef;
namespace Drivables::GrassShield {
'''
shield=(ROOT/'drivables/GrassShield.cpp').read_text()
a=shield.index('\t\tbool MakeVolume(');b=shield.index('\n\t}\n\n\tbool Init()',a)
prefix+=shield[a:b]
prefix+=r'''
bool FitVolume(unsigned id,const GrassMask::Profile& profile,GrassMask::Volume& out){
 assert(id==vehicle&&profile.low==(Drivables::OneBody::profileForm&0x00FFFFFF));
 carRef.root=&carRoot;return fitEnabled&&MakeVolume(&carRef,profile,out);
}
}
int fopen_s(FILE** file,const char* path,const char* mode){*file=fopen(path,mode);return *file?0:1;}

'''
tests=r'''
using namespace Drivables::CreosoteCrush;
const char* nativePaths[2];
NiTriStripsData* Original(const Asset& asset){
 FILE* file=fopen(nativePaths[&asset==&s_profiles[1].asset?1:0],"rb");assert(file);
 unsigned metadata[4];NiBound bound;
 assert(fread(metadata,sizeof metadata,1,file)==1&&fread(&bound,sizeof bound,1,file)==1);
 assert(metadata[0]==kVertices&&metadata[1]==kIndices-2&&metadata[2]==1&&metadata[3]==0x1001);
 auto p=Ni_Alloc<NiVector3>(kVertices),n=Ni_Alloc<NiVector3>(3*kVertices);auto uv=Ni_Alloc<NiPoint2>(kVertices);
 auto lengths=Ni_Alloc<UInt16>(1),indices=Ni_Alloc<UInt16>(kIndices);
 assert(fread(p,sizeof(NiVector3),kVertices,file)==kVertices);
 assert(fread(n,sizeof(NiVector3),3*kVertices,file)==3*kVertices);
 assert(fread(uv,sizeof(NiPoint2),kVertices,file)==kVertices);
 assert(fread(lengths,sizeof(UInt16),1,file)==1&&fread(indices,sizeof(UInt16),kIndices,file)==kIndices);
 assert(fgetc(file)==EOF);fclose(file);
 auto data=NiTriStripsData::Create(kVertices,p,n,nullptr,uv,kIndices-2,1,lengths,indices,1,0x1000);data->bounds=bound;return data;
}
void PositionCar(float x){carRoot.m_transformWorld={};carRoot.m_transformWorld.translate.x=x;}
void PoseCar(float yaw,float pitch,float roll,const NiVector3& position,float scale=1){
 float c=std::cos(yaw),s=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch),cr=std::cos(roll),sr=std::sin(roll);
 carRoot.m_transformWorld.rotate={{{c*cp,c*sp*sr-s*cr,c*sp*cr+s*sr},{s*cp,s*sp*sr+c*cr,s*sp*cr-c*sr},{-sp,cp*sr,cp*cr}}};
 carRoot.m_transformWorld.translate=position;carRoot.m_transformWorld.scale=scale;
}
int main(int argc,char** argv){
 assert(argc==5);s_ready=true;nativePaths[0]=argv[3];nativePaths[1]=argv[4];
 for(unsigned i=0;i<2;++i){
  assert(LoadAsset(s_profiles[i].asset,argv[i+1]));s_profiles[i].ready=true;
  auto data=Original(s_profiles[i].asset);assert(!Mismatch(data,s_profiles[i].asset));
  //native construction/loading/getters never read or write the alignment word at +0x42
  for(unsigned value:{0u,1u,kIndices-2,0xFFFFu}){data->pad42=value;assert(!Mismatch(data,s_profiles[i].asset));}
  std::swap(data->normals[kVertices],data->normals[2*kVertices]);assert(!strcmp(Mismatch(data,s_profiles[i].asset),"shading"));
  delete data;
 }
 auto& asset=s_profiles[0].asset;
 TESForm base;base.refID=kSmall;TESObjectREFR ref,twin;ref.refID=100;twin.refID=101;ref.baseForm=twin.baseForm=&base;
 NiNode root,twinRoot;NiTriStrips shape,twinShape;root.shape=&shape;twinRoot.shape=&twinShape;ref.root=&root;twin.root=&twinRoot;
 forms[100]=&ref;forms[101]=&twin;auto original=Original(asset);shape.SetGeometryData(original);twinShape.SetGeometryData(original);
 int baseline=allocations;
 State state;assert(Bind(state,&ref,&shape));state.amount=1;state.direction=0;Deform(state);
 assert(shape.geometryData!=original&&twinShape.geometryData==original&&root.refs==2&&shape.refs==2);
 assert(!Mismatch(original,asset)&&state.current->numVertices==kVertices&&(state.current->dirtyFlags&3)==3);
 for(unsigned direction=0;direction<kDirections;++direction)for(unsigned sample=0;sample<=12;++sample){
  state.direction=direction;state.amount=sample/12.f;Deform(state);
  for(unsigned i=0;i<kVertices;++i){
   auto n=state.current->normals[i],t=state.current->normals[i+2*kVertices],b=state.current->normals[i+kVertices];
   auto vector=[](NiVector3 v){return CreosoteBend::Vector{v.x,v.y,v.z};};
   assert(std::fabs(CreosoteBend::Dot(vector(n),vector(t)))<.001f);
   assert(std::fabs(CreosoteBend::Dot(vector(t),vector(t))-1)<.001f);
   float sign=CreosoteBend::Dot(CreosoteBend::Cross(vector(n),vector(t)),vector(b));
   float rest=CreosoteBend::Dot(CreosoteBend::Cross(vector(original->normals[i]),vector(original->normals[i+2*kVertices])),vector(original->normals[i+kVertices]));
   assert(sign*rest>0);
   if(!sample){
    assert(CreosoteBend::Dot(vector(t),vector(original->normals[i+2*kVertices]))>.999f);
    assert(CreosoteBend::Dot(vector(b),vector(original->normals[i+kVertices]))>.999f);
   }
  }
 }
 for(unsigned i=0;i<kVertices;++i){
  const auto& p=state.current->vertices[i];assert(p.z<27);
  if(original->vertices[i].z<=0)assert(!memcmp(&p,&original->vertices[i],sizeof p));
  auto& n=state.current->normals[i];float length=n.x*n.x+n.y*n.y+n.z*n.z;assert(std::fabs(length-1)<.01f);
 }
 assert(!memcmp(state.current->uvCoords,original->uvCoords,kVertices*sizeof(NiPoint2)));
 assert(!memcmp(state.current->strips,original->strips,kIndices*sizeof(UInt16)));
 Release(state);assert(shape.geometryData==original&&root.refs==1&&shape.refs==1&&allocations==baseline);
 for(int failure=0;failure<5;++failure){failAllocation=failure;assert(!Bind(state,&ref,&shape));failAllocation=-1;assert(shape.geometryData==original&&allocations==baseline);}
 failCreate=0;assert(!Bind(state,&ref,&shape));failCreate=-1;assert(allocations==baseline);
 original->vertices[0].x+=1;assert(!Bind(state,&ref,&shape));original->vertices[0].x-=1;
 original->strips[0]^=1;assert(!Bind(state,&ref,&shape));original->strips[0]^=1;
 root.m_flags=NiAVObject::kNiFlag_FixedBound;assert(!Find(&ref));root.m_flags=0;
 shape.m_transformWorld.scale=0;assert(!Find(&ref));shape.m_transformWorld.scale=1;
 assert(Bind(state,&ref,&shape));auto external=Original(asset);shape.SetGeometryData(external);Release(state);assert(shape.geometryData==external);
 shape.SetGeometryData(original);assert(allocations==baseline);
 assert(Bind(state,&ref,&shape));ref.root=nullptr;Release(state);assert(shape.geometryData==original&&allocations==baseline);ref.root=&root;
 TESObjectCELL cell;cell.objectList.refs={&ref,&twin};TES::GetSingleton()->currentInterior=&cell;
 //the second bush's leaves may brush the side, but its planted base is outside the track
 twin.position.y=twinRoot.m_transformWorld.translate.y=twinShape.m_transformWorld.translate.y=90;
 PositionCar(0);Update();for(unsigned i=0;i<10;++i)Update();assert(!s_recordCount&&shape.geometryData==original);
 PositionCar(10);Update();assert(s_recordCount==1&&shape.geometryData!=original&&twinShape.geometryData==original);
 for(unsigned i=0;i<30;++i)Update();
 assert(s_states[0].amount==1);
 int settled=publications;vehicle=0;for(unsigned i=0;i<300;++i)Update();assert(publications==settled&&shape.geometryData!=original&&s_recordCount==1);
 ref.root=nullptr;Update();assert(shape.geometryData==original&&allocations==baseline&&s_recordCount==1);
 ref.root=&root;Update();assert(shape.geometryData!=original&&s_states[0].amount==1);
 //a stale candidate page cannot rebind a shrub just released beyond the active range
 PlayerCharacter::GetSingleton()->position.x=3401;s_scanOrigin=PlayerCharacter::GetSingleton()->position;s_scanWait=.25f;
 int boundBefore=attachments;Update();assert(shape.geometryData==original&&attachments==boundBefore+1&&s_recordCount==1);
 Update();assert(attachments==boundBefore+1);
 PlayerCharacter::GetSingleton()->position.x=0;s_scanWait=0;Update();assert(shape.geometryData!=original);
 //loading clears private geometry and session history; a standing reload stays standing, even on foot
 Reset();assert(shape.geometryData==original&&s_recordCount==0&&allocations==baseline);
 for(unsigned i=0;i<30;++i)Update();
 assert(shape.geometryData==original&&!s_recordCount);
 //jumping to a new location, changing vehicle, or driving another profile must not flatten a bush
 Reset();vehicle=1;PositionCar(-500);Update();PositionCar(0);Update();assert(!s_recordCount);
 fitEnabled=false;PositionCar(10);Update();assert(!s_recordCount);fitEnabled=true;
 PositionCar(20);Update();assert(!s_recordCount);PositionCar(30);Update();assert(s_recordCount==1);
 Reset();assert(shape.geometryData==original&&twinShape.geometryData==original);
 //contact at the wheel line must work for every approach, with the root lower or higher than the car's ground origin
 cell.objectList.refs={&ref};vehicle=1;
 const NiVector3 worldRoot{63691.77734375f,115203.328125f,-298.84808349609375f};
 ref.position=root.m_transformWorld.translate=shape.m_transformWorld.translate=worldRoot;
 PlayerCharacter::GetSingleton()->position=worldRoot;
 unsigned approaches=0;
 for(unsigned heading=0;heading<24;++heading)for(float side:{-73.f,0.f,73.f})
 for(float depth:{-48.f,0.f,40.f})for(float scale:{.75f,1.f,1.5f})for(float travel:{-1.f,1.f}){
  Reset();float yaw=heading*6.28318530718f/24,cosine=std::cos(yaw),sine=std::sin(yaw);
  for(int step=0;step<=140&&!s_recordCount;++step){
   float along=travel*(-350+5*step);
   NiVector3 position{worldRoot.x+scale*(along*cosine+side*sine),worldRoot.y+scale*(along*sine-side*cosine),worldRoot.z-scale*depth};
   PoseCar(yaw,.25f,-.18f,position,scale);Update();
  }
  assert(s_recordCount==1&&shape.geometryData!=original);++approaches;
 }
 //fixed world slope, all headings: bank and pitch change with the approach
 for(unsigned heading=0;heading<24;++heading){
  Reset();float yaw=heading*6.28318530718f/24,c=std::cos(yaw),s=std::sin(yaw);
  for(int step=0;step<=140&&!s_recordCount;++step){
   float along=-350+5*step,dx=along*c+70*s,dy=along*s-70*c;
   PoseCar(yaw,-std::atan(.35f*c),std::atan(-.35f*s),{worldRoot.x+dx,worldRoot.y+dy,worldRoot.z+.35f*dx});Update();
  }
  assert(s_recordCount==1);++approaches;
 }
 //foliage beside the vehicle and roots a full storey above or below remain unaffected
 for(unsigned heading=0;heading<24;++heading)for(unsigned miss=0;miss<3;++miss){
  Reset();float yaw=heading*6.28318530718f/24,c=std::cos(yaw),s=std::sin(yaw);
  for(int step=0;step<=140;++step){
   float along=-350+5*step,side=miss==0?110:0,height=miss==1?250:miss==2?-250:0;
   PoseCar(yaw,0,0,{worldRoot.x+along*c+side*s,worldRoot.y+along*s-side*c,worldRoot.z+height});Update();
  }
  assert(!s_recordCount&&shape.geometryData==original);
 }
 //each shipped wheel's outer ground contact comes from the source nif, not the fitted contact bounds
 unsigned fleetCases=0;
 for(const auto& wheel:kFleetWheels)for(unsigned heading=0;heading<24;++heading)
 for(float depth:{-48.f,0.f,40.f})for(float scale:{.75f,1.5f})for(float travel:{-1.f,1.f}){
  Reset();Drivables::OneBody::profileForm=0x54000000|wheel.profile;
  float yaw=heading*6.28318530718f/24,c=std::cos(yaw),s=std::sin(yaw);
  NiVector3 parked{worldRoot.x-scale*(wheel.x*c-wheel.y*s),worldRoot.y-scale*(wheel.x*s+wheel.y*c),worldRoot.z-scale*depth};
  PoseCar(yaw,0,0,{parked.x-3*travel*c,parked.y-3*travel*s,parked.z},scale);Update();assert(!s_recordCount);
  PoseCar(yaw,0,0,parked,scale);Update();assert(s_recordCount==1&&shape.geometryData!=original);++fleetCases;
 }
 //different profiles on the same hull prime movement again; an unsupported profile never triggers
 Reset();PositionCar(0);ref.position=root.m_transformWorld.translate=shape.m_transformWorld.translate={0,0,0};
 PlayerCharacter::GetSingleton()->position={0,0,0};
 Drivables::OneBody::profileForm=0x54000AF3;Update();
 Drivables::OneBody::profileForm=0x54000BBB;PositionCar(3);Update();assert(!s_recordCount);
 PositionCar(6);Update();assert(s_recordCount==1);
 for(UInt32 profile:{0u,0x54000AE9u,0x54000C14u}){
  Reset();Drivables::OneBody::profileForm=profile;PositionCar(0);Update();PositionCar(3);Update();assert(!s_recordCount);
 }
 //wide-truck eligibility cannot carry over to a narrow formula car
 Reset();Drivables::OneBody::profileForm=0x54000AFE;
 ref.position.y=root.m_transformWorld.translate.y=shape.m_transformWorld.translate.y=100;
 PositionCar(0);Update();PositionCar(3);Update();assert(s_recordCount==1);
 Reset();Drivables::OneBody::profileForm=0x54000BBB;PositionCar(0);Update();PositionCar(3);Update();assert(!s_recordCount);
 printf("PASS: %u fleet wheel contacts, 12 profiles, profile changes and narrow-car exclusions\n",fleetCases);
 Reset();printf("PASS: %u forward/reverse heading, slope, height and scale approaches; 72 neighbouring/vertical misses\n",approaches);
 NiReplaceObject(&shape.geometryData,nullptr);NiReplaceObject(&twinShape.geometryData,nullptr);
 assert(dataCount==0&&allocations==0&&!cellLocks&&root.refs==1&&shape.refs==1);
 puts("PASS: real baked assets, native data ownership/dirty publication, isolated twins, roots, failed binds, movement-only root contact, idle/teleport rejection, session-only unload/reload, save-load reset and heading/slope/tyre contact");
}
'''
WORK.mkdir(parents=True,exist_ok=True)
subprocess.run([sys.executable,str(ROOT/'tools/build_creosote_crush_tracks.py'),'--check'],check=True)
fleet=json.loads((ROOT/'build/creosote_crush_fleet/profiles.json').read_text())
tracked=set(re.findall(r'\{0x[0-9A-F]{6}, "(\w+)"',(ROOT/'drivables/CreosoteCrushProfiles.h').read_text()))
names=[car['vehicle'] for car in fleet]
assert len(names)==len(set(names)) and set(names)==tracked,(names,tracked)
contacts=[]
for car in fleet:
    for wheel in car['wheels']:
        low,high=wheel['minimum'],wheel['maximum']
        side=low[1] if low[1]+high[1]<0 else high[1]
        contacts.append('{0x'+car['profile']+f', {(low[0]+high[0])*.5:.7f}f, {side:.7f}f'+'}')
prefix+='struct FleetWheel {UInt32 profile;float x,y;};\nconstexpr FleetWheel kFleetWheels[]={'+','.join(contacts)+'};\n'
fixtures=[native_fixture(s) for s in ('sm','lg')]
path=WORK/'runtime.cpp';path.write_text(prefix+source+tests)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-Wall','-Wextra','-Werror','-Wno-multichar','-I',str(ROOT),str(path),'-o',str(WORK/'runtime')],check=True)
subprocess.run([str(WORK/'runtime')]+[str(ROOT/f'mod/meshes/drivables/effects/creosote_{s}.crush') for s in ('sm','lg')]+[str(p) for p in fixtures],check=True)
