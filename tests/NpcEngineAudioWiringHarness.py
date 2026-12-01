"""Exercise the production audio-frame routing for player and NPC sessions."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def body(path):
    return '\n'.join(line for line in (ROOT / path).read_text().splitlines()
                     if not line.startswith(('#include', '#pragma')))


stub = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
#include "audio/FnvAudioBackend.h"
#include "audio/VehicleAudioFrame.h"
#include "audio/SoundPlayback.h"
#include "audio/PostLoadFade.h"
#include "audio/TyreAudioState.h"
struct Sound {unsigned soundKey=0xFFFFFFFF;};
namespace DrivingDynamics {struct State {
 float shiftTimer=0,shiftDuration=0,shiftTargetRPM=0,shiftTorqueScale=1,clutch=1;
 bool shiftChanged=false;unsigned gear=1,shiftFromGear=1,pendingGear=1,shiftReason=0;
};}
static unsigned playerUpdates=0,npcUpdates=0,npcStops=0,fallbacks=0,clutches=0;
static VehicleAudio::SessionInput lastInput;
unsigned GetTickCount(){return 0;}
namespace StartupTrace {void Mark(const char*){}}
namespace VehicleAudio {
 bool selected=true,degraded=false;
 bool Selected(){return selected;}
 bool Degraded(){return degraded;}
 void Update(const SessionInput& input,ShiftKind* shift){lastInput=input;++playerUpdates;*shift=kShift_Up;}
 void HardStop(){}void ClearSelection(){selected=false;}
 unsigned Submissions(){return 0;}unsigned Acquisitions(){return 0;}unsigned Failures(){return 0;}
 unsigned AudibleCuts(){return 0;}unsigned AudibleStarts(){return 0;}unsigned Drains(){return 0;}
 int NodeSwaps(){return 0;}int ActiveVoices(){return 0;}int PeakVoices(){return 0;}int IntervalChanges(){return 0;}
 float PhysicalRPM(){return 0;}float SmoothedRPM(){return 0;}float RawLoad(){return 0;}
 float FilteredLoad(){return 0;}float SmoothedLoad(){return 0;}float ShiftGain(){return 0;}
 float ShiftProgress(){return 0;}float CentsPerSecond(){return 0;}void SpeedRange(float&,float&){}
}
namespace Drivables {
 struct Config {bool profileAudio=true,profileExhaust=true,motorized=true,rotor=false,fuelOn=false;
  const char* audioProfile="motorcycle";const char* sndClutch="clutch.wav";};
 bool IsMotorized(const Config& c){return c.motorized;}
 bool UsesRotorcraftPresentation(const Config& c){return c.rotor;}
 void Log(const char*,...){}
 namespace DashboardAccess {float Fuel(unsigned,const Config&){return 0;}}
 namespace NpcEngineAudio {
  void Stop(unsigned& token){if(token)++npcStops;token=0;}
  void Update(unsigned& token,unsigned vehicleID,const char* profile,bool exhaust,const VehicleAudio::SessionInput& input){
   assert(vehicleID==42&&!strcmp(profile,"motorcycle")&&exhaust);token=17;++npcUpdates;lastInput=input;
  }
 }
 namespace SoundPlayback {void PlayAttachedVehicleSound(const Source&,const char*,float,bool){++clutches;}}
}
'''
stub += body('audio/SessionAudio.h') + body('audio/BankLoopRuntime.h') + r'''
namespace Drivables::SessionAudio {
 MixLevels UpdateMix(State&,const Config&,const MixInput&,float){return {};}
 void StartFallbackEngineLoops(State&,const Config&){++fallbacks;}
 unsigned TyreAudibleCuts(){return 0;}
}
'''

tests = r'''
int main(){
 using namespace Drivables;
 Config config;SessionAudio::State npc,player;
 SessionAudio::MixInput input;input.engineOn=true;input.throttle=.6f;
 DrivingDynamics::State dynamics;dynamics.shiftTimer=.2f;dynamics.shiftDuration=.5f;
 dynamics.shiftTargetRPM=2400;dynamics.gear=2;dynamics.shiftFromGear=1;dynamics.pendingGear=2;
 float rpm=3500,torque=.8f,clutch=.7f,boost=100,gain=0,loadGain=0;UInt8 gear=2;
 unsigned id=42;bool ai=true,driving=true,passive=false;
 SoundPlayback::Source source{id,ai,driving,passive,gain,loadGain,false};
 auto run=[&](SessionAudio::State& state){VehicleAudioFrame::Present(state,config,input,
  {rpm,torque,clutch,gear,boost,dynamics},source,1.f/75);};
 VehicleAudio::degraded=true;
 npc.frame.shiftStartPending=true;npc.frame.shiftReversalPending=true;
 run(npc);assert(npcUpdates==1&&!playerUpdates&&!fallbacks&&!clutches&&npc.npcEngine);
 assert(lastInput.rpm==rpm&&lastInput.throttle==input.throttle&&lastInput.torqueNorm==torque);
 assert(lastInput.shiftStarted&&lastInput.shiftIsReversal&&lastInput.shiftTargetValid);
 assert(std::fabs(lastInput.shiftProgress-.6f)<.00001f&&lastInput.shiftTargetRPM==2400);
 assert(!npc.frame.shiftStartPending&&!npc.frame.shiftReversalPending);
 run(npc);assert(npcUpdates==2&&!lastInput.shiftStarted);
 for(unsigned test=0;test<7;++test){
  npc.npcEngine=17;unsigned before=npcUpdates,stopped=npcStops;
  if(test==0)input.engineOn=false;
  if(test==1)config.profileAudio=false;
  if(test==2)config.motorized=false;
  if(test==3)config.rotor=true;
  if(test==4)npc.frame.dismountAudioStarted=true;
  if(test==5)passive=true;
  if(test==6)driving=false;
  run(npc);assert(npcUpdates==before&&npcStops==stopped+1&&!npc.npcEngine);
  config=Config();input.engineOn=true;npc.frame.dismountAudioStarted=false;passive=false;driving=true;
 }
 ai=false;VehicleAudio::degraded=false;run(player);
 assert(playerUpdates==1&&npcUpdates==2&&clutches==1&&!fallbacks);
 assert(!player.npcEngine);
 VehicleAudio::degraded=true;run(player);assert(fallbacks==1&&!VehicleAudio::selected);
 puts("PASS production player/NPC routing, independent degradation, shift signals and engine/exit eligibility");
}
'''

with tempfile.TemporaryDirectory(prefix='npc-engine-wiring-') as directory:
    path = Path(directory)
    source = path / 'wiring.cpp'
    source.write_text(stub + body('audio/VehicleAudioFrame.cpp') + tests)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        binary = path / 'wiring'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
