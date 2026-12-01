"""Check bicycle entry geometry and the existing transition exit handoff."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def function(text, name):
    match = re.search(r'\b' + name + r'\([^;{]*\)\s*\{', text)
    start = text.rfind('\n', 0, match.start()) + 1
    end, depth = text.index('{', match.start()) + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


boarding = (root / 'drivables/CycleBoarding.cpp').read_text()
rider = (root / 'drivables/RiderAnim.cpp').read_text()
transition = (root / 'drivables/RideTransition.cpp').read_text()
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include "dynamics/CycleTransitionFit.h"
#include "drivables/CycleBoarding.h"
using UInt32=unsigned;
struct NiVector3 {float x=0,y=0,z=0;};
constexpr unsigned kFormType_TESIdleForm=72;
struct TESForm {unsigned refID=123,typeID=kFormType_TESIdleForm;};
struct TESIdleForm:TESForm{};
struct TESObjectREFR:TESForm{NiVector3 position,rotation;};
struct Actor{};struct PlayerCharacter:Actor{static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}bool IsThirdPerson(){return true;}};
struct Config{bool bicycle=true,riderViewModel=true,bicycleAnimPack=true,motorcycle=false,deckPropulsion=false;unsigned bodyIdleLow=1;float riderSideOffset=0,riderFwdOffset=-26,riderZOffset=6,bicycleAnimZ=0;};
Config config;TESIdleForm form;TESObjectREFR vehicle;bool haveForm=true,hull=false,haveProfile=true,clips=true,active=true,pending=true,current=true;
TESForm* LookupForm(unsigned){return haveForm?&form:nullptr;}
namespace OneBody {bool IsHull(unsigned){return hull;}}
namespace CycleAnim {
 bool Active(){return active;}bool TransitionActive(){return pending;}float TransitionSeconds(){return 1.7f;}
 bool TransitionAvailable(TESIdleForm*){return clips;}
 float requestedSpeed=0;float BeginDismount(PlayerCharacter*,float speed){requestedSpeed=speed;return 1.7f;}
 struct Rider{bool active=false,pending=false;float rate=-1,speed=0;};
 bool Active(const Rider& r){return r.active;}bool TransitionActive(const Rider& r){return r.active&&r.pending;}
 float BeginDismount(Rider& r,Actor*,float speed,float rate){r.speed=speed;r.rate=rate;return 1.7f;}
}
namespace Drivables {
Config* ProfileForVehicle(TESObjectREFR*){return haveProfile?&config:nullptr;}
UInt32 SiblingFormID(TESObjectREFR*,UInt32 value){return value;}
}
'''
fixture += boarding[boarding.index('namespace Drivables::CycleBoarding'):]
fixture += r'''
namespace Drivables {
struct Bank{struct {bool enteringCar=false;} transition;CycleAnim::Rider cycle;};Bank s_playerSession,other,*s_cur=&s_playerSession;
#define s_cycleAnim (s_cur->cycle)
struct {float forward=0;} s_dynamics;
struct {bool active=false;} s_carAnim;
namespace CarAnim {bool TransitionAvailable(decltype(s_carAnim)&){return false;}float BeginDismount(decltype(s_carAnim)& r,Actor*,float){return r.active?2:0;}float TransitionSeconds(decltype(s_carAnim)&){return 2;}bool TransitionActive(decltype(s_carAnim)&){return false;}}
namespace RideContinuation {int Capture(Actor*){return 0;}bool Current(int){return current;}}
void HolsterCarDriverWeapon(Actor*){}
bool IsPlayerRider(Actor* actor){return actor==PlayerCharacter::GetSingleton();}
float BeginSeatedRiderDismount(Actor*,float=0);
'''
fixture += '\n'.join(function(rider, name) for name in
                     ('BeginSeatedRiderDismount', 'SeatedRiderTransitionSeconds', 'SeatedRiderTransitionActive'))
fixture += r'''
namespace RideTransition {
struct State{unsigned phase=7;float timer=1.7f;bool acted=false;};
unsigned commits=0;NiVector3 lastExit;float lastYaw=0;State* reentered=nullptr;
namespace Access {
struct Ride{unsigned vehicleID=123;};Ride ReadRide(){return {};}
Config& CurrentConfig(){return config;}
void CommitCarExit(PlayerCharacter*,const NiVector3* exit,float yaw,bool){++commits;assert(exit);lastExit=*exit;lastYaw=yaw;if(reentered)*reentered={};}
}
TESObjectREFR* ResolveVehicleRef(unsigned){return &vehicle;}
bool StandingPoint(TESObjectREFR* ref,NiVector3& feet,float& yaw){return CycleBoarding::StandingPoint(ref,feet,yaw);}
constexpr int kCameraTraceDismount=0;
void ArmCameraTrace(int,bool){}void TraceCameraHandoff(const char*){}void Log(const char*,...){}
bool BeginCameraTransition(int,TESObjectREFR*,const Config&,bool){return true;}
'''
fixture += function(transition, 'CompleteCarExit') + '}\n}\n'
fixture += r'''
int main(){
 using namespace Drivables;
 NiVector3 feet;float yaw;
 assert(CycleBoarding::Available(&vehicle));
 for(bool* flag:{&config.bicycle,&config.riderViewModel,&config.bicycleAnimPack}){*flag=false;assert(!CycleBoarding::Available(&vehicle));*flag=true;}
 for(bool* flag:{&config.motorcycle,&config.deckPropulsion}){*flag=true;assert(!CycleBoarding::Available(&vehicle));*flag=false;}
 for(bool* flag:{&haveForm,&haveProfile,&clips}){*flag=false;assert(!CycleBoarding::Available(&vehicle));*flag=true;}
 form.typeID=0;assert(!CycleBoarding::Available(&vehicle));form.typeID=kFormType_TESIdleForm;
 assert(!CycleBoarding::Available(nullptr)&&!CycleBoarding::StandingPoint(nullptr,feet,yaw));
 vehicle.position={100,200,300};
 assert(CycleBoarding::StandingPoint(&vehicle,feet,yaw));
 assert(std::fabs(feet.x-(100+CycleTransition::kStandingSide))<.0001f);
 assert(std::fabs(feet.y-(174+CycleTransition::kStandingForward))<.0001f);
 assert(std::fabs(feet.z-(326+CycleTransition::kStandingHeight))<.0001f);
 for(bool isHull:{false,true})for(float angle:{0.f,.7f,1.57079633f,3.14159265f,5.8f}){
  hull=isHull;vehicle.rotation.z=angle;
  NiVector3 left,right,chosen;float heading,otherYaw;bool side=false;
  assert(CycleBoarding::ApproachPoint(&vehicle,false,left,heading));
  assert(CycleBoarding::ApproachPoint(&vehicle,true,right,otherYaw));
  float separation=(right.x-left.x)*std::cos(heading)-(right.y-left.y)*std::sin(heading);
  assert(separation>120&&separation<130);
  for(bool wantRight:{false,true}){
   const auto& point=wantRight?right:left;
   assert(CycleBoarding::NearestApproach(&vehicle,point,side,chosen,otherYaw)&&side==wantRight);
   assert(std::hypot(chosen.x-point.x,chosen.y-point.y)<.0001f);
   NiVector3 standing;assert(CycleBoarding::StandingPoint(&vehicle,standing,otherYaw,wantRight));
   assert(std::fabs(std::hypot(point.x-standing.x,point.y-standing.y)-48)<.0001f);
  }
 }
 vehicle.rotation.z=0;
 hull=true;assert(CycleBoarding::StandingPoint(&vehicle,feet,yaw));
 assert(std::fabs(feet.x-(74+CycleTransition::kStandingForward))<.0001f);
 assert(std::fabs(feet.y-(200-CycleTransition::kStandingSide))<.0001f);
 vehicle.rotation.z=std::numeric_limits<float>::quiet_NaN();assert(!CycleBoarding::StandingPoint(&vehicle,feet,yaw));vehicle.rotation.z=0;
 auto pc=PlayerCharacter::GetSingleton();Actor npc;
 assert(BeginSeatedRiderDismount(pc)==1.7f&&BeginSeatedRiderDismount(&npc)==0);
 s_dynamics.forward=.8f;assert(BeginSeatedRiderDismount(pc)>0&&CycleAnim::requestedSpeed==.8f);
 s_dynamics.forward=-.8f;assert(BeginSeatedRiderDismount(pc)>0&&CycleAnim::requestedSpeed==-.8f);
 s_dynamics.forward=.7f;assert(BeginSeatedRiderDismount(pc)>0);
 assert(SeatedRiderTransitionActive()&&SeatedRiderTransitionSeconds()==1.7f);
 s_cur=&other;assert(!SeatedRiderTransitionActive()&&SeatedRiderTransitionSeconds()==0);
 //an npc rider swings off on its own bank's machine at the rate its stop asks, never the player's
 other.cycle.active=true;s_dynamics.forward=.1f;CycleAnim::requestedSpeed=0;
 assert(BeginSeatedRiderDismount(&npc,1.5f)==1.7f&&other.cycle.rate==1.5f&&other.cycle.speed==.1f&&CycleAnim::requestedSpeed==0);
 assert(!SeatedRiderTransitionActive());other.cycle.pending=true;assert(SeatedRiderTransitionActive());
 other.cycle=CycleAnim::Rider();s_cur=&s_playerSession;
 using namespace RideTransition;
 State state;assert(!CompleteCarExit(state)&&!commits);
 pending=false;assert(CompleteCarExit(state)&&commits==1&&state.phase==2&&state.timer==0&&state.acted);
 assert(std::fabs(lastExit.x-(74+CycleTransition::kStandingForward))<.0001f);
 assert(!CompleteCarExit(state)&&commits==1);
 state.phase=7;reentered=&state;assert(CompleteCarExit(state)&&commits==2&&state.phase==7&&!state.acted);
 puts("PASS bicycle profile/asset gates, standing geometry, low-speed exit, NPC isolation and one-shot callback-safe exit handoff");
}
'''
fixture = '#include <initializer_list>\n' + fixture
with tempfile.TemporaryDirectory(prefix='cycle-boarding-') as directory:
    cpp, exe = Path(directory) / 'boarding.cpp', Path(directory) / 'boarding'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-no-pie',
                    '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
