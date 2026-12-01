"""Run the actual corridor manager against controlled native lifecycle boundaries."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/RaceCorridor.cpp').read_text()
body=source[source.index('namespace Drivables::RaceRoad'):]
body=body.replace('*(void**)kLoaderSlot','MockLoader()')
fixture=r'''
#include "dynamics/RaceCorridor.h"
#include "drivables/RaceCorridor.h"
#include "drivables/Racing.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <limits>
#include <set>
#include <type_traits>
#include <vector>
#include <xmmintrin.h>
#define __fastcall
#define __thiscall
#define __cdecl
using UInt32=std::uintptr_t;
using UInt8=std::uint8_t;
using SInt32=std::int32_t;
constexpr unsigned kFormType_TESWorldSpace=1,kFormType_TESObjectCELL=2;
struct NiRefObject { int refs=0; };
struct NiNode:NiRefObject {};
struct NiAVObject:NiRefObject { bool hidden=false;void Show() { hidden=false; } void Hide() { hidden=true; } };
struct NiVector3 { float x=0,y=0,z=0; };
struct hkpWorld { NiVector3 vector310,vector320; };
struct bhkWorldM:NiRefObject {
 hkpWorld* refObject=nullptr;
 NiVector3 borderSize{262144.0f/7,262144.0f/7,262144.0f/7};
 NiVector3 worldTotalSize{63488.0f/7,63488.0f/7,63488.0f/7};
 NiVector3 broadPhaseSize{73728.0f/7,73728.0f/7,73728.0f/7};
 static bhkWorldM* GetSingleton();
};
namespace Drivables { constexpr float kGameUnitsPerHavok=7; }
struct hkVector4 { float x=0,y=0,z=0,w=0; };
struct hkpRigidBody { hkpWorld* pWorld=nullptr; unsigned group=0; };
struct bhkRigidBody {
 hkpRigidBody* refObject=nullptr;
 hkVector4 position;
 hkVector4* GetPosition(hkVector4* out) { assert(reinterpret_cast<std::uintptr_t>(out)%16==0);*out=position;return out; }
};
struct NiUpdateData {};
struct TempNiRefObject {
 NiRefObject* p;
 TempNiRefObject(NiRefObject* v):p(v) { if(p) ++p->refs; }
 ~TempNiRefObject() { if(p) { --p->refs; assert(p->refs>=0); } }
};
struct TESForm { unsigned typeID=0;UInt32 refID=0;bool deleted=false; };
struct TESWorldSpace;
struct CellCoord { SInt32 x=0,y=0; };
struct TESObjectCELL:TESForm {
 enum { kState_NotLoaded=0,kState_Unloading=1,kState_Loading=2,kState_Loaded=3,kState_Detaching=4,kState_Attaching=5,kState_Attached=6 };
 struct Render { NiNode* masterNode=nullptr; } render;
 CellCoord xy;
 CellCoord* exteriorCoords=&xy;
 Render* renderData=&render;
 NiNode node;
 NiAVObject land;
 unsigned loadingStage=0;
 int queuedRefCount=0,criticalQueuedRefCount=0,locks=0;
	float bodyPosition=0,referencePosition=0,boundPosition=0;
	unsigned sceneCalls=0;
 TESWorldSpace* worldSpace=nullptr;
 bool IsAttached() const { return loadingStage==kState_Attached; }
 void RefLockEnter() { ++locks; }
 void RefLockLeave() { assert(locks==1); --locks; }
};
struct GridCellArray { CellCoord worldXY;unsigned gridSize=1;TESObjectCELL* gridCells[121]={}; };
struct TESWorldSpace:TESForm { TESObjectCELL* GetCellAtPos(__m128); };
struct Actor:TESForm { NiVector3 position; TESObjectCELL* parentCell=nullptr; };
struct TES {
 GridCellArray* gridCellArray=nullptr;
 TESObjectCELL* currentInterior=nullptr;
 TESWorldSpace* currentWrldspc=nullptr;
 NiNode* objRoot=nullptr;
 unsigned exteriorBufferSize=0;
 static TES* GetSingleton();
};
struct DataHandler {};
static TES tes;
static GridCellArray grid;
static TESWorldSpace world;
static NiNode scene;
static bhkWorldM physics;
static hkpWorld havok;
static unsigned centerCalls=0;
static bool endOnCenter=false;
static NiVector3 physicsCenter;
bhkWorldM* bhkWorldM::GetSingleton() { return &physics; }
static DataHandler data;
static std::map<UInt32,TESForm*> forms;
static std::map<std::pair<int,int>,std::unique_ptr<TESObjectCELL>> cells;
static std::set<std::pair<int,int>> pending;
static std::vector<TESObjectCELL*> buffer;
static unsigned nativeBufferSize=6;
static bool finishJobs=true,delayModels=false,resetOnAttach=false;
static UInt32 thread=1;
static unsigned attaches=0,finishes=0,detaches=0,unloads=0,clearCalls[2]={},deferDepth=0,properties=0;
static bool resetOnScene=false,reenterOnScene=false;
static RaceCore::Track track;
static UInt32 GetCurrentThreadId() { return thread; }
static void Log(const char*,...) {}
static void* MockLoader() { return &pending; }
static TESForm* LookupForm(UInt32 id) { auto it=forms.find(id);return it==forms.end()?nullptr:it->second; }
TES* TES::GetSingleton() { return &tes; }
TESObjectCELL* TESWorldSpace::GetCellAtPos(__m128 v) {
 float p[4];_mm_storeu_ps(p,v);
 auto it=cells.find({(int)std::floor(p[0]/4096),(int)std::floor(p[1]/4096)});
 return it==cells.end()?nullptr:it->second.get();
}
static TESObjectCELL* NewCell(int x,int y) {
 auto& item=cells[{x,y}];if(item)return item.get();
 item=std::make_unique<TESObjectCELL>();auto* c=item.get();
 c->typeID=kFormType_TESObjectCELL;c->refID=1000+cells.size();c->worldSpace=&world;c->xy={x,y};
 forms[c->refID]=c;return c;
}
static bool Buffered(TESObjectCELL* c) { for(auto* v:buffer)if(v==c)return true;return false; }
static std::uintptr_t Engine(UInt32,void*,const std::vector<std::uintptr_t>&);
template<class T> static std::uintptr_t Pack(T x) {
 if constexpr(std::is_pointer_v<T>) return reinterpret_cast<std::uintptr_t>(x);
 else return static_cast<std::uintptr_t>(x);
}
template<class R=void,class T,class...A> static R ThisCall(UInt32 addr,T* self,A...args) {
 auto result=Engine(addr,self,{Pack(args)...});
 if constexpr(std::is_pointer_v<R>)return reinterpret_cast<R>(result);
 else if constexpr(!std::is_void_v<R>)return static_cast<R>(result);
}
template<class R> static R CdeclCall(UInt32 addr) { assert(addr==0x451010);return reinterpret_cast<R>(&physics); }
static UInt32 OriginalFor(UInt32);
struct CallDetour { UInt32 original=0;bool ReplaceCall(UInt32 site,UInt32) { original=OriginalFor(site);return true; }UInt32 GetOverwrittenAddr()const{return original;} };
static void WriteRelCall(UInt32,UInt32) {}
namespace Drivables::Racing { static bool keepBody=false;bool KeepRoadBody(bhkRigidBody*,RoadCorrection) { return keepBody; } void LogPhysics() {} }
namespace Drivables::LoadedAreaFlightFix { bool KeepFlightVelocity(bhkRigidBody*) { return false; } }
'''
cases=r'''
static unsigned loadRequests=0;
static void NativeDetach(TESObjectCELL* c,bool) { ++detaches;c->loadingStage=3; }
static void NativeAttach(TESObjectCELL* c,NiNode*) { assert(c->loadingStage==3);assert(!c->queuedRefCount);++attaches;c->loadingStage=5;if(resetOnAttach){resetOnAttach=false;Drivables::RaceRoad::End();} }
static void NativeUnload(DataHandler*,TESObjectCELL* c) { ++unloads;c->loadingStage=1;c->render.masterNode=nullptr; }
static void* NativeClear0(void* p) { ++clearCalls[0];return p; }
static void* NativeClear1(void* p) { ++clearCalls[1];return p; }
static void NativeDetachGrid(TES*,bool,void*) {}
static unsigned velocityCalls=0;
static void NativeVelocity(bhkRigidBody*,const void*) { ++velocityCalls; }
static bool NativeBuffered(TES*,TESObjectCELL* c) { return Buffered(c); }
static void NativeCellScene(TESObjectCELL* c) {
 assert(c->IsAttached() && c->render.masterNode);
 ++c->sceneCalls;
 //552840 -> UpdateTransformAndBounds -> collision UpdateWorldData -> TransChangeCallback.
 c->referencePosition=c->bodyPosition;c->boundPosition=c->bodyPosition;
}
static void NativeGridScene() {
 for(auto* c:grid.gridCells)if(c && c->IsAttached())NativeCellScene(c);
}
static UInt32 OriginalFor(UInt32 site) {
 switch(site) {
 case 0x4BA6DB:return (UInt32)NativeDetach;
 case 0x4BA98D:return (UInt32)NativeAttach;
 case 0x454FA3:return (UInt32)NativeUnload;
 case 0x453969:return (UInt32)NativeClear0;
 case 0x451325:return (UInt32)NativeClear1;
 case 0x454027:return (UInt32)NativeDetachGrid;
 case 0x6276B3:return (UInt32)NativeVelocity;
 case 0x528416:return (UInt32)NativeBuffered;
 default:assert(false);return 0;
 }
}
static void AddBuffer(TESObjectCELL* c) {
 for(auto it=buffer.begin();it!=buffer.end();++it)if(*it==c){buffer.erase(it);break;}
 //the native buffer prioritizes attached cells and reserves the grid-sized prefix.
 unsigned at=c->loadingStage>=5?0:(std::min)(grid.gridSize*grid.gridSize,(unsigned)buffer.size());
 buffer.insert(buffer.begin()+at,c);
 if(buffer.size()>nativeBufferSize) {
  auto* evicted=buffer.back();buffer.pop_back();Drivables::RaceRoad::EvictHook(&data,nullptr,evicted);
 }
}
static std::uintptr_t Engine(UInt32 addr,void* self,const std::vector<std::uintptr_t>& a) {
 auto* c=(TESObjectCELL*)self;
 switch(addr) {
 case 0x66B0D0: {
  auto** pointer=(NiRefObject**)self;auto* value=(NiRefObject*)a.at(0);
  if(*pointer!=value){if(*pointer){assert((*pointer)->refs>0);--(*pointer)->refs;}*pointer=value;if(value)++value->refs;}return (UInt32)pointer;
 }
 case 0x541AC0:c->RefLockEnter();return 0;
 case 0x541AE0:c->RefLockLeave();return 0;
 case 0x440D80:return ((TESForm*)self)->deleted;
 case 0x456FC0:assert(a.at(0)==2);return (UInt32)&c->land;
 case 0x453980:return nativeBufferSize;
 case 0x4BA490:return (UInt32)&grid.gridCells.at(0);
 case 0xC66300:++deferDepth;return 0;
 case 0xC68750: {
  assert(self==&physics && physics.refs==1);
  assert(Drivables::RaceRoad::s_busy && !Drivables::RaceRoad::Active());
  for(const auto& e:Drivables::RaceRoad::s_cells)assert(!e.used);
  ++centerCalls;physicsCenter=*(NiVector3*)a.at(0);
  havok.vector310={physicsCenter.x/7-physics.broadPhaseSize.x,physicsCenter.y/7-physics.broadPhaseSize.y,physicsCenter.z/7-physics.broadPhaseSize.z};
  havok.vector320={physicsCenter.x/7+physics.broadPhaseSize.x,physicsCenter.y/7+physics.broadPhaseSize.y,physicsCenter.z/7+physics.broadPhaseSize.z};
  if(endOnCenter){endOnCenter=false;Drivables::RaceRoad::End();}
  return 0;
 }
 case 0xC6B540:assert(deferDepth);--deferDepth;return 0;
 case 0x453490:return Buffered((TESObjectCELL*)a.at(0));
 case 0x454B90:AddBuffer((TESObjectCELL*)a.at(0));return 0;
 case 0x552BD0:NativeDetach(c,a.at(0));return 0;
 case 0x528110:
  if(finishJobs){auto jobs=pending;pending.clear();for(auto xy:jobs){auto* p=NewCell(xy.first,xy.second);p->loadingStage=3;p->render.masterNode=&p->node;AddBuffer(p);}}return 0;
 case 0x528080:return pending.count({(int)a.at(0),(int)a.at(1)});
 case 0x5283C0: {
  ++loadRequests;
  int x=(int)a.at(1),y=(int)a.at(2);auto* p=NewCell(x,y);
  if(Drivables::RaceRoad::BufferedHook(&tes,nullptr,p)){AddBuffer(p);return 0;}
  p->loadingStage=2;pending.insert({x,y});return 0;
 }
 case 0x5571A0:++loadRequests;c->queuedRefCount=delayModels?1:0;return 0;
 case 0x552970:NativeAttach(c,(NiNode*)a.at(0));return 0;
 case 0x54BCF0:assert(c->loadingStage==5);++finishes;c->loadingStage=6;return 0;
 case 0x5573E0:assert(c->IsAttached());return 0;
 case 0xA5A040:++properties;return 0;
 case 0xA59C60:return 0;
 case 0x552840: {
  assert(a.empty() && c->node.refs==1);
  NativeCellScene(c);
  if(reenterOnScene){reenterOnScene=false;Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);}
  if(resetOnScene){resetOnScene=false;Drivables::RaceRoad::End();}
  return 0;
 }
 default:std::printf("unhandled native boundary %lx\n",addr);assert(false);return 0;
 }
}
static void Tick(unsigned n=1,float distance=0) { for(unsigned i=0;i<n;++i)Drivables::RaceRoad::Update(track,distance,20,.1f); }
static void Setup() {
 Drivables::RaceRoad::End();
 pending.clear();buffer.clear();forms.clear();cells.clear();
 grid=GridCellArray();tes=TES();world=TESWorldSpace();
 physics=bhkWorldM();physics.refObject=&havok;centerCalls=0;endOnCenter=false;
 world.refID=1;world.typeID=kFormType_TESWorldSpace;forms[1]=&world;
 tes.gridCellArray=&grid;tes.currentWrldspc=&world;tes.objRoot=&scene;
 finishJobs=true;delayModels=resetOnAttach=false;attaches=finishes=detaches=unloads=properties=0;
 resetOnScene=reenterOnScene=false;
 auto* home=NewCell(0,0);home->loadingStage=6;home->render.masterNode=&home->node;grid.gridCells[0]=home;AddBuffer(home);
 assert(Drivables::RaceRoad::Begin(1,track));
 assert(centerCalls==1 && !physics.refs && !Drivables::RaceRoad::s_busy);
}
static void PhysicsCoverageChecks() {
 Setup();Tick(100);
 assert(centerCalls==1);
 for(unsigned i=0;i<track.count;++i) {
  auto p=track.points[i];auto c=RaceCorridor::CellAt(p);
  assert((c.x-1)*4096>havok.vector310.x*7 && (c.x+2)*4096<havok.vector320.x*7);
  assert((c.y-1)*4096>havok.vector310.y*7 && (c.y+2)*4096<havok.vector320.y*7);
  //native grid focus must stay below the recenter threshold throughout the race.
  assert(std::fabs(p.x-physicsCenter.x)+4096<physics.worldTotalSize.x*7);
  assert(std::fabs(p.y-physicsCenter.y)+4096<physics.worldTotalSize.y*7);
 }
 Drivables::RaceRoad::End();
 auto bad=std::make_unique<RaceCore::Track>(track);bad->points[0].x=300000;
 assert(!Drivables::RaceRoad::Begin(1,*bad) && centerCalls==1 && !Drivables::RaceRoad::Active());
 physics.refObject=nullptr;
 assert(!Drivables::RaceRoad::Begin(1,track) && centerCalls==1);
 physics.refObject=&havok;endOnCenter=true;
 assert(!Drivables::RaceRoad::Begin(1,track) && centerCalls==2);
 assert(!Drivables::RaceRoad::Active() && !Drivables::RaceRoad::s_busy && !physics.refs);
 std::puts("corridor physics checks passed: full route and cell coverage, native shift before attachment, single preparation call, oversized track rejection and reentrant teardown");
}
static TESObjectCELL* OwnedOutside() {
 for(auto& e:Drivables::RaceRoad::s_cells)if(e.used && e.owned){auto* c=Drivables::RaceRoad::Cell(e.id);if(c && c->IsAttached() && !Drivables::RaceRoad::InGrid(c))return c;}
 assert(false);return nullptr;
}
static void LoadedBoundaryChecks() {
 using namespace Drivables::RaceRoad;
 Setup();Tick(100);
 auto* outside=OwnedOutside();auto* entry=Held(outside);assert(entry);
 NiVector3 p{(outside->xy.x+.5f)*4096,(outside->xy.y+.5f)*4096,track.points[0].z};
 Actor actor;actor.refID=42;actor.position=p;actor.parentCell=outside;
 hkpRigidBody rigid{&havok,0x3E7};
 bhkRigidBody body;body.refObject=&rigid;body.position={p.x/7,p.y/7,p.z/7,0};
 auto check=[&](bool want) { assert(KeepLoadedActor(&actor)==want);assert(KeepLoadedBody(&body)==want); };
 check(true);assert(!KeepLoadedActor(nullptr) && !KeepLoadedBody(nullptr));
 //all pieces use their own live physics positions, independent of the actor root.
 actor.position.x+=9000;
 for(unsigned i=0;i<18;++i) {
  body.position.x=(p.x+i*4)/7;
  auto before=body.position;
  assert(KeepLoadedBody(&body));
  assert(body.position.x==before.x && body.position.y==before.y && body.position.z==before.z);
 }
 actor.position=p;body.position.x=p.x/7;
 assert(s_boundarySampleCount==16);
 auto beforeVelocity=velocityCalls;
 VelocityHook(&body,nullptr,&p);assert(velocityCalls==beforeVelocity);
 thread=2;check(false);VelocityHook(&body,nullptr,&p);assert(velocityCalls==beforeVelocity+1);thread=1;
 tes.currentWrldspc=nullptr;check(false);tes.currentWrldspc=&world;
 tes.currentInterior=outside;check(false);tes.currentInterior=nullptr;
 tes.objRoot=nullptr;check(false);tes.objRoot=&scene;
 tes.gridCellArray=nullptr;check(false);tes.gridCellArray=&grid;
 auto* home=grid.gridCells[0];auto gridXY=grid.worldXY;
 grid.worldXY=outside->xy;grid.gridCells[0]=outside;check(false);
 grid.worldXY=gridXY;grid.gridCells[0]=home;check(true);
 outside->deleted=true;check(false);outside->deleted=false;
 outside->loadingStage=5;check(false);outside->loadingStage=6;
 outside->renderData=nullptr;check(false);outside->renderData=&outside->render;
 outside->render.masterNode=nullptr;check(false);outside->render.masterNode=&outside->node;
 outside->worldSpace=nullptr;check(false);outside->worldSpace=&world;
 float hold=entry->hold;entry->hold=0;check(false);entry->hold=hold;
 entry->used=false;check(false);entry->used=true;
 actor.parentCell=nullptr;assert(!KeepLoadedActor(&actor));assert(KeepLoadedBody(&body));actor.parentCell=outside;
 body.refObject=nullptr;assert(!KeepLoadedBody(&body));body.refObject=&rigid;
 rigid.pWorld=nullptr;assert(!KeepLoadedBody(&body));rigid.pWorld=&havok;
 hkpWorld otherWorld;rigid.pWorld=&otherWorld;assert(!KeepLoadedBody(&body));rigid.pWorld=&havok;
 physics.refObject=nullptr;assert(!KeepLoadedBody(&body));physics.refObject=&havok;
 for(float z:{s_boundaryLow.z-1,s_boundaryHigh.z+1,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
  actor.position.z=z;body.position.z=z/7;check(false);
 }
 actor.position=p;body.position.z=p.z/7;
 actor.position.x=std::numeric_limits<float>::max();body.position.x=actor.position.x;check(false);
 actor.position=p;body.position.x=p.x/7;check(true);
 End();check(false);assert(s_boundarySamplesRead==16);
 puts("retained-cell recovery checks passed: 18 ragdoll bodies, live physics position, aligned SDK output, bounded diagnostics, native velocity chaining, grid handoff, thread/world/height/readiness/ownership rejection and teardown");
}
static void SceneChecks() {
 Setup();Tick(100);
 auto* outside=OwnedOutside();auto* home=grid.gridCells[0];
 outside->bodyPosition=7000;home->bodyPosition=80;
 //loading alone leaves moving references and culling bounds stale.
 NativeGridScene();
 assert(home->referencePosition==80 && outside->referencePosition==0 && outside->boundPosition==0);
 for(auto& kv:cells)kv.second->sceneCalls=0;
 Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);
 assert(outside->referencePosition==7000 && outside->boundPosition==7000);
 assert(home->sceneCalls==0 && outside->sceneCalls==1);
 //run at render cadence, faster than the 0.1-second road loading refresh.
 for(unsigned frame=1;frame<=1800;++frame) {
  outside->bodyPosition+=35;
  auto before=outside->sceneCalls;
  Drivables::RaceRoad::Update(track,0.0f,20.0f,1.0f/60);
  assert(outside->sceneCalls==before+1);
  assert(outside->referencePosition==outside->bodyPosition && outside->boundPosition==outside->bodyPosition);
 }
 auto before=outside->sceneCalls;
 thread=2;Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);thread=1;
 assert(outside->sceneCalls==before);
 outside->loadingStage=5;Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);outside->loadingStage=6;
 assert(outside->sceneCalls==before);
 reenterOnScene=true;Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);
 assert(outside->sceneCalls==before+1 && !Drivables::RaceRoad::s_busy);
 //handing the cell to the player grid must leave its update to the engine.
 grid.worldXY=outside->xy;grid.gridCells[0]=outside;before=outside->sceneCalls;
 Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);NativeGridScene();
 assert(outside->sceneCalls==before+1);
 Setup();Tick(100);
 for(auto& kv:cells)kv.second->sceneCalls=0;
 resetOnScene=true;Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);
 unsigned calls=0;for(auto& kv:cells){calls+=kv.second->sceneCalls;assert(kv.second->node.refs==0);}
 assert(calls==1 && !Drivables::RaceRoad::Active() && !Drivables::RaceRoad::s_busy);
 outside=cells.begin()->second.get();outside->sceneCalls=0;Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);assert(outside->sceneCalls==0);
 Setup();Tick(100);outside=OwnedOutside();before=outside->sceneCalls;
 tes.currentWrldspc=nullptr;Drivables::RaceRoad::Update(track,0.0f,20.0f,.016f);
 assert(!Drivables::RaceRoad::Active() && outside->sceneCalls==before);
 std::puts("corridor scene checks passed: native transform publication, every-frame cadence, grid handoff, thread/world guards, reentry and teardown");
}
int main(int argc,char** argv) {
 assert(Drivables::RaceRoad::InitHooks());
 assert(argc==2);FILE* race=std::fopen(argv[1],"r");assert(race);char line[512];unsigned expected=0;
 while(std::fgets(line,sizeof line,race)) {
  if(std::sscanf(line,"track %u %f %f",&expected,&track.length,&track.halfWidth)==3)continue;
  RaceCore::Point p;
  if(std::sscanf(line,"point %f %f %f",&p.x,&p.y,&p.z)==3){assert(track.count<RaceCore::kMaxPoints);track.points[track.count++]=p;}
 }
 std::fclose(race);assert(track.count==expected && expected>0);auto installedTrack=std::make_unique<RaceCore::Track>(track);PhysicsCoverageChecks();
 track.count=1024;track.length=track.count*256.0f;track.halfWidth=768;
 for(unsigned i=0;i<track.count;++i){float angle=i*RaceCore::kPi*2/track.count;float r=track.length/(RaceCore::kPi*2);track.points[i]={r*std::sin(angle),r-r*std::cos(angle),0};}
 LoadedBoundaryChecks();SceneChecks();
 Setup();finishJobs=false;Tick(10);assert(attaches==0);
 finishJobs=true;delayModels=true;Tick(60);assert(attaches==0);
 for(auto& kv:cells)kv.second->queuedRefCount=0;
 delayModels=false;Tick(100);assert(Drivables::RaceRoad::Ready());assert(attaches==finishes && properties==finishes);
 auto* outside=OwnedOutside();UInt32 id=outside->refID;
 auto before=detaches;Drivables::RaceRoad::DetachHook(outside,nullptr,true);assert(detaches==before && outside->IsAttached());
 buffer.erase(std::remove(buffer.begin(),buffer.end(),outside),buffer.end());
 before=unloads;Drivables::RaceRoad::EvictHook(&data,nullptr,outside);assert(unloads==before);
 assert(Drivables::RaceRoad::BufferedHook(&tes,nullptr,outside));
 Drivables::RaceRoad::DetachHook(grid.gridCells[0],nullptr,true);
 grid.worldXY=outside->xy;grid.gridCells[0]=outside;
 before=attaches;Drivables::RaceRoad::AttachHook(outside,nullptr,&scene);assert(attaches==before);
 Drivables::RaceRoad::End();assert(outside->IsAttached() && Buffered(outside));assert(!Drivables::RaceRoad::Active());
 assert(physics.refs==0 && deferDepth==0);
 for(auto& kv:cells)if(kv.second.get()!=outside)assert(!kv.second->IsAttached());
 Setup();Tick(100);outside=OwnedOutside();id=outside->refID;
 thread=2;before=detaches;Drivables::RaceRoad::DetachHook(outside,nullptr,true);assert(detaches==before+1);thread=1;
 Tick(100);assert(Drivables::RaceRoad::Ready());
 Drivables::RaceRoad::ClearHook<0>((void*)11);assert(clearCalls[0]==1 && clearCalls[1]==0);
 assert(!Drivables::RaceRoad::Active());
 Setup();Tick(100);Drivables::RaceRoad::DetachHook(grid.gridCells[0],nullptr,true);grid.gridCells[0]=nullptr;
 Drivables::RaceRoad::ClearHook<1>((void*)12);assert(clearCalls[0]==1 && clearCalls[1]==1);
 for(auto& kv:cells)assert(!kv.second->IsAttached());
 Setup();resetOnAttach=true;Tick(100);assert(!Drivables::RaceRoad::Active());assert(finishes==0 && physics.refs==0 && deferDepth==0);
 Setup();Tick(100);auto* home=grid.gridCells[0];
 buffer.erase(std::remove(buffer.begin(),buffer.end(),home),buffer.end());
 Drivables::RaceRoad::EvictHook(&data,nullptr,home);assert(home->IsAttached());
 Drivables::RaceRoad::End();assert(home->IsAttached() && Buffered(home));
 assert(physics.refs==0 && deferDepth==0);
 Setup();Tick(100);home=grid.gridCells[0];
 for(unsigned i=0;i<4000;++i) {
  float distance=i*140.0f;Tick(1,distance);
  assert(Drivables::RaceRoad::Active() && home->IsAttached());
  auto p=RaceCore::At(track,distance).p;
  auto* road=world.GetCellAtPos(_mm_set_ps(0,0,p.y,p.x));
  assert(road && road->IsAttached());
 }
 Drivables::RaceRoad::End();assert(home->IsAttached() && Buffered(home));
 for(auto& kv:cells)if(kv.second.get()!=home)assert(!kv.second->IsAttached());
 track=*installedTrack;
 for(unsigned opponents:{3u,7u,8u}) {
  Setup();
  Drivables::RaceRoad::Focus focus[RaceCore::kRacers];
  for(unsigned i=0;i<opponents;++i)focus[i]={track.length*i/opponents,48};
  for(unsigned tick=0;tick<150;++tick)Drivables::RaceRoad::Update(track,focus,opponents,.1f);
  assert(Drivables::RaceRoad::Ready());unsigned maxHeld=0,maxRequests=0;
  unsigned ticks=(unsigned)std::ceil(2*track.length/(48*RaceCore::kUnits*.1f));
  for(unsigned tick=0;tick<ticks;++tick) {
   for(unsigned i=0;i<opponents;++i)focus[i].distance=track.length*i/opponents+tick*48*RaceCore::kUnits*.1f;
   auto beforeRequests=loadRequests,beforeAttaches=attaches;
   Drivables::RaceRoad::Update(track,focus,opponents,.1f);
   assert(Drivables::RaceRoad::Active());
   unsigned requestCount=loadRequests-beforeRequests;
   assert(requestCount<=(opponents==8?5u:4u) && attaches-beforeAttaches<=(opponents==8?3u:2u));
   maxRequests=(std::max)(maxRequests,requestCount);
   unsigned held=0;for(auto& e:Drivables::RaceRoad::s_cells)if(e.used)++held;
   maxHeld=(std::max)(maxHeld,held);
   for(unsigned i=0;i<opponents;++i) {
    auto p=RaceCore::At(track,focus[i].distance).p;
    auto* c=world.GetCellAtPos(_mm_set_ps(0,0,p.y,p.x));
    if(!c || !c->IsAttached())std::fprintf(stderr,"missing road: field %u tick %u racer %u stage %u distance %.0f\n",opponents,tick,i,c?c->loadingStage:0,focus[i].distance);
    assert(c && c->IsAttached());
   }
  }
  std::printf("corridor field: %u opponents, two installed-track laps at 48 m/s, max retained %u/%u cells, requests %u/refresh\n",opponents,maxHeld,RaceCorridor::kMaxCells,maxRequests);
  Drivables::RaceRoad::End();assert(physics.refs==0 && deferDepth==0);
 }
 Setup();Drivables::RaceRoad::Focus invalid[RaceCore::kRacers+1];
 Drivables::RaceRoad::Update(track,invalid,RaceCore::kRacers+1,.1f);
 assert(!Drivables::RaceRoad::Active());
 std::puts("corridor native-boundary checks passed: asynchronous loads, model readiness, attachment order, eviction, grid handoff, cleanup, reentry and chaining");
}
'''
cases=cases.replace('grid.gridCells.at(0)','grid.gridCells[a.at(0)*grid.gridSize+a.at(1)]')
with TemporaryDirectory(prefix='race-corridor-') as temp:
    cpp=Path(temp)/'corridor.cpp';exe=Path(temp)/'corridor'
    cpp.write_text(fixture+body+cases)
    subprocess.run(['g++','-std=c++20','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    course=sys.argv[1] if len(sys.argv)>1 else '/mnt/d/Modding/VNV/mods/Ivanpah Raceway/config/drivables/races/ivanpah.txt'
    subprocess.run([str(exe),course],check=True)
