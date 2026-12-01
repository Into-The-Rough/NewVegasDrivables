"""Exercise session loop lifecycle and production coast/remount value transfers."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]


def block(source, signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def body(path):
    return '\n'.join(line for line in (root / path).read_text().splitlines()
                     if not line.startswith(('#include', '#pragma once')))


core = (root / 'Drivables.cpp').read_text()
parked = (root / 'drivables/ParkedVehicles.cpp').read_text()
code = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <vector>
#include "audio/TyreAudioState.h"
#include "drivables/RideControlsPolicy.h"
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=long;
#include "audio/AudioFrameState.h"
#define __forceinline inline
struct NiVector3 {float x=0,y=0,z=0;};
struct NiNode;struct TESObjectREFR{unsigned refID=41;};struct TESSound;
struct Sound;
template<class R=void,class... Args> R ThisCall(unsigned,Sound*,Args...);
'''
code += block((root / 'nvse/GameSound.h').read_text(), 'struct Sound') + ';\n'
code += body('audio/SessionAudio.h') + r'''
using namespace Drivables;
std::vector<unsigned> stopped,positioned,traced;
NiVector3 expectedPosition;
template<class R,class... Args> R ThisCall(unsigned address,Sound* handle,Args... args){
 assert(handle->soundKey!=0xFFFFFFFF);
 if(address==kAddr_SoundStop){stopped.push_back(handle->soundKey);handle->unk08=2;}
 else if constexpr(sizeof...(Args)==3){
  assert(address==0xAD8B60);float xyz[]={args...};
  assert(xyz[0]==expectedPosition.x && xyz[1]==expectedPosition.y && xyz[2]==expectedPosition.z);
  positioned.push_back(handle->soundKey);
 }else assert(false);
 if constexpr(!std::is_void_v<R>)return R(1);
}
namespace StartupTrace {
 void Event(unsigned key,const char* event,bool stop){
  assert(stop && !std::strcmp(event,"stop bank"));
  assert(traced.size()==stopped.size());traced.push_back(key);
 }
}
namespace Drivables::NpcEngineAudio {
 unsigned stops=0;
 void Stop(unsigned& token){if(token)++stops;token=0;}
}
'''
code += body('audio/SessionAudio.cpp') + r'''
namespace VehicleBailout {using BalanceLossState=int;}
namespace FlightPlanner {using State=int;using Command=int;}
namespace HoverBikeHop {using State=int;}
namespace HoverBikeDodge {using State=int;}
using DriveActions=int;
struct VehicleSessionState {
 SessionAudio::State audio;
 bool passiveMotion=false,driving=true,driveActive=true,aiDriving=false;
 bool impactBailoutPending=false,balanceBailoutPending=false,hkLive=false;
 bool flightAuthority=false,flightCmdValid=false,hoverClimbRequested=false;
 VehicleSessionState(){audio.frame.dismountAudioStarted=true;}
 bool engineOn=true,boostActive=true;
 float engStartTimer=3,hoverAscend=0,hoverVertCmd=0,hkLastContactAge=0;
 unsigned departingRiderID=0,departingRiderGroup=0,hkProxyID=3;
 void *hkBody=nullptr,*hkWorldObj=nullptr,*hkRoot=nullptr,*hkRef=nullptr;
 int riderBalance=0,flight=0,flightCmd=0,hoverHop=0,hoverDodge=0,actions=0;
} source,other;
VehicleSessionState* s_cur=&source;
struct UnoccupiedCoastState{bool active=false;unsigned vehRefID=0;};
struct UnoccupiedCoastSlot {VehicleSessionState bank;UnoccupiedCoastState state;unsigned sequence=0;} coast;
unsigned s_unoccupiedCoastSequence=0;
UnoccupiedCoastSlot* FindUnoccupiedCoast(unsigned id){return coast.state.active&&coast.state.vehRefID==id?&coast:nullptr;}
void Log(const char*,...){}
unsigned lightsHidden=0,sharedStops=0;
namespace MotorcycleDramaFx {void HideLight(){++lightsHidden;}}
namespace PlayerPresentation {
 enum class Owner{Player,Other};
 void StopAudio(Owner owner,bool){if(owner==Owner::Player)++sharedStops;}
}
'''
state = (root / 'drivables/CoreState.h').read_text()
engine_owner = 'EngineDemand::State engineDemand;' in state
if engine_owner:
    code = code.replace('struct VehicleSessionState {',
        body('drivables/EngineDemand.h') + '\nstruct VehicleSessionState {', 1)
    code = code.replace('bool engineOn=true,boostActive=true;',
        'EngineDemand::State engineDemand={3,true};bool boostActive=true;')
    code = code.replace('float engStartTimer=3,hoverAscend=0,', 'float hoverAscend=0,')
for name in ['s_aiDriving', 's_engineOn', 's_engStartTimer', 's_boostActive']:
    code += re.search(r'^#define ' + name + r' .*$', state, re.M)[0] + '\n'
code += block(core, 'static void StopBankLoops()') + '\n'
code += block(core, 'static void StopEngineLoop(') + '\n'
code += block(parked, 'bool ResumeUnoccupiedCoast(') + '\n'
start = parked.index('\t\tslot->bank = *s_cur;')
end = parked.index('\t\tHkHandOffContactListener();', start)
code += 'void Handoff(TESObjectREFR* veh){auto slot=&coast;\n' + parked[start:end] + '}\n'
code += r'''
void Seed(SessionAudio::State& a,unsigned first){
 Sound* handles[]={&a.sndIdle,&a.sndLow,&a.sndHigh,&a.sndRoad,&a.sndRoadFast,
  &a.sndRoadDetail,&a.sndWind,&a.sndSkid,&a.sndDirt,&a.sndPedal,&a.sndFreewheel,
  &a.sndBrake,&a.sndHoverStrain,&a.sndGunFire,&a.sndFlightWind,&a.sndFlightRattle,
  &a.sndFlightWash,&a.sndFlightScrape,&a.sndGearTravel,&a.motorcycleScrapeSound,
  &a.sndRoadOut,&a.sndRoadFastOut,&a.sndRoadDetailOut,&a.sndGrind};
 for(unsigned i=0;i<24;++i){handles[i]->soundKey=first+i;handles[i]->byte04=1;handles[i]->unk08=7;}
}
void Defaults(const SessionAudio::State& a){
 assert(a.bankGain==1.0f);
 assert(a.volIdle==-23 && a.volLow==-14.6f && a.volHigh==-15);
 assert(a.volSkid==-50 && a.volDirt==-50 && a.volHoverStrain==-100 && a.volHoverBrake==-100);
 assert(!a.pitchIdle && a.pitchLH==-23 && !a.pitchSkid && !a.pitchDirt);
 assert(a.tyreAudio.bank==TyreAudio::kNone && a.roadSoundSurface==0xFF && !a.motorcycleScrapeRetry);
}
int main(){
 Sound* live[24];SessionAudio::State blank;Defaults(blank);
 assert(SessionAudio::Collect(blank,live)==0);
 for(bool trace:{false,true}){
  SessionAudio::State a;Seed(a,100);Seed(other.audio,300);s_cur=&other;
  assert(SessionAudio::Collect(a,live)==24);
  for(unsigned i=0;i<24;++i)assert(live[i]->soundKey==100+i);
  expectedPosition={1,2,3};positioned.clear();SessionAudio::Place(a,expectedPosition);
  assert(positioned.size()==24);
  for(unsigned i=0;i<24;++i)assert(positioned[i]==100+i);
  a.sndLow=Sound();a.sndGearTravel=Sound();
  a.npcEngine=42;unsigned npcStops=NpcEngineAudio::stops;
  stopped.clear();traced.clear();SessionAudio::Stop(a,trace);
  assert(!a.npcEngine && NpcEngineAudio::stops==npcStops+1);
  assert(stopped.size()==22 && traced.size()==(trace?22u:0u));
  unsigned count=0;
  for(unsigned i=0;i<24;++i)if(i!=1 && i!=18)assert(stopped[count++]==100+i);
  assert(!SessionAudio::Collect(a,live) && SessionAudio::Collect(other.audio,live)==24);
  assert(a.sndIdle.byte04==0 && a.sndIdle.unk08==0);
  Defaults(a);SessionAudio::Stop(a,trace);assert(stopped.size()==22);
 }
 for(bool player:{false,true}){
  source=VehicleSessionState();Seed(source.audio,500);s_cur=&source;
  source.aiDriving=!player;source.audio.bankGain=.37f;source.audio.volIdle=-9;source.audio.tyreAudio.bank=TyreAudio::kTruck;
  stopped.clear();traced.clear();sharedStops=lightsHidden=0;
  StopEngineLoop(player?PlayerPresentation::Owner::Player:PlayerPresentation::Owner::Other,true);
  assert(stopped.size()==24 && lightsHidden==1 && sharedStops==unsigned(player));
  assert(!source.engineOn && !source.boostActive && !source.engStartTimer && !source.audio.frame.dismountAudioStarted);
  assert(!SessionAudio::Collect(source.audio,live) && source.audio.tyreAudio.bank==TyreAudio::kNone);
  assert(source.audio.volIdle==-9);
  assert(source.audio.bankGain==.37f);
  TESObjectREFR vehicle;coast=UnoccupiedCoastSlot();Handoff(&vehicle);
  assert(coast.state.active && coast.bank.passiveMotion && !SessionAudio::Collect(coast.bank.audio,live));
  assert(coast.bank.audio.volIdle==-9 && !SessionAudio::Collect(source.audio,live));
  assert(coast.bank.audio.bankGain==.37f && source.audio.bankGain==.37f);
  //a coast-owned handle must survive remount without being stopped by slot reset.
  coast.bank.audio.sndFlightScrape.soundKey=901;
  VehicleSessionState destination;unsigned stops=stopped.size();
  assert(ResumeUnoccupiedCoast(vehicle.refID,destination));
  assert(!coast.state.active && !SessionAudio::Collect(coast.bank.audio,live));
  assert(destination.audio.sndFlightScrape.soundKey==901 && destination.audio.volIdle==-9);
  assert(destination.audio.bankGain==.37f && coast.bank.audio.bankGain==1.0f);
  assert(stopped.size()==stops && !destination.passiveMotion);
  SessionAudio::Stop(destination.audio,false);assert(stopped.size()==stops+1 && stopped.back()==901);
  assert(!ResumeUnoccupiedCoast(vehicle.refID,destination));
 }
 std::puts("session audio: defaults, all 24 handles, stop/place ordering, isolation, coast and remount passed");
}
'''
with TemporaryDirectory(prefix='session-audio-') as directory:
    if engine_owner:
        code = code.replace('source.engineOn', 'source.engineDemand.running')
        code = code.replace('source.engStartTimer', 'source.engineDemand.startTimer')
    path = Path(directory)
    cpp = path / 'test.cpp'
    cpp.write_text(code)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
