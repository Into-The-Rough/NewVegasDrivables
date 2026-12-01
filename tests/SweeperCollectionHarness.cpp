#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <type_traits>
#include <vector>
using UInt32 = uint32_t;
using UInt8 = uint8_t;
using SInt32 = int32_t;
constexpr unsigned kFormType_TESObjectMISC = 31, LAYER_CLUTTER = 4;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}
 NiVector3 PS() const {return *this;}
};
struct NiFixedString { std::string name; static NiFixedString Intern(const char* s) {return {s};} };
struct hkpWorldObject { unsigned collisionType=1; };
struct bhkWorldObject { hkpWorldObject* refObject=nullptr; };
struct bhkNiCollisionObject { bhkWorldObject* worldObj=nullptr; };
struct NiNode {
 struct {NiVector3 translate;float scale=1;} m_transformWorld;
 bhkNiCollisionObject* m_collisionObject=nullptr;
 NiNode* brush=nullptr;
 NiNode* GetObjectByName(NiFixedString* name) {assert(name->name=="SweepBrush");return brush;}
};
using NiAVObject=NiNode;
struct TESForm {
 UInt32 refID=0, typeID=0;
 bool reference=false;
 bool GetIsReference() {return reference;}
};
struct TESObjectMISC : TESForm {
 struct {void* script=nullptr;} scriptable;
 struct {float weight=1;} weight;
 int16_t bounds[6]={-5,-5,-5,5,5,5};
};
struct TESContainer {};
struct TESObjectCELL;
struct TESObjectREFR : TESForm {
 TESForm* baseForm=nullptr;
 TESObjectCELL* parentCell=nullptr;
 NiNode* node=nullptr;
 bool deleted=false, taken=false, disabled=false, persistent=false, quest=false, owned=false;
 bool container=false;
 float cargo=0;
 int collected=0;
 std::vector<int> extras;
 struct {SInt32 count=1;int marker=42;SInt32 GetCount() {return count;}} extraDataList;
 TESObjectREFR() {reference=true;}
 bool IsDeleted() {return deleted;}
 bool IsTaken() {return taken;}
 bool GetDisabled() {return disabled;}
 bool IsPersistentOrQuestItem() {return persistent;}
 bool BaseIsQuestItem() {return quest;}
 bool IsOwnedByActor(TESObjectREFR*,bool faction) {assert(faction);return !owned;}
 NiNode* GetNiNode_v() {return node;}
 NiNode* GetRefNiNode() {return node;}
};
struct PlayerCharacter : TESObjectREFR {
 TESObjectREFR* grabbedRef=nullptr;
 static PlayerCharacter* instance;
 static PlayerCharacter* GetSingleton() {return instance;}
};
PlayerCharacter* PlayerCharacter::instance;
struct TESWorldSpace {
 TESObjectCELL* neighbor=nullptr;
 TESObjectCELL* GetCellAtPos(NiVector3) {return neighbor;}
};
static int locks;
struct TESObjectCELL {
 TESWorldSpace* worldSpace=nullptr;
 bool attached=true;
 struct List {
  std::vector<TESObjectREFR*> items;
  struct Iterator {
   List* list;size_t index;
   explicit operator bool() const {return index<list->items.size();}
   void operator++() {++index;}
   TESObjectREFR* Get() {return list->items[index];}
  };
  Iterator Begin(){return {this,0};}
 } objectList;
 bool IsAttached() {return attached;}
 void RefLockEnter() {++locks;}
 void RefLockLeave() {assert(locks==1);--locks;}
};
namespace Mock {
 std::map<UInt32,TESForm*> forms;
 unsigned epoch=1, ride=1, service=1, transfers=0, retires=0, weights=0, rays=0;
 bool weighed=true, blocked=false, complete=true, hitTarget=false;
 TESObjectREFR* target=nullptr;
 UInt8* expectedDriveBody=nullptr;
 std::function<void()> weightCallback,transferCallback,retireCallback,rayCallback;
 std::vector<std::string> messages;
 void Fire(std::function<void()>& callback) {if(callback) {auto fn=callback;callback={};fn();}}
}
namespace Drivables {
 struct Config {float cargoLimit=100;};
 static Config config;
 TESForm* LookupForm(UInt32 id) {auto it=Mock::forms.find(id);return it==Mock::forms.end()?nullptr:it->second;}
 UInt8* GetVehicleNode(TESObjectREFR* ref) {return reinterpret_cast<UInt8*>(ref->node);}
 Config* ProfileForVehicle(TESObjectREFR*) {return &config;}
 UInt32 SpawnedActorWorld() {return Mock::epoch;}
 bool VehicleCargoWeight(TESObjectREFR* vehicle,float& weight) {
  assert(!locks);++Mock::weights;weight=vehicle->cargo;Mock::Fire(Mock::weightCallback);return Mock::weighed;
 }
 void CornerMessage(const char* text) {Mock::messages.emplace_back(text);}
 void Log(const char*,...) {}
#include SWEEPER_BODY_RESOLVER
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8 layer) {assert(layer==LAYER_CLUTTER);return layer;}
 namespace RideContinuation {
  struct Token {unsigned generation;};
  Token Capture(PlayerCharacter*) {return {Mock::ride};}
  bool Current(Token token) {return token.generation==Mock::ride;}
 }
 namespace VehicleServiceQuery {
  struct Token {TESObjectREFR* vehicle;UInt32 id;unsigned generation;};
  Token Capture(TESObjectREFR* vehicle) {return {vehicle,vehicle->refID,Mock::service};}
  bool Current(Token token) {
   return token.generation==Mock::service && LookupForm(token.id)==token.vehicle && !token.vehicle->deleted;
  }
 }
 namespace SceneQueries {
  struct Context {UInt8* driveBody=nullptr;};
  struct RayRequest {NiVector3 from,to;UInt32 filterInfo;};
  struct RayOutputs {float* fraction;UInt32* actor;TESObjectREFR** owner;int* material;UInt8** body;NiVector3* normal;bool* complete;};
  bool ProbeRay(const Context& context,const RayRequest&,const RayOutputs& out) {
   assert(context.driveBody==Mock::expectedDriveBody);
   assert(!locks);++Mock::rays;*out.complete=Mock::complete;
   *out.owner=Mock::hitTarget?Mock::target:nullptr;Mock::Fire(Mock::rayCallback);return Mock::blocked;
  }
 }
}
template<class T=void> T ThisCall(UInt32 address,TESObjectREFR* ref) {
 assert(!locks);
 if constexpr(std::is_pointer_v<T>) {assert(address==0x55D310);return ref->container?reinterpret_cast<T>(ref):nullptr;}
 else {assert(address==0x572230);ref->deleted=true;ref->node=nullptr;++Mock::retires;Mock::Fire(Mock::retireCallback);}
}
template<class T=void> T ThisCall(UInt32 address,TESObjectREFR* vehicle,TESObjectREFR* ref,SInt32 count,bool a,bool b) {
 assert(address==0x574B30 && !a && !b && !locks && !ref->deleted && vehicle->container);
 assert(count==ref->extraDataList.count);
 ++Mock::transfers;vehicle->cargo+=static_cast<TESObjectMISC*>(ref->baseForm)->weight.weight*count;
 vehicle->collected+=count;vehicle->extras.push_back(ref->extraDataList.marker);Mock::Fire(Mock::transferCallback);
}
template<size_t N,class... A> void sprintf_s(char (&out)[N],const char* fmt,A... args) {std::snprintf(out,N,fmt,args...);}
#define SWEEPER_COLLECTION_TEST
#include "../drivables/SweeperCollection.cpp"
using namespace Drivables;
struct Fixture {
 PlayerCharacter player;
 TESObjectMISC can;
 TESForm vehicleBase;
 TESObjectREFR vehicle,item;
 NiNode chassis,brush,loose;
 hkpWorldObject body;
 bhkWorldObject wrapper;
 bhkNiCollisionObject collision;
 TESObjectCELL cell,neighbor;
 TESWorldSpace world;
 Fixture() {
  SweeperCollection::Reset();Mock::forms.clear();Mock::messages.clear();
  Mock::epoch=Mock::ride=Mock::service=1;Mock::transfers=Mock::retires=Mock::weights=Mock::rays=0;
  Mock::weighed=Mock::complete=true;Mock::blocked=Mock::hitTarget=false;
  Mock::weightCallback=Mock::transferCallback=Mock::retireCallback=Mock::rayCallback={};
  config.cargoLimit=100;PlayerCharacter::instance=&player;
  player.refID=1;vehicle.refID=2;item.refID=3;can.refID=4;can.typeID=kFormType_TESObjectMISC;
  vehicle.baseForm=&vehicleBase;vehicle.node=&chassis;vehicle.parentCell=&cell;vehicle.container=true;
  wrapper.refObject=&body;collision.worldObj=&wrapper;chassis.m_collisionObject=&collision;
  Mock::expectedDriveBody=reinterpret_cast<UInt8*>(&body);
  chassis.brush=&brush;brush.m_transformWorld.translate={119,0,9};
  item.baseForm=&can;item.node=&loose;item.parentCell=&cell;loose.m_transformWorld.translate={130,0,5};
  cell.objectList.items={&vehicle,&player,&item};
  Mock::forms={{1,&player},{2,&vehicle},{3,&item},{4,&can}};Mock::target=&item;
 }
 void Tick(bool active=true) {SweeperCollection::Update(&vehicle,0.2f,active);assert(!locks);}
};
int main() {
 unsigned cases=0;
 {Fixture f;f.item.extraDataList.count=3;f.item.extraDataList.marker=987;f.Tick();
  assert(f.item.deleted && f.vehicle.collected==3 && f.vehicle.cargo==3 && f.vehicle.extras[0]==987);
  f.Tick();assert(Mock::transfers==1 && Mock::retires==1);++cases;}
 {Fixture f;f.Tick(false);assert(!Mock::transfers);f.Tick();assert(Mock::transfers==1);++cases;}
 {Fixture f;f.vehicle.cargo=100;f.Tick();f.Tick();assert(!Mock::transfers && Mock::messages.size()==1);
  f.vehicle.cargo=99;f.Tick();assert(Mock::transfers==1 && f.vehicle.cargo==100);++cases;}
 {Fixture f;f.vehicle.cargo=99.5f;f.Tick();assert(!Mock::transfers && !f.item.deleted);
  f.can.weight.weight=.5f;f.Tick();assert(Mock::transfers==1 && f.vehicle.cargo==100);++cases;}
 {Fixture f;f.item.extraDataList.count=2;f.vehicle.cargo=99;f.Tick();assert(!Mock::transfers && f.item.extraDataList.count==2);++cases;}
 for (unsigned mode=0;mode<15;++mode) {
  Fixture f;
  switch(mode) {
   case 0:f.item.owned=true;break;
   case 1:f.item.quest=true;break;
   case 2:f.item.persistent=true;break;
   case 3:f.can.scriptable.script=&f;break;
   case 4:f.can.typeID=42;break;
   case 5:f.can.weight.weight=3;break;
   case 6:f.can.bounds[3]=50;break;
   case 7:f.loose.m_transformWorld.scale=5;break;
   case 8:f.player.grabbedRef=&f.item;break;
   case 9:f.item.node=nullptr;break;
   case 10:f.loose.m_transformWorld.translate.x=1000;break;
   case 11:f.can.weight.weight=std::numeric_limits<float>::quiet_NaN();break;
   case 12:f.item.extraDataList.count=-1;break;
   case 13:f.item.taken=true;break;
   case 14:f.item.disabled=true;break;
  }
  f.Tick();assert(!Mock::transfers);++cases;
 }
 {Fixture f;Mock::blocked=true;f.Tick();assert(!Mock::transfers);Mock::hitTarget=true;f.Tick();assert(Mock::transfers==1);++cases;}
 {Fixture f;Mock::complete=false;f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;f.cell.worldSpace=&f.world;f.world.neighbor=&f.neighbor;
  f.cell.objectList.items.clear();f.neighbor.objectList.items={&f.item};f.Tick();assert(Mock::transfers==1);++cases;}
 {Fixture f;f.cell.attached=false;f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;f.chassis.brush=nullptr;f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;f.vehicle.container=false;f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::weighed=false;f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::weightCallback=[&]{++Mock::ride;Mock::forms.erase(2);};f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::weightCallback=[&]{f.item.baseForm=&f.vehicleBase;};f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::rayCallback=[&]{++Mock::ride;Mock::forms.erase(2);};f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::transferCallback=[&]{++Mock::ride;SweeperCollection::Reset();f.Tick();};f.Tick();
  assert(Mock::transfers==1 && Mock::retires==1 && !SweeperCollection::s_busy && SweeperCollection::s_collected==0);++cases;}
 {Fixture f;Mock::transferCallback=[&]{++Mock::epoch;Mock::forms.clear();};f.Tick();assert(Mock::transfers==1 && !Mock::retires);++cases;}
 {Fixture f;TESObjectREFR replacement;Mock::transferCallback=[&]{Mock::forms[3]=&replacement;};
  f.Tick();assert(Mock::transfers==1 && !Mock::retires && !replacement.deleted);++cases;}
 {Fixture f;Mock::retireCallback=[&]{++Mock::ride;SweeperCollection::Reset();};f.Tick();
  assert(Mock::transfers==1 && Mock::retires==1 && SweeperCollection::s_vehicle==0);++cases;}
 {Fixture f;Mock::weightCallback=[&]{f.Tick();};f.Tick();assert(Mock::transfers==1);++cases;}
 {Fixture f;std::vector<TESObjectREFR> pile(12);for(unsigned i=0;i<pile.size();++i) {
  pile[i].refID=100+i;pile[i].baseForm=&f.can;pile[i].node=&f.loose;Mock::forms[100+i]=&pile[i];f.cell.objectList.items.push_back(&pile[i]);
 }f.Tick();assert(Mock::transfers==4);++cases;}
 {Fixture f;Mock::rayCallback=[&]{f.vehicle.cargo=100;};f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::weightCallback=[&]{f.brush.m_transformWorld.translate.x+=500;};f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::rayCallback=[&]{Mock::weightCallback=[&]{f.loose.m_transformWorld.translate.x+=1;};};
  f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::rayCallback=[&]{f.item.extraDataList.count=200;};f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::rayCallback=[&]{f.can.typeID=42;};f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;f.vehicle.cargo=99;f.item.extraDataList.count=2;
  TESObjectREFR small;small.refID=5;small.baseForm=&f.can;small.node=&f.loose;
  Mock::forms[5]=&small;f.cell.objectList.items.push_back(&small);f.Tick();
  assert(Mock::transfers==1 && !f.item.deleted && small.deleted && f.vehicle.cargo==100);++cases;}
 {Fixture f;std::vector<TESObjectREFR> pile(40);for(unsigned i=0;i<pile.size();++i) {
  pile[i].refID=100+i;pile[i].baseForm=&f.can;pile[i].node=&f.loose;Mock::forms[100+i]=&pile[i];f.cell.objectList.items.push_back(&pile[i]);
 }Mock::blocked=true;f.Tick();assert(Mock::rays==16 && !Mock::transfers);
  Mock::blocked=false;f.Tick();assert(pile[15].deleted && Mock::transfers==4);++cases;}
 {Fixture f;f.brush.m_transformWorld.translate.x=std::numeric_limits<float>::quiet_NaN();f.Tick();assert(!Mock::transfers);++cases;}
 {Fixture f;Mock::weightCallback=[&]{SweeperCollection::Reset();f.Tick();};f.Tick();
  assert(!Mock::transfers && !SweeperCollection::s_busy && SweeperCollection::s_vehicle==0);++cases;}
 {Fixture f;Mock::transferCallback=[&]{f.item.taken=true;};f.Tick();assert(Mock::retires==1 && f.item.deleted);++cases;}
 {Fixture f;Mock::transferCallback=[&]{f.item.disabled=true;};f.Tick();assert(Mock::retires==1 && f.item.deleted);++cases;}
 {Fixture f;f.chassis.m_collisionObject=nullptr;Mock::expectedDriveBody=nullptr;f.Tick();assert(Mock::transfers==1);++cases;}
 {Fixture f;f.wrapper.refObject=nullptr;Mock::expectedDriveBody=nullptr;f.Tick();assert(Mock::transfers==1);++cases;}
 {Fixture f;f.body.collisionType=2;Mock::expectedDriveBody=nullptr;f.Tick();assert(Mock::transfers==1);++cases;}
 std::printf("Sweeper collection: %u scenarios passed\n",cases);
}
