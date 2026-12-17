"""Run production stop ownership decisions and radio cleanup across session banks."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
from SuspensionFixtureSchema import legacy_bank_schema, legacy_bank_macros
from tempfile import TemporaryDirectory
import argparse
import re
import subprocess
from seated_rider_names import modernise

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--baseline')
args = (parser.parse_args() if __name__ == '__main__' else
        argparse.Namespace(baseline=globals().get('baseline_revision')))


def read(path):
    source = (modernise(subprocess.check_output(['git', 'show', args.baseline + ':' + path],
              cwd=root, text=True)) if args.baseline else (root / path).read_text())
    return legacy_transition_schema(source).replace('DrivingPause::CancelTravel();', 's_travelResetDelay = 0;')


def block(source, signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


core = legacy_bank_schema(read('Drivables.cpp'))
radio = read('drivables/VehicleRadio.cpp')
parked = legacy_bank_schema(read('drivables/ParkedVehicles.cpp'))
state = legacy_bank_macros(read('drivables/CoreState.h'))
stop = block(core, 'static void StopDriving(bool placeAtVehicle, bool audioFade,')
#retain contiguous decision blocks; physical parking/placement is a stub boundary.
prefix = stop[:stop.index('\n\t\tif (s_vehRefID)')]
camera_start = ('\n\t\tPlayerPresentation::CancelTransition(' if
                'PlayerPresentation::CancelTransition(' in stop else
                '\n\t\tif (VehicleCamera::CancelTransitionOnStop')
presentation = stop[stop.index(camera_start):
                    stop.index('\n\t\tif (veh) SetVehicleLifeState')]
tail = stop[stop.index('\n\t\ts_driving = false;'):]
close = block(core, 'static void AiSessionClosed()\n')
engine = block(core, 'static void StopEngineLoop(')
boundary = '\n'.join(block(core[match.start():], 'namespace PlayerPresentation')
                     for match in re.finditer(r'namespace PlayerPresentation\s*\{', core))
camera_owner_active = 'DrivingCameraMotion::ResetLook()' in boundary

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using UInt8=unsigned char; using UInt32=unsigned;
std::string calls;
void Log(const char*,...) {}
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESObjectREFR {UInt32 refID=100;};
struct Actor:TESObjectREFR {};
namespace HorseTakeover { bool Releasing(unsigned,unsigned){return false;}bool WasReleased(unsigned,unsigned){return false;} }
namespace RideContinuation { struct Token{};Token Capture(Actor* =nullptr){return {};}bool Current(Token){return true;} }
namespace SeatOccupancy { bool ReleaseVehicle(UInt32,bool,const char*){return true;} }
struct PlayerCharacter:Actor {
 enum {kControlFlag_Sneak=1<<6};
 UInt8 pcControlFlags=0;
 static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}
};
namespace RecoveryPolicy {using State=int;}
namespace HopperDynamics {using State=int;}
namespace HoverDynamics {using State=int;}
namespace HoverGlide {using State=int;}
namespace AiSteering {using State=int;using PursuitState=int;}
namespace FormationFollow {using State=int;}
namespace VehicleBailout {using BalanceLossState=int;}
namespace DrivingDynamics {
 using LandingResponseState=int;using TumbleDamageState=int;
 using LandingContactGate=int;using ContactReleaseGrace=int;
}
namespace LandingDamage {using State=int;}
namespace TyreAudio {using State=int;}
using LandingImpact=int;using BailoutCoastPending=int;
struct Config {bool livingMount=false;const char* sndDisengage="exit";bool exposed=false;} s_cfgGlobal;
struct Session {
 struct {float roadFollowHk=3;} controllerSupport;
 struct {
  float landCaptureHk=3,landCaptureTime=3,landReboundHk=3,landReboundTime=3;
  bool landReboundPending=true;
  int landResponse=3,landCandidateImpact=3,landingGate=3;
 } landing;
 struct {int motorcycleFork=3;} wheelPose;
 Config cfg;
 NiVector3 riderCameraOffset={1,2,3};UInt32 uncullFrames=0;
 struct {UInt32 refID=0;UInt32 RefID()const{return refID;}Actor*Resolve()const{return nullptr;}} aiNpc;
 UInt32 chaseSpawnedDriverID=0,rideDriverParamID=0,aiHandoverMountID=0;
 bool aiHandoverRob=false,livingMountLifeStateLent=false;int mountSwimming=0;
 bool aiDriving=false,driving=true,driveActive=true,engineOn=true;
 bool dismountCarAnimated=false;
 bool balanceBailoutPending=false,impactBailoutPending=false;
 bool fCollTumble=false,landReboundPending=false;
 struct {bool headlightManualOverride=false,lightsOn=false;float headlightAutoTimer=0;} headlights;
 UInt32 vehRefID=100,aiChaseTargetID=0,mountPhase=0,recoveryGroundFrame=0;
 float engStartTimer=0,speed=5;
 float hopperLaunchMS=0,roadFollowHk=0,landCaptureHk=0,landCaptureTime=0;
 float landReboundHk=0,landReboundTime=0,fCollVel=0,fCollTimer=0,fCollEnergyKJ=0;
 int motorcycleWheelie=0,motorcycleFork=0,motorcycleStoppie=0,motorcyclePitch=0,recovery=0;
 int aiRoute=0,aiPursuit=0,formationFollow=0,hopperBounce=0,hoverMotion=0,hoverGlide=0;
 int hoverPublication=0;
 int riderBalance=0,landResponse=0,tumbleDamage=0,landCandidateImpact=0;
 int landingDamage=0,landingGate=0,singleTrackRearContact=0;
 int tyreAudio=0;bool boostActive=false;
 struct {int tyreAudio=0,sndSwim=0;float bankGain=1;struct {bool dismountAudioStarted=false;} frame;} audio;
} s_playerSession,s_aiSessions[2];
Session* s_cur=&s_playerSession;
struct BankScope {Session* previous;BankScope(Session* bank):previous(s_cur){s_cur=bank;}
 ~BankScope(){s_cur=previous;}};
using VehicleSessionState=Session;
Session* SessionForVehicle(UInt32 id){
 if(s_playerSession.driveActive && s_playerSession.vehRefID==id)return &s_playerSession;
 for(auto& bank:s_aiSessions)if(bank.driveActive && bank.vehRefID==id)return &bank;
 return nullptr;
}
bool IsAiBank(Session* bank){return bank==&s_aiSessions[0] || bank==&s_aiSessions[1];}
unsigned s_cycleAPGeneration=0,s_combatProxyCount=7,s_combatProxyDropped=3;
float s_combatProxyTimer=2,s_travelResetDelay=9;
bool s_combatProxyFirstScan=true,s_dirActive=true;
float s_camLookIn=1,s_camLookApplied=1,s_camRoll=1;
float s_dirWeight=1,s_dirRollTimer=1,s_dirCalmTimer=1;
BailoutCoastPending s_bailoutCoastPending=0;
struct {bool active=true,controlsHeld=false;} s_cameraTransition;
unsigned trailerEnds=0;
unsigned playerHorse=0,aiHorse=0,closed=0;
unsigned mixerStops=0,impactStops=0,hornStops=0;
unsigned fadeStops=0,hardStops=0,selectionClears=0;
bool mutateFlag=false;
Actor vehicle;
TESObjectREFR* ResolveVehicleRef(){return &vehicle;}
bool ResolveDriverBodySeat(TESObjectREFR*,NiVector3&){return true;}
void RestoreDriverSway(){}
void RestoreCompanionSway(){}
namespace Boarding {void Restore(){}void SeatChange(TESObjectREFR*,NiVector3&,bool){}}
namespace RideExit {unsigned closes=0;void CloseDoors(){++closes;}}
void ClearChuteFall(const char*){calls+='F';}
namespace VehicleAudio {
 bool SelectedHasShutdownSample(){return false;}
 void RequestStop(){++mixerStops;++fadeStops;}void HardStop(){++mixerStops;++hardStops;}
 void ClearSelection(){++selectionClears;}
}
namespace VehicleImpact {void Teardown(){++impactStops;}}
namespace VehicleHorn {void Reset(){++hornStops;}}
namespace CamTrim {void EndDrive(){calls+='C';}}
unsigned weaponResets=0;
void ResetDriveByFire(){if(!IsAiBank(s_cur))++weaponResets;}
'''
if camera_owner_active:
    camera = read('camera/DrivingCameraMotion.cpp')
    camera_fixture = re.sub(r'#include "(\w+\.h)"', lambda m: f'#include "{root}/camera/{m[1]}"',
                            read('camera/DrivingCameraMotion.h').replace('#pragma once', ''))
    camera_fixture += r'''
namespace Drivables::DrivingCameraMotion {
static State s_state=[] {
 State value;value.director.active=true;
 value.lookIn=value.lookApplied=value.roll=1;
 value.director.weight=value.director.rollTimer=value.director.calmTimer=1;
 return value;
}();
'''
    for signature in ['const State& Read()', 'void ResetLook()', 'void ResetDirector()']:
        camera_fixture += block(camera, signature) + '\n'
    camera_fixture += '}\nnamespace DrivingCameraMotion=Drivables::DrivingCameraMotion;\n'
    camera_fixture += 'bool s_combatProxyFirstScan=true;\n'
    for name, member, kind in [
        ('s_dirActive', 'director.active', 'bool'),
        ('s_camLookIn', 'lookIn', 'float'), ('s_camLookApplied', 'lookApplied', 'float'),
        ('s_camRoll', 'roll', 'float'), ('s_dirWeight', 'director.weight', 'float'),
        ('s_dirRollTimer', 'director.rollTimer', 'float'),
        ('s_dirCalmTimer', 'director.calmTimer', 'float'),
    ]:
        camera_fixture += f'{kind}& {name}=DrivingCameraMotion::s_state.{member};\n'
    previous = '''bool s_combatProxyFirstScan=true,s_dirActive=true;
float s_camLookIn=1,s_camLookApplied=1,s_camRoll=1;
float s_dirWeight=1,s_dirRollTimer=1,s_dirCalmTimer=1;'''
    assert previous in fixture
    fixture = fixture.replace(previous, camera_fixture)
fixture += read('camera/VehicleCameraState.h').replace('#pragma once', '')
fixture += r'''
void RestorePlayerState(PlayerCharacter*,VehicleCamera::ExitReason,bool){calls+='P';}
std::string riderCalls,controllerPhase;
UInt8 s_savedControlFlags=0;
template<class P,class F> static void SetPlayerControlFlags(P* pc,F flags){if(pc)pc->pcControlFlags=flags;}
bool crosshair=false,culled=false;
VehicleCamera::ExitReason cameraReason=VehicleCamera::kNormalExit;
void TraceCameraHandoff(const char*){assert(s_cur==&s_playerSession);}
namespace MountInput {void Reset(){riderCalls+='I';}}
namespace MountDialogue {void SetRideLoop(unsigned){riderCalls+='L';}}
namespace MountProxyPair {void Unbind(UInt32){riderCalls+='U';}}
namespace SealedCab {void UnsealTarget(UInt32,const char*){}}
void RestoreCameraState(PlayerCharacter*,VehicleCamera::ExitReason reason){
 assert(s_cur==&s_playerSession);cameraReason=reason;riderCalls+='C';
 BankScope callback(&s_aiSessions[0]);
}
void StopSeatedRider(PlayerCharacter*){assert(s_cur==&s_playerSession);riderCalls+='H';}
void StopBicycleRider(PlayerCharacter*){riderCalls+='B';}
void SetPlayerGhost(PlayerCharacter*,bool){riderCalls+='G';}
void EndCompanionRide(bool){riderCalls+='E';}
void SetPlayerTransitionCulled(PlayerCharacter*,bool value){culled=value;riderCalls+='V';}
void SetCrosshairVisible(bool value){crosshair=value;riderCalls+='X';}
void RestoreDrivingHUD(){riderCalls+='D';calls+='P';}
namespace MountedPlayerController {void Restore(PlayerCharacter*,const char* phase){controllerPhase=phase;riderCalls+='R';}}
void RestoreMountedPlayerController(PlayerCharacter* pc,const char* phase){MountedPlayerController::Restore(pc,phase);}
void StopBankLoops(){calls+='E';}
bool HasMountedHeadlights(){return false;}
void SetHeadlights(void*,bool){}
void ClearMountedHeadlights(){}
namespace RearLampPolicy {enum{kOff};}
void UpdateRearLamps(TESObjectREFR*,int){}
bool IsPedalBike(const Config&){return false;}
bool HasExposedRider(const Config& c){return c.exposed;}
bool CapturesRideInput(const Config& c){return HasExposedRider(c);}
bool s_playerCabSeat=false;
bool CapturesPlayerInput(const Config& c){return CapturesRideInput(c)||s_playerCabSeat;}
void PlayLifecycleSound(const char*){calls+='S';}
void ReleaseCombatProxy(Actor*,PlayerCharacter*){calls+='X';}
void ReleaseCombatSurrogate(PlayerCharacter*){calls+='U';}
namespace ThermalView {void Off(const char*){calls+='T';}}
namespace Searchlight {void Reset(){calls+='L';}}
namespace TractorBeam {void Release(const char*){}}
namespace SaucerFx {void Release(){}}
namespace BoostFx {void Release(){}}
namespace Balloon {void Release(){}}
namespace RideControls {void SwallowActivate(){}}
namespace HangGlider {void Release(){}}
namespace FlatTyreFeel {void Release(){}}
void StopMissileFlights(){calls+='M';}
void ReleaseSlowmo(){assert(s_cur==&s_playerSession);calls+='W';}
void HideDashboard(){assert(s_cur==&s_playerSession);calls+='H';}
void ResetClusterState(){assert(s_cur==&s_playerSession);calls+='D';}
void QueueVehicleEvent(UInt32,UInt32,UInt8){calls+='Q';}
constexpr UInt8 kVev_Dismount=1;
void QueueRideEnd(){calls+='A';++closed;}
Actor* AiNpcResolve(){return nullptr;}
void ReleaseAiCombatSurrogate(UInt32,Actor*){}
void AiNpcEnd(bool){
 //callbacks may temporarily enter another bank, then restore the closing scope.
 BankScope callback(&s_playerSession);
 assert(s_cur==&s_playerSession);
}
void ChaseDriverCleanup(){}
namespace MountSwimming {void Stop(int&,int&,bool){}}
void DropCarriedPlayer(){}
unsigned s_playerRideGeneration=0;
namespace HorseTravel {void Reset(){}}
namespace HorseObstacleRuntime {void Reset(){}}
namespace HorseImpactAudio {void Reset(){}}
namespace DeckTricksRuntime {void Reset(){}}
namespace DeckGrindRuntime {void Reset(){}}
namespace DeckSpinRuntime {void Reset(){}}
namespace DeckGrabRuntime {void Reset(){}}
namespace IndustrialControls {void Stop(UInt32){}}
void ResetRideFields(Session*){}
void BeginUnoccupiedCoast(TESObjectREFR*){
 calls+='B';assert(!s_cur->driving && !s_cur->driveActive);
 s_cur->vehRefID=0;
}
'''
#reuse the actual banking aliases, so the fixture does not invent which state is shared.
fixture += re.search(r'constexpr UInt8 kDrivingControlMask = [^;]+;', core)[0] + '\n'
fixture += re.search(r'constexpr UInt8 kExposedRideControlMask = [^;]+;', core)[0] + '\n'
fixture += re.search(r'static UInt8 RideControlMask\([^\n]*', core)[0] + '\n'
for name in sorted(set(re.findall(r'\bs_\w+', prefix + presentation + tail + close + engine))):
    match = re.search(r'^#define ' + name + r' .*$', state, re.M)
    if match:
        fixture += match[0] + '\n'
fixture += 'namespace Trailer {void OnRideEnd(){++trailerEnds;}}\n'
fixture += 'namespace VehicleRadio {void EndDrive();}\n' + boundary + '\n'
fixture += engine + '\n'
fixture += block(core, 'UInt32 RideDriverForVehicle(') + '\n'
fixture += close + r'''
void StopAiLivingMount(){++aiHorse;AiSessionClosed();s_driving=s_driveActive=false;}
void StopLivingMount(bool,bool,const NiVector3*,VehicleCamera::ExitReason){
 ++playerHorse;s_driving=s_driveActive=false;
}
namespace VehicleRadio {
'''
start = radio.index('\n\tstatic bool s_capable')
fixture += radio[start:radio.index('\n\tstruct NearbyStations', start)]
fixture += r'''
bool nativeOn=true;
TESObjectREFR station{500};
unsigned disables=0;
bool Enabled(){return nativeOn;}
TESObjectREFR* CurrentStation(){return nativeOn?&station:nullptr;}
bool SetEnabled(bool enabled){nativeOn=enabled;if(!enabled)++disables;calls+='R';return enabled;}
'''
for signature in ['void DisarmInput()', 'static void CacheCurrentStation()',
                  'static VehicleState* FindVehicleState(', 'static void RememberActiveState()',
                  'void EndDrive()']:
    fixture += block(radio, signature) + '\n'
fixture += '}\n' + prefix + r'''
 //parking/placement is outside this ownership fixture; maintain its local outputs.
 TESObjectREFR* vehicle=ResolveVehicleRef();Actor* veh=static_cast<Actor*>(vehicle);
 bool keepVehicleMoving=retainVehicleMotion;
 if(mutateFlag)s_aiDriving=!s_aiDriving;
''' + presentation + tail + r'''
void Seed(bool playerRiding) {
 s_playerSession=Session();s_playerSession.driving=playerRiding;
 s_aiSessions[0]=s_aiSessions[1]=Session();
 s_aiSessions[0].aiDriving=s_aiSessions[1].aiDriving=true;
 s_aiSessions[0].vehRefID=200;s_aiSessions[1].vehRefID=300;
 s_combatProxyCount=7;s_combatProxyDropped=3;s_combatProxyTimer=2;s_combatProxyFirstScan=true;
 trailerEnds=0;s_travelResetDelay=9;
 s_cameraTransition.active=true;calls.clear();closed=playerHorse=aiHorse=0;
 mixerStops=impactStops=hornStops=0;
 fadeStops=hardStops=selectionClears=0;
 weaponResets=0;riderCalls.clear();controllerPhase.clear();crosshair=culled=false;
 using namespace VehicleRadio;
 s_capable=playerRiding;s_activeVehicle=playerRiding?100:0;s_vehicleStates.clear();
 nativeOn=true;disables=0;s_inputArmed=true;s_restorePending=true;
}
int main(int argc,char**argv){
 assert(argc==2);const std::string check=argv[1];
 for(bool player:{false,true})for(bool horse:{false,true})for(bool coast:{false,true})
 for(bool riding:{false,true})for(bool mutate:{false,true}){
  Seed(riding);mutateFlag=mutate;
  s_cur=player?&s_playerSession:&s_aiSessions[0];s_cfg.livingMount=horse;
  Session untouched=player?s_aiSessions[1]:s_playerSession;
  float roadBefore=s_roadFollowHk,captureBefore=s_landCaptureTime;
  bool reboundBefore=s_landReboundPending;
  StopDriving(false,true,false,coast,nullptr);
  const Session& other=player?s_aiSessions[1]:s_playerSession;
  assert(other.driving==untouched.driving && other.vehRefID==untouched.vehRefID);
  assert(!s_driving && !s_driveActive);
  if(!horse && !coast){
   assert(s_roadFollowHk==0 && s_landCaptureHk==0 && s_landCaptureTime==0);
   assert(s_landReboundHk==0 && s_landReboundTime==0 && !s_landReboundPending);
   assert(s_landResponse==0 && s_landCandidateImpact==0 && s_landingGate==0);
  }
  if(coast){assert(s_roadFollowHk==roadBefore && s_landCaptureTime==captureBefore && s_landReboundPending==reboundBefore);}
  assert(other.controllerSupport.roadFollowHk==untouched.controllerSupport.roadFollowHk);
  assert(other.landing.landReboundPending==untouched.landing.landReboundPending);
  if(check=="radio-power"){
   assert(VehicleRadio::nativeOn==!(player && !horse && riding));
   assert(VehicleRadio::disables==unsigned(player && !horse && riding));
  }else if(check=="radio-state"){
   if(!player || horse){
    assert(VehicleRadio::s_activeVehicle==(riding?100u:0u));
    assert(VehicleRadio::s_capable==riding && VehicleRadio::s_inputArmed);
    assert(VehicleRadio::s_restorePending && VehicleRadio::s_vehicleStates.empty());
   }else{
    assert(!VehicleRadio::s_activeVehicle && !VehicleRadio::s_inputArmed);
    if(riding){assert(VehicleRadio::s_vehicleStates.size()==1);
     const auto& saved=VehicleRadio::s_vehicleStates[0];
     assert(saved.vehicleRefID==100 && saved.stationRefID==500 && saved.wasOn);}
   }
  }else if(check=="tow"){
   assert(trailerEnds==unsigned(player && !horse));
  }else if(check=="combat"){
   assert(s_combatProxyCount==((!player || horse)?7u:0u));
   assert(s_combatProxyDropped==((!player || horse)?3u:0u));
   assert(s_combatProxyTimer==((!player || horse)?2:0));
   assert(s_combatProxyFirstScan==(!player || horse));
  }else if(check=="mixer"){
   assert(mixerStops==unsigned(player && !horse));
   assert(impactStops==mixerStops && hornStops==mixerStops);
  }else if(check=="routing"){
   assert(playerHorse==unsigned(player && horse));assert(aiHorse==unsigned(!player && horse));
   assert(closed==unsigned(!player));
   if(!horse){
    std::string expected=player ? (riding?"FRCPESXUTLM":"FCPESXUTLM") : "EA";
    if(coast)expected+='B';if(player)expected+="WHD";
    if(!player || riding)expected+='Q';
    assert(calls==expected);
   }
  }else assert(false);
 }
 if(check=="routing"){
  Seed(true);mutateFlag=false;s_cur=&s_aiSessions[0];
  StopDriving(false,true,false,false,nullptr);
  StopDriving(false,true,false,false,nullptr);
  assert(closed==1 && s_combatProxyCount==7 && VehicleRadio::nativeOn && !trailerEnds);
  assert(!mixerStops && !impactStops && !hornStops);
 }
 std::printf("teardown ownership: %s passed (32 interleaved scenarios)\n",argv[1]);
}
'''

if 's_playerSession.riderSeat.cameraOffset' in core:
    fixture = fixture.replace('struct TESObjectREFR {',
        read('drivables/DrivingSeat.h').replace('#pragma once', '') + '\nstruct TESObjectREFR {', 1)
    fixture = fixture.replace('NiVector3 riderCameraOffset={1,2,3};',
        'Drivables::DrivingSeat::State riderSeat={0,{1,2,3}};')

if 'HopperRuntime::State hopper;' in state:
    fixture = fixture.replace('int aiRoute=0,aiPursuit=0,formationFollow=0,hopperBounce=0,hoverMotion=0,hoverGlide=0;',
        'struct {int bounce=0;bool contact=false;float charge=0;} hopper;\nint aiRoute=0,aiPursuit=0,formationFollow=0,hoverMotion=0,hoverGlide=0;')
    fixture = fixture.replace('float roadFollowHk=3;', 'float roadFollowHk=3,launchMS=0;')

if 'EngineDemand::State engineDemand;' in state:
    fixture = fixture.replace('struct Session {',
        read('drivables/EngineDemand.h').replace('#pragma once', '') + '\nstruct Session {', 1)
    fixture = fixture.replace('driveActive=true,engineOn=true;',
        'driveActive=true;Drivables::EngineDemand::State engineDemand={0,true};')
    fixture = fixture.replace('float engStartTimer=0,speed=5;', 'float speed=5;')

if 'RideNavigation::State navigation;' in state:
    fixture = fixture.replace('struct Session {',
        'struct Session {\nstruct {UInt32 chaseTargetID=0;int route=0,pursuit=0,formation=0;} navigation;', 1)

if __name__ == '__main__':
    with TemporaryDirectory(prefix='teardown-ownership-') as directory:
        path = Path(directory)
        cpp = path / 'test.cpp'
        cpp.write_text(fixture)
        failures = []
        for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                            '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
            exe = path / mode
            subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root / 'drivables'), str(cpp), '-o', str(exe)], check=True)
            for case in ['radio-power', 'radio-state', 'tow', 'combat', 'mixer', 'routing']:
                result = subprocess.run([str(exe), case])
                if result.returncode:
                    failures.append(f'{mode}/{case}: {result.returncode}')
        if failures:
            raise SystemExit('teardown ownership failures: ' + ', '.join(failures))
