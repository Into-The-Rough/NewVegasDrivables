"""compile the production horse fall adapter against native-contract fixtures."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HorseFalls.cpp").read_text()
source = source[source.index("namespace Drivables::HorseFalls"):]
start = source.index("\tbool InitHooks(")
end = source.index("\n\tvoid SetRidden(", start)
source = source[:start] + source[end:]
fixture = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
#include <unordered_map>
#include <limits>
#include "drivables/HorseFalls.h"
#include "dynamics/ContactFilter.h"
#include <cstring>
#define __fastcall
#define __thiscall
using UInt32 = unsigned;
using UInt8 = unsigned char;
constexpr unsigned kFormType_TESCreature = 36;
struct CallDetour {};
//native Move uses delta/dt, then 0x4a3e00 -> 0x4a3e90. stewie's
//ActorGroundClamp.cpp independently records hk2ni as 6.999125671386719.
static float nativeScale = 1.0f / 6.999125671386719f;
template<class T> T CdeclCall(unsigned address,float value){
 assert(address==0x4A3E90);return T(value*nativeScale);
}
struct NiVector3 {float x=0,y=0,z=0;};
struct hkVector {float x=0,y=0,z=0,w=0;};
struct bhkCharacterListener {
 enum {kLanded=0x80,kSupported=0x100};
 unsigned flags=0;hkVector supportNormal{0,0,1,0};
};
struct hkpCharacterProxy {hkVector velocity;};
class bhkCharacterController {
public:
 hkpCharacterProxy* refObject=nullptr;
 struct {unsigned hkState=0;} chrContext;
 bhkCharacterListener chrListener;
 struct {unsigned supportedState=2; hkVector surfaceNormal{0,0,1,0},surfaceVelocity;} surfaceInfo;
 float gravityMult=1;
 float nativeDrop=0;
};
template<class T> T ThisCall(unsigned address,bhkCharacterController* cc){
 assert(address==0xC70550);return T(cc->nativeDrop);
}
class TESForm {public: unsigned refID=0,typeID=0; bool actor=false; bool IsActor(){return actor;} };
struct TESActorBaseData {bool noKnock=true;};
class TESActorBase : public TESForm {public: TESActorBaseData baseData;};
class Actor;
struct MiddleHighProcess {enum {kState_KnockedDown=1};};
struct Process {
 unsigned processLevel=0; int knocked=0; unsigned finishes=0,pushes=0;
 bhkCharacterController* controller=nullptr;
 bhkCharacterController* GetCharacterController(){return controller;}
 int GetKnockedState(){return knocked;}
 void FinishKnockdown(Actor*);
 void PushActorAway(Actor*,float,float,float,float);
};
struct NiFixedString {
 const char* name;
 static NiFixedString Intern(const char* name){return {name};}
};
struct hkpRigidBody {
 bool pWorld=true, mobile=false;
 unsigned layerType=8;
 bool IsMobile(){return mobile;}
};
struct bhkRigidBody {
 hkpRigidBody* refObject;
 bhkRigidBody* GetRigidBody(){return this;}
};
struct bhkNiCollisionObject {bhkRigidBody* worldObj;};
struct NiAVObject {bhkNiCollisionObject* m_collisionObject;};
struct NiNode {
 NiAVObject *left, *right;
 NiAVObject* GetObjectByName(NiFixedString* name){
  if(!strcmp(name->name,"Bip01 L Thigh"))return left;
  if(!strcmp(name->name,"Bip01 R Thigh"))return right;
  return nullptr;
 }
};
namespace HorseMount {
 bool death=false;
 bool HoldsDeathRagdoll(unsigned){return death;}
}
static NiNode* restored=nullptr;
static unsigned recoveries=0;
void CdeclCall(unsigned address,NiNode* root,float phase){
 assert(address==0xC9BDF0 && phase==1.0f);
 restored=root;
 ++recoveries;
 Drivables::HorseFalls::Update(1.0f/75);
}
class Actor : public TESForm {
public:
 TESForm* baseForm=nullptr; Process* baseProcess=nullptr; void* parentCell=(void*)100;
 NiVector3 position,rotation; bool inWater=false,isSwimming=false,dead=false,paralyzed=false,deleted=false,pushable=true,loaded=true;
 enum {kLifeState_Restrained=5};
 int lifeState=0;
 NiNode* root=nullptr;
 NiNode* GetRefNiNode(){return root;}
 Actor(){actor=true;}
 TESForm* GetBaseForm(){return baseForm;}
 bool GetDead(){return dead;} bool GetIsParalyzed(){return paralyzed;}
 bool IsDeleted(){return deleted;} bool IsPushable(){return pushable;}
 void* GetNiNode_v(){return loaded ? this : nullptr;}
 float AdjustPushForce(float f){return f;}
};
static std::unordered_map<unsigned,TESForm*> forms;
namespace Drivables {
 TESForm* LookupForm(unsigned ref){auto it=forms.find(ref);return it==forms.end()?nullptr:it->second;}
 namespace HorseAppearance {bool IsBase(unsigned ref){return ref==42;}}
 namespace SeatOccupancy {unsigned seated=0;bool IsSeatedOccupant(unsigned ref){return ref&&ref==seated;}}
 void SetWalkerVelocity(Actor* actor,float x,float y,float z){actor->baseProcess->controller->refObject->velocity={x,y,z,0};}
}
void Log(const char*,...){}
struct NVSESerializationInterface {
 std::vector<unsigned> record; unsigned cursor=0;
 bool OpenRecord(unsigned,unsigned){record.clear();cursor=0;return true;}
 void WriteRecord32(unsigned ref){record.push_back(ref);}
 unsigned ReadRecord32(){assert(cursor<record.size());return record[cursor++];}
 bool ResolveRefID(unsigned ref,unsigned* out){*out=ref;return forms.count(ref)!=0;}
};
'''
tests = r'''
using namespace Drivables::HorseFalls;
static bool Next(Actor* horse,Event& event){unsigned cursor=0;return TakeEvent(horse,event,cursor);}
static bool BaseOriginal(TESActorBaseData* base){return !base->noKnock;}
static bool NativeEligibility(Actor* actor){return !actor->dead && !actor->paralyzed && BaseCheck(&static_cast<TESActorBase*>(actor->baseForm)->baseData,nullptr);}
void Process::FinishKnockdown(Actor* actor){++finishes;if(!actor->paralyzed)knocked=0;}
void Process::PushActorAway(Actor* actor,float,float,float,float){++pushes;if(PushCheck(actor,nullptr))knocked=2;}
static Actor* nestedActor=nullptr;
static bool ReentrantEligibility(Actor* actor){
 assert(!UpdateCheck(nestedActor,nullptr));
 return NativeEligibility(actor);
}
static void CheckAirborneMomentum(Actor& horse,bhkCharacterController& cc,hkpCharacterProxy& proxy){
 LivingMount::Params params{900,100,200,90,240,180,900,800,400,350,60,0.8f,0.5f,0.55f,600,550};
 for(float hz:{30.0f,60.0f,144.0f})for(float speed:{90.0f,780.0f})
 for(float heading:{-2.1f,0.0f,0.5f,1.57f})for(float gain:{0.1f,1.0f}){
  SetRidden(horse.refID);horse.position={};horse.rotation.z=heading;
  cc.chrContext.hkState=2;cc.surfaceInfo.supportedState=0;
  //include sideways collision momentum; ground commands only carry forward speed.
  float vx=std::sin(heading+0.3f)*speed,vy=std::cos(heading+0.3f)*speed;
  proxy.velocity={vx*nativeScale,vy*nativeScale,0,0};
  LivingMount::State state{};state.heading=heading;state.speed=speed;
  float dt=1/hz,expectedSpeed=speed;
  for(int frame=0;frame<int(4*hz);++frame){
   if(frame==int(hz)){proxy.velocity.x*=0.5f;proxy.velocity.y*=0.5f;expectedSpeed*=0.5f;}
   auto sample=Read(&horse,&cc);
   LivingMount::Input input{1,1,1,1,true,false,90};
   HorseFall::Control(state,input,sample,true,0,150,params.topSpeed);
   auto motion=LivingMount::Step(state,params,input,150,dt);
   assert(std::fabs(state.heading-heading)<0.00001f && input.coast);
   float ch=std::cos(heading),sh=std::sin(heading);
   NiVector3 delta{(motion.worldX*ch-motion.worldY*sh)*dt,
    (motion.worldX*sh+motion.worldY*ch)*dt,17};
   auto before=BeforeMove(&horse,&cc,dt,&delta);
   assert(before.valid && delta.z==17);
   //Actor::Move rotates local delta to world; controller Move divides by dt,
   //then converts Ni to Havok. in-air calculateMovement approaches that target.
   float requestX=(delta.x*ch+delta.y*sh)/dt*nativeScale;
   float requestY=(-delta.x*sh+delta.y*ch)/dt*nativeScale;
   assert(std::hypot(requestX,requestY)<=expectedSpeed*nativeScale+0.01f);
   assert(std::fabs(requestX-proxy.velocity.x)<0.01f);
   assert(std::fabs(requestY-proxy.velocity.y)<0.01f);
   proxy.velocity.x+=(requestX-proxy.velocity.x)*gain;
   proxy.velocity.y+=(requestY-proxy.velocity.y)*gain;
   proxy.velocity.z-=9.81f*70*nativeScale*dt;
   horse.position.x+=proxy.velocity.x/nativeScale*dt;
   horse.position.y+=proxy.velocity.y/nativeScale*dt;
   horse.position.z+=proxy.velocity.z/nativeScale*dt;
   AfterMove(&horse,&cc,before,dt,false);
   Event observed;while(Next(&horse,observed)){}
   assert(std::fabs(std::hypot(proxy.velocity.x,proxy.velocity.y)/nativeScale-expectedSpeed)<0.1f);
   assert(std::fabs(state.speed)<=expectedSpeed+0.1f);
  }
 }
 horse.position={};horse.rotation={};proxy.velocity={};cc.chrContext.hkState=0;
 cc.surfaceInfo.supportedState=2;SetRidden(horse.refID);
 std::puts("horse momentum: native-unit closed loop at walk/gallop, 30/60/144 Hz, headings and collision loss passed");
}
static void CheckDropTracking(Actor& horse,bhkCharacterController& cc,hkpCharacterProxy& proxy){
 const float units=70*nativeScale;
 NiVector3 delta;Event event;
 for(float hz:{30.0f,60.0f,144.0f})for(float below:{0.0f,2.0f,5.0f}){
  SetRidden(horse.refID);horse.position={};proxy.velocity={};cc.chrContext.hkState=0;
  cc.chrListener.flags=0x100;cc.nativeDrop=0;
  auto before=BeforeMove(&horse,&cc,1/hz,&delta);AfterMove(&horse,&cc,before,1/hz,false);
  while(Next(&horse,event)){}
  cc.chrContext.hkState=1;
  before=BeforeMove(&horse,&cc,1/hz,&delta);
  cc.chrContext.hkState=2;cc.chrListener.flags=0;proxy.velocity.z=4.5f*units;
  AfterMove(&horse,&cc,before,1/hz,true);
  bool handed=false,landed=false;unsigned transitions=0;
  for(unsigned frame=1;frame<unsigned(4*hz);++frame){
   float t=frame/hz,z=4.5f*t-0.5f*9.81f*t*t;
   before=BeforeMove(&horse,&cc,1/hz,&delta);
   bool contact=t>0.5f && z<=-below;
   horse.position.z=(contact ? -below:z)*70;
   //native height can be reset by another mod; it cannot erase our observed drop.
   cc.nativeDrop=(frame%3 ? 0.0f:321.0f);
   proxy.velocity.z=(contact ? -3.5f:4.5f-9.81f*t)*units;
   if(contact){cc.chrContext.hkState=0;cc.chrListener.flags=0x180;}
   AfterMove(&horse,&cc,before,1/hz,true);
   auto flight=FlightFor(Read(&horse,&cc),1/hz);
   handed|=flight.falling;
   if(flight.falling){
    auto stale=Read(&horse,&cc);stale.epoch++;
    assert(!FlightFor(stale,1/hz).active);
    stale=Read(&horse,&cc);stale.position.z+=10;
    assert(!FlightFor(stale,1/hz).active);
    stale=Read(&horse,&cc);stale.cell++;
    assert(!FlightFor(stale,1/hz).active);
    assert(!FlightFor(Read(&horse,&cc),0.25f).active);
   }
   while(Next(&horse,event)){
    if(!event.before.flight.falling && event.after.flight.falling)++transitions;
    if(event.impact.landing){
     landed=true;
     float expectedDrop=4.5f*4.5f/(2*9.81f)+below;
     assert(event.after.flight.active && std::fabs(event.after.flight.drop-expectedDrop)<0.02f);
     assert(event.impact.severity==(below>=5 ? HorseFall::kStumble:HorseFall::kClean));
     assert(event.after.flight.seconds>0.8f);
    }
   }
   if(contact){assert(!flight.active);break;}
  }
  assert(landed && handed==(below>=5) && transitions==(below>=5 ? 1u:0u));
  before=BeforeMove(&horse,&cc,1/hz,&delta);AfterMove(&horse,&cc,before,1/hz,false);
  assert(!Next(&horse,event));
 }
 //repeated little drops must not accumulate into the height of the whole hillside.
 SetRidden(horse.refID);horse.position={};proxy.velocity={};cc.chrContext.hkState=0;cc.chrListener.flags=0x100;
 for(unsigned hop=0;hop<100;++hop){
  auto before=BeforeMove(&horse,&cc,0.05f,&delta);AfterMove(&horse,&cc,before,0.05f,false);
  before=BeforeMove(&horse,&cc,0.05f,&delta);
  cc.chrContext.hkState=2;cc.chrListener.flags=0;proxy.velocity.z=-2*units;
  horse.position.z-=7;AfterMove(&horse,&cc,before,0.05f,false);
  while(Next(&horse,event)){}
  before=BeforeMove(&horse,&cc,0.05f,&delta);
  cc.chrContext.hkState=0;cc.chrListener.flags=0x180;horse.position.z-=7;
  AfterMove(&horse,&cc,before,0.05f,false);
  assert(Next(&horse,event) && event.impact.landing && event.impact.severity==HorseFall::kClean);
  assert(std::fabs(event.after.flight.drop-0.2f)<0.001f);
 }
 //a new launch immediately after landing cannot inherit the completed flight.
 cc.chrContext.hkState=1;cc.chrListener.flags=0;
 assert(!FlightFor(Read(&horse,&cc),0.05f).active);
 auto before=BeforeMove(&horse,&cc,0.05f,&delta);
 cc.chrContext.hkState=2;proxy.velocity.z=4.5f*units;
 AfterMove(&horse,&cc,before,0.05f,true);
 auto fresh=FlightFor(Read(&horse,&cc),0.05f);
 assert(fresh.active && fresh.drop==0 && !fresh.falling && fresh.seconds==0.05f);
 //water invalidates history even when the controller/position are unchanged.
 horse.inWater=true;before=BeforeMove(&horse,&cc,0.05f,&delta);assert(!before.valid);
 horse.inWater=false;assert(!FlightFor(Read(&horse,&cc),0.05f).active);
 horse.position={};proxy.velocity={};cc.chrContext.hkState=0;cc.chrListener.flags=0x100;
 SetRidden(horse.refID);cc.nativeDrop=140;assert(Read(&horse,&cc).nativeDrop==2);cc.nativeDrop=0;
 std::puts("horse drops: apex measurement, sustained descent, impact severity, held jump, reset native height and repeated hops passed");
}
static void CheckNativeLanding(Actor& horse,bhkCharacterController& cc,hkpCharacterProxy& proxy){
 const float units=70*nativeScale;
 NiVector3 delta;Event event;
 for(float hz:{30.0f,60.0f,144.0f})for(float speed:{7.44f,8.0f,14.0f}){
  SetRidden(horse.refID);cc.chrContext.hkState=2;cc.chrListener.flags=0;
  //these caches can disagree: native movement uses listener +0x40, not surfaceInfo +0x10.
  cc.surfaceInfo.supportedState=0;cc.surfaceInfo.surfaceNormal={1,0,0,0};
  cc.chrListener.supportNormal={0,0,1,0};
  proxy.velocity={1.06f*units,-11.09f*units,-speed*units,0};
  auto before=BeforeMove(&horse,&cc,1/hz,&delta);AfterMove(&horse,&cc,before,1/hz,false);
  before=BeforeMove(&horse,&cc,1/hz,&delta);assert(before.continuous);
  //0xcd3fe1..0xcd405c sets grounded and landed/supported without consuming velocity.
  cc.chrContext.hkState=0;cc.chrListener.flags=0x180;
  auto unchanged=proxy.velocity;
  AfterMove(&horse,&cc,before,1/hz,true); //jump intent may still be held when landing
  assert(Next(&horse,event) && event.impact.landing);
  assert(event.impact.severity==(speed>=11 ? HorseFall::kCrash : speed>=8 ? HorseFall::kStumble : HorseFall::kClean));
  assert(std::fabs(event.impact.speed-speed)<0.001f);
  assert(event.after.support==0 && event.after.supported && event.after.landed);
  assert(proxy.velocity.x==unchanged.x && proxy.velocity.y==unchanged.y && proxy.velocity.z==unchanged.z);
  //one landing only, even if the caller sees the flag again on the next grounded sample.
  before=BeforeMove(&horse,&cc,1/hz,&delta);AfterMove(&horse,&cc,before,1/hz,false);
  assert(!Next(&horse,event));
 }
 SetRidden(horse.refID);cc.chrContext.hkState=1;cc.chrListener.flags=0;
 proxy.velocity={0,0,-14*units,0};
 auto before=BeforeMove(&horse,&cc,1/60.0f,&delta);AfterMove(&horse,&cc,before,1/60.0f,true);
 before=BeforeMove(&horse,&cc,1/60.0f,&delta);assert(before.continuous);
 cc.chrContext.hkState=2;proxy.velocity.z=3.01f*units;
 AfterMove(&horse,&cc,before,1/60.0f,true);assert(!Next(&horse,event));
 horse.position={};proxy.velocity={};cc.chrContext.hkState=0;
 cc.surfaceInfo.supportedState=2;cc.surfaceInfo.surfaceNormal={0,0,1,0};SetRidden(horse.refID);
 std::puts("native landings: delayed velocity, listener contact normal, takeoff exclusion and single delivery passed");
}
static void TestMountedLoad(Actor& horse){
 constexpr float dt=1.0f/75;
 hkpRigidBody left,right;
 bhkRigidBody a{&left},b{&right};
 bhkNiCollisionObject c{&a},d{&b};
 NiAVObject l{&c},r{&d};
 NiNode root{&l,&r};
 horse.root=&root;
 horse.lifeState=Actor::kLifeState_Restrained;
 SetRidden(horse.refID,true);
 for(int i=0;i<18;++i)Update(dt);
 assert(!recoveries);
 left={true,true,29};
 Update(dt);
 right={true,false,29};
 Update(dt);
 right={true,true,8};
 Update(dt);
 assert(!recoveries);
 right={true,true,29};
 Update(dt);
 Update(dt);
 assert(recoveries==1 && restored==&root);
 SetRidden(horse.refID);
 Update(dt);
 SetRidden(horse.refID,true);
 SetRidden(0);
 Update(dt);
 for(int i=0;i<6;++i){
  SetRidden(horse.refID,true);
  horse.paralyzed=i==0;
  horse.baseProcess->knocked=i==1;
  HorseMount::death=i==2;
  horse.dead=i==3;
  horse.lifeState=i==4?0:5;
  horse.baseForm->refID=i==5?43:42;
  Update(dt);
 }
 horse.baseForm->refID=42;
 Update(dt);
 SetRidden(horse.refID,true);
 right.pWorld=false;
 for(int i=0;i<50;++i)Update(dt);
 right.pWorld=true;
 Update(dt);
 assert(recoveries==1);
 //the load menu closed between the first live update and havok restoring both legs
 SetRidden(horse.refID,true);
 right.pWorld=false;
 Update(.020086f);
 SetRidden(horse.refID);
 Update(dt);
 right.pWorld=true;
 Update(dt);
 assert(recoveries==2 && restored==&root);
 SetRidden(horse.refID);
 Update(dt);
 assert(recoveries==2);
 //a refresh must neither extend the deadline nor transfer it to another ride
 SetRidden(horse.refID,true);
 right.pWorld=false;
 for(int i=0;i<45;++i){Update(dt);SetRidden(horse.refID);}
 right.pWorld=true;
 Update(dt);
 assert(recoveries==2);
 SetRidden(horse.refID,true);
 SetRidden(horse.refID+1);
 SetRidden(horse.refID);
 Update(dt);
 assert(recoveries==2);
 horse.lifeState=0;
 horse.root=nullptr;
 SetRidden(0);
 std::puts("mounted load: delayed ragdoll, one-shot recovery, live state guards and cancellation passed");
}
int main(){
 s_ready=true;s_originalBase=BaseOriginal;s_originalPush=s_originalUpdate=NativeEligibility;
 TESActorBase base;base.refID=42;base.typeID=kFormType_TESCreature;
 hkpCharacterProxy proxy;bhkCharacterController cc;cc.refObject=&proxy;
 Process process;process.controller=&cc;
 Actor horse;horse.refID=100;horse.baseForm=&base;horse.baseProcess=&process;forms[100]=&horse;
 TestMountedLoad(horse);
 Process otherProcess;Actor other;other.refID=101;other.baseForm=&base;other.baseProcess=&otherProcess;forms[101]=&other;
 assert(!PushCheck(&horse,nullptr));assert(BeginCrash(&horse));
 assert(PushCheck(&horse,nullptr));assert(!PushCheck(&other,nullptr));assert(base.baseData.noKnock);
 //nested checks sharing a creature base cannot borrow the crash exemption.
 nestedActor=&other;s_originalPush=ReentrantEligibility;
 assert(PushCheck(&horse,nullptr));assert(s_allowedBase==nullptr);
 s_originalPush=NativeEligibility;
 std::thread foreign([&]{for(int i=0;i<10000;++i)assert(!PushCheck(&other,nullptr));});
 for(int i=0;i<10000;++i)assert(PushCheck(&horse,nullptr));
 foreign.join();
 horse.dead=true;assert(!PushCheck(&horse,nullptr));horse.dead=false;
 //a seated occupant is refused by both wrappers before the native check, the horse exemption included
 Drivables::SeatOccupancy::seated=horse.refID;assert(!PushCheck(&horse,nullptr)&&!UpdateCheck(&horse,nullptr));
 assert(!s_allowedBase);Drivables::SeatOccupancy::seated=0;assert(PushCheck(&horse,nullptr));
 horse.paralyzed=true;assert(!PushCheck(&horse,nullptr));horse.paralyzed=false;
 Push(&horse,{0,8,-12},-0.5f,0);assert(process.knocked==2 && process.pushes==1);
 assert(UpdateCheck(&horse,nullptr));assert(!BeginCrash(&horse));
 NVSESerializationInterface save;Save(&save);assert(save.record.size()==8 && save.record[0]==100);
 assert(IsCrashRecord(1,32)&&!IsCrashRecord(2,32)&&!IsCrashRecord(1,20)&&!IsCrashRecord(1,0));
 OnWorldReset(true);assert(!Holds(100));PrepareLoad();LoadRecord(&save,1,32);OnPostLoad(true);assert(Holds(100));
 OnWorldReset(true);PrepareLoad();OnPostLoad(false);assert(Holds(100));
 auto good=save.record;save.record[0]=999;save.cursor=0;
 OnWorldReset(true);PrepareLoad();LoadRecord(&save,1,32);OnPostLoad(true);assert(!Holds(100));
 save.record=good;save.cursor=0;OnWorldReset(true);PrepareLoad();LoadRecord(&save,1,32);OnPostLoad(true);
 for(int i=0;i<150;++i)Update(0.1f);
 assert(Holds(100)&&process.knocked==2&&process.finishes==0);
 process.knocked=1;horse.paralyzed=true;for(int i=0;i<30;++i)Update(0.1f);assert(Holds(100)&&process.knocked==1);
 horse.paralyzed=false;for(int i=0;i<30;++i)Update(0.1f);assert(!Holds(100)&&!process.knocked&&process.finishes>0);
 CheckAirborneMomentum(horse,cc,proxy);
 CheckDropTracking(horse,cc,proxy);
 CheckNativeLanding(horse,cc,proxy);
 //native movement is sampled around one caller-owned integration; foreign refs are untouched.
 SetRidden(100);NiVector3 delta{99,99,99};cc.chrContext.hkState=0;
 auto before=BeforeMove(&horse,&cc,1/60.0f,&delta);AfterMove(&horse,&cc,before,1/60.0f,false);
 std::thread nextWorker([&]{auto observed=BeforeMove(&horse,&cc,1/60.0f,&delta);assert(observed.continuous);});nextWorker.join();
 const float units=70.0f*nativeScale;
 proxy.velocity={3*units,4*units,-4*units,0};before=BeforeMove(&horse,&cc,1/60.0f,&delta);
 cc.chrContext.hkState=2;cc.surfaceInfo.supportedState=0;proxy.velocity.z=-0.16f*units;
 AfterMove(&horse,&cc,before,1/60.0f,false);assert(std::fabs(proxy.velocity.z/units+4.16f)<0.001f);
 Event event;assert(Next(&horse,event));assert(event.restoredZ < -4);
 horse.rotation.z=0.5f;before=BeforeMove(&horse,&cc,1/60.0f,&delta);
 assert(std::fabs(delta.x-(3*std::cos(0.5f)-4*std::sin(0.5f))*70/60)<0.001f);
 assert(std::fabs(before.velocity.x-3)<0.001f && std::fabs(before.velocity.y-4)<0.001f);
 assert(std::fabs(before.velocity.z+4.16f)<0.001f);
 //read the engine's current conversion, rather than baking in a rounded 7 or vehicle calibration.
 nativeScale=0.125f;auto rescaled=Read(&horse,&cc);
 assert(std::fabs(rescaled.velocity.x-proxy.velocity.x/8.75f)<0.001f);
 assert(!HorseFall::SameStep(before,rescaled,1/60.0f));nativeScale=1.0f/6.999125671386719f;
 auto savedVelocity=proxy.velocity;
 for(float invalid:{100000.0f,std::numeric_limits<float>::quiet_NaN()}){
  proxy.velocity.x=invalid;delta={99,99,17};before=BeforeMove(&horse,&cc,1/60.0f,&delta);
  assert(!before.valid && delta.x==0 && delta.y==0 && delta.z==17);
 }
 proxy.velocity=savedVelocity;
 for(float badDt:{0.0f,-0.1f,0.25f,std::numeric_limits<float>::quiet_NaN()}){
  delta={99,99,17};BeforeMove(&horse,&cc,badDt,&delta);assert(delta.x==0 && delta.y==0 && delta.z==17);
 }
 horse.inWater=true;delta={99,99,17};before=BeforeMove(&horse,&cc,1/60.0f,&delta);
 assert(!before.valid && !HorseFall::Air(before) && delta.x==99 && delta.y==99);horse.inWater=false;
 auto untouched=BeforeMove(&other,&cc,1/60.0f,&delta);assert(!untouched.valid);
 //a controller replacement does not inherit the previous actor/controller trajectory.
 bhkCharacterController replaced=cc;process.controller=&replaced;
 auto changed=BeforeMove(&horse,&replaced,1/60.0f,&delta);assert(!changed.continuous);
 process.controller=&cc;horse.rotation.z=0;
 //four producers, one consumer; no torn payloads or stale epoch deliveries.
 Event message;message.before=message.after=Read(&horse,&cc);
 unsigned epoch=message.before.epoch;
 std::atomic<int> live{4};std::vector<std::thread> writers;
 for(unsigned w=0;w<4;++w)writers.emplace_back([&,w]{for(unsigned n=1;n<5000;++n){auto item=message;item.impact.speed=float(w*5000+n);item.restoredZ=-item.impact.speed;Publish(item);}--live;});
 unsigned count=0;
 while(live.load() || count==0){if(Next(&horse,event)){assert(event.impact.speed==-event.restoredZ);assert(event.before.epoch==epoch);++count;}}
 for(auto& writer:writers)writer.join();
 while(Next(&horse,event))assert(event.impact.speed==-event.restoredZ);
 Publish(message);SetRidden(100);assert(!Next(&horse,event));
 message.before=message.after=Read(&horse,&cc);Publish(message);horse.position.x+=200;
 assert(!Next(&horse,event));horse.position.x-=200;
 //a ride striking the ridden horse becomes its crash or stumble, carrying the launch
 while(Next(&horse,event)){}
 SetRidden(100);proxy.velocity={1*units,0,0,0};cc.chrContext.hkState=0;
 assert(!Strike(&other,{3,4,0},true));assert(!Next(&horse,event));
 assert(!Strike(&horse,{std::numeric_limits<float>::quiet_NaN(),0,0},true));
 for(bool knock:{true,false}){
  assert(Strike(&horse,{3,4,0},knock));assert(Next(&horse,event));
  assert(event.impact.severity==(knock ? HorseFall::kCrash : HorseFall::kStumble));
  assert(std::fabs(event.impact.speed-5)<0.001f && !event.impact.landing);
  assert(std::fabs(event.before.velocity.x-4)<0.001f && std::fabs(event.before.velocity.y-4)<0.001f);
  assert(std::fabs(event.after.velocity.x-1)<0.001f && event.restoredZ==event.after.velocity.z);
  assert(!Next(&horse,event));
 }
 //a stale strike is dropped once the ride changes hands
 assert(Strike(&horse,{3,4,0},true));SetRidden(100);assert(!Next(&horse,event));
 SetRidden(0);assert(!Strike(&horse,{3,4,0},true));
 horse.inWater=true;SetRidden(100);assert(!Strike(&horse,{3,4,0},true));horse.inWater=false;
 proxy.velocity={};
 OnWorldReset(false);assert(!Holds(100));
 std::puts("horse fall vehicle strike: ridden-only crash and stumble events carrying the launch passed");
 std::puts("horse fall native adapter: scoped hooks, recovery, saves, movement and concurrent mailbox passed");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / "horse-fall-native.cpp"
    exe = Path(folder) / "horse-fall-native"
    cpp.write_text(fixture + source + tests)
    subprocess.run(["g++", "-std=c++17", "-pthread", "-O1", "-g", "-Wall", "-Wextra", "-Wno-multichar", "-Wno-unused-variable", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
