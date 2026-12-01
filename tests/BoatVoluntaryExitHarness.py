"""Exercise both production voluntary exit routes without the game executable."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'Drivables.cpp').read_text()
source = source.replace('RideTransition::BeginExit(s_cur->transition)', 'BeginDismount()')


def block(start):
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


api = block(source.index('\tbool DismountPlayer()'))
key_start = source.index('\t\t\tif (exitKey && !s_prevExitKey && !s_mountPhase && !Racing::Hold(veh->refID))',
    source.index('bool exitKey = RideControls::Held(RideControls::Action::Exit);'))
key = block(key_start)
fixture = r'''
#include <cassert>
#include <cstdio>
struct Actor {unsigned refID=1;} hull;
using TESObjectREFR=Actor;
struct {bool driving=true;} s_playerSession;
struct {bool boat=false,livingMount=false,hopper=false;} s_cfg;
struct {int hopper=0,controllerSupport=0;} bank, *s_cur=&bank;
struct {float forward=0,left=0;} s_dynamics;
float s_fVertVel=0;bool s_airborne=false,s_rollover=false;
struct {bool active=false;} s_hkRollover;
TESObjectREFR* GetCrosshairRef(){return nullptr;}
bool HkActive(){return true;}
namespace HopperRuntime {bool SettledForGate(int,int,float,float,float,bool,bool){return true;}}
namespace HopperGateTransit {bool TryActivate(unsigned,unsigned,bool){assert(false);return false;}}
struct BankScope {BankScope(decltype(s_playerSession)*){}};
bool s_prevExitKey=false;
unsigned s_mountPhase=0, begins=0, captures=0, bails=0, resolves=0;
namespace Racing {bool held=false;bool Hold(unsigned){return held;}}
namespace VehicleBailout {enum Kind {kSafe,kRagdoll,kFatal};}
VehicleBailout::Kind speedOutcome=VehicleBailout::kSafe;
struct BailoutSnapshot {struct {VehicleBailout::Kind kind;} outcome;};
Actor* ResolveVehicle(){++resolves;return &hull;}
BailoutSnapshot CaptureBailout(Actor*){++captures;return {{speedOutcome}};}
void BeginDismount(){++begins;}
void ApplyMovingBailout(BailoutSnapshot){++bails;}
namespace PlayerSeat {unsigned leaves=0;bool seated=false;bool Leave(const char*){++leaves;return seated;}}
'''
tests = r'''
bool Key(bool exitKey){Actor* veh=&hull;
KEY_BLOCK
s_prevExitKey=exitKey;return true;
}
int main(){
    for(auto outcome:{VehicleBailout::kSafe,VehicleBailout::kRagdoll,VehicleBailout::kFatal}){
        speedOutcome=outcome;s_cfg.boat=true;begins=captures=bails=resolves=0;
        assert(DismountPlayer());assert(begins==1&&!captures&&!bails&&!resolves);
        s_prevExitKey=false;Key(true);assert(begins==2&&!captures&&!bails);
        Key(true);assert(begins==2);
        Key(false);Key(true);assert(begins==3);
        s_mountPhase=1;Key(false);Key(true);assert(begins==3);s_mountPhase=0;
        //nobody leaves a ride the race is holding on its grid, and a key held through the start still needs a fresh press
        Racing::held=true;Key(false);Key(true);assert(begins==3);
        Racing::held=false;Key(true);assert(begins==3);Key(false);Key(true);assert(begins==4);begins=3;
        s_cfg.boat=false;begins=captures=bails=0;s_prevExitKey=false;
        assert(DismountPlayer());Key(true);
        assert(captures==2);
        assert(begins==(outcome==VehicleBailout::kSafe?2u:0u));
        assert(bails==(outcome==VehicleBailout::kSafe?0u:2u));
    }
    s_cfg.livingMount=true;begins=captures=bails=0;
    assert(DismountPlayer());assert(begins==1&&!captures&&!bails);
    s_playerSession.driving=false;assert(!DismountPlayer());assert(begins==1);
    //on foot the call reaches a passenger seat, a seated player leaves it
    assert(PlayerSeat::leaves==1);PlayerSeat::seated=true;assert(DismountPlayer()&&PlayerSeat::leaves==2&&begins==1);
    puts("PASS: boats take normal deck exit at every bailout speed; both API/key paths, edge gating, cars and mounts");
}
'''.replace('KEY_BLOCK', key)
with TemporaryDirectory(prefix='boat-voluntary-exit-') as tmp:
    cpp, exe = Path(tmp) / 'exit.cpp', Path(tmp) / 'exit'
    cpp.write_text('#include <initializer_list>\n' + fixture + api + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-fsanitize=undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
