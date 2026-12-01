"""Actual catchup relocation tail and ride token across synchronous MoveTo events."""
from pathlib import Path
import argparse
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BASE = '12def5d67b14b4d80501f42f7a3681fb59688b07'
parser = argparse.ArgumentParser()
parser.add_argument('--baseline', action='store_true')
parser.add_argument('--native', action='store_true')
parser.add_argument('--core', type=Path, default=ROOT / 'Drivables.cpp')
args = parser.parse_args()
current = args.core.read_text()
baseline = subprocess.check_output(['git', 'show', BASE + ':Drivables.cpp'], cwd=ROOT, text=True)


def block(text, marker):
    start = text.index(marker)
    opening = text.index('{', start)
    depth = 1
    for end in range(opening + 1, len(text)):
        depth += (text[end] == '{') - (text[end] == '}')
        if not depth:
            return text[start:end + 1]
    raise AssertionError(marker)


def relocation(text, name):
    extracted = 'CompanionMountCatchup::Update(' in text
    catchup = (ROOT / 'drivables/CompanionMountCatchup.cpp').read_text() if extracted else ''
    body = block(catchup, 'bool Update(') if extracted else block(text, 'static bool UpdateCompanionMountCatchup(')
    #the relocation is the pair move the catchup shares with the unstick repair, replayed with it
    shared = 'using Drivables::CompanionMountCatchup::PairMove;\n' + block(catchup, 'static TESObjectREFR* Anchor(') + '\n' + block(catchup, 'PairMove MovePair(') + '\n' if 'PairMove MovePair(' in catchup else ''
    tail = body[body.index('\t\tUInt32 horseID ='):]
    hold = '' if extracted else block(text, 'static void HoldCompanionMount(')
    caller = block(text, 'static void UpdateAiLivingMount(')
    branch = block(caller, 'if (s_cur->rideSource == kRide_Companion && index < kMaxAiSessions)')
    function = 'namespace CompanionMountCatchup {\n' + shared + 'bool Update(Drivables::CompanionMountCatchup::State&, const Config& config, UInt32 index, Actor* npc, Actor* mount, bool, float) {' if extracted else 'bool UpdateCompanionMountCatchup(UInt32 index, Actor* npc, Actor* mount, bool, float) {'
    return '\nnamespace ' + name + ' {\n' + hold + '\n' + function + '''
 Actor* leader=&lead;NiVector3 point{200,300,44};float gap=2200;const char* why="fell-behind";
''' + tail + ('\n}' if extracted else '') + '''
void Frame() {UInt32 index=1;Actor* npc=&rider;Actor* mount=&horse;float dt=.1f;
''' + branch + '\n ++downstream;\n}\n}\n'


token = '\n'.join(block(current, marker) for marker in [
    'RideContinuation::Token RideContinuation::Capture(', 'bool RideContinuation::Current('])
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
using UInt8=unsigned char;using UInt32=unsigned long;
#endif
#include "drivables/Config.h"
#include "drivables/CompanionMountCatchup.h"
#include "drivables/CompanionCatchupAccess.h"
#include "drivables/RideContinuation.h"
#include "drivables/MountMotion.h"
#include "drivables/DriveActions.h"
#include "dynamics/FormationFollow.h"
struct NiVector3 {float x,y,z;NiVector3(){} NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct Cell {bool attached=true;bool IsAttached(){return attached;}};
class TESForm {public:UInt32 refID=0;bool actor=true;bool IsActor(){return actor;}};
class TESObjectREFR:public TESForm {public:NiVector3 position{0,0,0};Cell* parentCell=nullptr;bool deleted=false;bool IsDeleted(){return deleted;}};
struct AnimData {};
class BaseProcess {public:AnimData* animation=nullptr;AnimData* GetAnimData(){return animation;}};
class Actor:public TESObjectREFR {public:BaseProcess* baseProcess=nullptr;bool dead=false,disabled=false;bool GetDead(){return dead;}bool GetDisabled(){return disabled;}};
class PlayerCharacter:public Actor {public:AnimData* animData1stPerson=nullptr;static PlayerCharacter* GetSingleton(){return nullptr;}};
Actor horse,rider,lead,replacementHorse,replacementRider;Cell cell;BaseProcess oldProcess,newProcess;
std::map<UInt32,TESForm*> forms;
std::vector<unsigned> events;
unsigned mutation=0,boundary=0,moves=0,ownedAfter=0,resolveAfter=0,downstream=0;
bool callbackSeen=false;
namespace Drivables {
struct Session {
 struct Driver {Actor* OwnedActor();}aiNpc;
 bool driving=true,driveActive=true;UInt32 vehRefID=77;Config cfg;
 UInt8 rideSource=2;float heading=9;UInt8 currentGroup=9;
 struct {float speed=21,prevSpeedCmd=22;}planarMotion;
 struct {FormationFollow::State formation;UInt8 groupSlot=0;}navigation;
 CompanionMountCatchup::State companionCatchup;
 struct {float livingMountJumpBuffered=23;}mountJump;
 MountMotion::State mountMotion;LivingMount::FastHoofState livingMountFastHooves;
 float moveWX=24,moveWY=25,trueHorizMS=26,trueVzMS=27,trueWX=28,trueWY=29;
 float fLastX=30,fLastY=31,fLastZ=32,hopperLaunchMS=33,jumpGrace=34,livingMountJumpTime=35;
 bool livingMountJumping=true,livingMountSawAirborne=true,livingMountCarryPending=true;
 NiVector3 prevPos{36,37,38};DriveActions actions;
} bank,otherBank,s_playerSession;
Session* s_cur=&bank;unsigned s_cycleAPGeneration=0;
constexpr UInt8 kRide_Companion=2;constexpr UInt32 kMaxAiSessions=8;
#define s_vehRefID (s_cur->vehRefID)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
#define s_cfg (s_cur->cfg)
#define s_aiNpc (s_cur->aiNpc)
#define s_heading (s_cur->heading)
#define s_curAnimGroup (s_cur->currentGroup)
#define s_moveWX (s_cur->moveWX)
#define s_moveWY (s_cur->moveWY)
#define s_trueHorizMS (s_cur->trueHorizMS)
#define s_trueVzMS (s_cur->trueVzMS)
#define s_trueWX (s_cur->trueWX)
#define s_trueWY (s_cur->trueWY)
#define s_fLastX (s_cur->fLastX)
#define s_fLastY (s_cur->fLastY)
#define s_fLastZ (s_cur->fLastZ)
#define s_prevPos (s_cur->prevPos)
#define s_actions (s_cur->actions)
#define s_hopperLaunchMS (s_cur->hopperLaunchMS)
#define s_jumpGrace (s_cur->jumpGrace)
#define s_livingMountJumping (s_cur->livingMountJumping)
#define s_livingMountSawAirborne (s_cur->livingMountSawAirborne)
#define s_livingMountJumpTime (s_cur->livingMountJumpTime)
#define s_livingMountCarryPending (s_cur->livingMountCarryPending)
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
TESObjectREFR* ResolveVehicleRef(UInt32 id){return static_cast<TESObjectREFR*>(LookupForm(id));}
TESObjectREFR* ResolveVehicleRef(){if(callbackSeen)++resolveAfter;return ResolveVehicleRef(s_vehRefID);}
Actor* AiNpcOwnedActor(){if(callbackSeen)++ownedAfter;auto* actor=LookupForm(14);return actor==&rider?&rider:nullptr;}
Actor* Session::Driver::OwnedActor(){return AiNpcOwnedActor();}
float MountSeatHeight(bool,float saddle){events.push_back(10);return saddle+2;}
void SetRiderCapsuleCollision(Actor*,Actor*,bool){events.push_back(11);}
void Log(const char*,...){events.push_back(12);}
namespace MountMotion {void Stop(State& state){state=State();events.push_back(13);}}
TOKEN
}
namespace HorseMount {bool AiReady(UInt32,Actor*,Actor*){return true;}bool AiMountClipActive(UInt32){return false;}bool AiDismountClipActive(UInt32){return false;}bool AiActionActive(UInt32){return false;}float AiSaddleHeight(UInt32){events.push_back(14);return 20;}void AiSuspend(UInt32){events.push_back(15);}}
namespace HorseHoofTrace {void Reset(UInt32){events.push_back(16);}}
using namespace Drivables;
void Mutate(){
 callbackSeen=true;
 switch(mutation){
 case 0:break;
 case 1:++s_cycleAPGeneration;break;
 case 2:s_cur=&otherBank;break;
 case 3:s_vehRefID=88;break;
 case 4:s_driving=!s_driving;break;
 case 5:s_driveActive=!s_driveActive;break;
 case 6:forms[77]=&replacementHorse;break;
 case 7:forms.erase(77);break;
 case 8:horse.baseProcess=&newProcess;break;
 case 9:horse.baseProcess=nullptr;break;
 case 10:rider.baseProcess=&newProcess;break;
 case 11:rider.baseProcess=nullptr;break;
 case 12:bank.cfg.seatFwdOffset=100;break;
 case 13:++s_cycleAPGeneration;bank=Session();break;
 default:assert(false);
 }
 if(mutation>0&&mutation<8||mutation==13){s_cur->planarMotion.speed=333;s_cur->fLastX=444;}
}
namespace Drivables {void MoveToRef(TESObjectREFR* ref,TESObjectREFR* target,float x,float y,float z){
 ++moves;events.push_back(100+moves);ref->position={target->position.x+x,target->position.y+y,target->position.z+z};
 if(moves==boundary)Mutate();
}}
void Reset(unsigned flags){
 bank=Session();otherBank=Session();s_playerSession=Session();s_cur=&bank;++s_cycleAPGeneration;
 bank.driving=bool(flags&1);bank.driveActive=bool(flags&2);bank.cfg.seatFwdOffset=8;bank.cfg.mountLowSeat=1;
 horse=Actor();rider=Actor();lead=Actor();replacementHorse=Actor();replacementRider=Actor();
 horse.refID=replacementHorse.refID=77;rider.refID=replacementRider.refID=14;lead.refID=90;
 horse.parentCell=rider.parentCell=lead.parentCell=&cell;cell.attached=true;
 horse.position={1,2,3};rider.position={4,5,6};lead.position={7,8,9};
 horse.baseProcess=rider.baseProcess=&oldProcess;
 forms={{77,&horse},{14,&rider},{90,&lead}};events.clear();moves=ownedAfter=resolveAfter=downstream=0;callbackSeen=false;
}
'''.replace('TOKEN', token)
if 'CompanionMountCatchup::Update(' in current:
    access = block(current, 'namespace CompanionCatchupAccess')
    fixture += '\nnamespace Drivables::CompanionCatchupAccess {\n' + '\n'.join(block(access, marker) for marker in [
        'Destination ReadDestination(', 'Ride ReadRide(', 'Actor* OwnedRider(',
        'TESObjectREFR* CurrentHorse(', 'void Hold(', 'void PrepareMove(']) + '\n}\n'
    fixture += '''
namespace Drivables::MountSeat {float Height(const Config&,bool first,float saddle){return MountSeatHeight(first,saddle);}}
namespace Drivables::MountProxyPair {bool Bind(Actor* rider,Actor* horse){SetRiderCapsuleCollision(rider,horse,true);return true;}}
'''
fixture += relocation(baseline, 'Frozen') + relocation(current, 'Candidate')
fixture += r'''
unsigned failures=0,cases=0,valid=0,blocked=0;
void Check(bool ok,const char* why){if(!ok){++failures;if(failures<15)printf("FAIL boundary %u mutation %u: %s\n",boundary,mutation,why);}}
int main(){
 for(boundary=1;boundary<=2;++boundary)for(unsigned flags=0;flags<4;++flags)for(mutation=0;mutation<14;++mutation){
  if(boundary==2&&!(flags&1))continue;
  Reset(flags);Frozen::Frame();auto expected=events;auto expectedHorse=horse.position,expectedRider=rider.position;auto expectedBank=bank;
  Reset(flags);SELECTED::Frame();++cases;
  bool invalid=(mutation>0&&mutation<8)||mutation==13;
  Check(callbackSeen,"selected native boundary reached");Check(downstream==0,"actual caller stops after catchup");
  if(!invalid){++valid;Check(events==expected,"valid event order");
   Check(horse.position.x==expectedHorse.x&&horse.position.y==expectedHorse.y&&horse.position.z==expectedHorse.z,"horse destination");
   Check(rider.position.x==expectedRider.x&&rider.position.y==expectedRider.y&&rider.position.z==expectedRider.z,"rider destination");
   Check(bank.planarMotion.speed==expectedBank.planarMotion.speed&&bank.fLastX==expectedBank.fLastX&&bank.heading==expectedBank.heading,"valid reset semantics");
  }else{++blocked;Check(moves==boundary,"no second relocation after invalidation");
   Check(ownedAfter==0&&resolveAfter==0,"no current-bank lookup after invalidation");
   Check(s_cur->planarMotion.speed==333&&s_cur->fLastX==444,"replacement bank untouched");
   Check(events.back()==100+boundary,"no log or tail after invalidation");
  }
 }
 printf("companion catchup continuation: %u cases, %u valid, %u invalid, %u failed checks; actual relocation/caller/token bodies\n",cases,valid,blocked,failures);
 EXPECTATION
}
'''.replace('SELECTED', 'Frozen' if args.baseline else 'Candidate').replace('EXPECTATION',
    'assert(failures>0&&blocked>0);puts("BASELINE reproduced unsafe catchup continuation");return 0;' if args.baseline
    else 'assert(failures==0&&valid>0&&blocked>0);return 0;')
work = ROOT / 'build/core_to_10000/companion_catchup/lifetime_replay' / ('native' if args.native else 'host') / ('baseline' if args.baseline else 'candidate')
work.mkdir(parents=True, exist_ok=True)
(work / 'replay.cpp').write_text(fixture)
with tempfile.TemporaryDirectory(prefix='run-', dir=work if args.native else None) as folder:
    directory = Path(folder)
    cpp = directory / 'replay.cpp'
    cpp.write_text(fixture)
    if not args.native:
        for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
            exe = directory / name
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
    else:
        def windows(path):
            return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
        for name, flags in [('optimized', ['/O2', '/fp:precise']), ('rtc', ['/Od', '/RTC1', '/fp:precise'])]:
            exe = directory / (name + '.exe')
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags, '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
            bat = directory / (name + '.bat')
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=directory, check=True)
            subprocess.run([str(exe)], check=True)
