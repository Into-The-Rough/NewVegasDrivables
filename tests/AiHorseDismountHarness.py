"""Reproduce a completed horse dismount returning to the seat update."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess
from SuspensionFixtureSchema import legacy_bank_schema
import RideStopFixture

root = Path(__file__).resolve().parents[1]
source = (root / 'Drivables.cpp').read_text()
source = legacy_bank_schema(source, ('planarMotion',))


def block(signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


hold = block('static void AiHorseSeatHold(UInt32 index, Actor* mount, float dt)\n\t{')
stop_ride = block('static void StopAiRide(bool careen = false)')
update = block('static void UpdateAiLivingMount(')
prologue = re.search(r'Actor\* npc = [^;]+;', update)[0] + '\n' + re.search(r'const bool native = [^;]+;', update)[0]
start = update.index('\t\tif (native) {')
end = update.index('\t\t//a race rider', start)
dispatch = prologue + '\n' + update[start:end]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include "drivables/RideStop.h"
using namespace Drivables;
using UInt32=unsigned;
constexpr unsigned kMaxAiSessions=8, kRide_Companion=4, kRide_Traveller=5, kEnd_Stopped=0;
constexpr unsigned kFormType_TESObjectREFR=0x3A;
using UInt8=unsigned char;
struct Actor {unsigned refID=1;struct {float z=0;} rotation;@CONFIDENCE@};
struct TESForm {unsigned refID=0,typeID=0;bool IsActor() const {return false;}};
struct TESObjectREFR : TESForm {struct {float x=0,y=0,z=0;} position;void* parentCell=nullptr;};
TESForm* LookupForm(unsigned){return nullptr;}
struct Config {unsigned livingMount=1,havokDrive=0;@CONFIG@};
bool IsVtolAircraft(const Config& c){return c.vtol;}
struct Bank {@BANK@ bool driving=false;unsigned vehRefID=0;Config cfg;
 unsigned rideSource=kRide_Companion,rideEndReason=99;unsigned aiHandoverMountID=0;bool aiHandoverRob=false;bool aiMountRight=false;
 struct {unsigned leaderID=0;} navigation;} bank;
#define s_aiHandoverMountID (s_cur->aiHandoverMountID)
#define s_cfg (s_cur->cfg)
auto s_cur=&bank;
using VehicleSessionState=Bank;
Bank s_playerSession,s_aiSessions[kMaxAiSessions];
unsigned s_vehRefID=0x20;
float s_fvWX=0,s_fvWY=0;
struct DriveActions {bool analogueSteer=false;float brake=0,throttle=0,steer=0,handbrake=0;};
DriveActions s_actions;
float s_speed=0,s_heading=0,s_trueHorizMS=0;
const char* s_aiEndReason=nullptr;
bool driving=true,bound=true;
unsigned stops=0,seated=0,parked=0,requests=0;
Actor rider;
struct { Actor* Resolve(){return &rider;} Actor* OwnedActor(){return &rider;} unsigned RefID(){return rider.refID;} } s_aiNpc;
namespace RiderBrain {void NoteParked(unsigned,unsigned){++parked;}}
namespace HorseMount {
 bool climbing=false,stepping=false,missing=false;
 bool AiMountClipActive(unsigned){return climbing;}
 bool AiDismountClipActive(unsigned){return stepping;}
 bool AiActionActive(unsigned){return false;}
 bool side=false;float AiBeginDismountClip(unsigned,bool right){side=right;++requests;stepping=!missing;return missing?0:1.73f;}
}
void AiBrainFrame(Actor*,float){}
namespace RideContinuation {struct Token{};Token Capture(Actor*){return {};}bool Current(Token){return true;}}
//end reasons are replayed by AiRideEndWiringHarness, none is pending here
bool AiRideCanStepOff(Bank*,bool){return true;}
bool ConsumeAiEndReason(bool){assert(!s_aiEndReason);return false;}
//handovers are replayed by HorseHandoverWiringHarness, none is requested here
bool ClaimAiHandover(){return false;}
void HandRideToPlayer(unsigned,unsigned){assert(false);}
namespace AiRideEnd {struct Claimant{};bool HandoverFires(Claimant){assert(false);return false;}Claimant ReadClaimant(unsigned long){assert(false);return {};}}
DriveActions AiDriveActions(Actor*,float){return {};}
void Log(const char*,...){}
void StopDriving(bool placeAtVehicle,bool=false,bool=false,bool=false){
 assert(!placeAtVehicle && !s_aiEndReason && driving);
 assert(bank.rideEndReason==kEnd_Stopped);
 driving=bound=false;++stops;
 //the real cleanup may invalidate actors and resets the session configuration.
 bank=Bank();
}
'''
tests = r'''
void Reset(){
 bank=Bank();bank.aiDismountStage=1;bank.driving=true;
 s_aiEndReason=nullptr;s_speed=0;driving=bound=true;stops=seated=parked=requests=0;
 HorseMount::climbing=HorseMount::stepping=HorseMount::missing=false;
}
int main(){
 Actor horse;
 Reset();
 for(unsigned frame=0;frame<150 && driving;++frame){
  if(frame==106)HorseMount::stepping=false;
  Update(&horse,1.0f/60.0f);
 }
 assert(stops==1 && !bound && !driving && requests==1 && parked==0);
 assert(seated==106); //no seating or controller work after the completed dismount
 Reset();HorseMount::missing=true;
 Update(&horse,0.02f);assert(stops==1 && seated==0);
 Reset();s_speed=100;
 for(unsigned frame=0;frame<450 && driving;++frame)Update(&horse,1.0f/60.0f);
 assert(stops==1 && requests==1); //both braking and stuck-clip timeouts still terminate
 Reset();bank.rideSource=1;HorseMount::missing=true;
 Update(&horse,0.02f);assert(stops==1 && parked==1);
 Reset();bank.aiDismountStage=0;
 for(unsigned frame=0;frame<300;++frame)Update(&horse,1.0f/60.0f);
 assert(stops==0 && driving && bound && seated==300);
 Reset();bank.aiDismountStage=0;HorseMount::climbing=true;
 Update(&horse,0.02f);assert(stops==0 && requests==0);
 std::puts("ai horse dismount: completed/missing/stalled clips, braking timeout, ordinary rider, ongoing ride and cleanup boundary passed");
}
'''
with TemporaryDirectory(prefix='ai-horse-dismount-') as directory:
    path = Path(directory)
    complete = re.search(r'constexpr UInt8 kAiDismountComplete = [^;]+;', source)[0]
    stubbed = fixture.replace('@BANK@', RideStopFixture.BANK).replace('@CONFIG@', RideStopFixture.CONFIG)
    stubbed = stubbed.replace('@CONFIDENCE@', RideStopFixture.CONFIDENCE)
    stop = legacy_bank_schema(RideStopFixture.runtime(), ('planarMotion',))
    code = stubbed + '\nvoid Log(const char*,...);\n' + RideStopFixture.SHIMS + stop + '\n' + complete + '\n' + stop_ride + '\n' + hold + '\nvoid Update(Actor* mount,float dt){unsigned index=0;\n'
    code += dispatch + '\nassert(driving);++seated;\n}\n' + tests
    (path / 'test.cpp').write_text(code)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter', *flags,
                        '-I', str(root), str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
