"""Exercise production ownership, native dirty publication and reference lifecycle contracts."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/creosote_trial_20260913'
source = (ROOT/'drivables/Creosote.cpp').read_text()
source = source[source.index('namespace Drivables::Creosote'):]
prefix = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <xmmintrin.h>
#include "dynamics/GrassMask.h"
#include "dynamics/CreosoteBend.h"
using UInt32=uintptr_t;using UInt16=uint16_t;using UInt8=uint8_t;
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
 unsigned numVertices=0,numTriangles=0,pad42=0,numStrips=0,dataFlags=0,keepFlags=0,dirtyFlags=0x4000;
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
struct NiAVObject {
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
GrassMask::Volume cars[16];unsigned carCount=0;
namespace Drivables::GrassShield {unsigned CopyVolumes(GrassMask::Volume* out,unsigned capacity){unsigned count=std::min(carCount,capacity);std::copy(cars,cars+count,out);return count;}}
namespace Drivables::TreeBend {
 constexpr unsigned kWastelandShrub=0x1c487;
 struct Plant {NiNode* root;float amount=0;CreosoteBend::Vector direction;};
 unsigned active=0,published=0;bool ready=true;
 bool Ready(){return ready;}
 Plant* Bind(NiNode* root){++active;return new Plant{root,0,{}};}
 bool Valid(Plant* plant,NiNode* root){return ready&&plant&&plant->root==root;}
 float Radius(const Plant*){return 80;}
 void SetBend(Plant* plant,float amount,CreosoteBend::Vector direction){plant->amount=amount;plant->direction=direction;}
 void Release(Plant* plant){assert(active);--active;delete plant;}
 void Publish(){published=active;}
 void Clear(){published=0;}
 void ReadCounters(unsigned& draws,unsigned& lods){draws=lods=0;}
}
'''
tests=r'''
NiTriStripsData* Original(){
 auto p=Ni_Alloc<NiVector3>(3),n=Ni_Alloc<NiVector3>(9);auto uv=Ni_Alloc<NiPoint2>(3);auto colours=Ni_Alloc<NiColorAlpha>(3);auto lengths=Ni_Alloc<UInt16>(1),indices=Ni_Alloc<UInt16>(3);
 p[0]={-10,0,-2};p[1]={10,0,50};p[2]={0,10,60};
 for(unsigned i=0;i<3;++i){n[i]={0,0,1};n[i+3]={0,1,0};n[i+6]={1,0,0};indices[i]=i;uv[i]={float(i),float(i*2)};}
 lengths[0]=3;return NiTriStripsData::Create(3,p,n,colours,uv,1,1,lengths,indices,1,0x1000);
}
int main(){
 using namespace Drivables::Creosote;
 TESForm base;base.refID=kSmall;TESObjectREFR ref,twin;ref.refID=100;twin.refID=101;ref.baseForm=twin.baseForm=&base;
 NiNode root,twinRoot;NiTriStrips shape,twinShape;root.shape=&shape;twinRoot.shape=&twinShape;ref.root=&root;twin.root=&twinRoot;forms[100]=&ref;forms[101]=&twin;
 auto original=Original();shape.SetGeometryData(original);twinShape.SetGeometryData(original);
 NiVector3 rest[3];std::memcpy(rest,original->vertices,sizeof rest);int baseline=allocations;
 State state;assert(Bind(state,&ref,&shape));assert(shape.geometryData!=original&&twinShape.geometryData==original);
 auto& part=state.parts[0];
 assert(part.current->refs==2&&original->refs==2);assert(!std::memcmp(part.current->uvCoords,original->uvCoords,sizeof(NiPoint2)*3));
 state.amount=1;state.direction={1,0,0};Deform(state);
 assert((part.current->dirtyFlags&3)==3&&(part.current->dirtyFlags&0x7000)==0);
 assert(part.current->vertices[1].z<original->vertices[1].z&&part.current->vertices[1].x>original->vertices[1].x);
 assert(!std::memcmp(part.current->vertices,original->vertices,sizeof(NiVector3)));
 assert(!std::memcmp(original->vertices,rest,sizeof rest));assert(dataCount==2);
 ref.disabled=true;root.m_flags=1;Release(state,true);assert(shape.geometryData==original&&dataCount==1&&allocations==baseline);ref.disabled=false;root.m_flags=0;
 //a rebuilt root can still own our private data; restore it before dropping the saved source
 assert(Bind(state,&ref,&shape));NiNode rebuilt;rebuilt.shape=&shape;ref.root=&rebuilt;Release(state,true);assert(shape.geometryData==original&&dataCount==1);ref.root=&root;
 //another mesh owner wins; releasing our state must leave its replacement attached
 assert(Bind(state,&ref,&shape));auto external=Original();shape.SetGeometryData(external);Release(state,true);assert(shape.geometryData==external&&dataCount==2);
 shape.SetGeometryData(original);assert(dataCount==1);
 assert(Bind(state,&ref,&shape));shape.SetGeometryData(original);ref.root=nullptr;Release(state,true);assert(dataCount==1);ref.root=&root;
 //invalid source metadata fails without changing the live model or allocating arrays
 unsigned indices=0;original->stripLengths[0]=2;assert(!Valid(original,indices)&&!Bind(state,&ref,&shape));original->stripLengths[0]=3;
 original->strips[2]=3;assert(!Valid(original,indices));original->strips[2]=2;assert(allocations==baseline);
 original->numTriangles=2;assert(!Valid(original,indices));original->numTriangles=1;
 root.m_flags=NiAVObject::kNiFlag_FixedBound;assert(!Find(&ref));root.m_flags=0;
 //stationary parked coverage, gradual recovery and exact original restoration on foot
 for(unsigned a=0;a<3;++a){cars[0].inverse[a][a]=1;cars[0].minimum[a]=cars[0].worldMinimum[a]=-100;cars[0].maximum[a]=cars[0].worldMaximum[a]=100;}
 carCount=1;TESObjectCELL cell;cell.objectList.refs={&ref,&twin};TES::GetSingleton()->currentInterior=&cell;
 Reset();Update();assert(!cellLocks&&s_count==2&&shape.geometryData!=original&&twinShape.geometryData!=original);
 assert(shape.geometryData!=twinShape.geometryData);
 for(unsigned i=0;i<60;++i)Update();
 assert(s_states[0].amount>.99f);
 carCount=0;for(unsigned i=0;i<1600;++i)Update();assert(shape.geometryData==original&&twinShape.geometryData==original&&dataCount==1&&allocations==baseline);
 carCount=1;Update();assert(shape.geometryData!=original);Reset();assert(shape.geometryData==original&&twinShape.geometryData==original&&dataCount==1);
 assert(!std::memcmp(original->vertices,rest,sizeof rest));assert(publications>50);
 //sagebrush must attach both parts together, including colourless NVMIM geometry
 TESForm sageBase;sageBase.refID=kSage;ref.baseForm=&sageBase;
 NiTriStrips canopy;root.canopy=&canopy;auto canopyOriginal=Original();
 Ni_Free(canopyOriginal->vertexColors,3);canopyOriginal->vertexColors=nullptr;canopy.SetGeometryData(canopyOriginal);
 baseline=allocations;int before=attachments;
 canopyOriginal->stripLengths[0]=2;assert(!Bind(state,&ref,&shape));
 assert(attachments==before&&allocations==baseline&&shape.geometryData==original&&canopy.geometryData==canopyOriginal);
 canopyOriginal->stripLengths[0]=3;root.canopy=nullptr;assert(!Bind(state,&ref,&shape));assert(attachments==before&&allocations==baseline);root.canopy=&canopy;
 for(int failure=0;failure<11;++failure){
  failAllocation=failure;assert(!Bind(state,&ref,&shape));failAllocation=-1;
  assert(attachments==before&&allocations==baseline&&dataCount==2);
 }
 for(int failure=0;failure<2;++failure){
  failCreate=failure;assert(!Bind(state,&ref,&shape));failCreate=-1;
  assert(attachments==before&&allocations==baseline&&dataCount==2);
 }
 assert(Bind(state,&ref,&shape));state.amount=1;state.direction={0,1,0};Deform(state);
 assert(state.parts[0].current!=state.parts[1].current&&!state.parts[1].current->vertexColors);
 assert(!std::memcmp(state.parts[0].current->vertices,state.parts[1].current->vertices,sizeof(NiVector3)*3));
 assert(!std::memcmp(original->vertices,rest,sizeof rest)&&!std::memcmp(canopyOriginal->vertices,rest,sizeof rest));
 Release(state,true);assert(allocations==baseline&&dataCount==2);
 //losing either part restores the other without replacing another owner's geometry
 assert(Bind(state,&ref,&shape));external=Original();canopy.SetGeometryData(external);Release(state,true);
 assert(shape.geometryData==original&&canopy.geometryData==external&&dataCount==2);
 canopyOriginal=external;
 assert(Bind(state,&ref,&shape));shape.SetGeometryData(original);root.shape=nullptr;Release(state,true);
 assert(canopy.geometryData==canopyOriginal&&dataCount==2);root.shape=&shape;
 //both parts share one state and recover together through the production update loop
 cell.objectList.refs={&ref};Reset();Update();
 assert(shape.geometryData!=original&&canopy.geometryData!=canopyOriginal);
 for(unsigned i=0;i<60;++i)Update();
 assert(!std::memcmp(shape.geometryData->vertices,canopy.geometryData->vertices,sizeof(NiVector3)*3));
 canopy.m_flags=NiAVObject::kNiFlag_Hidden;Update();
 assert(shape.geometryData==original&&canopy.geometryData==canopyOriginal);canopy.m_flags=0;
 Update();carCount=0;for(unsigned i=0;i<1600;++i)Update();
 assert(shape.geometryData==original&&canopy.geometryData==canopyOriginal&&dataCount==2);
 NiReplaceObject(&canopy.geometryData,nullptr);
 NiReplaceObject(&shape.geometryData,nullptr);NiReplaceObject(&twinShape.geometryData,nullptr);assert(dataCount==0&&allocations==0);
 //TREE contact uses the root and shader state without searching for prepared NIF parts
 TESForm treeBase;treeBase.refID=Drivables::TreeBend::kWastelandShrub;ref.baseForm=&treeBase;
 root.shape=nullptr;root.canopy=nullptr;root.prepared=false;carCount=1;Reset();Update();
 assert(Drivables::TreeBend::active==1&&Drivables::TreeBend::published==1);
 for(unsigned i=0;i<60;++i)Update();
 assert(s_states[0].tree&&s_states[0].tree->amount>.99f&&dataCount==0);
 carCount=0;for(unsigned i=0;i<30;++i)Update();assert(s_states[0].tree->amount>.99f);
 for(unsigned i=0;i<1600;++i)Update();
 assert(Drivables::TreeBend::active==0&&Drivables::TreeBend::published==0);
 carCount=1;Update();assert(Drivables::TreeBend::active==1);Reset();assert(Drivables::TreeBend::active==0);
 Update();ref.disabled=true;Update();assert(Drivables::TreeBend::active==0);ref.disabled=false;
 Drivables::TreeBend::ready=false;Update();assert(Drivables::TreeBend::active==0);
 puts("PASS: native-array ownership, private twins, mutable dirty publication, planted roots, restoration, unload, malformed strips, parked pressure, recovery, two-part sagebrush, atomic binding and allocation failures");
}
'''
WORK.mkdir(parents=True,exist_ok=True)
path=WORK/'runtime.cpp';path.write_text(prefix+source+tests)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-Wall','-Wextra','-Werror','-I',str(ROOT),str(path),'-o',str(WORK/'runtime')],check=True)
subprocess.run([str(WORK/'runtime')],check=True)
