"""Exercise production tree ownership, per-draw isolation, LOD and hook chaining offline."""
from pathlib import Path
import subprocess
ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/wasteland_shrub_trial'
source=(ROOT/'drivables/TreeBend.cpp').read_text()
source=source[source.index('namespace Drivables::TreeBend'):]
start=source.index('\tbool Init()');end=source.index('\tbool Ready()',start)
source=source[:start]+source[end:]
prefix=r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>
#include <cstdio>
#include "dynamics/CreosoteBend.h"
#define __thiscall
#define __fastcall
#define __stdcall
using UInt32=uintptr_t;using UInt16=uint16_t;using UInt8=uint8_t;
constexpr UInt32 kVtbl_BSTreeNode=0x10668e4;
struct BSTreeNode;
using LodFn=UInt32(*)(void*,BSTreeNode*);
struct ModelVtable {void* pad[2]{};LodFn update=nullptr;};
struct NiRefObject {void* table=nullptr;unsigned refs=1;};
struct NiVector3 {float x=0,y=0,z=0;};
struct NiMatrix33 {
 float values[9]={1,0,0,0,1,0,0,0,1};
 bool operator==(const NiMatrix33& b)const{for(unsigned i=0;i<9;++i)if(std::fabs(values[i]-b.values[i])>.00001f)return false;return true;}
};
struct NiTransform {
 NiMatrix33 rotate;NiVector3 translate;float scale=1;
 void operator=(const NiTransform& b){rotate=b.rotate;translate=b.translate;}
};
struct NiBound {NiVector3 center;float radius;NiBound(float x=0,float y=0,float z=30,float r=100):center{x,y,z},radius(r){}};
struct NiNode;
struct NiAVObject:NiRefObject {
 enum{kNiFlag_Hidden=1,kNiFlag_FixedBound=0x2000};
 NiNode* m_parent=nullptr;NiBound bound;NiBound* m_kWorldBound=&bound;unsigned m_flags=0;
 NiTransform m_transformWorld;void* m_controller=nullptr;
 void SetFixedBound(bool fixed){if(fixed)m_flags|=kNiFlag_FixedBound;else m_flags&=~kNiFlag_FixedBound;}
};
struct NiNode:NiAVObject {unsigned upward=0;void UpdateUpwardPass(){++upward;}};
struct NiGeometryData {NiBound bounds;};
struct NiGeometry:NiAVObject {
 NiGeometryData* geometryData=nullptr;void* skinInstance=nullptr;
 void UpdateWorldBound(){assert(geometryData);if(((m_flags&0x80000)&&!(m_flags&kNiFlag_FixedBound))||m_kWorldBound->radius==0)*m_kWorldBound=geometryData->bounds;}
};
struct NiTriBasedGeom:NiGeometry {};
struct BSTreeNode:NiNode {
 NiRefObject* model=nullptr;NiNode groups[3];std::vector<NiTriBasedGeom*> branch,leaf;
 bool branchVisible=false,leafVisible=false,billboardVisible=true;
 std::vector<unsigned> branchAlpha,leafAlpha;
 BSTreeNode(){table=(void*)kVtbl_BSTreeNode;}
 NiRefObject* GetModel(){return model;}
 NiNode* GetBranchNode(){return &groups[0];}NiNode* GetLeafNode(){return &groups[1];}NiNode* GetBillboardNode(){return &groups[2];}
 NiTriBasedGeom* GetBranchLevel(UInt16 i){return i<branch.size()?branch[i]:nullptr;}
 NiTriBasedGeom* GetLeafLevel(UInt16 i){return i<leaf.size()?leaf[i]:nullptr;}
 bool SetVisibilityForBranches(bool b){return branchVisible=b;}bool SetVisibilityForLeaves(bool b){return leafVisible=b;}bool SetVisibilityForBillboards(bool b){return billboardVisible=b;}
 bool SetVisibilityOnBranch(UInt16 i,UInt8 alpha){if(i>=branch.size())return false;branchAlpha.resize(branch.size());branchAlpha[i]=alpha;return true;}
 bool SetVisibilityOnLeaf(UInt16 i,UInt8 alpha){if(i>=leaf.size())return false;leafAlpha.resize(leaf.size());leafAlpha[i]=alpha;return true;}
};
template<class T>void NiReplaceObject(T** slot,T* next){if(*slot==next)return;auto old=*slot;if(next)++next->refs;*slot=next;if(old&&!--old->refs)delete old;}
template<class T>void NiReplaceObject(T** slot,std::nullptr_t){NiReplaceObject(slot,(T*)nullptr);}
using SetupFn=UInt32(*)(void*,NiGeometry*,const void*,const void*,void*,const void*,const void*,const NiTransform*,const NiBound*);
struct VertexShaderView {void* handle=nullptr;};
struct CallDetour {UInt32 address=0;UInt32 GetOverwrittenAddr(){return address;}};
template<class... T>void Log(const char*,T...){}
namespace Drivables::TreeBend {
 constexpr unsigned kWastelandShrub=0x1c487;
 void Clear();
 namespace DeviceApi {
 float last[4]{};bool fail=false,failReplacement=false;unsigned calls=0,releases=0;
 bool Upload(const float* p){std::memcpy(last,p,sizeof(last));++calls;return !fail;}
 bool Replacement(void*,bool,void*& out){out=nullptr;return !failReplacement;}
 void ReleaseShader(void*){++releases;}
 }
}
'''
tests=r'''
using namespace Drivables::TreeBend;
bool resetInOriginal=false;
unsigned originalLods=0;
UInt32 NativeLod(void*,BSTreeNode* root){++originalLods;root->billboardVisible=true;root->branchVisible=root->leafVisible=false;if(resetInOriginal)Clear();return 456;}
struct Fixture {
 NiGeometryData data;ModelVtable table;NiRefObject model;BSTreeNode root;
 Fixture(unsigned branches=2,unsigned leaves=2) {
  table.update=NativeLod;model.table=&table;root.model=&model;
  for(unsigned kind=0;kind<2;++kind)for(unsigned i=0;i<(kind?leaves:branches);++i) {
   auto shape=new NiTriBasedGeom;shape->geometryData=&data;shape->m_parent=&root.groups[kind];
   (kind?root.leaf:root.branch).push_back(shape);
  }
 }
 ~Fixture(){for(auto* shape:root.branch){assert(shape->refs==1);delete shape;}for(auto* shape:root.leaf){assert(shape->refs==1);delete shape;}assert(root.refs==1);}
};
UInt32 Setup0(void* self,NiGeometry* shape,const void* a,const void* b,void* c,const void* d,const void* e,const NiTransform* f,const NiBound* g){
 assert(self==(void*)11&&shape&&a==(void*)1&&b==(void*)2&&c==(void*)3&&d==(void*)4&&e==(void*)5&&f==&shape->m_transformWorld&&g==shape->m_kWorldBound);
 if(resetInOriginal)Clear();return 101;
}
UInt32 Setup1(void*,NiGeometry*,const void*,const void*,void*,const void*,const void*,const NiTransform*,const NiBound*){return 202;}
VertexShaderView factories[3];
template<unsigned N>void* Factory(const char* path,void* macros,const char* version,const char* name){
 assert(path==(const char*)1&&macros==(void*)2&&version==(const char*)3&&name==(const char*)4);return &factories[N];
}
int main(){
 s_installed=true;s_healthy=true;s_lod=NativeLod;s_setup[0]=Setup0;s_setup[1]=Setup1;
 Fixture a,b;
 //shared SpeedTree data must not couple two placements
 b.root.branch[0]->geometryData=a.root.branch[0]->geometryData;
 auto* p=Bind(&a.root);auto* q=Bind(&b.root);assert(p&&q&&p!=q);
 assert(a.root.refs==2&&a.root.branch[0]->refs==2);assert(Valid(p,&a.root));
 SetBend(p,.8f,{1,0,0});SetBend(q,.2f,{0,1,0});Publish();
 Upload(a.root.branch[0]);assert(DeviceApi::last[0]==.8f&&DeviceApi::last[1]==1);
 Upload(a.root.leaf[1]);assert(DeviceApi::last[0]==.8f);
 Upload(b.root.branch[0]);assert(DeviceApi::last[0]==.2f&&DeviceApi::last[2]==1);
 NiTriBasedGeom unrelated;unrelated.geometryData=&a.data;
 Upload(&unrelated);assert(DeviceApi::last[0]==0);
 assert(LodHook(&a.model,nullptr,&a.root)==456&&!a.root.billboardVisible);
 assert(a.root.branchAlpha[0]==84&&a.root.branchAlpha[1]==255);
 Fixture other;assert(LodHook(&other.model,nullptr,&other.root)==456&&other.root.billboardVisible);
 auto* shape=a.root.branch[0];
 assert(SetupHook<0>((void*)11,nullptr,shape,(void*)1,(void*)2,(void*)3,(void*)4,(void*)5,&shape->m_transformWorld,shape->m_kWorldBound)==101);
 assert(DeviceApi::last[0]==.8f);
 assert(SetupHook<1>(nullptr,nullptr,shape,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr)==202);
 resetInOriginal=true;
 SetupHook<0>((void*)11,nullptr,shape,(void*)1,(void*)2,(void*)3,(void*)4,(void*)5,&shape->m_transformWorld,shape->m_kWorldBound);
 assert(DeviceApi::last[0]==0);
 Publish();LodHook(&a.model,nullptr,&a.root);assert(a.root.billboardVisible);
 resetInOriginal=false;
 //restoring an owned bound must also work after another mod changes the data
 NiGeometryData external;external.bounds.radius=77;shape->geometryData=&external;
 assert(!Valid(p,&a.root));Release(p);assert(!(shape->m_flags&NiAVObject::kNiFlag_FixedBound)&&shape->bound.radius==77);
 assert(a.root.billboardVisible&&a.root.refs==1);Publish();Upload(b.root.leaf[0]);assert(DeviceApi::last[0]==.2f);
 //a replaced bound belongs to its new owner
 auto* second=b.root.branch[0];NiBound foreign;foreign.radius=888;second->m_kWorldBound=&foreign;
 assert(!Valid(q,&b.root));Release(q);assert(foreign.radius==888&&(second->m_flags&NiAVObject::kNiFlag_FixedBound));
 second->m_kWorldBound=&second->bound;second->SetFixedBound(false);
 //mutating an owned bound transfers ownership too
 p=Bind(&a.root);assert(p);shape->bound.radius=999;Release(p);assert(shape->bound.radius==999&&(shape->m_flags&NiAVObject::kNiFlag_FixedBound));shape->SetFixedBound(false);shape->UpdateWorldBound();
 p=Bind(&a.root);assert(p);float rest=shape->bound.radius;shape->geometryData=nullptr;
 assert(!Valid(p,&a.root));Release(p);assert(!(shape->m_flags&NiAVObject::kNiFlag_FixedBound)&&shape->bound.radius!=rest);shape->geometryData=&external;
 //detached geometry stays alive until its pending render entries are unpublished
 p=Bind(&a.root);assert(p);auto* detached=a.root.leaf.back();a.root.leaf.pop_back();--detached->refs;assert(detached->refs==1);
 Publish();assert(!Valid(p,&a.root));Release(p);
 //admission is transactional, including missing later levels and replacement transforms
 Fixture rejected;rejected.root.leaf[1]->skinInstance=(void*)1;assert(!Bind(&rejected.root));assert(rejected.root.refs==1&&rejected.root.branch[0]->m_flags==0);
 Fixture many(9,1);assert(!Bind(&many.root));assert(many.root.branch[0]->m_flags==0);
 rejected.root.leaf[1]->skinInstance=nullptr;rejected.root.leaf[1]->m_transformWorld.scale=2;assert(!Bind(&rejected.root));
 //moved roots drop stale bounds rather than retaining fixed coordinates
 p=Bind(&a.root);assert(p);shape->m_transformWorld.translate.x=20;assert(!Valid(p,&a.root));Release(p);assert(!(shape->m_flags&NiAVObject::kNiFlag_FixedBound));shape->m_transformWorld.translate.x=0;
 s_factory[0].address=(UInt32)Factory<0>;s_factory[1].address=(UInt32)Factory<1>;s_factory[2].address=(UInt32)Factory<2>;
 assert(CreateHook<0>((const char*)1,(void*)2,(const char*)3,(const char*)4)==&factories[0]);
 assert(CreateHook<1>((const char*)1,(void*)2,(const char*)3,(const char*)4)==&factories[1]);
 assert(CreateHook<2>((const char*)1,(void*)2,(const char*)3,(const char*)4)==&factories[2]);
 p=Bind(&a.root);assert(p);SetBend(p,1,{1,0,0});Publish();
 DeviceApi::failReplacement=true;CreateHook<1>((const char*)1,(void*)2,(const char*)3,(const char*)4);
 assert(!Ready());Upload(a.root.branch[0]);assert(DeviceApi::last[0]==0);Release(p);
 puts("PASS: production tree isolation, LOD, restoration, retained geometry and per-site chaining");
}
'''
WORK.mkdir(parents=True,exist_ok=True)
p=WORK/'tree_runtime.cpp';p.write_text(prefix+source+tests)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(ROOT),str(p),'-o',str(WORK/'tree_runtime')],check=True)
subprocess.run([str(WORK/'tree_runtime')],check=True)
