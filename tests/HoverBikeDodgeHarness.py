"""Exercise production dodge publication with native cast results supplied at its boundary."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/FlightShadow.cpp').read_text()
start = source.index('\tstatic void ApplyDodge(')
function = source[start:source.index('\n\tstatic void Configure(', start)]
code = r'''
#include "drivables/Config.h"
#include "dynamics/HoverBikeDodge.h"
#include "dynamics/FlightPlanner.h"
#include "dynamics/HoverBikeContact.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using FlightPlanner::Snapshot;
using FlightPlanner::Command;
struct TESObjectREFR {};
namespace Drivables {
struct VehicleSessionState {
 Config cfg; HoverBikeDodge::State hoverDodge; FlightPlanner::State flight;
 bool driveActive=true,passiveMotion=false,engineOn=true;
 unsigned vehRefID=123;
};
}
FlightPlanner::FlightScheduler s_sched;
FlightPlanner::Params s_params;
struct {unsigned publishRefused=0,publishInvalid=0,localMoves=0,lastPublishRef=0,contactSlides=0,contactSteps=0;FlightShell::Vec3 lastPublishNormal;HoverBikeContact::State contactRide;} s_diag[1];
int s_queryParams=0,calls=0,blocked=0;
FlightShell::CastResult response;
FlightShell::CastRequest requests[5];
namespace FlightQuery {
bool Execute(TESObjectREFR*,const FlightShell::CastRequest& q,FlightShell::CastResult& r,int){
 assert(calls<5);requests[calls++]=q;r=response;
 if(blocked==calls)r.hasObstruction=true;
 return r.valid;
}
}
void Log(const char*,...){}
'''
code += function
code += r'''
void Tap(HoverBikeDodge::State& s,bool left=true){
 HoverBikeDodge::Input(s,left,!left,true,.016f);
 HoverBikeDodge::Input(s,false,false,true,.06f);
 HoverBikeDodge::Input(s,left,!left,true,.06f);
}
bool Near(float a,float b){return std::fabs(a-b)<.001f;}
int main(){
 using namespace HoverBikeDodge;
 State input;Tap(input);assert(input.pending&&input.direction==-1);
 input=State();Input(input,true,false,true,.016f);
 for(int i=0;i<90;++i)Input(input,true,false,true,.016f);
 assert(!Busy(input));
 Input(input,false,false,true,.016f);Input(input,true,false,true,.016f);assert(!Busy(input));
 input=State();Input(input,true,true,true,.016f);Input(input,false,false,true,.016f);
 Input(input,true,false,true,.016f);assert(!Busy(input));
 Input(input,true,false,false,.016f);Input(input,true,false,true,.016f);assert(!Busy(input));
 for(float hz:{30.f,60.f,144.f})for(int direction:{-1,1})for(float distance:{.5f,2.16f,4.f}){
  Drivables::VehicleSessionState b;b.cfg.hoverBike=b.cfg.motorcycle=b.cfg.hoverRigidFlight=1;
  b.cfg.hoverDodgeDistance=distance;
  Snapshot snap;snap.yaw=.7f;snap.velocity={std::sin(.7f)*12,std::cos(.7f)*12,-3};
  Tap(b.hoverDodge,direction<0);assert(b.hoverDodge.pending);
  Command cmd;cmd.mode=FlightPlanner::kCruise;cmd.linearVelocity=snap.velocity;cmd.verticalAccel=9;
  float travel=0,dt=1/hz;int frames=0;
  while(Busy(b.hoverDodge)){
   calls=blocked=0;response={};response.valid=true;
   ApplyDodge(b,nullptr,snap,cmd,true,dt);
   b.cfg.hoverDodgeDistance=1;b.cfg.hoverDodgeCooldown=10;
   assert(cmd.linearVelocity.z==-3&&cmd.verticalAccel==9);
   if(calls)travel+=(cmd.linearVelocity.x*std::cos(.7f)-cmd.linearVelocity.y*std::sin(.7f))*dt*70;
   if(calls){
    assert(calls==2&&requests[0].shape==FlightShell::kShapeYawEnvelope);
    assert(Near(cmd.linearVelocity.x*std::sin(.7f)+cmd.linearVelocity.y*std::cos(.7f),12));
    assert(cmd.yawRate==0);
   }
   assert(++frames<70);
  }
  assert(Near(travel,direction*distance*70));
  assert(b.hoverDodge.cooldownSeconds==2);
  assert(b.hoverDodge.serial==1);Tap(b.hoverDodge);assert(!Busy(b.hoverDodge));
 }
 for(int failure=0;failure<9;++failure){
  Drivables::VehicleSessionState b;b.cfg.hoverBike=b.cfg.motorcycle=b.cfg.hoverRigidFlight=1;
  Snapshot snap;snap.velocity={0,12,-2};Command cmd;cmd.mode=FlightPlanner::kCruise;
  cmd.linearVelocity=snap.velocity;Tap(b.hoverDodge);
  calls=blocked=0;response={};response.valid=true;
  if(failure==0)response.valid=false;
  if(failure==1)response.trafficVeto=true;
  if(failure==2)response.startOverlap=true;
  if(failure==3)blocked=1;
  if(failure==4)blocked=2;
  if(failure==5)b.passiveMotion=true;
  if(failure==6)b.engineOn=false;
  if(failure==7)cmd.mode=FlightPlanner::kHardBlocked;
  ApplyDodge(b,nullptr,snap,cmd,failure!=8,.016f);
  assert(!Busy(b.hoverDodge)&&b.hoverDodge.serial==0);
  assert(cmd.linearVelocity.x==0&&cmd.linearVelocity.y==12&&cmd.linearVelocity.z==-2);
 }
 {
  Drivables::VehicleSessionState b;b.cfg.hoverBike=b.cfg.motorcycle=b.cfg.hoverRigidFlight=1;
  Snapshot snap;snap.velocity={0,12,-2};Command cmd;cmd.mode=FlightPlanner::kCruise;
  cmd.linearVelocity=snap.velocity;Tap(b.hoverDodge,false);
  calls=blocked=0;response={};response.valid=true;
  ApplyDodge(b,nullptr,snap,cmd,true,.016f);assert(b.hoverDodge.active&&cmd.linearVelocity.x>0);
  calls=0;response.trafficVeto=true;
  ApplyDodge(b,nullptr,snap,cmd,true,.016f);
  assert(!Busy(b.hoverDodge)&&Near(cmd.linearVelocity.x,0)&&cmd.linearVelocity.y==12&&cmd.linearVelocity.z==-2);
 }
 {
  Drivables::VehicleSessionState b;b.cfg.hoverBike=b.cfg.motorcycle=b.cfg.hoverRigidFlight=1;
  Snapshot snap;snap.velocity={0,12,0};Command cmd;cmd.mode=FlightPlanner::kCruise;
  cmd.linearVelocity=snap.velocity;Tap(b.hoverDodge,false);
  calls=blocked=0;response={};response.valid=true;
  ApplyDodge(b,nullptr,snap,cmd,true,.016f);
  cmd.linearVelocity.y=6;calls=0;
  ApplyDodge(b,nullptr,snap,cmd,true,.016f);assert(cmd.linearVelocity.y==6);
  b.hoverDodge.remaining=0;calls=0;cmd.linearVelocity.x=2;
  ApplyDodge(b,nullptr,snap,cmd,true,.016f);assert(calls==0&&!Busy(b.hoverDodge));
  assert(cmd.linearVelocity.x==2&&cmd.linearVelocity.y==6);
 }
 for(int failure=0;failure<5;++failure){
  Drivables::VehicleSessionState b;Snapshot snap;snap.hasBody=true;snap.proxyRefID=123;snap.position={10,20,30};
  Command cmd;cmd.mode=FlightPlanner::kCruise;cmd.linearVelocity={3,12,1};cmd.yawRate=.5f;
  calls=blocked=0;response={};response.valid=true;
  if(failure==1)response.valid=false;
  if(failure==2)response.hasObstruction=true;
  if(failure==3)response.trafficVeto=true;
  if(failure==4)response.startOverlap=true;
  CheckPublication(b,nullptr,snap,cmd,.016f);assert(calls>=1&&calls<=3);
  assert(Near(requests[0].endPos.y,20+12*.016f*70));
  if(failure)assert(cmd.linearVelocity.x==0&&cmd.linearVelocity.y==0&&cmd.yawRate==.5f);
  else assert(cmd.linearVelocity.x==3&&cmd.linearVelocity.y==12&&cmd.yawRate==.5f);
 }
 for(int obstruction=0;obstruction<3;++obstruction){
  Drivables::VehicleSessionState b;Snapshot snap;
  snap.hasBody=true;snap.proxyRefID=123;snap.requestedVelocity={.18f,0,0};
  s_params.hoverbikeFlow=true;
  FlightPlanner::BeginFrame(b.flight,s_params,snap,2);
  for(unsigned i=0;i<b.flight.requestCount;++i){
   FlightShell::CastResult clear;clear.valid=true;
   FlightPlanner::ConsumeResult(b.flight,s_params,i,clear);
  }
  b.flight.plan.valid=false;b.flight.ladderExhausted=true;b.flight.speedCap=0;
  Command cmd=FlightPlanner::FinishFrame(b.flight,s_params,.016f);
  assert(cmd.mode==FlightPlanner::kCruise&&cmd.linearVelocity.x>0);
  calls=blocked=0;response={};response.valid=obstruction!=2;
  response.hasObstruction=obstruction==1;response.obstructionRefID=456;
  unsigned moves=s_diag[0].localMoves;
  CheckPublication(b,nullptr,snap,cmd,.016f);
  assert(calls>=1&&calls<=3&&!b.flight.plan.valid);
  if(obstruction)assert(cmd.linearVelocity.x==0&&cmd.mode==FlightPlanner::kCruise);
  else assert(cmd.linearVelocity.x>0&&s_diag[0].localMoves==moves+1);
  if(obstruction==1)assert(s_diag[0].lastPublishRef==456);
 }
 puts("PASS exhausted route can move locally only after a fresh clear cast; wall and invalid casts stop it");
 for(float cooldown:{0.f,10.f}){
  State s;Tap(s);Aim(s,0,{},2.16f,cooldown);Commit(s,.016f);
  assert(s.cooldown==cooldown&&Near(s.sideSpeed,5.4f));
  Cancel(s);Input(s,false,false,true,.016f);Tap(s);assert(Busy(s)==(cooldown==0));
 }
 {
  Drivables::VehicleSessionState b;b.cfg.hoverBike=b.cfg.motorcycle=b.cfg.hoverRigidFlight=1;
  Snapshot snap;snap.hasBody=true;snap.proxyRefID=123;snap.velocity={0,12,0};
  b.flight.safetyBlocked=true;
  Command cmd;cmd.mode=FlightPlanner::kCruise;cmd.linearVelocity=snap.velocity;
  s_params.hoverbikeContact=true;Tap(b.hoverDodge,false);
  calls=blocked=0;response={};response.valid=true;
  ApplyDodge(b,nullptr,snap,cmd,true,.016f);
  assert(calls==0&&b.hoverDodge.active&&cmd.linearVelocity.x>0&&cmd.linearVelocity.y==12);
  blocked=1;response.obstructionNormal={-1,0,0};
  CheckPublication(b,nullptr,snap,cmd,.016f);
  assert(calls==2&&cmd.linearVelocity.x==0&&cmd.linearVelocity.y==12);
  s_params.hoverbikeContact=false;
 }
 puts("PASS contact-mode dodge beside a wall shares final casts and preserves forward glide");
 FlightPlanner::SessionNeed needs[FlightPlanner::kMaxSessions];
 FlightPlanner::SessionGrant grants[FlightPlanner::kMaxSessions];
 for(unsigned i=0;i<FlightPlanner::kMaxSessions;++i){needs[i].key=i+1;needs[i].supportDue=true;needs[i].candidateReserve=3;}
 FlightPlanner::SchedulerPlan(s_sched,needs,FlightPlanner::kMaxSessions,grants,kCastReserve);
 unsigned total=kCastReserve;for(auto grant:grants)total+=grant.tokens;
 assert(total<=FlightPlanner::kFrameCastCeiling);
 puts("PASS dodge tap/hold/cooldown, both directions at 30/60/144Hz, forward and vertical preservation, blocked/invalid/traffic casts, authority gates and global cast budget");
}
'''
if 'engineDemand.running' in source:
    engine_header = (root / 'drivables/EngineDemand.h').read_text()
    engine_state = engine_header[engine_header.index('\tstruct State\n'):engine_header.index('\n\tstruct Outputs')]
    code = code.replace('struct VehicleSessionState {',
        'namespace EngineDemand {\n' + engine_state + '\n}\nstruct VehicleSessionState {', 1)
    code = code.replace('bool driveActive=true,passiveMotion=false,engineOn=true;', 'bool driveActive=true,passiveMotion=false;EngineDemand::State engineDemand{0,true};')
    code = code.replace('b.engineOn', 'b.engineDemand.running')

with tempfile.TemporaryDirectory(prefix='hover-dodge-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(code)
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined'])]:
        exe = path / name
        subprocess.run(['g++', '-std=c++17', '-I', str(root), *flags,
                        str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
