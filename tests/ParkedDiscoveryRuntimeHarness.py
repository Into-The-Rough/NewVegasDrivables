"""Replay the whole parked owner, root primitive and actual core integration fragments."""
from pathlib import Path
import argparse, os, subprocess, tempfile
ROOT=Path(__file__).resolve().parents[1]
BASE='afa85250'
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');p.add_argument('--core',type=Path,default=ROOT/'Drivables.cpp');a=p.parse_args()
old=subprocess.check_output(['git','show',BASE+':Drivables.cpp'],cwd=ROOT,text=True)
parked=subprocess.check_output(['git','show',BASE+':drivables/ParkedVehicles.cpp'],cwd=ROOT,text=True)
core=a.core.read_text()
assert 'namespace ParkedDiscoveryAccess' in core,'use actual integrated core or explicit --core preview'
def block(s,m):
 x=s.index(m)
 while ';' in s[x:s.index('{',x)]:x=s.index(m,x+len(m))
 y=s.index('{',x)+1;d=1
 while d:d+=(s[y]=='{')-(s[y]=='}');y+=1
 return s[x:y]
def strip(s):return '\n'.join(l for l in s.splitlines() if not l.startswith(('#include','#pragma once')))
def between(s,x,y):
 start=s.index(x);return s[start:s.index(y,start)]
sdk=(ROOT/'nvse/GameObjects.h').read_text()
root_owner=(ROOT/'drivables/VehicleRootPose.cpp').read_text()
owner=(ROOT/'drivables/ParkedDiscovery.cpp').read_text()
assert 'CoreState' not in owner+root_owner and 's_cur' not in owner+root_owner
assert 'NiNode* node = veh->GetRefNiNode();' in root_owner
assert 'TES* tes = TES::GetSingleton();' in owner
fixture=r'''
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include <xmmintrin.h>
#include <type_traits>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
#define __cdecl
#define __thiscall
#define __fastcall
#endif
#include "drivables/Config.h"
#include "drivables/ParkedDiscovery.h"
#include "drivables/ParkedDiscoveryAccess.h"
#include "drivables/VehicleRootPose.h"
#include <cassert>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <map>
#include <set>
#include <vector>
#include <type_traits>
#include <limits>
static std::vector<std::uint32_t> events;
void Word(std::uint32_t x){events.push_back(x);}
void Float(float f){std::uint32_t x;memcpy(&x,&f,4);Word(x);}
void Event(unsigned tag,UInt32 id=0){Word(tag);Word(static_cast<std::uint32_t>(id));}
struct NiVector3 {float x,y,z;NiVector3(){}NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiMatrix33{float cr[3][3];};
struct NiTransform{NiMatrix33 rotate;NiVector3 translate;float scale;};
struct NiNode{UInt8 pad[0x34]{};NiTransform m_transformLocal{NiMatrix33{},NiVector3(0,0,0),0};};
static_assert(offsetof(NiNode,m_transformLocal)==0x34);
constexpr UInt8 kFormType_TESObjectCONT=21,kFormType_TESObjectREFR=58,kFormType_Creature=60;
struct TESObjectCELL;
struct TESForm {
 std::uint32_t vtable=0;UInt8 typeID=0,pad05[3]{};UInt32 flags=0,refID=0;UInt8 pad10[8]{};
 bool GetIsReference();bool IsActor();
};
struct TESObjectREFR:TESForm {
 struct RenderState{UInt8 pad[0x14]{};NiNode*rootNode=nullptr;};
 UInt8 child[8]{};TESForm*baseForm=nullptr;NiVector3 rotation{0,0,0},position{0,0,0};float scale=1;
 TESObjectCELL*parentCell=nullptr;UInt8 extra[32]{};RenderState*renderState=nullptr;
 __forceinline NiNode *GetRefNiNode() const {return renderState ? renderState->rootNode : nullptr;}
};
struct Actor:TESObjectREFR {
 UInt8 pad68[0xA0]{};UInt32 lifeState=0;
 bool GetDead() const {return (lifeState == 1) || (lifeState == 2);}
};
#ifdef _MSC_VER
static_assert(offsetof(TESObjectREFR,renderState)==0x64);
static_assert(offsetof(TESObjectREFR::RenderState,rootNode)==0x14);
static_assert(offsetof(TESObjectREFR,position)==0x30);
static_assert(offsetof(Actor,lifeState)==0x108);
#endif
struct PlayerCharacter:Actor{static PlayerCharacter*GetSingleton();};
struct RefList {
 std::vector<TESObjectREFR*> refs;UInt32 id=0;
 struct Iterator {RefList*list;size_t index;explicit operator bool()const{return index<list->refs.size();}void operator++(){Event(3,list->id);++index;}TESObjectREFR*Get(){Event(2,list->id);return list->refs[index];}};
 Iterator Begin(){Event(1,id);return {this,0};}
};
struct TESObjectCELL{UInt32 id=0;bool interior=false;RefList objectList;bool IsInterior()const{return interior;}void RefLockEnter(){}void RefLockLeave(){}};
struct GridCellArray{UInt32 gridSize=0;TESObjectCELL**gridCells=nullptr;};
struct TES{UInt8 pad[8]{};GridCellArray*gridCellArray=nullptr;static TES*GetSingleton();};
static_assert(offsetof(TES,gridCellArray)==8);
static TES*tesPointer=nullptr;
static const std::uintptr_t kAddr_TESPtr=reinterpret_cast<std::uintptr_t>(&tesPointer);
static Actor refs[64];static TESForm bases[64];static NiNode nodes[65];
static TESObjectREFR::RenderState render[64];static PlayerCharacter player;static PlayerCharacter*playerPointer;
static TESObjectCELL cells[34];static TESObjectCELL*gridCells[36];static GridCellArray grid;static TES tes;
static bool referenceType[64],actorType[64],registered[64],profileFound[64],hull[64],frozen[64],job[64],hood[64];
static unsigned scenario=0;static bool candidate=false;
bool TESForm::GetIsReference(){Event(4,refID);return refID<64&&referenceType[refID];}
bool TESForm::IsActor(){Event(5,refID);return refID<64&&actorType[refID];}
PlayerCharacter*PlayerCharacter::GetSingleton(){Event(6);return playerPointer;}
TES*TES::GetSingleton(){return tesPointer;}
static unsigned MatrixID(void*p){for(unsigned i=0;i<65;++i)if(p==&nodes[i].m_transformLocal.rotate)return i;assert(false);return 0;}
#ifdef _MSC_VER
void __fastcall NativeRotate(void*p,void*,float yaw)
#else
void NativeRotate(void*p,float yaw)
#endif
{Event(7,MatrixID(p));Float(yaw);auto*m=static_cast<NiMatrix33*>(p);for(unsigned i=0;i<9;++i)m->cr[i/3][i%3]=yaw+float(i)*.125f;}
#ifdef _MSC_VER
void __fastcall NativeTranslate(NiNode*node,void*,const NiVector3*p)
#else
void NativeTranslate(NiNode*node,const NiVector3*p)
#endif
{Event(8,static_cast<UInt32>(node-nodes));Float(p->x);Float(p->y);Float(p->z);node->m_transformLocal.translate=*p;}
static const std::uintptr_t kAddr_MakeZRotation=reinterpret_cast<std::uintptr_t>(NativeRotate);
static const std::uintptr_t kAddr_NiNodeSetLocalTranslate=reinterpret_cast<std::uintptr_t>(NativeTranslate);
namespace Drivables {
Config s_cfgGlobal,profiles[64];
std::map<UInt32,UInt8>s_tyreStateMap;
struct Bank{bool driving=false;UInt32 vehRefID=0;}s_playerSession,s_aiSessions[8];
constexpr UInt32 kMaxAiSessions=8;UInt32 s_liveVehicles[16]{};std::map<UInt32,int>s_parkedMotion;
TESForm*LookupForm(UInt32 id){Event(9,id);return id>0&&id<64&&scenario%13!=id%13?&refs[id]:nullptr;}
bool AnySessionDriving(UInt32 id){Event(10,id);if(s_playerSession.driving&&s_playerSession.vehRefID==id)return true;for(const auto&b:s_aiSessions)if(b.driving&&b.vehRefID==id)return true;return false;}
bool IsRegisteredVehicleActor(TESObjectREFR*v){Event(11,v->refID);return v->baseForm&&registered[v->refID];}
Config*ProfileForForm(UInt32 id){Event(12,id);return id>=100&&id<164&&profileFound[id-100]?&profiles[id-100]:nullptr;}
Config*ProfileForVehicle(TESObjectREFR*v){Event(13,v->refID);return v->baseForm?ProfileForForm(v->baseForm->refID):nullptr;}
namespace OneBody {
 bool IsHull(UInt32 id){Event(14,id);return hull[id];}
 bool EnsureHull(TESObjectREFR*v){Event(15,v->refID);hull[v->refID]=true;return true;}
 UInt32 CopyHullRefsAfter(UInt32 after,UInt32*out,UInt32 capacity){Event(16,after);Word(capacity);UInt32 n=0;for(UInt32 id=1;id<64&&n<capacity;++id)if(id>after&&hull[id])out[n++]=id;return n;}
 UInt32 HullCount(){Event(17);return 3;}bool GetHullRecord(UInt32 i,UInt32&id,UInt32&profile,float&hp){Event(18,i);id=i+20;profile=100;hp=40;return true;}
}
namespace DamageVisuals {void StopSmoke(TESObjectREFR*v){Event(19,v->refID);}void ForgetSmoke(UInt32 id){Event(20,id);}}
namespace VehicleFlames {void Forget(UInt32 id){Event(21,id);}}
void ConvertOneBodySeed(Actor*v){Event(22,v->refID);}
float VehicleHealthFraction(TESObjectREFR*v){Event(23,v->refID);return float(v->refID)*.01f;}
void UpdateVehicleDamageSmoke(TESObjectREFR*v,const Config&c,float health){Event(24,v->refID);Word(c.damageFx);Float(health);}
UInt8 VehicleGlassState(UInt32 id){Event(25,id);return static_cast<UInt8>(id%8);}void ApplyGlassState(TESObjectREFR*v,UInt8 mask){Event(26,v->refID);Word(mask);}
UInt8 LampMaskFor(UInt32 id){Event(27,id);return static_cast<UInt8>(id%4);}void ApplyLampState(TESObjectREFR*v,UInt8 mask){Event(28,v->refID);Word(mask);}
bool HoodDamageEnabled(TESObjectREFR*v){Event(29,v->refID);return hood[v->refID];}UInt8 VehicleHoodState(UInt32 id){Event(30,id);return static_cast<UInt8>(id%3);}
void ApplyHoodPose(TESObjectREFR*v,UInt8 mask,float angle){Event(31,v->refID);Word(mask);Float(angle);}void ApplyDoorDamageState(TESObjectREFR*v){Event(32,v->refID);}
namespace Bumpers{void Apply(TESObjectREFR*v){Event(33,v->refID);}}
namespace Boots{void Apply(TESObjectREFR*v){Event(34,v->refID);}}
namespace RearLights{void Apply(TESObjectREFR*v){Event(35,v->refID);}}
namespace BucketLoader{void Track(TESObjectREFR*){}}
void ParkVehicle(Actor*v){Event(36,v->refID);}bool ParkedHold(Actor*v){Event(37,v->refID);return true;}
bool DeflateJobActive(UInt32 id){Event(38,id);return job[id];}
void ApplyParkedFlats(TESObjectREFR*v,UInt8 mask,UInt8 previous){Event(39,v->refID);Word(mask);Word(previous);}
bool ParkedConform(Actor*v){Event(40,v->refID);return true;}
bool ParkedFrozenContains(UInt32 id){Event(41,id);return frozen[id];}
UInt8*GetVehicleNode(TESObjectREFR*v){Event(42,v->refID);return v->refID==58?reinterpret_cast<UInt8*>(&nodes[64]):reinterpret_cast<UInt8*>(v->GetRefNiNode());}
void UpdateSceneObject(UInt8*node){Event(43,static_cast<UInt32>(reinterpret_cast<NiNode*>(node)-nodes));}
namespace Boarding{void Present(){Event(44);}}
namespace SeatNodeEpoch{inline void Begin(){}}
void LateUpdateCompanionRide(){Event(45);}void ApplyCompanionPassengerVisual(){Event(46);}void ApplyAiDriverVisuals(){Event(47);}void TraceCameraHandoff(const char*text){Event(48,text[8]=='s'?1:2);}
using StartThreadsFn=int(__thiscall*)(void*);using RunTasksFn=float*(__thiscall*)(float*);
#ifdef _MSC_VER
int __fastcall OriginalStart(void*manager,void*){assert(manager==&nodes[0]);Event(49);return 123;}
float*__fastcall OriginalRun(float*manager,void*){assert(manager==&nodes[0].m_transformLocal.scale);Event(50);return manager;}
#else
int OriginalStart(void*manager){assert(manager==&nodes[0]);Event(49);return 123;}
float*OriginalRun(float*manager){assert(manager==&nodes[0].m_transformLocal.scale);Event(50);return manager;}
#endif
static StartThreadsFn s_originalStartThreads=reinterpret_cast<StartThreadsFn>(OriginalStart);
static RunTasksFn s_originalRunTasks=reinterpret_cast<RunTasksFn>(OriginalRun);
}
'''.replace('__forceinline','inline')
node_getter=block(sdk,'__forceinline NiNode *GetRefNiNode() const').replace('__forceinline','inline')
assert node_getter in fixture
assert block(sdk,'bool GetDead() const') in fixture
for name in ['ParkedDiscovery.h','ParkedDiscoveryAccess.h','VehicleRootPose.h']:
 fixture=fixture.replace('#include "drivables/'+name+'"',strip((ROOT/'drivables'/name).read_text()))
fixture+=strip(root_owner)+'\n'+strip(owner)+'\nnamespace Drivables {\n'+block(core,'namespace ParkedDiscoveryAccess')+'\nnamespace Frozen {\n'
fixture+=block(old,'struct SeenVehicle')+';\nconstexpr int kSeenSlots=32;SeenVehicle s_seenVehicles[32];UInt32 s_seenScanIdx=0;float s_parkedClaimWindow=0,s_parkedClaimTimer=0;\n'
for marker in ['void NoteSeenVehicle(', 'static void MarkVehicleFlatsDirty(']:fixture+=block(old,marker)+'\n'
#the cell lists are read under their lock and acted on after, the frozen scan takes the same order
frozen_scan=block(parked,'void ParkedClaimLoadedCells(')
inline_loop='''		for (UInt32 ci = 0; ci < cellCount; ci++) {
			for (auto it = cells[ci]->objectList.Begin(); (bool)it; ++it) {
				TESObjectREFR* r = it.Get();
				if (!r || !r->baseForm || (r->flags & 0x20)) continue;
				if (r->baseForm->typeID == kFormType_TESObjectCONT) {
					OneBody::EnsureHull(r);
					continue;
				}
				if (!IsRegisteredVehicleActor(r)) continue;
				Actor* veh = (Actor*)r;
				if (veh->GetDead() || AnySessionDriving(veh->refID)) continue;
				NoteSeenVehicle(veh->refID);
				UInt8* root = GetVehicleNode(veh);
				if (root) ParkVehicle(veh);	//no root yet, the sweep returns for it
			}
		}'''
locked_loop='''		std::vector<UInt32> found;
		for (UInt32 ci = 0; ci < cellCount; ci++) {
			cells[ci]->RefLockEnter();
			for (auto it = cells[ci]->objectList.Begin(); (bool)it; ++it) {
				TESObjectREFR* r = it.Get();
				if (!r || !r->baseForm || (r->flags & 0x20)) continue;
				if (r->baseForm->typeID == kFormType_TESObjectCONT || IsRegisteredVehicleActor(r)) found.push_back(r->refID);
			}
			cells[ci]->RefLockLeave();
		}
		for (UInt32 id : found) {
			TESForm* form = LookupForm(id);
			TESObjectREFR* r = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			if (!r || !r->baseForm || (r->flags & 0x20)) continue;
			if (r->baseForm->typeID == kFormType_TESObjectCONT) {
				OneBody::EnsureHull(r);
				continue;
			}
			if (!IsRegisteredVehicleActor(r)) continue;
			Actor* veh = (Actor*)r;
			if (veh->GetDead() || AnySessionDriving(veh->refID)) continue;
			NoteSeenVehicle(veh->refID);
			UInt8* root = GetVehicleNode(veh);
			if (root) ParkVehicle(veh);
		}'''
assert frozen_scan.count(inline_loop)==1,'frozen scan loop moved'
fixture+=frozen_scan.replace(inline_loop,locked_loop)+'\n'
for marker in ['static void ParkedClaimTick(', 'static void ParkedHoldAll(', 'static void ScanSeenVehicles(', 'static UInt8* StageVehicleNode(', 'static UInt8* StageVehicleNodeFromReference(', 'void SyncVehicleNode(Actor* veh, float yaw)', 'static void StageParkedVehicleRoots(']:fixture+=block(old,marker)+'\n'
# The 64-bit host adapter names the already-proven SDK fields. Win32 executes the original raw loads.
if not a.native:
 fixture=fixture.replace('UInt8* rs = *(UInt8**)((UInt8*)veh + 0x64);\n\t\tUInt8* node = rs ? *(UInt8**)(rs + 0x14) : nullptr;','UInt8* node = (UInt8*)veh->GetRefNiNode();')
for which,source in [('Frozen',old),('Integrated',core)]:
 if which=='Integrated':fixture+='}\nnamespace Integrated {\n'
 for marker in ['static int __fastcall ParkedStartThreadsHook(', 'static float* __fastcall ParkedRunTasksHook(']:fixture+=block(source,marker)+'\n'
 fixture+='template<class Visitor>\n'+block(source,'static void VisitKnownVehicleIDs(')+'\n'
 fixture+=block(source,'void VisitObstacles(')+'\n'
 fixture+='void Update(float dt){\n'+between(source,'for (int i = 0; i < 16; i++) NoteSeenVehicle(s_liveVehicles[i]);','\t\tDamageVisuals::UpdatePendingFlames();')+'}\n'
 reset=between(source,'//refIDs survive the reset','\t\tProjectileImpactHooks::ResetImpactLogs();')
 fixture+='void ResetApplied(){\n'+reset+'}\n'
 post=between(source,'//claim every parked vehicle before the first frame renders','\t\tVehicleImpact::Teardown();')
 fixture+='void AfterLoad(){\n'+post+'}\n'
 if which=='Frozen':
  fixture+='void Forget(UInt32 refID){\n'+between(old,'for (int i = 0; i < kSeenSlots; i++)\n\t\t\tif (s_seenVehicles[i].refID == refID)','\t\tfor (int i = 0; i < 16; i++)')+'}\n'
fixture+='}\n}\n'
fixture+=r'''
namespace Drivables {
void Prepare(unsigned test,bool own){
 candidate=own;scenario=test;events.clear();s_cfgGlobal=Config();s_cfgGlobal.glassShatter=test%2;s_cfgGlobal.doorDamage=(test/2)%2;
 s_playerSession={test%3==0,5};for(unsigned i=0;i<8;++i)s_aiSessions[i]={test%5==i,UInt32(i+8)};
 for(unsigned i=0;i<16;++i)s_liveVehicles[i]=(test+i)%7==0?0:UInt32((i*3+test)%63+1);
 s_parkedMotion={{3,1},{9,2},{47,3}};s_tyreStateMap.clear();
 for(unsigned i=0;i<65;++i){nodes[i]=NiNode();nodes[i].m_transformLocal.scale=1;}
 for(unsigned i=0;i<64;++i){
  refs[i]=Actor();bases[i]=TESForm();bases[i].refID=100+i;bases[i].typeID=(test+i)%9==0?kFormType_TESObjectCONT:0;
  refs[i].refID=i;refs[i].baseForm=&bases[i];refs[i].parentCell=(test+i)%11?&cells[i%34]:nullptr;
  refs[i].position={float(i)*2,float(i)*3,float(i)*4};refs[i].rotation={0,0,float(i)*.05f};refs[i].lifeState=(test+i)%9==0?1:0;
  refs[i].flags=(test+i)%13==0?0x20:0;render[i].rootNode=(test+i)%7?&nodes[i]:nullptr;refs[i].renderState=(test+i)%17?&render[i]:nullptr;
  referenceType[i]=(test+i)%7!=0;actorType[i]=(test+i)%3!=0;registered[i]=(test+i)%5!=0;profileFound[i]=(test+i)%8!=0;
  hull[i]=(test+i)%4==0;frozen[i]=(test+i)%3==0;job[i]=(test+i)%6==0;hood[i]=(test+i)%2==0;
  profiles[i]=Config();profiles[i].oneBody=(test+i)%5==0;profiles[i].creatureAnims=(test+i)%3==0;profiles[i].damageFx=(test+i)%2;
  if((test+i)%3)s_tyreStateMap[i]=static_cast<UInt8>((i+test)%64);
 }
 for(unsigned i=0;i<34;++i){cells[i].id=i;cells[i].interior=i==0&&test%4==0;cells[i].objectList.id=i;cells[i].objectList.refs={&refs[(i*2+test)%63+1],nullptr,&refs[(i*3+test)%63+1]};}
 for(unsigned i=0;i<36;++i)gridCells[i]=i%9==0?nullptr:&cells[i%34];
 grid.gridSize=test%2?6:3;grid.gridCells=test%19==0?nullptr:gridCells;tes.gridCellArray=test%23==0?nullptr:&grid;tesPointer=test%29==0?nullptr:&tes;
 playerPointer=test%31==0?nullptr:&player;player.parentCell=test%37==0?nullptr:&cells[0];
 UInt32 cursor=test%7==0?~UInt32(0):UInt32(test*17);
 if(own){for(auto&v:ParkedDiscovery::s_seenVehicles)v={};ParkedDiscovery::s_seenScanIdx=cursor;ParkedDiscovery::s_parkedClaimWindow=test%5?0:.04f;ParkedDiscovery::s_parkedClaimTimer=test%3?.025f:0;}
 else{for(auto&v:Frozen::s_seenVehicles)v={};Frozen::s_seenScanIdx=cursor;Frozen::s_parkedClaimWindow=test%5?0:.04f;Frozen::s_parkedClaimTimer=test%3?.025f:0;}
 for(unsigned i=0;i<32;++i){UInt32 id=(i+test)%6?UInt32((i+test)%63+1):0;UInt8 applied=i%4==0?0xFF:i%4==1?0xFE:UInt8(i);
  if(own)ParkedDiscovery::s_seenVehicles[i]={id,applied};else Frozen::s_seenVehicles[i]={id,applied};}
}
void Snapshot(){
 if(candidate){Word(static_cast<std::uint32_t>(ParkedDiscovery::s_seenScanIdx));Float(ParkedDiscovery::s_parkedClaimWindow);Float(ParkedDiscovery::s_parkedClaimTimer);for(auto&v:ParkedDiscovery::s_seenVehicles){Word(static_cast<std::uint32_t>(v.refID));Word(v.applied);}}
 else{Word(static_cast<std::uint32_t>(Frozen::s_seenScanIdx));Float(Frozen::s_parkedClaimWindow);Float(Frozen::s_parkedClaimTimer);for(auto&v:Frozen::s_seenVehicles){Word(static_cast<std::uint32_t>(v.refID));Word(v.applied);}}
 Word(static_cast<std::uint32_t>(s_tyreStateMap.size()));for(auto&v:s_tyreStateMap){Word(static_cast<std::uint32_t>(v.first));Word(v.second);}
 for(auto&n:nodes){for(auto&row:n.m_transformLocal.rotate.cr)for(float f:row)Float(f);Float(n.m_transformLocal.translate.x);Float(n.m_transformLocal.translate.y);Float(n.m_transformLocal.translate.z);}
}
void Note(UInt32 id){if(candidate)NoteSeenVehicle(id);else Frozen::NoteSeenVehicle(id);}
void Dirty(UInt32 id){if(candidate)ParkedDiscovery::MarkFlatsDirty(id);else Frozen::MarkVehicleFlatsDirty(id);}
void Forget(UInt32 id){if(candidate)ParkedDiscovery::Forget(id);else Frozen::Forget(id);}
void Visit(void(*fn)(UInt32,void*),void*c){if(candidate)ParkedDiscovery::Visit(fn,c);else for(auto&v:Frozen::s_seenVehicles)fn(v.refID,c);}
void Observe(UInt32 id,void*){Event(51,id);}
void Run(unsigned test,bool own){
 Prepare(test,own);Note(0);Note(test%64);Dirty(test%64);Dirty(0);Forget((test+3)%64);
 for(unsigned frame=0;frame<6;++frame){float dt=frame==0&&test%11==0?-.05f:frame==1&&test%13==0?6.f:frame==2&&test%7==0?0.f:.02f;
  if(frame==2){if(own)Integrated::AfterLoad();else Frozen::AfterLoad();}
  if(own)Integrated::Update(dt);else Frozen::Update(dt);
  int result=own?Integrated::ParkedStartThreadsHook(&nodes[0],nullptr):Frozen::ParkedStartThreadsHook(&nodes[0],nullptr);assert(result==123);
  auto result2=own?Integrated::ParkedRunTasksHook(&nodes[0].m_transformLocal.scale,nullptr):Frozen::ParkedRunTasksHook(&nodes[0].m_transformLocal.scale,nullptr);assert(result2==&nodes[0].m_transformLocal.scale);
  if(frame==3){if(own)Integrated::ResetApplied();else Frozen::ResetApplied();}
  Snapshot();
 }
 auto visit=[](UInt32 id){Observe(id,nullptr);};
 if(own){Integrated::VisitKnownVehicleIDs(visit);Integrated::VisitObstacles(Observe,nullptr);SyncVehicleNode(&refs[58],.75f);}
 else{Frozen::VisitKnownVehicleIDs(visit);Frozen::VisitObstacles(Observe,nullptr);Frozen::SyncVehicleNode(&refs[58],.75f);}
 Snapshot();
}
void ScanMasks(unsigned test,bool own){
 Prepare(test,own);scenario=0;const UInt32 id=1;refs[id].parentCell=&cells[0];refs[id].baseForm=&bases[id];refs[id].lifeState=0;
 actorType[id]=(test/512)%2;referenceType[id]=registered[id]=profileFound[id]=true;hull[id]=!actorType[id];profiles[id].oneBody=0;
 s_playerSession={};for(auto&b:s_aiSessions)b={};UInt8 mask=UInt8(test%64),applied=(test/64)%4==0?0xFF:(test/64)%4==1?0xFE:(test/64)%4==2?mask:UInt8(mask^1);
 s_tyreStateMap[id]=mask;job[id]=(test/256)%2;
 if(own){ParkedDiscovery::s_seenScanIdx=0;ParkedDiscovery::s_seenVehicles[1]={id,applied};ParkedDiscovery::ScanOne();assert(ParkedDiscovery::s_seenVehicles[1].applied==(job[id]?applied:mask));}
 else{Frozen::s_seenScanIdx=0;Frozen::s_seenVehicles[1]={id,applied};Frozen::ScanSeenVehicles();assert(Frozen::s_seenVehicles[1].applied==(job[id]?applied:mask));}
 Snapshot();
}
void Registry(bool own){
 Prepare(0,own);if(own){for(auto&v:ParkedDiscovery::s_seenVehicles)v={};ParkedDiscovery::s_seenScanIdx=7;}else{for(auto&v:Frozen::s_seenVehicles)v={};Frozen::s_seenScanIdx=7;}
 Dirty(0);Snapshot();Note(0);for(UInt32 i=1;i<=32;++i)Note(i);Dirty(12);Note(12);Note(33);
 if(own){assert(ParkedDiscovery::s_seenVehicles[7].refID==33);assert(ParkedDiscovery::s_seenVehicles[11].applied==0xFE);}
 else{assert(Frozen::s_seenVehicles[7].refID==33);assert(Frozen::s_seenVehicles[11].applied==0xFE);}
 unsigned index=0;Visit([](UInt32 id,void*p){auto&i=*static_cast<unsigned*>(p);Event(52,id);if(i++==0){Forget(32);Note(48);}},&index);assert(index==32);Snapshot();
 Forget(7);Forget(0);Snapshot();if(own)Integrated::ResetApplied();else Frozen::ResetApplied();Snapshot();
}
}
int main(){using namespace Drivables;unsigned long long words=0;
 auto compare=[&](unsigned test,const char*label,const std::vector<std::uint32_t>&expected){if(events!=expected){size_t i=0;while(i<events.size()&&i<expected.size()&&events[i]==expected[i])++i;printf("FAIL %s %u record %zu expected %u got %u sizes %zu/%zu\n",label,test,i,i<expected.size()?expected[i]:0,i<events.size()?events[i]:0,expected.size(),events.size());return false;}words+=events.size();return true;};
 for(unsigned i=0;i<1400;++i){Run(i,false);auto expected=events;Run(i,true);if(!compare(i,"frame",expected))return 1;}
 for(unsigned i=0;i<1024;++i){ScanMasks(i,false);auto expected=events;ScanMasks(i,true);if(!compare(i,"mask",expected))return 1;}
 Registry(false);auto expected=events;Registry(true);if(!compare(0,"registry",expected))return 1;
 printf("parked discovery: 2425 whole-owner/coordinator cases, %llu exact ordered words; live visits, zero dirtying, masks, claim/reset, root ABI/order\n",words);
}
'''
work=ROOT/'build/core_to_10000/seen_vehicles/replay'/('native' if a.native else 'host');work.mkdir(parents=True,exist_ok=True)
(work/'replay.cpp').write_text(fixture)
with tempfile.TemporaryDirectory(prefix='run-',dir=work if a.native else None) as folder:
 folder=Path(folder);cpp=folder/'replay.cpp';cpp.write_text(fixture)
 def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
 for mode,flags in ([('optimized',['/O2','/fp:precise']),('rtc',['/Od','/RTC1','/fp:precise'])] if a.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]):
  exe=folder/(mode+('.exe' if a.native else ''))
  if a.native:
   command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
   bat=folder/(mode+'.bat');bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=folder,check=True)
  else:subprocess.run([os.environ.get('CXX','g++'),'-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
