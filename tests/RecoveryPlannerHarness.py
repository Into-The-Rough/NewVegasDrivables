"""Run the production manual planner with placement queries stubbed."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/VehicleRecovery.cpp').read_text()
planner = source[source.index('\tstatic bool PlanManualRecovery'):source.index('\n\tUInt32 PlayerRecoveryVehicle')]
fixture = r'''
#include "drivables/RecoveryPolicy.h"
#include "dynamics/FlightShellTypes.h"
#include <cassert>
#include <climits>
#include <cstdio>
struct TESObjectREFR {};
struct hkMatrix3x4 { float cr[3][4]{}; };
struct Session { RecoveryPolicy::State recovery; } session;
auto s_cur=&session;
bool searchClear=true,searchInPlace=false,placementClear=true;
unsigned searchCalls=0,placementCalls=0;
bool FindStuckRecovery(TESObjectREFR*,const RecoveryPolicy::State& state,RecoveryPolicy::Pose& target,hkMatrix3x4& rotation,bool& inPlace){
 ++searchCalls; target=state.latest.pose; if(!searchInPlace) target.y-=140; rotation.cr[2][2]=.97f; inPlace=searchInPlace; return searchClear;
}
bool ManualTarget(TESObjectREFR*,const RecoveryPolicy::Pose& at,RecoveryPolicy::Pose& target,unsigned& budget,
 hkMatrix3x4* =nullptr,FlightShell::Vec3* =nullptr,bool* =nullptr,bool =false){
 ++placementCalls; if(!budget)return false;--budget;target=at;return placementClear;}
bool WalkRightTarget(TESObjectREFR*,const RecoveryPolicy::Pose&,const FlightShell::Vec3&,RecoveryPolicy::Pose&,hkMatrix3x4&){return false;}
'''
checks = r'''
int main(){
 using namespace RecoveryPolicy;
 TESObjectREFR vehicle; Pose target; unsigned index=0; hkMatrix3x4 rotation; bool escaped=true,seated=true;
 session.recovery.latest.pose={10,20,30,.2f};
 auto run=[&](Action action,Reason reason){searchCalls=placementCalls=0;return PlanManualRecovery(&vehicle,{action,reason},target,index,&rotation,&escaped,&seated);};
 assert(run(Action::Reset,Reason::Spin) && !escaped && !seated && !searchCalls && !placementCalls && target.y==20);
 assert(run(Action::Right,Reason::Flipped) && !escaped && !seated && !searchCalls && placementCalls==1);
 //a stuck car is handed to the search, which owns reseat, breadcrumbs and open ground alike
 assert(run(Action::Backtrack,Reason::Stuck) && escaped && !seated && searchCalls==1 && !placementCalls);
 assert(index==UINT_MAX && target.y==-120 && rotation.cr[2][2]==.97f);
 searchInPlace=true;
 assert(run(Action::Backtrack,Reason::Stuck) && escaped && seated && target.y==20);
 searchInPlace=false;
 //the request path can plan without an output rotation; commit will obtain it again
 assert(PlanManualRecovery(&vehicle,{Action::Backtrack,Reason::Stuck},target,index));
 //a failed search is final; there is no second, stricter planner behind it
 searchClear=false; session.recovery.count=1; session.recovery.trail[0].pose={10,150,30,.2f};
 assert(!run(Action::Backtrack,Reason::Stuck) && searchCalls==1 && !placementCalls);
 searchClear=true;
 //a car falling through the world goes back to the newest place it stood
 assert(run(Action::Backtrack,Reason::Void) && !escaped && !searchCalls && placementCalls==1 && index==0 && target.y==150);
 assert(run(Action::Backtrack,Reason::Invalid) && !escaped && !searchCalls && placementCalls==1);
 placementClear=false;
 assert(!run(Action::Backtrack,Reason::Void) && placementCalls==1);
 session.recovery={}; auto& stuck=session.recovery;
 stuck.initialized=true; stuck.latest.valid=stuck.latest.available=stuck.latest.supported=stuck.latest.powered=true;
 stuck.latest.up=.98f; stuck.settled=stuck.still=2.54f; stuck.demand=.62f;
 auto firstPress=Classify(stuck,stuck.latest);
 assert(firstPress.action==Action::Backtrack && firstPress.reason==Reason::Stuck);
 searchCalls=0;
 assert(PlanManualRecovery(&vehicle,firstPress,target,index,&rotation,&escaped) && escaped && searchCalls==1);
 puts("recovery planner: in-place reset and righting stay separate; stuck goes to the ranked search only, which carries rotation and seat; void and invalid fall back to the newest breadcrumb");
}
'''
with TemporaryDirectory() as directory:
    cpp = Path(directory) / 'planner.cpp'
    cpp.write_text(fixture + planner + checks)
    for flags, name in ((['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')):
        binary = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
