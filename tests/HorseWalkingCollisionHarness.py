"""Check the production walking filters' x86 ABI and their isolation contract."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
work = root / 'build/horse_walking_collision'
work.mkdir(parents=True, exist_ok=True)
source = (root / 'drivables/HorseWalkingCollision.cpp').read_text()
source = source[source.index('namespace Drivables::HorseWalkingCollision'):]
mount = (root / 'drivables/MountProxyPair.cpp').read_text()
collectors = mount[mount.index('namespace Drivables::MountProxyPair'):mount.index('\n\ttemplate<unsigned I>\n\tstatic void Install(')]
queries = mount[mount.index('\n\tunsigned VehicleForRider('):mount.index('\n\tunsigned HorseForRider(')]
collectors += queries + '\n}\n'
source = source.replace('constexpr UInt32 kBodySlot = 0x10C3C10, kShapeSlot = 0x10C3BFC, kPairSlot = 0x10C3BF8;', 'const UInt32 kBodySlot = (UInt32)&slots[0], kShapeSlot = (UInt32)&slots[1], kPairSlot = (UInt32)&slots[2];')
fixture = r'''
#include <windows.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "drivables/MountPairRegistry.h"
using UInt8=unsigned char;
using UInt32=unsigned;
static_assert(sizeof(void*)==4);
constexpr unsigned LAYER_BIPED=8,LAYER_CHARCONTROLLER=30,kFormType_TESCreature=0x2B;
struct TESModel {
 const char* path="Drivables\\HAP_Horse\\skeleton.nif";
 const char* GetModelPath() { return path; }
};
struct TESForm { unsigned refID,typeID=kFormType_TESCreature;TESModel model; };
using TESCreature=TESForm;
struct TESObjectREFR { unsigned refID; TESForm* baseForm; };
struct hkCdBody {
 const hkCdBody* parent=nullptr;
 TESObjectREFR* owner=nullptr;
 const hkCdBody* GetRoot() const { return parent ? parent->GetRoot() : this; }
 TESObjectREFR* GetParentRef() const { return GetRoot()->owner; }
};
struct hkpCollidableHeader:hkCdBody { unsigned collisionType=1,filterInfo=0; };
struct hkpWorldObject { enum { kFilterFlag_NoCollision=0x40 }; };
struct hkpCdPoint { const hkCdBody* bodyA; const hkCdBody* bodyB; };
struct hkCdPoint { const hkCdBody* cdBody1; const hkCdBody* cdBody2; };
namespace Drivables {
 namespace RaceActorCollision {bool active=false; bool IgnorePair(const hkCdBody*,const hkCdBody*) {return active;}}
 struct Config { bool livingMount; };
 struct Entry { unsigned formID; Config cfg; };
 std::vector<Entry> s_vehicles;
 namespace VehicleProfiles { const std::vector<Entry>& Entries(){return s_vehicles;} }
 namespace MountProxyPair { unsigned VehicleForRider(unsigned); bool OwnCollision(unsigned,unsigned); }
}
static std::vector<TESForm*> forms;
static TESForm* LookupForm(unsigned id) { for(auto* f:forms) if(f->refID==id)return f;return nullptr; }
static unsigned writes=0,slots[3];
static void SafeWrite32(unsigned address,unsigned value) { *(unsigned*)address=value;++writes; }
static void Log(const char*,...) {}
'''
tests = r'''
namespace H=Drivables::HorseWalkingCollision;
namespace M=Drivables::MountProxyPair;
static unsigned originals=0;
static UInt8 nativeResult=0;
static const hkCdBody *expectedA,*expectedB;
static void* expectedFilter;
static UInt8* expectedOut;
static int input,containerA,containerB;
static UInt8* __fastcall Body(void* f,void*,UInt8* out,const hkCdBody* a,const hkCdBody* b) {
 assert(f==expectedFilter&&out==expectedOut&&a==expectedA&&b==expectedB);
 ++originals;*out=nativeResult;return out;
}
static UInt8* __fastcall Shape(void* f,void*,UInt8* out,const void* in,const hkCdBody* a,const hkCdBody* b,const void* c,unsigned key) {
 assert(in==&input&&c==&containerA&&key==0xABCD1234);
 return Body(f,nullptr,out,a,b);
}
static UInt8* __fastcall Pair(void* f,void*,UInt8* out,const void* in,const hkCdBody* a,const hkCdBody* b,const void* c,const void* d,unsigned key,unsigned key2) {
 assert(in==&input&&c==&containerA&&d==&containerB&&key==0xABCD1234&&key2==0xFEDC5678);
 return Body(f,nullptr,out,a,b);
}
static void Check(const hkCdBody* a,const hkCdBody* b,bool expected) {
 UInt8 out=255;int filter;
 expectedA=a;expectedB=b;expectedFilter=&filter;expectedOut=&out;
 volatile H::BodyFilter body=reinterpret_cast<H::BodyFilter>(H::FilterBodies);
 volatile H::ShapeFilter shape=reinterpret_cast<H::ShapeFilter>(H::FilterShape);
 volatile H::ShapePairFilter pair=reinterpret_cast<H::ShapePairFilter>(H::FilterShapePair);
 unsigned before,after,count=originals;
 __asm mov before,esp
 assert(body(&filter,&out,a,b)==&out&&out==static_cast<UInt8>(expected));
 assert(shape(&filter,&out,&input,a,b,&containerA,0xABCD1234)==&out&&out==static_cast<UInt8>(expected));
 assert(pair(&filter,&out,&input,a,b,&containerA,&containerB,0xABCD1234,0xFEDC5678)==&out&&out==static_cast<UInt8>(expected));
 __asm mov after,esp
 assert(before==after&&originals==count+3);
}
static unsigned contacts=0;
static void __fastcall Point(void*,void*,const hkpCdPoint*) { ++contacts; }
static void __fastcall Root(void*,void*,const hkCdPoint*) { ++contacts; }
int main() {
 auto* bodySlot=&slots[0];auto* shapeSlot=&slots[1];auto* pairSlot=&slots[2];
 TESForm horse{0x55000C25}, car{0x55000001,kFormType_TESCreature,"Drivables\\car.nif"};
 TESForm nonliving{0x55000002}, wrongType{0x55000003,1};
 forms={&horse,&car,&nonliving,&wrongType};
 Drivables::s_vehicles={{horse.refID,{true}},{car.refID,{true}},{nonliving.refID,{false}},{wrongType.refID,{true}},{99,{true}}};
 *bodySlot=0xC84880;*shapeSlot=0xDEADBEEF;*pairSlot=0xC84960;
 H::InitHooks();assert(!H::s_ready&&!writes&&*bodySlot==0xC84880&&*pairSlot==0xC84960);
 *shapeSlot=0xC848B0;H::InitHooks();assert(H::s_ready&&writes==3&&H::s_baseCount==1&&H::s_bases[0]==horse.refID);
 H::InitHooks();assert(writes==3);
 H::s_bodyOriginal=reinterpret_cast<H::BodyFilter>(Body);
 H::s_shapeOriginal=reinterpret_cast<H::ShapeFilter>(Shape);
 H::s_pairOriginal=reinterpret_cast<H::ShapePairFilter>(Pair);
 TESObjectREFR player{0x14,nullptr}, npc{123,nullptr}, mount{0xFF00272F,&horse}, vehicle{0xFF000001,&car};
 hkpCollidableHeader a,b;
 a.owner=&player;a.collisionType=2;a.filterInfo=(1u<<16)|30;
 b.owner=&mount;b.collisionType=1;b.filterInfo=(2u<<16)|8;
 auto originalA=a.filterInfo,originalB=b.filterInfo;
 hkCdBody childA{&a,nullptr},childB{&b,nullptr};
 for(unsigned i=0;i<10000;++i) { Check(&a,&b,true);Check(&b,&a,true);Check(&childA,&childB,true); }
 assert(a.filterInfo==originalA&&b.filterInfo==originalB);
 for(unsigned x=0;x<64;++x) for(unsigned y=0;y<64;++y) {
  a.filterInfo=(1u<<16)|x;b.filterInfo=(2u<<16)|y;
  Check(&a,&b,x==30&&y==8);
 }
 a.filterInfo=originalA;b.filterInfo=originalB;
 a.owner=&npc;Check(&a,&b,false);a.owner=&player;
 b.owner=&vehicle;Check(&a,&b,false);b.owner=&mount;
 a.collisionType=1;Check(&a,&b,false);a.collisionType=2;
 b.collisionType=2;Check(&a,&b,false);b.collisionType=1;
 a.owner=nullptr;Check(&a,&b,false);a.owner=&player;
 b.owner=nullptr;Check(&a,&b,false);b.owner=&mount;
 mount.baseForm=nullptr;Check(&a,&b,false);mount.baseForm=&horse;
 Check(nullptr,&b,false);Check(&a,nullptr,false);
 for(unsigned group: {0u,1u}) { b.filterInfo=(group<<16)|8;Check(&a,&b,false); }
 b.filterInfo=originalB;a.filterInfo=30;Check(&a,&b,false);a.filterInfo=originalA;
 a.filterInfo|=0x4000;Check(&a,&b,false);a.filterInfo=originalA;
 b.filterInfo|=0x4000;Check(&a,&b,false);b.filterInfo=originalB;
 nativeResult=1;a.owner=&npc;Check(&a,&b,true);a.owner=&player;nativeResult=0;
 assert(!H::IgnoreMountedPair(&a,&b));
 H::SetApproachHorse(mount.refID);
 for(unsigned native : {0u,1u}) {
  nativeResult=native;
  Check(&childA,&childB,false);Check(&b,&a,false);
  assert(H::IgnoreMountedPair(&childB,&childA));
  TESObjectREFR stranger{mount.refID+1,&horse};
  b.owner=&stranger;Check(&a,&b,true);assert(!H::IgnoreMountedPair(&a,&b));b.owner=&mount;
  a.owner=&npc;Check(&a,&b,native!=0);a.owner=&player;
 }
 H::SetApproachHorse(0);nativeResult=0;Check(&a,&b,true);
 M::s_pairs.Bind(player.refID,mount.refID);M::s_active.store(true);
 Check(&a,&b,false);assert(H::IgnoreMountedPair(&a,&b)&&H::IgnoreMountedPair(&b,&a));
 M::s_addPoint[0]=reinterpret_cast<M::AddPoint>(Point);M::s_addRootPoint[0]=reinterpret_cast<M::AddRootPoint>(Root);
 hkpCdPoint point{&a,&childB};hkCdPoint root{&b,&a};
 M::CollectPoint<0>(nullptr,nullptr,&point);M::CollectRootPoint<0>(nullptr,nullptr,&root);assert(!contacts);
 a.owner=&npc;assert(!H::IgnoreMountedPair(&a,&b));M::CollectPoint<0>(nullptr,nullptr,&point);assert(contacts==1);a.owner=&player;
 b.owner=&vehicle;assert(!H::IgnoreMountedPair(&a,&b));M::CollectPoint<0>(nullptr,nullptr,&point);assert(contacts==2);b.owner=&mount;
 M::s_pairs.Reset();M::s_active.store(false);Check(&a,&b,true);M::CollectPoint<0>(nullptr,nullptr,&point);assert(contacts==3);
 M::s_vehicles.Bind(player.refID,vehicle.refID);Check(&a,&b,false);assert(H::IgnoreMountedPair(&a,&b));M::s_vehicles.Reset();
 Drivables::RaceActorCollision::active=true;
 M::CollectPoint<0>(nullptr,nullptr,&point);M::CollectRootPoint<0>(nullptr,nullptr,&root);assert(contacts==3);
 Drivables::RaceActorCollision::active=false;
 M::CollectPoint<0>(nullptr,nullptr,&point);assert(contacts==4);
 puts("PASS Win32 production filters: all three ABIs, 4096 layer pairs, ownership, flags, startup isolation, cached mount collectors and dismount");
}
'''
(work / 'test.cpp').write_text(fixture + source + collectors + tests)
# Use a real x86 bridge with stack/uninitialized-variable runtime checks.
bridge = (root / 'tests/CollisionOwnerBridgeHarness.py').read_text()
project = bridge.split("project = '''", 1)[1].split("'''", 1)[0]
project = project.replace('\\\\', '\\').replace('<Optimization>MaxSpeed</Optimization>', '<Optimization>Disabled</Optimization><BasicRuntimeChecks>EnableFastChecks</BasicRuntimeChecks>')
project = project.replace('<LanguageStandard>', '<AdditionalIncludeDirectories>$(ProjectDir)..\\..\\</AdditionalIncludeDirectories><LanguageStandard>')
(work / 'test.vcxproj').write_text(project)
windows_project = subprocess.check_output(['wslpath', '-w', str(work / 'test.vcxproj')], text=True).strip()
subprocess.run(['/mnt/c/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/MSBuild.exe',
                windows_project, '-p:Configuration=Release', '-p:Platform=Win32', '-verbosity:minimal'], check=True)
subprocess.run([str(work / 'bin/test.exe')], check=True)
