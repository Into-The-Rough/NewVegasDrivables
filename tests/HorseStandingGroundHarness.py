"""Production standing alignment against native matrix and scene contracts."""
import ast
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
tree = ast.parse((ROOT / "tests/HorseSlopeSceneHarness.py").read_text())
shared = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign)
              and any(isinstance(t, ast.Name) and t.id == "fixture" for t in n.targets))
types = shared[:shared.index("struct TESForm")]
types = types.replace("struct NiVector3 {float x=0,y=0,z=0;};", "struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};")
math = shared[shared.index("template<class Ret=void"):shared.index("unsigned queries=0")]
math = math[:math.index("NiAVObject* Find(")]
math = math.replace('Ret ThisCall(UInt32 fn,Args... args)', 'Ret ThisCall(UInt32 fn,void* self,Args... args)')
math = math.replace('reinterpret_cast<Ret(*)(Args...)>(fn)(args...);',
                    'reinterpret_cast<Ret(*)(void*,Args...)>(fn)(self,args...);', 1)
math = math.replace('assert(y==0&&z==0);*m=NiMatrix33();', 'assert(z==0);*m=NiMatrix33();')
math = math.replace('m->cr[1][2]=std::sin(x);m->cr[2][1]=-std::sin(x);', '''
 m->cr[1][2]=std::sin(x);m->cr[2][1]=-std::sin(x);
 NiMatrix33 roll;roll.cr[0][0]=roll.cr[2][2]=std::cos(y);
 roll.cr[0][2]=-std::sin(y);roll.cr[2][0]=std::sin(y);
 Product(m,m,&roll);''')
fixture = r'''
#include <functional>
#include "drivables/HorseStandingGround.h"
#include "drivables/HorseIdlePolicy.h"
using SInt32=int;
struct TESObjectCELL {enum{kState_Attached=6};unsigned loadingStage=6;void* worldSpace=nullptr;bool interior=false;bool IsInterior()const{return interior;}} cell,otherCell;
struct TESForm {unsigned refID=1;bool actor=true;bool IsActor()const{return actor;}} base;
struct TESObjectREFR:TESForm {};
struct hkpCharacterState {enum{kState_OnGround=0};};
struct Controller {struct{unsigned hkState=0;}chrContext;} controller;
struct Process {unsigned processLevel=0;void* package=nullptr;Controller* ctrl=&controller;
 Controller* GetCharacterController(){return ctrl;}void* GetInterruptPackage(){return package;}} process;
void MovementRead();
struct ActorMover {unsigned flags=0;unsigned GetMovementFlags(){MovementRead();return flags;}} mover,otherMover;
struct Actor:TESObjectREFR {
 enum{kLifeState_Alive=0,kLifeState_Restrained=5};unsigned lifeState=5;
 ActorMover* actorMover=&mover;
 TESForm* baseForm=&base;TESObjectCELL* parentCell=&cell;NiNode* root=nullptr;Process* baseProcess=&process;
 NiVector3 position,rotation;bool dead=false,deleted=false,disabled=false,isInCombat=false,inWater=false,isSwimming=false;
 bool knocked=false,sitting=false;void* combatTarget=nullptr;
 NiNode* GetRefNiNode(){return root;}bool GetDead(){return dead;}bool IsDeleted(){return deleted;}
 bool GetDisabled(){return disabled;}bool GetHasKnockedState(){return knocked;}unsigned GetSitSleepState(){return sitting;}
} horse;
Actor* target=&horse;
struct PlayerCharacter {NiVector3 position;TESObjectCELL* parentCell=&cell;static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
std::function<void()> onRay,onPublish,onMovement;
void Call(std::function<void()>& f){auto copy=f;f={};if(copy)copy();}
void MovementRead(){Call(onMovement);}
constexpr unsigned LAYER_CAMERAPICK=37;
bool waiting=true,owned=true,riding=false,petting=false,busy=false,pending=false,mounting=false;
bool tethered=false;
unsigned active=1,rays=0,splices=0,updates=0,logs=0;
float gx=0,gy=.2f,groundZ=90;
int miss=-1;bool spliceFails=false;
NiNode root,frame,bone,inserted,replacement,mounted;
namespace Drivables {
 struct Config {bool mountSlopeAlignment=true,horseAppearance=true;} profile;
 Config* ProfileForForm(unsigned id){return id==1?&profile:nullptr;}
 namespace HorseOwnership {enum{kCommandFree=0,kCommandFollow=1,kCommandWait=2};unsigned command=kCommandWait;
  unsigned GetCommand(unsigned){return command;}unsigned ActiveHorseRefID(){return active;}bool IsStabled(unsigned){return owned;}}
 namespace HorseAppearance {bool IsBase(unsigned id){return id==1;}
  unsigned known[4]={};unsigned knownCount=0;
  unsigned Known(UInt32* out,unsigned capacity){unsigned n=0;for(;n<knownCount&&n<capacity;++n)out[n]=known[n];return n;}}
 namespace HorseTethers {bool Contains(unsigned){return tethered;}}
 namespace HorseLead {bool Active(unsigned){return false;}}
 bool HorseWaitOwnsRestraint(unsigned){return waiting;}
 bool HorseActivationPending(unsigned){return pending;}
 bool HorseCareMounting(unsigned){return mounting;}
 bool AnySessionDriving(unsigned){return riding;}
 bool HorsePettingActive(unsigned){return petting;}
 namespace HorseCrap {bool Busy(unsigned){return busy;}}
 namespace HorseReactions {bool Busy(unsigned){return busy;}}
 namespace HorseSocial {bool Busy(unsigned){return busy;}}
 TESForm* LookupForm(unsigned id){return id==1?target:nullptr;}
 unsigned VehicleFilterInfo(TESObjectREFR* a,unsigned l){assert(a==&horse&&l==37);return 0x12340025;}
 void Log(const char*,...){++logs;}
 auto kAddr_MakeZRotation=reinterpret_cast<UInt32>(&Yaw);
 auto kAddr_MatrixFromEuler=reinterpret_cast<UInt32>(&Euler);
 auto kAddr_MatrixMultiply=reinterpret_cast<UInt32>(&Product);
 NiVector3 WorldDeltaToLocal(NiAVObject* p,const NiVector3& delta){
  NiTransform inverse;Invert(&p->m_transformWorld,&inverse);NiVector3 v;
  Vector(&inverse.rotate,&v,&delta);return {v.x*inverse.scale,v.y*inverse.scale,v.z*inverse.scale};
 }
 void UpdateSceneObject(UInt8* raw){
  ++updates;auto* node=reinterpret_cast<NiNode*>(raw);
  if(auto* p=node->m_parent){
   Product(&p->m_transformWorld.rotate,&node->m_transformWorld.rotate,&node->m_transformLocal.rotate);
   NiVector3 v;Vector(&p->m_transformWorld.rotate,&v,&node->m_transformLocal.translate);
   node->m_transformWorld.translate={p->m_transformWorld.translate.x+v.x*p->m_transformWorld.scale,
    p->m_transformWorld.translate.y+v.y*p->m_transformWorld.scale,p->m_transformWorld.translate.z+v.z*p->m_transformWorld.scale};
   node->m_transformWorld.scale=p->m_transformWorld.scale*node->m_transformLocal.scale;
  }else node->m_transformWorld=node->m_transformLocal;
  if(node->child)UpdateSceneObject(reinterpret_cast<UInt8*>(node->child));
  Call(onPublish);
 }
 UInt8* SpliceNodeAbove(NiAVObject* b,const char* name){
  ++splices;if(spliceFails)return nullptr;
  inserted=NiNode();inserted.name=name;inserted.m_parent=b->m_parent;
  inserted.child=b;b->m_parent->child=&inserted;b->m_parent=&inserted;
  return reinterpret_cast<UInt8*>(&inserted);
 }
}
#include "drivables/SceneQueries.h"
namespace Drivables::SceneQueries {
 bool ProbeGroundSelected(const Context&,const GroundRequest& r,const GroundOutputs& o){
  assert(r.ignoreA==&horse&&!r.ignoreB&&r.policy->ignoreWater&&r.filterInfo==0x12340025);
  unsigned ray=rays++%5;
  *o.height=groundZ+gx*(r.position.x-horse.position.x)+gy*(r.position.y-horse.position.y);
  float length=std::sqrt(gx*gx+gy*gy+1);
  *o.normal={-gx/length,-gy/length,1/length};Call(onRay);
  return int(ray)!=miss;
 }
}
'''
source = "\n".join(line for line in (ROOT / "drivables/HorseStandingGround.cpp").read_text().splitlines()
                   if not line.startswith("#include"))
source = source.replace("0x4B4880", "kInvert").replace("0x4B4500", "kVector")
tests = r'''
namespace G=Drivables::HorseStandingGround;
void Tick(float dt=.02f){G::Update(dt,true);}
void Fresh(float yaw=0,float scale=1){
 onRay=onPublish=onMovement={};G::Reset();
 horse=Actor();target=&horse;process=Process();controller=Controller();cell=TESObjectCELL();
 waiting=owned=true;riding=petting=busy=pending=mounting=false;active=1;rays=splices=updates=logs=0;
 tethered=false;mover=ActorMover();otherMover=ActorMover();
 Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
 gx=.25f;gy=.4f;groundZ=90;miss=-1;spliceFails=false;Drivables::profile={};
 root=NiNode();frame=NiNode();bone=NiNode();inserted=NiNode();replacement=NiNode();
 root.name="root";frame.name="frame";bone.name="Bip01 NonAccum";
 root.child=&frame;frame.m_parent=&root;frame.child=&bone;bone.m_parent=&frame;
 horse.root=&root;horse.position={10,20,100};horse.rotation.z=yaw;
 root.m_transformLocal.translate=horse.position;root.m_transformLocal.scale=scale;
 Yaw(&root.m_transformLocal.rotate,yaw);frame.m_transformLocal.translate={8,-3,20};
 Drivables::UpdateSceneObject(reinterpret_cast<UInt8*>(&root));
}
void Settle(float dt=.02f){for(unsigned i=0;i<unsigned(4/dt);++i)Tick(dt);}
void Identity(){
 assert(!G::s_state.written);
 assert(std::fabs(inserted.m_transformLocal.translate.z)<.0001f);
 for(int i=0;i<3;++i)for(int j=0;j<3;++j)assert(std::fabs(inserted.m_transformLocal.rotate.cr[i][j]-(i==j?1.f:0.f))<.0001f);
}
void Contact(){
 assert(G::s_state.written && G::s_state.reason==HorseSlope::kSupported);
 for(float x:{0.f})for(float y:{-50.f,50.f}){
  NiVector3 point{x-8,y+3,-20},v;Vector(&bone.m_transformWorld.rotate,&v,&point);
  float px=bone.m_transformWorld.translate.x+v.x*bone.m_transformWorld.scale;
  float py=bone.m_transformWorld.translate.y+v.y*bone.m_transformWorld.scale;
  float pz=bone.m_transformWorld.translate.z+v.z*bone.m_transformWorld.scale;
  assert(std::fabs(pz-(groundZ+gx*(px-horse.position.x)+gy*(py-horse.position.y)))<.015f);
 }
 assert(std::fabs(G::s_state.side.pitch)<=HorseSlope::kMaxRoll+.000001f);
 float side=gx*std::cos(horse.rotation.z)-gy*std::sin(horse.rotation.z);
 assert(std::fabs(G::s_state.side.pitch-HorseSlope::SideRoll(side,G::s_state.forward.pitch))<.00001f);
 assert(horse.position.x==10&&horse.position.y==20&&horse.position.z==100);
}
int main(){
 for(float yaw:{0.f,.7f,1.57f,3.14f,5.f})for(float scale:{.5f,1.f,2.f})
  for(float step:{1.f/30,1.f/60,1.f/144}){
   Fresh(yaw,scale);Settle(step);Contact();assert(rays<=105&&splices==1&&logs==1);
   G::Release(99);assert(G::s_state.written);G::Release(1);Identity();
  }
 puts("PASS uphill/downhill contact and limited side lean: five headings, three scales and frame rates");
 Fresh();Settle();G::Pose pose;unsigned created=splices;
 assert(G::Take(1,pose));assert(!G::s_state.written&&splices==created);
 assert(G::Return(1,pose));Settle();Contact();assert(splices==created);
 assert(bone.m_parent==&inserted&&inserted.m_parent==&frame);
 G::Release(1);Identity();
 puts("PASS shared pivot handoff without recreation or an identity write");
 for(unsigned failure=0;failure<16;++failure){
  Fresh();Settle();
  switch(failure){
   case 0:waiting=false;break;case 1:riding=true;break;case 2:petting=true;break;
   case 3:busy=true;break;case 4:horse.dead=true;break;case 5:horse.isInCombat=true;break;
   case 6:horse.inWater=true;break;case 7:horse.isSwimming=true;break;case 8:controller.chrContext.hkState=1;break;
   case 9:horse.knocked=true;break;case 10:horse.sitting=true;break;case 11:process.package=&cell;break;
   case 12:horse.lifeState=0;break;case 13:active=0;break;case 14:Drivables::profile.mountSlopeAlignment=false;break;
   case 15:horse.position.x+=3;break;
  }
  Tick();Identity();
 }
 puts("PASS release for lost Wait restraint, mount, care, threats, water, air and displacement");
 for(unsigned command:{0u,1u}){
  Fresh();waiting=false;horse.lifeState=Actor::kLifeState_Alive;
  Drivables::HorseOwnership::command=command;
  Tick();assert(!G::s_state.written);Settle();Contact();
  assert(Drivables::HorseOwnership::command==command&&horse.lifeState==Actor::kLifeState_Alive);
  unsigned before=rays;mover.flags=1;Tick();Identity();assert(rays==before);
  for(unsigned i=0;i<30;++i){horse.position.y+=1;Tick();assert(rays==before);}
  horse.position.y=20;mover.flags=0;Settle();Contact();
  process.package=&cell;Tick();Identity();process.package=nullptr;Settle();Contact();
  horse.position.x+=3;Tick();Identity();horse.position.x=10;Settle();Contact();
  mover.flags=0x100;Settle();Contact();
  tethered=true;Tick();Identity();tethered=false;Settle();Contact();
  horse.lifeState=Actor::kLifeState_Restrained;Tick();Identity();
  horse.lifeState=Actor::kLifeState_Alive;Settle();Contact();
  horse.actorMover=nullptr;Tick();Identity();horse.actorMover=&mover;Settle();Contact();
  pending=true;assert(G::Take(1,pose));assert(!G::s_state.written&&pose.root==reinterpret_cast<std::uintptr_t>(&root));
 }
 puts("PASS free/follow settle, movement/package release, resettle and mounting handoff without command changes");
 for(unsigned change=0;change<5;++change){
  Fresh();waiting=false;horse.lifeState=Actor::kLifeState_Alive;Drivables::HorseOwnership::command=0;Settle();
  onMovement=[change](){switch(change){case 0:G::Reset();break;case 1:target=nullptr;break;
   case 2:horse.actorMover=&otherMover;break;case 3:G::Update(.02f,true);break;case 4:tethered=true;break;}};
  unsigned before=rays;Tick();assert(!G::s_state.written&&rays==before);
 }
 puts("PASS mover read reentry, deletion, replacement and ownership changes");
 for(int i=0;i<5;++i){Fresh();miss=i;Settle();assert(G::s_state.reason==HorseSlope::kMissing);assert(!G::s_state.forward.pitch);}
 Fresh();gx=2;Settle();assert(G::s_state.reason!=HorseSlope::kSupported);
 Fresh();Settle();unsigned before=rays;G::Update(.02f,false);assert(rays==before);Contact();
 Fresh();spliceFails=true;Settle();assert(splices==1&&G::s_state.unavailable);
 puts("PASS missing support, steep terrain, menus and unavailable scene fail closed");
 for(unsigned change=0;change<9;++change){
  Fresh();Settle();G::s_state.poll=0;
  onRay=[change](){switch(change){case 0:G::Reset();break;case 1:G::Update(.02f,true);break;
   case 2:horse.root=&replacement;break;case 3:target=nullptr;break;case 4:horse.position.z+=2;break;
   case 5:active=0;break;case 6:waiting=false;break;case 7:horse.baseProcess=nullptr;break;case 8:horse.parentCell=&otherCell;break;}};
  unsigned before=rays;Tick();assert(rays==before+1);assert(!G::s_state.written);
 }
 Fresh();Settle();onPublish=[](){G::Reset();};Tick();Identity();
 Fresh();Settle();G::Reset();Identity();
 puts("PASS query reentry, reset, deletion, scene replacement, teleport and publication reset");
 {
  using namespace Drivables;
  auto Loose=[](){Fresh();active=0;owned=false;waiting=false;horse.lifeState=Actor::kLifeState_Alive;
   HorseAppearance::known[0]=1;HorseAppearance::knownCount=1;player=PlayerCharacter();player.position={500,20,100};};
  auto Fitted=[](){
   assert(!G::s_state.written&&G::s_loose[0].written&&G::s_loose[0].reason==HorseSlope::kSupported&&G::s_looseHorse[0]==1);
   G::s_state=G::s_loose[0];Contact();G::s_state={};};
  auto Level=[](){assert(!G::s_loose[0].written);Identity();};
  //a riderless horse nobody holds is fitted where it stands, and let go the moment it means to move
  Loose();Tick();assert(!G::s_loose[0].written);Settle();Fitted();
  unsigned before=rays;mover.flags=1;Tick();Level();assert(rays==before);
  mover.flags=0;Settle();Fitted();
  horse.position.x+=3;Tick();Level();horse.position.x=10;Settle();Fitted();
  horse.isInCombat=true;Tick();Level();horse.isInCombat=false;Settle();Fitted();
  horse.lifeState=Actor::kLifeState_Restrained;Tick();Level();horse.lifeState=Actor::kLifeState_Alive;Settle();Fitted();
  //a ride takes its pose over without an identity write, the slot is given up on the next look
  G::Pose pose;assert(G::Read(1,pose)&&G::Take(1,pose)&&pose.root==reinterpret_cast<std::uintptr_t>(&root));
  assert(!G::s_loose[0].written&&inserted.m_transformLocal.translate.z!=0);
  riding=true;before=rays;Settle();assert(rays==before&&!G::s_loose[0].written&&G::s_looseHorse[0]==0);
  riding=false;Settle();Fitted();G::Release(1);Level();
  //beyond reach, in another cell space or dead it is left alone
  Loose();player.position={4000,20,100};Settle();assert(rays==0&&G::s_looseHorse[0]==0);
  Loose();otherCell.interior=true;player.parentCell=&otherCell;Settle();assert(rays==0&&G::s_looseHorse[0]==0);otherCell=TESObjectCELL();
  Loose();horse.dead=true;Settle();assert(rays==0&&G::s_looseHorse[0]==0);
  //the held horse is never fitted twice
  Fresh();HorseAppearance::known[0]=1;HorseAppearance::knownCount=1;player=PlayerCharacter();Settle();
  Contact();assert(G::s_looseHorse[0]==0&&!G::s_loose[0].written);
  //a reset lets every horse go
  Loose();Settle();Fitted();G::Reset();Level();assert(G::s_looseHorse[0]==0);
  HorseAppearance::knownCount=0;
  puts("PASS riderless horses: fitted standing, released on intent, combat and restraint, ride handoff, reach, cell space, death and reset");
 }
}
'''
with TemporaryDirectory() as temp:
    cpp = Path(temp) / "standing.cpp"
    cpp.write_text(types + math + fixture + source + tests)
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        binary = Path(temp) / "test"
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
