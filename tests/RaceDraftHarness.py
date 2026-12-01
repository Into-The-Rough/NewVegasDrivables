"""Exercise production slipstream policy, UI/audio boundaries and dynamics parameter wiring."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
from tempfile import TemporaryDirectory
import subprocess
import re
import xml.etree.ElementTree as ET

root=Path(__file__).resolve().parents[1]
source=legacy_transition_schema((root/'drivables/Racing.cpp').read_text())
def function(name):
    m=re.search(r'\b(?:static )?(?:void|float|Command|bool) '+name+r'\([^;{}]*\)\s*\{',source)
    start=m.start();brace=source.index('{',start);depth=1
    for end in range(brace+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[start:end+1]
    raise AssertionError(name)
state=source[source.index('\tstruct DraftSlot '):source.index('\n\n\tstatic TESObjectREFR* Ref')]
production='\n'.join(function(n) for n in ['CycleFinish','WantsCycleSprint','ClearDraft','DragScale','PedalEffortScale','UpdateDraft','DraftHud','CheckpointBeep','RoadCommand'])
core=legacy_transition_schema((root/'Drivables.cpp').read_text())
a=core.index('static bool StepPatchDynamics(');a=core.index('\n\t\tDrivingDynamics::Parameters p = DynamicsParameters();',a)
b=core.index('\n\t\ts_dynamics.forward = forward;',a)
parameter_code=core[a:b]
fixture=r'''
#include "dynamics/RaceCore.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/RaceCycle.h"
#include "dynamics/CarRaceNavigation.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
using namespace RaceCore;
namespace Dynamite {bool Lane(unsigned,const Track&,const Car*,unsigned,float,float&){return false;}}
using UInt32=std::uint32_t;using UInt8=unsigned char;
constexpr unsigned kEntrants=8;
enum Phase {Idle,Preparing,Countdown,Running,Results};
Phase s_phase=Running;
unsigned s_laps=2;float s_time=10;
bool s_slipstream=true,s_checkpointBeep=true,s_catchup=true;
Track s_track;
static bool WantsCycleSprint(const struct Racer&);
struct Racer {
 UInt32 vehicle=0,driver=0;Car car;Progress progress;Driver brain;RaceCycle::Energy energy;CarRaceNavigation::State navigation;
 bool mounted=true,remote=false,returning=false,recover=false,knockedOff=false;float roadSpeed=48;
};
Racer s_racers[8];unsigned s_entrants=8;
struct VehicleSessionState {bool driving=true,driveActive=true,engineOn=true,airborne=false;unsigned mountPhase=0;};
VehicleSessionState banks[8];
VehicleSessionState* SessionForVehicle(UInt32 id){for(unsigned i=0;i<8;++i)if(id==s_racers[i].vehicle)return &banks[i];return nullptr;}
struct TESObjectREFR {UInt32 refID=0;bool loaded=true;void* GetRefNiNode(){return loaded?this:nullptr;}};
TESObjectREFR cars[8],driver;
TESObjectREFR* Ref(UInt32 id){for(auto& c:cars)if(id==c.refID)return &c;return nullptr;}
UInt32 VehicleFilterInfo(TESObjectREFR* r,UInt8 layer){assert(r && layer==37);return r->refID;}
bool rayComplete[8],rayHit[8];TESObjectREFR* owners[8];unsigned picks=0;
bool ProbeRay(float x,float y,float z,float ex,float ey,float ez,UInt32 filter,float* fraction,UInt32*,TESObjectREFR** owner,int*,UInt8**,void*,bool skip,bool* complete){
 assert(fraction && complete && !skip && z==132 && ez==132 && x==0 && ex==0);
 for(unsigned i=0;i<8;++i)if(cars[i].refID==filter){
  assert(y==s_racers[i].car.p.y && ey>y);++picks;*fraction=.5f;*complete=rayComplete[i];*owner=owners[i];return rayHit[i];
 }
 assert(false);return false;
}
struct Tile {bool visible=false;float amount=0,alpha=0;};Tile tile,rootTile;
struct HUDMainMenu {Tile* tile=&rootTile;static HUDMainMenu* Get(){static HUDMainMenu hud;return &hud;}};
bool tilePresent=true;
Tile* TileChild(Tile* root,const char* name){assert(root==&rootTile && !strcmp(name,"drvRaceDraft"));return tilePresent?&tile:nullptr;}
void TileFloat(UInt8* ptr,const char* name,float f){assert(ptr==(UInt8*)&tile);
 if(!strcmp(name,"_draft")){assert(f>=0 && f<=1);tile.amount=f;}
 else if(!strcmp(name,"alpha")){assert(f>=0 && f<=255);tile.alpha=f;}
 else if(!strcmp(name,"visible"))tile.visible=f!=0;
 else assert(false);
}
unsigned soundInits=0,plays=0;bool audioAvailable=true;
namespace RaceAudio {void Checkpoint(){++soundInits;if(audioAvailable)++plays;}}
struct Sound {UInt32 soundKey=~0u;void Play(){assert(soundKey!=~0u);++plays;}};
struct BSGameSound {enum {kFlag_2D=1,kFlag_UnkBit8=256};};
struct BSAudioManager {
 static BSAudioManager* Get(){static BSAudioManager manager;return &manager;}
 void InitSoundPath(Sound& sound,const char* name,UInt32 flags){
  assert(!strcmp(name,"Data\\Sound\\fx\\ui\\hacking\\ui_hacking_passgood.wav") && flags==257);++soundInits;if(audioAvailable)sound.soundKey=123;
 }
};
template<class... A>void Log(const char*,A...){}
Command CarRoadCommand(Racer& r,const Car& car,const Car* traffic,unsigned count,float dt){
 CarRaceNavigation::Access access;access.ready=true;
 return CarRaceNavigation::Drive(s_track,r.navigation,r.brain,car,traffic,count,dt,access);
}
'''
physics=r'''
namespace Racing {float DragScale(UInt32 vehicle){return ::DragScale(vehicle);}float PedalEffortScale(UInt32 vehicle,float& catchup){return ::PedalEffortScale(vehicle,catchup);}}
UInt32 s_vehRefID=100;bool s_airborne=false,s_cycle=false;
bool s_aiDriving=false;namespace InsaneMode{void ApplyOverdrive(UInt32,DrivingDynamics::Parameters&,bool&){}}
struct {} s_cfg;float s_tyreDeflate[4]{},driveScale=1;
namespace FlatTyreFeel {template<class C,class T> float RollingMultiplier(const C&,const T&){return 1;}}
namespace HordePickups {void TuneBoost(UInt32,DrivingDynamics::Parameters&,bool){}}
namespace RiderFitness {struct Factors {};void ScaleDynamics(DrivingDynamics::Parameters&,const Factors&){}}
RiderFitness::Factors s_riderStep;
DrivingDynamics::Parameters DynamicsParameters(){DrivingDynamics::Parameters p;p.aeroDrag=4;p.bicycle=s_cycle;return p;}
DrivingDynamics::Parameters ApplyParameters(float forward,float throttle,float serviceBrake,float handbrake,bool boost=false){
'''+parameter_code+r'''
 return p;
}
'''
tests=r'''
void tick(unsigned count,float dt=.01f){for(unsigned i=0;i<count;++i)UpdateDraft(dt);}
void fresh(){ClearDraft();UpdateDraft(0);tick(100);}
int main(){
 float catchup=0;assert(PedalEffortScale(0,catchup)==1 && PedalEffortScale(100,catchup)==1);
 s_track.length=100000;s_track.count=4;s_track.halfWidth=768;
 s_track.points[0]={0,0,0};s_track.points[1]={0,25000,0};s_track.points[2]={25000,25000,0};s_track.points[3]={25000,0,0};
 Car follow,lead;follow.present=lead.present=true;follow.speed=lead.speed=25;lead.p.y=lead.distance=1000;
 assert(DraftStrength(follow,lead,s_track.length)==1);
 Car bike=follow,bikeLead=lead;bike.cycle=bikeLead.cycle=true;bike.speed=bikeLead.speed=8;bike.halfLength=bikeLead.halfLength=56;bike.halfWidth=bikeLead.halfWidth=35;bikeLead.distance=bikeLead.p.y=300;
 assert(!DraftStrength(bike,bikeLead,s_track.length));bike.speed=bikeLead.speed=25;assert(!DraftStrength(bike,bikeLead,s_track.length));
 follow.allowDraft=false;assert(!DraftStrength(follow,lead,s_track.length));follow.allowDraft=true;lead.allowDraft=false;assert(!DraftStrength(follow,lead,s_track.length));lead.allowDraft=true;bikeLead.p.y=bikeLead.distance=900;assert(!DraftStrength(bike,bikeLead,s_track.length));
 bike.draft=1;bike.topSpeed=8;assert(DraftTopSpeed(bike)==8);follow.draft=1;follow.allowDraft=false;assert(DraftTopSpeed(follow)==follow.topSpeed);follow.allowDraft=true;
 Car other=lead;other.p.x=600;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.heading=kPi;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.p.z=200;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.distance=10000;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.speed=0;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.slip=.5f;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.p.y=other.distance=400;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.p.y=other.distance=2600;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.halfWidth=NAN;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.p.x=NAN;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.present=false;assert(!DraftStrength(follow,other,s_track.length));
 other=lead;other.racing=false;assert(!DraftStrength(follow,other,s_track.length));
 follow.distance=99500;lead.distance=500;assert(DraftStrength(follow,lead,s_track.length)==1);
 for(float dt:{1.f/30,1.f/60,1.f/144}){
  float amount=0;for(float t=0;t<1;t+=dt)amount=DraftAmount(amount,1,dt);assert(amount==1);
  for(float t=0;t<.7f;t+=dt)amount=DraftAmount(amount,0,dt);assert(amount==0);
 }
 assert(DraftAmount(NAN,NAN,.1f)==0);
 for(unsigned i=0;i<8;++i){
  auto& r=s_racers[i];r.vehicle=cars[i].refID=100+i;r.driver=200+i;
  r.car.p={0,1000.f*i,12};r.car.distance=r.car.p.y;r.car.speed=25;r.car.present=true;rayComplete[i]=true;
 }
 UpdateDraft(0);tick(30);assert(s_racers[0].car.draft>0 && s_racers[0].car.draft<1);
 DraftHud(true);assert(tile.visible && tile.amount==s_racers[0].car.draft);tick(70);
 for(unsigned i=0;i<7;++i){assert(s_drafts[i].leader==101+i && s_racers[i].car.draft==1 && DragScale(100+i)==.75f);}
 assert(s_racers[7].car.draft==0 && DragScale(107)==1 && DragScale(999)==1 && DragScale(0)==1);
 unsigned before=picks;s_draftPoll=.1f;tick(60,1.f/60);assert(picks-before<=70);
 rayHit[0]=true;owners[0]=&cars[5];fresh();assert(DragScale(100)==1 && DragScale(101)==.75f);
 rayComplete[0]=false;rayHit[0]=false;fresh();assert(DragScale(100)==1);
 rayComplete[0]=true;rayHit[0]=true;owners[0]=&cars[1];fresh();assert(DragScale(100)==.75f);
 driver.refID=s_racers[1].driver;owners[0]=&driver;fresh();assert(DragScale(100)==.75f);
 rayHit[0]=false;owners[0]=nullptr;
 s_racers[0].car.cycle=true;s_racers[0].car.draft=1;assert(DragScale(100)==1);UpdateDraft(.01f);assert(s_racers[0].car.draft==0 && !s_drafts[0].vehicle);s_racers[0].car.cycle=false;fresh();
 s_racers[1].car.allowDraft=false;s_racers[1].car.draft=1;assert(DragScale(101)==1);fresh();assert(s_drafts[0].leader!=101 && s_racers[1].car.draft==0);s_racers[1].car.allowDraft=true;fresh();
 banks[0].airborne=true;UpdateDraft(.01f);assert(DragScale(100)==1);banks[0].airborne=false;
 banks[0].mountPhase=3;fresh();assert(DragScale(100)==1);banks[0].mountPhase=0;
 banks[0].engineOn=false;fresh();assert(DragScale(100)==1);banks[0].engineOn=true;
 s_racers[0].remote=true;fresh();assert(DragScale(100)==1);s_racers[0].remote=false;
 s_racers[0].returning=true;fresh();assert(DragScale(100)==1);s_racers[0].returning=false;
 s_racers[0].progress.dnf=true;fresh();DraftHud(true);assert(!tile.visible && DragScale(100)==1);s_racers[0].progress.dnf=false;
 s_racers[0].progress.finished=true;fresh();assert(DragScale(100)==1);s_racers[0].progress.finished=false;
 cars[0].loaded=false;fresh();assert(DragScale(100)==1);cars[0].loaded=true;
 fresh();cars[0].refID=s_racers[0].vehicle=500;UpdateDraft(.01f);assert(s_racers[0].car.draft<.02f && DragScale(100)==1);
 cars[0].refID=s_racers[0].vehicle=100;fresh();
 s_cycle=true;assert(ApplyParameters(8,1,0,0).aeroDrag==4&&ApplyParameters(25,1,0,0).aeroDrag==4);s_cycle=false;
 auto original=DynamicsParameters();auto reduced=ApplyParameters(25,1,0,0);
 assert(reduced.aeroDrag==3 && original.aeroDrag==4 && reduced.mass==original.mass && reduced.engineTorque==original.engineTorque && reduced.brakeTorque==original.brakeTorque);
 assert(ApplyParameters(25,0,0,0).aeroDrag==4 && ApplyParameters(-25,1,0,0).aeroDrag==4);
 assert(ApplyParameters(25,1,1,0).aeroDrag==4 && ApplyParameters(25,1,0,1).aeroDrag==4);
 s_airborne=true;assert(ApplyParameters(25,1,0,0).aeroDrag==4);s_airborne=false;
 DrivingDynamics::State normal,drafting;DrivingDynamics::Reset(normal,original);DrivingDynamics::Reset(drafting,reduced);
 normal.forward=drafting.forward=25;
 DrivingDynamics::FrameInput input;input.dt=.01f;input.integrate=false;input.drivetrain=true;input.engineOn=true;
 assert(DrivingDynamics::StepFrame(normal,original,input) && DrivingDynamics::StepFrame(drafting,reduced,input));
 assert(normal.dragForce<0 && drafting.dragForce<0 && std::fabs(drafting.dragForce-normal.dragForce*.75f)<.01f);
 Racer r=s_racers[0];r.car.topSpeed=36;r.car.draft=1;r.car.speed=37.9f;r.roadSpeed=37;
 assert(DraftTopSpeed(r.car)>38 && RoadCommand(r,nullptr,0,.1f).brake>0);
 r.roadSpeed=0;auto stop=RoadCommand(r,nullptr,0,.1f);assert(stop.brake==1 && stop.throttle==0 && !stop.recover);
 r.car.topSpeed=48;assert(DraftTopSpeed(r.car)==48);
 DraftHud(false);assert(!tile.visible && tile.alpha==0);DraftHud(true);assert(tile.visible);
 tilePresent=false;DraftHud(true);tilePresent=true;
 s_slipstream=false;assert(DragScale(100)==1);UpdateDraft(.1f);DraftHud(true);assert(!tile.visible);
 s_slipstream=true;fresh();s_phase=Results;assert(DragScale(100)==1);UpdateDraft(.1f);DraftHud(true);assert(!tile.visible);
 CheckpointBeep();assert(plays==1 && soundInits==1);s_checkpointBeep=false;CheckpointBeep();assert(plays==1 && soundInits==1);
 s_checkpointBeep=true;audioAvailable=false;CheckpointBeep();assert(plays==1 && soundInits==2);
 //the ordered gate state owns event delivery; standing in or recrossing a passed gate cannot repeat it.
 s_track.gateCount=2;s_track.gates[0]={{0,0,0},{0,1,0},0,900};s_track.gates[1]={{0,1000,0},{0,1,0},1000,900};
 Progress progress;audioAvailable=true;
 for(unsigned i=0;i<100;++i)if(Advance(s_track,progress,{0,-100,0},{0,100,0},2,1,.01f))CheckpointBeep();
 assert(plays==2 && progress.next==1);
 s_phase=Running;s_racers[1].car.cycle=true;s_racers[1].brain.personality={1,1,1,1};
 assert(PedalEffortScale(100,catchup)==1 && PedalEffortScale(101,catchup)==1.04f && PedalEffortScale(999,catchup)==1);
 s_cycle=true;s_vehRefID=101;auto baseline=DynamicsParameters();auto stronger=ApplyParameters(8,1,0,0);
 assert(stronger.engineTorque==baseline.engineTorque*1.04f && stronger.clutchCapacity==baseline.clutchCapacity*1.04f && stronger.aeroDrag==baseline.aeroDrag && stronger.engineMaxRPM==baseline.engineMaxRPM*1.02f && stronger.shiftUpFullRPM==baseline.shiftUpFullRPM*1.02f);
 auto sprint=ApplyParameters(8,1,0,0,true);assert(std::fabs(sprint.engineMaxRPM/stronger.engineMaxRPM-1.2f)<.0001f);
 s_racers[1].brain.catchup=.06f;auto pursuit=ApplyParameters(8,1,0,0);
 assert(std::fabs(pursuit.engineTorque/stronger.engineTorque-1.06f)<.0001f && std::fabs(pursuit.engineMaxRPM/stronger.engineMaxRPM-1.06f)<.0001f);
 s_vehRefID=100;auto player=ApplyParameters(8,1,0,0);assert(player.engineTorque==baseline.engineTorque && player.engineMaxRPM==baseline.engineMaxRPM);
 s_vehRefID=101;s_catchup=false;auto disabled=ApplyParameters(8,1,0,0);assert(disabled.engineTorque==stronger.engineTorque);s_catchup=true;
 s_racers[1].knockedOff=true;assert(ApplyParameters(8,1,0,0).engineTorque==stronger.engineTorque);s_racers[1].knockedOff=false;
 for(float amount:{-1.f,NAN,0.f,.03f,.06f,1.f}){
  s_racers[1].brain.catchup=amount;auto result=ApplyParameters(8,1,0,0);
  float expected=1+(std::isfinite(amount)?Clamp(amount,0,kCatchupMax):0);
  assert(std::fabs(result.engineTorque/stronger.engineTorque-expected)<.0001f && std::fabs(result.engineMaxRPM/stronger.engineMaxRPM-expected)<.0001f);
 }
 s_racers[1].brain.catchup=0;
 for(unsigned mode=0;mode<4;++mode){
  s_phase=Running;s_racers[1].car.cycle=true;s_racers[1].progress.dnf=s_racers[1].progress.finished=false;
  if(mode==0)s_phase=Countdown;if(mode==1)s_racers[1].car.cycle=false;if(mode==2)s_racers[1].progress.dnf=true;if(mode==3)s_racers[1].progress.finished=true;
  assert(PedalEffortScale(101,catchup)==1);
 }
 puts("PASS race-only NPC pedal strength, unchanged player/cars/drag and disabled finish/DNF/countdown gates");
 puts("PASS production physical catch-up capped at 6 percent, player exclusion, toggle, knocked-off and invalid-input gates");
 puts("PASS drafting geometry/wrap/invalid inputs, independent eight-car sampling, native LOS contract, 30/60/144 Hz fades, neutral non-racers, physics drag-only wiring and brake/air gates, road caps, HUD, live toggles, native checkpoint sound failure and ordered events");
}
'''
if 'engineDemand.running' in source:
    engine_header = (root / 'drivables/EngineDemand.h').read_text()
    engine_state = engine_header[engine_header.index('\tstruct State\n'):engine_header.index('\n\tstruct Outputs')]
    fixture = fixture.replace('struct VehicleSessionState {',
        'namespace Drivables::EngineDemand {\n' + engine_state + '\n}\nstruct VehicleSessionState {', 1)
    fixture = fixture.replace('bool driving=true,driveActive=true,engineOn=true,airborne=false;', 'bool driving=true,driveActive=true,airborne=false;Drivables::EngineDemand::State engineDemand{0,true};')
    tests = tests.replace('banks[0].engineOn', 'banks[0].engineDemand.running')

with TemporaryDirectory(prefix='race-draft-') as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
    cpp.write_text(fixture+state+production+physics+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
xml=(root/'mod/menus/prefabs/Drivables/DrivablesDashboard.xml').read_text()
xml=re.sub(r'&(?!amp;|lt;|gt;|quot;|apos;)[A-Za-z_][A-Za-z_0-9]*;','1',xml)
tree=ET.fromstring('<root>'+xml+'</root>')
bar=tree.findall('.//rect[@name="drvRaceDraft"]');assert len(bar)==1
assert bar[0].find('visible').text=='0' and bar[0].find('_draft').text=='0'
assert bar[0].find('text/string').text=='SLIPSTREAM'
assert bar[0].find('image[@name="drvRaceDraftFill"]/width/copy').get('trait')=='_draft'
print('PASS vanilla HUD bar fragment and native alpha/width bindings')
