"""Exercise the production scene snapshot and renderer hooks without running FNV."""
from pathlib import Path
import subprocess
ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/foliage_clip_trial'
source=(ROOT/'drivables/FoliageClip.cpp').read_text()
source=source[source.index('namespace Drivables::FoliageClip'):]
a=source.index('\tbool Init()');b=source.index('\tstatic void Collect',a)
source=source[:a]+source[b:]
source=source.replace('(NiVector3*(__cdecl*)())0x4ED180','GetOrigin')
prefix=r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>
#include "dynamics/FoliageClipMask.h"
#include "dynamics/FoliageCabin.h"
#define __fastcall
#define __thiscall
#define _countof(x) (sizeof(x)/sizeof((x)[0]))
using UInt32=uintptr_t;using UInt16=uint16_t;using UInt8=uint8_t;
constexpr UInt32 kVtbl_BSTreeNode=0x10668E4;
struct NiVector3{float x=0,y=0,z=0;};
NiVector3* GetOrigin(){static NiVector3 origin;return &origin;}
struct NiBound{NiVector3 center;float radius=100;};
struct NiRefObject{void* table=nullptr;unsigned refs=1;};
struct NiGeometry;
struct NiAVObject:NiRefObject{
 bool geometry=false;unsigned m_flags=0;NiBound bound;NiBound* m_kWorldBound=&bound;
 NiGeometry* GetTriBasedGeom(){return geometry?(NiGeometry*)this:nullptr;}
};
struct NiGeometryData{};
struct NiGeometry:NiAVObject{NiGeometryData* geometryData=nullptr;void* skinInstance=nullptr;NiGeometry(){geometry=true;}};
using NiTriBasedGeom=NiGeometry;
struct NiFixedString{const char* text;static NiFixedString Intern(const char* s){return{s};}};
struct NiNode:NiAVObject{NiGeometry* shape=nullptr;NiGeometry* canopy=nullptr;NiAVObject* GetObjectByName(NiFixedString* name){return strcmp(name->text,"DrvSagebrush1")==0?canopy:shape;}};
struct BSTreeNode:NiNode{
 std::vector<NiGeometry*> branch,leaf;NiGeometry* billboard=nullptr;
 BSTreeNode(){table=(void*)kVtbl_BSTreeNode;}
 NiGeometry* GetBranchLevel(UInt16 i){return i<branch.size()?branch[i]:nullptr;}
 NiGeometry* GetLeafLevel(UInt16 i){return i<leaf.size()?leaf[i]:nullptr;}
 NiAVObject* GetBillboard(){return billboard;}
};
template<class T>void NiReplaceObject(T** slot,T* next){auto old=*slot;if(old==next)return;if(next)++next->refs;*slot=next;if(old){assert(old->refs>1);--old->refs;}}
template<class T>void NiReplaceObject(T** slot,std::nullptr_t){NiReplaceObject(slot,(T*)nullptr);}
struct NiDX9Renderer{float viewProjection[16]{};};
struct TESForm{UInt32 refID=0;virtual bool GetIsReference(){return false;}};
struct TESObjectREFR:TESForm{
 TESForm* baseForm=nullptr;NiNode* root=nullptr;NiVector3 position;bool disabled=false,deleted=false;
 bool GetIsReference()override{return true;}bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}NiNode* GetRefNiNode(){return root;}
};
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
struct RefList{
 std::vector<TESObjectREFR*> refs;
 struct Iterator{RefList* list;unsigned i=0;explicit operator bool()const{return i<list->refs.size();}void operator++(){++i;}TESObjectREFR* operator*(){return list->refs[i];}};
 Iterator Begin(){return{this};}
};
struct Coord{int x=0,y=0;};
struct TESObjectCELL{RefList objectList;Coord* exteriorCoords=nullptr;bool IsAttached(){return true;}};
struct GridCellArray{
 unsigned gridSize=0;TESObjectCELL** gridCells=nullptr;
 struct Iterator{GridCellArray* grid;unsigned i=0;explicit operator bool()const{return i<grid->gridSize*grid->gridSize;}void operator++(){++i;}TESObjectCELL* operator*(){return grid->gridCells[i];}};
 Iterator Begin(){return{this};}
};
struct TES{TESObjectCELL* currentInterior=nullptr;GridCellArray* gridCellArray=nullptr;static TES* GetSingleton(){static TES tes;return &tes;}};
unsigned cellLocks=0;
template<class T>T ThisCall(unsigned address,TESObjectCELL*){if(address==0x541AC0)++cellLocks;else{assert(address==0x541AE0&&cellLocks);--cellLocks;}}
struct PlayerCharacter{NiVector3 position;static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
struct TimeGlobal{float secondsPassed=1.f/60;static TimeGlobal* Get(){static TimeGlobal t;return &t;}};
void Log(const char*,...){}
GrassMask::Volume cars[16];unsigned carCount=0;
namespace Drivables::GrassShield{unsigned CopyFittedVolumes(const GrassMask::Profile& profile,GrassMask::Volume* out,unsigned capacity){assert(profile.low==FoliageCabin::kOldRusty.low);auto n=std::min(carCount,capacity);std::copy(cars,cars+n,out);return n;}}
namespace Drivables::FoliageClip{
 using RenderFn=void(*)(NiDX9Renderer*,NiGeometry*);using RendererView=NiDX9Renderer;
 void Reset();
 namespace DeviceApi{
 using DrawFn=bool(*)(void*);unsigned clipped=0,unclipped=0;bool fail=false;
 bool Render(const float*,const float*,const FoliageClipMask::Box&,DrawFn draw,void* context){if(fail)return false;++clipped;for(unsigned i=0;i<6;++i)if(!draw(context))break;return true;}
 void Unclipped(DrawFn draw,void* context){++unclipped;draw(context);}
 void ReadCounters(unsigned& a,unsigned& b,unsigned& c){a=b=c=0;}
 }
}
'''
tests=r'''
using namespace Drivables::FoliageClip;
unsigned calls[4]{};bool resetDuring=false,replaceDuring=false,nested=false;NiGeometry* child=nullptr;NiGeometryData replacement;
template<unsigned Site>void Original(NiDX9Renderer* renderer,NiGeometry* shape){
 ++calls[Site];assert(!cellLocks);
 if(resetDuring){resetDuring=false;Reset();}
 if(replaceDuring){replaceDuring=false;shape->geometryData=&replacement;}
 if(nested){nested=false;RenderHook<3>(renderer,nullptr,child);}
}
int main(){
 s_installed=true;s_render[0]=Original<0>;s_render[1]=Original<1>;s_render[2]=Original<2>;s_render[3]=Original<3>;
 TESForm base;base.refID=0x000EC8D3;TESObjectREFR ref,twin;ref.refID=1;twin.refID=2;ref.baseForm=twin.baseForm=&base;
 NiNode root,other;NiGeometry shape,second;NiGeometryData data;shape.geometryData=second.geometryData=&data;
 root.shape=&shape;other.shape=&second;ref.root=&root;twin.root=&other;forms[1]=&ref;forms[2]=&twin;
 other.bound.center.x=second.bound.center.x=1000;
 TESObjectCELL cell;cell.objectList.refs={&ref,&twin};TES::GetSingleton()->currentInterior=&cell;
 for(unsigned a=0;a<3;++a){cars[0].inverse[a][a]=1;cars[0].minimum[a]=cars[0].worldMinimum[a]=FoliageCabin::kOldRusty.minimum[a];cars[0].maximum[a]=cars[0].worldMaximum[a]=FoliageCabin::kOldRusty.maximum[a];}carCount=1;
 Update();assert(!cellLocks&&s_published==1&&root.refs==2&&shape.refs==2&&other.refs==1&&second.refs==1);
 NiDX9Renderer renderer;
 RenderHook<0>(&renderer,nullptr,&shape);assert(calls[0]==6&&DeviceApi::clipped==1);
 RenderHook<1>(&renderer,nullptr,&shape);assert(calls[1]==6);
 RenderHook<2>(&renderer,nullptr,&shape);assert(calls[2]==6);
 RenderHook<3>(&renderer,nullptr,&shape);assert(calls[3]==6);
 RenderHook<0>(&renderer,nullptr,&second);assert(calls[0]==7);
 assert(shape.geometryData==&data&&shape.bound.radius==100&&shape.m_flags==0);
 for(unsigned i=0;i<10;++i)Update();assert(root.refs==2&&shape.refs==2&&s_published==1);
 child=&second;nested=true;unsigned n=calls[3];RenderHook<0>(&renderer,nullptr,&shape);assert(calls[3]==n+1&&DeviceApi::unclipped==1);
 replaceDuring=true;unsigned before=calls[0];RenderHook<0>(&renderer,nullptr,&shape);assert(calls[0]==before+1);shape.geometryData=&data;
 resetDuring=true;before=calls[0];RenderHook<0>(&renderer,nullptr,&shape);assert(calls[0]==before+1&&s_published==0&&shape.refs==1&&root.refs==1);
 Update();ref.disabled=true;Update();assert(s_published==0&&shape.refs==1);ref.disabled=false;Update();
 carCount=0;Update();assert(s_published==0&&shape.refs==1&&root.refs==1);carCount=1;
 //all native tree levels are eligible; visibility and shared source data stay untouched
 BSTreeNode tree;NiGeometry branch,leaf,billboard;branch.geometryData=leaf.geometryData=billboard.geometryData=&data;
 tree.branch={&branch};tree.leaf={&leaf};tree.billboard=&billboard;tree.m_flags=19;leaf.m_flags=1;
 base.refID=kWasteland;ref.root=&tree;cell.objectList.refs={&ref};Reset();Update();
 assert(s_published==3&&tree.refs==2&&branch.refs==2&&leaf.refs==2&&billboard.refs==2);
 assert(tree.m_flags==19&&leaf.m_flags==1&&branch.geometryData==&data&&leaf.geometryData==&data);
 ref.root=nullptr;Update();assert(!s_published&&tree.refs==1&&branch.refs==1&&leaf.refs==1&&billboard.refs==1);
 Reset();assert(!cellLocks);
 puts("PASS: production snapshot, contact-only clipping, private placements, four original render targets, nested draws, cancellation, unload and scene restoration");
}
'''
WORK.mkdir(parents=True,exist_ok=True)
path=WORK/'runtime.cpp';path.write_text(prefix+source+tests)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(ROOT),str(path),'-o',str(WORK/'runtime')],check=True)
subprocess.run([str(WORK/'runtime')],check=True)
