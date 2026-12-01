"""Exercise exposed ride selection, seat origins and owned input state from production."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
anim = (root / 'drivables/RiderAnim.cpp').read_text()
core = (root / 'Drivables.cpp').read_text()
config = (root / 'drivables/Config.h').read_text()

def function(source, signature):
    start = source.index(signature)
    end = source.index('\n\t}', start) + len('\n\t}')
    return source[start:end]

selection = '\n'.join(line for line in config.splitlines()
                      if 'inline bool HasExposedRider(' in line or 'inline bool SeatsOpenCabDriver(' in line
                      or 'inline bool CapturesRideInput(' in line)
position = function(anim, '\tstatic void CyclePackTrim(') + '\n' + function(anim, '\tstatic bool SeatedCapsulePosition(') + '\n' + function(anim, '\tbool ExposedRiderPosition(')
loop = function(anim, '\tUInt32 PlayerRideLoop(')
start = core.index('\t\ts_savedControlFlags = pc->pcControlFlags;', core.index('static void StartDriving(TESObjectREFR* veh, bool resume)'))
end = re.compile(r'\n\s*s_savedPlayerRotation =').search(core, start).start()
begin = core[start:end]
start = core.index('//a deferred handoff is released by the camera transition')
restore = core[start:core.index('RestoreCameraState', start)]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
using UInt32=unsigned;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiMatrix33 {float cr[3][3]{{1,0,0},{0,1,0},{0,0,1}};};
struct TESObjectREFR {};
struct Actor {};
struct Form {unsigned refID=0;};
struct Config {
 bool livingMount=false,bicycle=false,humanPowered=false,hoverBike=false,standingRider=false;
 bool riderViewModel=false,motorcycle=false,openCab=false,boat=false;
 float bicycleAnimZ=0,bicycleStandRise=0,bicycleStandForward=0,deckAnimFwdOff=0,deckAnimZOff=0;
} s_cfg;
struct PlayerSession { Config& cfg; } s_playerSession{s_cfg};
struct Pack;
struct BicycleRider {
 bool worldValid=true,cycle=false,deck=false;
 Pack* cyclePack=nullptr;
 NiVector3 world{10,20,30};NiMatrix33 rotation;
 unsigned bodyIdleFormID=50;
} s_player,aiRider;
struct Bank{NiVector3 riderCameraOffset;} s_aiSessions[8],playerBank;
Bank* s_cur=&playerBank;
bool s_aiDriving=false,s_driving=true,aiActive=false;
bool IsAiBank(Bank* b){return b>=s_aiSessions && b<s_aiSessions+8;}
bool AiRiderActive(unsigned i){assert(i<8);return aiActive;}
BicycleRider& AiRider(unsigned i){assert(i<8);return aiRider;}
bool CyclePackActive(const BicycleRider& r){return r.cycle;}
bool DeckPackActive(const BicycleRider& r){return r.deck;}
float deckDrop=0;
float DeckPackZ(const BicycleRider&){return s_cfg.deckAnimZOff-deckDrop;}
unsigned cycleSync=0,bodySync=0;
void SyncBicycleRiderNode(BicycleRider&,Actor*,TESObjectREFR*){++cycleSync;}
void SyncSeatedRiderNode(TESObjectREFR*){++bodySync;}
bool s_seatedRiderActive=false,s_seatedRiderWorldValid=true,transition=false;
NiVector3 s_seatedRiderWorld{40,50,80};
unsigned s_seatedRiderIdleFormID=51;
bool SeatedRiderTransitionActive(){return transition;}
struct Pack {bool active=false,currentLoop=false;Form* current=nullptr;struct {unsigned state=0;} machine;};
struct Player {unsigned pcControlFlags=0;bool autoMove=true;unsigned refID=0x14;};
unsigned s_savedControlFlags=0;constexpr unsigned kDrivingControlMask=0x69;
constexpr unsigned kExposedRideControlMask=0x40;
struct {bool controlsHeld=false;} s_cameraTransition;
template<class P,class F> static void SetPlayerControlFlags(P* pc,F flags){if(pc)pc->pcControlFlags=flags;}
namespace MountInput {unsigned begins=0;void Begin(){++begins;}}
namespace MountDialogue {void SetRideLoop(unsigned){}}
bool s_playerCabSeat=false,directHull=false,cabSeatResolves=false;
TESObjectREFR* veh=nullptr;
namespace CamTrim {bool InputHookLive(){return true;}}
bool ResolveDriverBodySeat(TESObjectREFR*,NiVector3&){return cabSeatResolves;}
namespace SealedCab {unsigned unsealed=0;bool CanSealTarget(){return true;}void UnsealTarget(unsigned,const char*){++unsealed;}}
void Log(const char*,...){}
'''
ride_mask = ('bool SealsCabDriver(const Config& c){return !c.openCab&&!HasExposedRider(c)&&!c.livingMount;}\n'
    'bool UsesTyreContact(const Config& c){return !c.boat;}\n'
    + re.search(r'\tstatic bool CapturesPlayerInput\([^\n]*', core)[0] + '\n'
    + re.search(r'\tstatic UInt8 RideControlMask\([^\n]*', core)[0].replace('UInt8', 'unsigned') + '\n')
pack_source = ''
for name in ('Cycle', 'Deck'):
    pack = (root / f'drivables/{name}Anim.cpp').read_text()
    pack_source += f'\n#include "dynamics/{name}Policy.h"\nnamespace {name}Anim {{\nusing namespace {name}Policy;\nPack s_player;\nfloat stand = 0;\nbool Active() {{ return s_player.active; }}\nfloat StandWeight(const Pack&) {{ return stand; }}\nfloat StandWeight() {{ return stand; }}\n'
    pack_source += function(pack, '\tunsigned SeatLoopForm(') + '\n}\n'

tests = r'''
int main(){
 Actor actor;TESObjectREFR vehicle;NiVector3 position;
 assert(!ExposedRiderPosition(&actor,&vehicle,position));
 s_cfg.openCab=true;assert(!ExposedRiderPosition(&actor,&vehicle,position));
 s_cfg={};s_cfg.livingMount=true;assert(!ExposedRiderPosition(&actor,&vehicle,position));
 s_cfg={};s_cfg.bicycle=s_cfg.riderViewModel=true;
 assert(ExposedRiderPosition(&actor,&vehicle,position));
 assert(position.x==10 && position.y==20 && position.z==30);
 s_player.cycle=true;s_cfg.bicycleAnimZ=12;
 s_player.rotation.cr[0][2]=1;s_player.rotation.cr[2][2]=0;
 assert(ExposedRiderPosition(&actor,&vehicle,position) && position.x==22 && position.z==30);
 //a profile that stands to ride lifts and shifts the rider by how far out of the saddle he is
 s_cfg.bicycleStandRise=8;s_cfg.bicycleStandForward=6;
 assert(ExposedRiderPosition(&actor,&vehicle,position) && position.x==22 && position.y==20);
 CycleAnim::stand=.5f;
 assert(ExposedRiderPosition(&actor,&vehicle,position) && position.x==26 && position.y==23 && position.z==30);
 CycleAnim::stand=0;s_cfg.bicycleStandRise=s_cfg.bicycleStandForward=0;
 s_player.cycle=false;s_player.deck=true;s_cfg.deckAnimFwdOff=5;s_cfg.deckAnimZOff=2;
 assert(ExposedRiderPosition(&actor,&vehicle,position) && position.x==12 && position.y==25);
 deckDrop=.5f;assert(ExposedRiderPosition(&actor,&vehicle,position) && position.x==11.5f && position.y==25);deckDrop=0;
 s_player.deck=false;s_player.worldValid=false;
 assert(!ExposedRiderPosition(&actor,&vehicle,position));s_player.worldValid=true;
 s_player.world.z=NAN;assert(!ExposedRiderPosition(&actor,&vehicle,position));s_player.world.z=30;
 assert(!ExposedRiderPosition(nullptr,&vehicle,position));
 assert(!ExposedRiderPosition(&actor,nullptr,position));
 s_aiDriving=true;s_cur=&s_aiSessions[3];aiActive=true;
 aiRider.world={101,102,103};assert(ExposedRiderPosition(&actor,&vehicle,position) && position.z==103);
 s_aiDriving=false;s_cur=&playerBank;aiActive=false;
 for(unsigned kind=0;kind<3;++kind){
  s_cfg={};s_cfg.humanPowered=kind==0;s_cfg.hoverBike=kind==1;s_cfg.standingRider=kind==2;
  s_seatedRiderActive=true;
  assert(ExposedRiderPosition(&actor,&vehicle,position));
  assert(position.x==40 && position.y==50 && position.z==50);
 }
 //an open cab seats its driver on the same pelvis origin, a boat parks its driver over the deck
 s_cfg={};s_cfg.openCab=true;
 assert(ExposedRiderPosition(&actor,&vehicle,position) && position.x==40 && position.y==50 && position.z==50);
 s_cfg.boat=true;assert(!ExposedRiderPosition(&actor,&vehicle,position));
 s_cfg.boat=false;s_cfg.livingMount=true;assert(!ExposedRiderPosition(&actor,&vehicle,position));
 s_cfg={};s_cfg.standingRider=true;
 s_seatedRiderWorldValid=false;assert(!ExposedRiderPosition(&actor,&vehicle,position));s_seatedRiderWorldValid=true;
 s_seatedRiderActive=false;assert(!ExposedRiderPosition(&actor,&vehicle,position));s_seatedRiderActive=true;
 assert(PlayerRideLoop()==51);transition=true;assert(!PlayerRideLoop());transition=false;
 s_cfg.bicycle=s_cfg.riderViewModel=true;assert(PlayerRideLoop()==50);
 Form clip{100};CycleAnim::s_player={true,true,&clip};assert(PlayerRideLoop()==100);
 CycleAnim::s_player.machine.state=CyclePolicy::kSJump;assert(!PlayerRideLoop());
 CycleAnim::s_player.machine.state=CyclePolicy::kSWheelie;assert(!PlayerRideLoop());
 CycleAnim::s_player.machine.state=CyclePolicy::kSIdle;
 CycleAnim::s_player.currentLoop=false;assert(!PlayerRideLoop());CycleAnim::s_player={};
 DeckAnim::s_player={true,true,&clip};assert(PlayerRideLoop()==100);
 DeckAnim::s_player.machine.state=DeckPolicy::kSAir;assert(!PlayerRideLoop());
 DeckAnim::s_player.machine.state=DeckPolicy::kSRide;
 DeckAnim::s_player.currentLoop=false;assert(!PlayerRideLoop());DeckAnim::s_player={};
 s_driving=false;assert(!PlayerRideLoop());s_driving=true;
 //the native combat gate reads movement bit 1. Exposed and seated open-cab starts must never add it, they hold
 //sneak (0x40) only and capture input, so does a closed ground cab with a driver seat. A seatless closed car and an open boat keep the driving lock
 for(unsigned kind=0;kind<5;++kind) for(unsigned flags=0;flags<256;++flags){
  s_cfg={};s_cfg.bicycle=kind==1;s_cfg.openCab=kind==2||kind==3;s_cfg.boat=kind==3;
  directHull=true;cabSeatResolves=kind==4;
  bool exposed=kind==1||kind==2||kind==4;
  Player player{flags,true};unsigned before=MountInput::begins;Begin(&player);
  assert(player.pcControlFlags==(exposed?flags|0x40:flags|0x69));
  assert(MountInput::begins==before+exposed);
  if(exposed){assert(!player.autoMove);player.pcControlFlags|=2;}
  assert(s_playerCabSeat==(kind==4));
  Restore(&player,false);assert(player.pcControlFlags==(exposed?flags|2:flags));assert(!s_playerCabSeat);
  if(exposed){
   Player horse{flags,true};Begin(&horse);s_cameraTransition.controlsHeld=false;
   Restore(&horse,true);assert(horse.pcControlFlags==flags);
   Player held{flags,true};Begin(&held);s_cameraTransition.controlsHeld=true;
   Restore(&held,true);assert(held.pcControlFlags==(flags|0x40));s_cameraTransition.controlsHeld=false;
  }
 }
 puts("exposed riders: profile gates, player/NPC seat origins, pack trims, invalid poses, greeting loops and native control-lock ownership passed");
}
'''
with TemporaryDirectory(prefix='exposed-rider-') as directory:
    path=Path(directory)
    source=fixture+pack_source+selection+ride_mask+position+loop+'\nvoid Begin(Player* pc){\n'+begin+'\n}\nvoid Restore(Player* pc,bool deferHandoff){\n'+restore+'\n}\n'+tests
    if 's_cur->riderSeat' in begin:
        source=source.replace('struct Bank{NiVector3 riderCameraOffset;}',
            (root/'drivables/DrivingSeat.h').read_text().replace('#pragma once','')
            +'\nnamespace DrivingSeat=Drivables::DrivingSeat;\nstruct Bank{DrivingSeat::State riderSeat;}')
    (path/'test.cpp').write_text(source)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie','-I',str(root),str(path/'test.cpp'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')],check=True)
