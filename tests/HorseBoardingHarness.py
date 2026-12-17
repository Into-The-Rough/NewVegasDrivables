"""Exercise the player boarding commands with native movement, collision and input doubles."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
production = (root / 'drivables/HorseBoarding.cpp').read_text()
entry = (root / 'drivables/RideEntry.cpp').read_text()
exit_path = entry[entry.index('static bool HorseLanding('):entry.index('bool FromRight()')]
transition = (root / 'drivables/RideTransition.cpp').read_text()
dispatch = transition[transition.index('void Update(State& state, float dt)'):transition.index('if (state.phase == 7)')]
assert 'Access::CommitExit(pc, cinematic, ConsumeStandingExit(), dt);' in transition
fixture = r'''
#include <cassert>
#include <cmath>
#include <functional>
#include "drivables/LivingMount.h"
#include "drivables/HorseBoarding.h"
struct NiVector3 { float x=0,y=0,z=0; };
struct TESObjectREFR { unsigned refID=0; NiVector3 position{},rotation{}; bool IsActor(){return true;} };
class Actor : public TESObjectREFR {};
struct ActorMover {
 enum { kMoveFlag_Forward=1,kMoveFlag_Walking=256,kMoveFlag_Running=512,kMoveFlag_Sneaking=1024,kMoveFlag_Swimming=2048,
        kMoveFlag_Jump=4096,kMoveFlag_Flying=8192,kMoveFlag_Fall=16384 };
 unsigned flags=0; unsigned GetMovementFlags(){return flags;}
};
struct Process { bool IsWeaponOut(){return false;}bool GetWantsWeaponOut(){return false;} } process;
class PlayerCharacter : public Actor { public: static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;} bool third=true;bool IsThirdPerson(){return third;}ActorMover* actorMover=nullptr; Process* baseProcess=&process; };
enum class hkpCharacterState {kState_OnGround, Air, kState_Swimming};
struct bhkCharacterController {struct {hkpCharacterState hkState{};} chrContext;} controller;
namespace HavokBody {constexpr float kMetresToGame=70;}
namespace HorseMount {
 int requests=0;float duration=1.73f, phase=-1;float BeginDismountClip(){++requests;return duration;}float ExitClipPhase(){return phase;}
 bool ready=true, action=false;
 bool VariantAvailable(unsigned, Drivables::HorseBoarding::Move move, bool){
  return ready && move!=Drivables::HorseBoarding::Move::Ordinary && move!=Drivables::HorseBoarding::Move::Checking;
 }
 bool ActionActive(){return action;}
 bool MountGroundPoint(TESObjectREFR*, const auto&, bool right, NiVector3& feet, float&){
  feet={right?37.f:-37.f,-5.6f,0.f};return true;
 }
}
namespace Drivables {
void Log(const char*,...){}
auto* GetCharCtrl(Actor*){return &controller;}
namespace HorseFalls {
 struct Sample {bool valid=true;hkpCharacterState state{};NiVector3 velocity{};float velocityUnits=1;};
 Sample sample, rider;
 Sample Read(Actor* actor,bhkCharacterController*){return actor && actor->refID==20 ? rider : sample;}
}
namespace RideContinuation {bool valid=true;Actor* Capture(Actor* a){return a;}bool Current(Actor*){return valid;}}
namespace ExitClearance {
 bool clear=true;std::function<void()> onLane;
 bool HorseLane(TESObjectREFR*,const NiVector3&,float,float){
  auto call=std::move(onLane);onLane={};if(call)call();return clear;
 }
}
namespace HorseTethers { bool pending=false;void CancelPending(unsigned){pending=false;}bool HasPending(){return pending;} }
namespace RideTransitionAccess { struct {float mountRiderYaw=0;} config;const auto& CurrentConfig(){return config;} }
namespace RideControls {enum class Action {MoveForward,Boost};bool held=true,boost=false;bool Held(Action a){return a==Action::Boost?boost:held;}}
namespace HorseBoarding {float speed=0;float ExitSpeed(unsigned){return speed;}}
}
'''
exit_fixture = r'''
namespace Drivables::HorseExitLeanTrace { void Cancel(){} }
namespace Drivables::RideTransition {
 using UInt32=unsigned;
 using Config=decltype(RideTransitionAccess::config);
 static Actor* horseRef;
 TESObjectREFR* ResolveVehicleRef(unsigned id){return horseRef && horseRef->refID==id ? horseRef : nullptr;}
 namespace Access {
  struct Ride{unsigned vehicleID;};
  Ride ReadRide(){return {horseRef ? horseRef->refID : 0u};}
  auto& CurrentConfig(){return RideTransitionAccess::config;}
 }
 namespace RideContinuation {
  TESObjectREFR* CapturePlayer(TESObjectREFR* horse){return horse;}
  bool CurrentPlayer(TESObjectREFR* token){return token && token==horseRef;}
 }
 namespace AiRideEnd {std::function<void()> onGround;float StandHeight(PlayerCharacter*,TESObjectREFR*,float,float,float){if(onGround)onGround();return 5.f;}}
 struct State{unsigned vehicleID=19,phase=6; float timer=0; bool acted=false;};
 static unsigned exitCameraHorse;
 static NiVector3 exitCameraLanding,standingExit;
 static float standingExitYaw,exitCameraPhase;
 static unsigned commits;void UpdateApproach(State&,float){assert(false);}
 static bool standingExitValid,approachRight;
'''
checks = r'''
int main(){
 using namespace Drivables;
 using namespace HorseBoarding;
 Actor horse;horse.refID=19;RideTransition::horseRef=&horse;
 PlayerCharacter player;player.refID=20;ActorMover mover;player.actorMover=&mover;
 NiVector3 left{-37.f,-5.6f,0};LivingMount::Input command{};
 for(bool right:{false,true})for(bool third:{false,true}){
  player.third=third;Reset();NiVector3 side=left;if(right)side.x=-side.x;
  player.position={right?36.f:-36.f,70.9f,0};player.rotation.z=3.14f;
  mover.flags=ActorMover::kMoveFlag_Forward;
  assert(!Shoulder(&player,&horse,right,side,0));
  mover.flags|=ActorMover::kMoveFlag_Running;
  ExitClearance::clear=false;assert(!Shoulder(&player,&horse,right,side,0));
  ExitClearance::clear=true;assert(Shoulder(&player,&horse,right,side,0));
  assert(Current(20)==Move::Ordinary);command={};
  Drive(19,false,command,false);assert(!command.forward);
  Drive(19,true,command,false);assert(command.forward==1 && command.cap==kPlantSpeed);
  player.position={right?46.f:-46.f,-48.f,0};player.rotation.z=0;
  assert(Shoulder(&player,&horse,right,side,0)&&Current(19)==Move::Alongside);
  command={1};Drive(19,0,command,false);assert(command.forward==0);
  command={.5f};Drive(19,-1,command,false);assert(command.forward==.5f);
  ExitPoint(Move::Jog,right,0,side);
  assert(std::fabs(std::fabs(side.x)-48.3f)<.01f && std::fabs(side.y+20.2f)<.01f);
 }
 for(bool right:{false,true})for(float yaw:{0.f,.83f,-1.6f}){
  float sign=right?1.f:-1.f;
  auto point=[&](float side,float ahead){
   return NiVector3{sign*side*std::cos(yaw)+ahead*std::sin(yaw),
                    -sign*side*std::sin(yaw)+ahead*std::cos(yaw),0};
  };
  auto stand=point(37,-5.6f);Reset();
  auto place=[&](Move move){
   bool hop=move==Move::Hop;
   mover.flags=ActorMover::kMoveFlag_Forward|(hop?ActorMover::kMoveFlag_Running:ActorMover::kMoveFlag_Walking);
   player.position=hop?stand:point(46.013f,-116.178f);player.rotation.z=yaw+(hop?(-sign*1.57079633f):0.f);
   HorseFalls::rider={true,hkpCharacterState::kState_OnGround,{2.f*std::sin(player.rotation.z),2.f*std::cos(player.rotation.z),0},1};
   HorseFalls::sample={};
  };
  for(auto move:{Move::Walk,Move::Hop}){
   place(move);assert(Shoulder(&player,&horse,right,stand,yaw)&&Current(19)==move);
   command={1};Drive(19,0,command,false);assert(command.brake==1&&!command.forward);
   command={.8f};Drive(19,-1,command,false);assert(command.forward==.8f);
   for(unsigned veto=0;veto<11;++veto){
    Reset();place(move);ExitClearance::clear=true;HorseMount::ready=true;Drivables::RideContinuation::valid=true;
    if(veto==0)player.position.x+=50;
    if(veto==1)player.position.z+=30;
    if(veto==2)player.rotation.z+=3.14f;
    if(veto==3)HorseFalls::rider.state=hkpCharacterState::Air;
    if(veto==4)HorseFalls::rider.velocity={};
    if(veto==5)HorseFalls::sample.velocity={.9f,0,0};
    if(veto==6)HorseMount::ready=false;
    if(veto==7)ExitClearance::clear=false;
    if(veto==8)mover.flags=0;
    if(veto==9)Drivables::RideContinuation::valid=false;
    player.third=veto!=10;
    assert(!Shoulder(&player,&horse,right,stand,yaw)&&Current(19)==Move::Ordinary);
   }
   Drivables::RideContinuation::valid=true;player.third=true;
  }
  auto endpoint=stand;ExitPoint(Move::Quick,right,yaw,endpoint);
  auto expected=point(60.016f,-14.444f);
  assert(std::hypot(endpoint.x-expected.x,endpoint.y-expected.y)<.002f);
 }
 HorseFalls::sample={};ExitClearance::clear=true;HorseMount::ready=true;RideControls::held=false;RideControls::boost=true;speed=0;
 for(bool right:{false,true}){
  assert(!CheckDismount(&horse,right,true,0)&&Current(19)==Move::Quick);
  command={1};Drive(19,0,command,true);assert(command.brake==1&&!command.forward&&ReleaseVelocity(&horse).y==0);
  for(int veto=0;veto<7;++veto){
   HorseFalls::sample={};speed=0;RideControls::held=false;RideControls::boost=true;PlayerCharacter::GetSingleton()->third=true;ExitClearance::clear=true;HorseMount::ready=true;
   if(veto==0){RideControls::held=true;RideControls::boost=false;}
   if(veto==1)speed=10;
   if(veto==2)HorseFalls::sample.velocity={.3f,0,0};
   if(veto==3)ExitClearance::clear=false;
   if(veto==4)HorseMount::ready=false;
   if(veto==5)HorseFalls::sample.state=hkpCharacterState::Air;
   if(veto==6)PlayerCharacter::GetSingleton()->third=false;
   assert(CheckDismount(&horse,right,true,0)==(veto==1 || veto==2 || veto==5));
   assert(Current(19)==Move::Ordinary);
  }
  HorseFalls::sample={};PlayerCharacter::GetSingleton()->third=true;
 }
 RideControls::boost=false;
 for(int hz:{30,60,144}){
  PlayerCharacter::GetSingleton()->third=false;RideControls::held=true;speed=525.f;controller.chrContext.hkState=hkpCharacterState::kState_OnGround;
  assert(CheckDismount(&horse,false,true,0));
  for(int frame=0;speed>90.f;++frame){
   command={}; Drive(19,false,command,true);assert(command.brake==1 && command.forward==0);
   assert(CheckDismount(&horse,false,false,1.f/hz));
   speed-=480.f/hz;
  }
  assert(!CheckDismount(&horse,false,false,1.f/hz) && Current(19)==Move::Jog);
  command={};Drive(19,false,command,true);assert(command.forward==1 && command.cap==85.f);
  HorseFalls::sample={true,hkpCharacterState::kState_OnGround,{3,4,2},.5f};
  auto carry=ReleaseVelocity(&horse);assert(std::fabs(std::hypot(carry.x,carry.y)-85.f/70.f*.5f)<.001f&&carry.z==0);
  RideControls::held=false;assert(ReleaseVelocity(&horse).x==0);
  RideControls::held=true;speed=500;assert(CheckDismount(&horse,true,true,0));
  speed=84;ExitClearance::clear=false;
  assert(CheckDismount(&horse,true,false,1.f/hz)&&Current(19)==Move::Ordinary);
  speed=0; HorseFalls::sample={};
  assert(!CheckDismount(&horse,true,false,1.f/hz));
  ExitClearance::clear=true;
 }
 PlayerCharacter::GetSingleton()->third=true;
 for(bool sameID:{false,true})for(bool outerClear:{false,true}){
  Actor replacement;replacement.refID=sameID?horse.refID:29;
  speed=500;RideControls::held=true;RideControls::boost=false;HorseFalls::sample={};ExitClearance::clear=true;
  assert(CheckDismount(&horse,false,true,0));
  speed=80;
  ExitClearance::onLane=[&](){
   speed=0;RideControls::boost=true;
   assert(!CheckDismount(&replacement,true,true,0));
   assert(Current(replacement.refID)==Move::Quick);
   ExitClearance::clear=outerClear;
  };
  assert(CheckDismount(&horse,false,false,.016f));
  assert(Current(replacement.refID)==Move::Quick);
  assert(!CheckDismount(&horse,false,false,.016f));
  assert(Current(replacement.refID)==Move::Quick);
 }
 speed=500;RideControls::held=true;RideControls::boost=false;ExitClearance::clear=true;
 assert(CheckDismount(&horse,false,true,0));
 speed=80;ExitClearance::onLane=[](){Drivables::RideContinuation::valid=false;};
 assert(!CheckDismount(&horse,false,false,.016f)&&Current(horse.refID)==Move::Ordinary);
 Drivables::RideContinuation::valid=true;
 for(auto move:{Move::Ordinary,Move::Jog,Move::Quick}) for(bool right:{false,true}) for(int hz:{30,60,144}){
  using namespace RideTransition;
  approachRight=right; State state; bool jog=move==Move::Jog,quick=move==Move::Quick;RideControls::held=jog;RideControls::boost=quick;HorseFalls::sample={};
  speed=jog?85:0;HorseMount::duration=AuthoredExit(move)?Seconds(move):1.733333f;
  CheckDismount(&horse,right,true,0);assert(Current(19)==move);
  exitCameraPhase=0;HorseMount::phase=-1;commits=0;HorseMount::requests=0;
  state.timer=BeginHorseExitClip();
  NiVector3 landing;
  assert(HorseExitPhase(19,landing)==0 && landing.z==5 && HorseExitPhase(99,landing)==0);
  float previous=0,dt=1.f/hz;
  for(int frame=1;!commits;++frame){
   assert(frame<500);
   float sample=frame*dt-.24f;
   float duration=jog?kJogSeconds:quick?kQuickSeconds:right?1.700000f:1.733333f;
   HorseMount::phase=sample<0 ? -1.f : std::fmin(1.f,sample/duration);
   Update(state,dt);
   float phase=HorseExitPhase(19,landing);
   assert(phase>=previous && phase-previous<.04f);
   if(sample<0) assert(phase==0);
   if(HorseMount::phase>.5f) assert(phase>.49f);
   if(!jog && !quick && HorseMount::phase<.99f) assert(!commits);
   if(commits){
    if(jog)assert(sample>=.99f && sample<1.0491f);
    if(quick)assert(sample>=1.55f && sample<1.6333f);
    if(!jog&&!quick)assert(HorseMount::phase>=.99f);
   }
   previous=phase;
  }
  assert(commits==1 && HorseMount::requests==1 && previous==1 && standingExitValid);
  assert(std::fabs(landing.x-standingExit.x)<.01f && landing.z==standingExit.z);
  assert(std::fabs(landing.x-(right?1:-1)*(jog?48.3f:quick?60.016f:37.f))<.01f);
 }
 for(auto move:{Move::Ordinary,Move::Jog,Move::Quick})for(bool stalled:{true,false}){
  using namespace RideTransition;
  State state;RideControls::held=move==Move::Jog;RideControls::boost=move==Move::Quick;speed=RideControls::held?85:0;
  CheckDismount(&horse,false,true,0);assert(Current(19)==move);
  exitCameraPhase=0;commits=0;HorseMount::requests=0;HorseMount::duration=1.733333f;
  HorseMount::phase=stalled?.4f:-1.f;state.timer=BeginHorseExitClip();float previous=0;
  for(int tick=0;!commits;++tick){
   assert(tick<240);
   if(HorseBoarding::Current(19)==Move::Ordinary) speed=0;
   if(tick==2 && stalled) HorseMount::phase=.27f;
   if(tick==3 && stalled) HorseMount::phase=-1;
   Update(state,1.f/60.f);assert(exitCameraPhase>=previous);previous=exitCameraPhase;
  }
  assert(HorseMount::requests==(stalled||move==Move::Ordinary?1:2));
 }
 {
  using namespace RideTransition;
  State state;RideControls::held=false;RideControls::boost=false;speed=0;
  CheckDismount(&horse,false,true,0);commits=0;HorseMount::duration=1.733333f;
  state.timer=BeginHorseExitClip();HorseMount::phase=1;
  AiRideEnd::onGround=[&](){state.phase=2;state.vehicleID=99;};
  Update(state,.016f);
  assert(!commits && state.vehicleID==99);
  AiRideEnd::onGround={};
 }
 for(int hz:{30,60,144}) {
  float dt=1.f/hz;
  for(int reason=0;reason<6;++reason) {
   Reset();HorseFalls::sample={};HorseMount::ready=reason!=2;
   RideControls::held=reason>1;RideControls::boost=reason==1;ExitClearance::clear=reason!=3;
   speed=reason==5?-64.f:525.f;
   assert(CheckDismount(&horse,false,true,0));
   if(reason==4) { RideControls::held=false;assert(CheckDismount(&horse,false,false,dt)); }
   assert(Current(19)==Move::Ordinary);
   LivingMount::State motion{};motion.speed=speed;
   LivingMount::Params params{};params.topSpeed=710;params.acceleration=160;
   unsigned frames=0;
   while(CheckDismount(&horse,false,false,dt)) {
    assert(++frames<4u*hz && Current(19)==Move::Ordinary);
    command={1};Drive(19,-1,command,true);assert(command.brake==1 && command.forward==0);
    LivingMount::Step(motion,params,command,92.f,dt); speed=motion.speed;
   }
   assert(std::fabs(speed)<=.5f);
   for(int i=0;i<hz;++i){command={1};Drive(19,-1,command,true);assert(command.brake==1 && command.forward==0);}
   for(unsigned id:{0u,19u,99u}) {command={.7f};Drive(id,-1,command,false);assert(command.forward==.7f && !command.brake);}
   command={.7f};Drive(99,-1,command,true);assert(command.forward==.7f && !command.brake);
  }
  HorseMount::ready=true;ExitClearance::clear=true;RideControls::held=false;RideControls::boost=false;speed=NAN;
  controller.chrContext.hkState=hkpCharacterState::Air;
  assert(CheckDismount(&horse,false,true,0));for(int i=0;i<hz;++i)assert(CheckDismount(&horse,false,false,dt));
  speed=0;controller.chrContext.hkState=hkpCharacterState::kState_OnGround;
  assert(!CheckDismount(&horse,false,false,dt)&&Current(19)==Move::Ordinary);
  speed=NAN;assert(CheckDismount(&horse,false,true,0));int frames=0;while(CheckDismount(&horse,false,false,dt))assert(++frames<5*hz);
  assert(Current(19)==Move::Cancelled);
  speed=80;assert(CheckDismount(&horse,true,true,0));speed=NAN;controller.chrContext.hkState=hkpCharacterState::kState_Swimming;
  assert(!CheckDismount(&horse,true,false,dt)&&!CheckDismount(&horse,true,true,0));
  controller.chrContext.hkState=hkpCharacterState::kState_OnGround;
  speed=0;float camera=0;assert(!CheckDismount(&horse,true,true,0));
  assert(AdvanceExit(19,.944f,1.7333f,dt,camera)==ClipEnd::Playing);
  assert(AdvanceExit(19,-1,1.7333f,dt,camera)==ClipEnd::Landed);
  assert(!CheckDismount(&horse,true,true,0));camera=0;
  assert(AdvanceExit(19,.944f,1.7333f,dt,camera)==ClipEnd::Playing);
  int frozen=0;while(AdvanceExit(19,.944f,1.7333f,dt,camera)==ClipEnd::Playing)assert(++frozen<hz);
  assert(frozen*dt<.11f);
  for(bool boost:{false,true}) {
   speed=525;RideControls::held=true;RideControls::boost=boost;
   assert(CheckDismount(&horse,false,true,0) && Current(19)==Move::Checking);
   speed=85;assert(!CheckDismount(&horse,false,false,dt) && Current(19)==Move::Jog);
  }
  speed=85;RideControls::held=true;
  assert(!CheckDismount(&horse,true,true,0)&&Current(19)==Move::Jog);RideControls::held=false;
  assert(AdvanceExit(19,-1,kJogSeconds,dt,camera)==ClipEnd::Ordinary);
  assert(CheckDismount(&horse,true,false,dt));
 }
 {
  using namespace RideTransition;
  State state; speed=NAN;RideControls::held=false;RideControls::boost=false;HorseFalls::sample={};
  HorseTethers::pending=true;
  assert(CheckDismount(&horse,false,true,0));HorseMount::requests=0;commits=0; state.timer=-1;
  for(int frame=0;state.phase==6;++frame){assert(frame<255);Update(state,1.f/60);}
  assert(!commits && !HorseMount::requests && state.phase==0 && !HorseTethers::pending && !standingExitValid);
  speed=0;RideControls::boost=false;assert(!CheckDismount(&horse,false,true,0));state.phase=6;
  HorseMount::phase=.944f;state.timer=BeginHorseExitClip();Update(state,1.f/60);assert(!commits);
  HorseMount::phase=-1;Update(state,1.f/60);assert(commits==1 && standingExitValid);
 }
 for(int veto=0;veto<6;++veto){
  speed=veto==0?15:85; HorseTethers::pending=veto==1;HorseMount::action=veto==2;HorseMount::ready=veto!=3;
  RideControls::held=veto!=4;controller.chrContext.hkState=veto==5?hkpCharacterState::Air:hkpCharacterState::kState_OnGround;
  assert(CheckDismount(&horse,false,true,0)&&Current(19)==Move::Ordinary);
 }
}
'''
with TemporaryDirectory() as directory:
    src = Path(directory) / 'boarding.cpp'
    exe = src.with_suffix('')
    src.write_text('#include <initializer_list>\n' + fixture + production[production.index('namespace Drivables::HorseBoarding'):] + exit_fixture + exit_path + dispatch + 'if(state.phase==2 && !state.acted){++commits;state.acted=true;} } }\n' + checks)
    subprocess.run(['g++','-std=c++20','-O2','-Wall','-Werror','-I',str(root),str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('walk, hop, shoulder, alongside, jog and quick: sided origins, controls, terrain, POV, camera and fallbacks pass at 30/60/144 Hz')
