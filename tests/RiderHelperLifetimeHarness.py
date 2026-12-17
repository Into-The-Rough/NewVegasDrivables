"""Exercise production presentation helpers and the ride-continuation identity API."""
from pathlib import Path
import argparse
import re
import subprocess
from seated_rider_names import modernise

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/core_to_5000/rider_helpers/replay'
parser = argparse.ArgumentParser()
parser.add_argument('--integration-preview', action='store_true')
parser.add_argument('--baseline', action='store_true')
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
WORK = WORK / ('native' if args.native else 'host')
WORK.mkdir(parents=True, exist_ok=True)
candidate = ROOT / 'build/core_to_5000/rider_helpers/integration_preview'
base = candidate if args.integration_preview else ROOT
source = (base / 'drivables/RiderAnim.cpp').read_text()
core = (base / 'Drivables.cpp').read_text()
baseline_source = modernise(subprocess.check_output(
    ['git', 'show', '78c93a79:drivables/RiderAnim.cpp'], cwd=ROOT, text=True))
if args.baseline:
    source = baseline_source
    if 'RideContinuation::Token RideContinuation::Capture(' not in core:
        core = (candidate / 'Drivables.cpp').read_text()


def function(text, marker):
    start = text.index(marker)
    opening = text.index('{', start)
    depth = 1
    for end in range(opening + 1, len(text)):
        depth += (text[end] == '{') - (text[end] == '}')
        if not depth:
            return text[start:end + 1]
    raise AssertionError(marker)


token = '\n'.join(function(core, marker) for marker in
                  ['RideContinuation::Token RideContinuation::Capture(', 'bool RideContinuation::Current('])
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <vector>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
using UInt8=unsigned char;using UInt32=unsigned long;
#endif
#include "drivables/Config.h"
#include "drivables/RideContinuation.h"
constexpr UInt32 kFormType_TESIdleForm=0x48,kFormType_TESObjectREFR=0x3D;
struct TESForm {UInt32 refID=0,typeID=0;};
class TESObjectREFR:public TESForm {};
struct TESIdleForm:TESForm {};
struct AnimIdle {TESIdleForm* idleForm=nullptr;};
std::function<void()> callback;unsigned callbackAt=0,callbacks=0,nativeCalls=0;
std::vector<unsigned> nativeOrder;
void native(unsigned id){++nativeCalls;nativeOrder.push_back(id);if(callback&&callbackAt==id){++callbacks;callback();}}
struct AnimData {void* nSceneRoot=this;AnimIdle* idleAnim=nullptr;AnimIdle* queuedIdleAnim=nullptr;bool done=false;void PlayIdle(TESIdleForm*){native(1);}};
template<class T>T ThisCall(UInt32 address,AnimData* data){assert(address==0x4985F0);return !data->queuedIdleAnim&&(!data->idleAnim||data->done);}
class BaseProcess {public:AnimData* data=nullptr;bool wants=false,out=false;
 AnimData* GetAnimData(){return data;}bool GetWantsWeaponOut(){return wants;}bool IsWeaponOut(){return out;}};
class Actor:public TESObjectREFR {public:BaseProcess* baseProcess=nullptr;};
class PlayerCharacter:public Actor {public:AnimData* animData1stPerson=nullptr;
 static PlayerCharacter* current;static PlayerCharacter* GetSingleton(){return current;}};
PlayerCharacter player,replacementPlayer;PlayerCharacter* PlayerCharacter::current=&player;
AnimData body,firstPerson,replacementAnimation;BaseProcess process,replacementProcess;
TESObjectREFR vehicle,replacementVehicle;TESIdleForm idleForm,steerForm,foreignForm;
std::map<UInt32,TESForm*> forms;
namespace Drivables {
namespace IdleQueue {
struct Request {
 bool Bind(AnimData*){return false;}
 bool Observe(AnimData*,float,bool=false){return true;}
 bool Ready(AnimData* data,Actor*){return data&&data->nSceneRoot&&!data->queuedIdleAnim;}
 void Submit(AnimData* data,TESIdleForm* form,bool=false){assert(!data->queuedIdleAnim);data->PlayIdle(form);}
 void Stop(AnimData*){native(5);}
};
bool Playing(AnimData* data,UInt32 id){return data->idleAnim&&data->idleAnim->idleForm->refID==id;}
}
struct Session {IdleQueue::Request driverIdle;bool driving=true,driveActive=true;UInt32 vehicleID=77;Config cfg;struct {int motion=0;}driverSway;} bank,otherBank;
Session* s_cur=&bank;unsigned s_cycleAPGeneration=0;
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
#define s_vehRefID (s_cur->vehicleID)
#define s_cfg (s_cur->cfg)
TESForm* LookupForm(UInt32 id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
TESObjectREFR* ResolveVehicleRef(UInt32 id){return static_cast<TESObjectREFR*>(LookupForm(id));}
void Log(const char*,...){}
bool IsPlayerRider(Actor* actor){return actor==PlayerCharacter::current;}
struct BicycleRider {IdleQueue::Request bodyIdle,handlebarIdle;
 UInt32 bodyIdleFormID=20,idleFormID=20,bodyIdleRequests=0,idleRequests=0;
 bool bodyIdleActive=false,bodyIdleEverActive=false,idleActive=false,idleEverActive=false;
 bool idleBlocked=false;
 float bodyIdleRetry=0,idleRetry=0;
} s_player;
bool s_seatedRiderActive=true,s_seatedRiderIdleActive=false,s_seatedRiderIdleEverActive=false;
UInt32 s_seatedRiderIdleFormID=20,s_seatedRiderIdleRequests=0,s_seatedRiderVehicleRefID=77;
float s_seatedRiderIdleRetry=0,s_engStartTimer=0;
unsigned s_mountPhase=0;bool s_airborne=false,s_rollover=false,s_dbDrawn=true;
struct {float contactAccelerationLong=0,contactAccelerationLat=0,forward=4;int direction=1;}s_dynamics;
struct {float steer=1,brake=0,handbrake=0,reverse=0;}s_actions;
int s_steerIdleSide=0;float s_steerIdleDwell=0;
constexpr UInt32 kFormID_ChairDynamicIdle=50;
namespace OccupantSway {bool Eligible(const Config&){return false;}}
namespace OccupantMotion {void Update(int&,float,float,float,bool){}}
void HolsterSeatedRiderWeapon(Actor*,bool){native(6);}
void KeepDriverSeatParts(Actor*,AnimData*){}
bool UsesDefaultHopperSeat(Actor*){return false;}bool HopperWeaponBusy(Actor*){return false;}bool HopperSeatBusy(Actor*){return false;}
UInt32 SiblingFormID(TESObjectREFR*,UInt32 low){return low;}
namespace CarAnim {
 struct Rider {bool active=false,ready=true,transition=false;} s;
 struct Signals {float speedMS,steer,brake;bool reverse,reverseGear,igniting;};
 bool Active(const Rider& r){return r.active;}bool Ready(const Rider& r){return r.ready;}
 bool TransitionActive(const Rider& r){return r.transition;}
 void Update(Rider&,Actor*,const Signals&,float){native(2);}
 void Suspend(Rider&,Actor*){native(3);}void End(Rider&,Actor*){native(4);}
}
CarAnim::Rider s_carAnim;
namespace IdleCleanup {void StopOwned(AnimData*,UInt32){native(5);}}
'''
fixture += 'namespace IdleHandover' + (ROOT/'drivables/IdleHandover.h').read_text().split('namespace IdleHandover', 1)[1]
fixture += token + '\n'
fixture += function(source, 'struct SteerPoses {') + ';\n'
for marker in ['static bool ProfileSteerPoses(', 'static bool IsSteerPose(']:
    fixture += function(source, marker) + '\n'
fixture += 'static void SetSeatedRiderAxis() {}\n'
markers = ['void SetSeatedRiderIdleForm(', 'static void SelectSteerIdle(',
           'void MaintainSeatedRider(', 'void MaintainBicycleBodyIdle(BicycleRider&',
           'void MaintainBicycleRider(']
for marker in markers:
    fixture += function(source, marker) + '\n'
baseline = '\n'.join(function(baseline_source, marker) for marker in markers)
for name in ['SetSeatedRiderIdleForm', 'SelectSteerIdle', 'MaintainSeatedRider',
             'MaintainBicycleBodyIdle', 'MaintainBicycleRider']:
    baseline = re.sub(r'\b' + name + r'\b', 'Baseline' + name, baseline)
fixture += baseline
fixture += r'''
}
using namespace Drivables;
unsigned failures=0,checks=0,path=0;
void Check(bool okay,const char* name){++checks;if(!okay){++failures;std::printf("FAIL %s path %u\n",name,path);}}
void Reset(){
 s_cur=&bank;bank=Session();otherBank=Session();++s_cycleAPGeneration;
 player.refID=replacementPlayer.refID=14;vehicle.refID=replacementVehicle.refID=77;
 vehicle.typeID=replacementVehicle.typeID=kFormType_TESObjectREFR;
 idleForm.refID=20;steerForm.refID=21;idleForm.typeID=steerForm.typeID=kFormType_TESIdleForm;
 forms={{14,&player},{77,&vehicle},{20,&idleForm},{21,&steerForm}};
 PlayerCharacter::current=&player;process=BaseProcess();process.data=&body;
 replacementProcess.data=&replacementAnimation;player.baseProcess=&process;
 player.animData1stPerson=&firstPerson;body=AnimData();firstPerson=AnimData();
 s_player=BicycleRider();s_carAnim=CarAnim::Rider();
 s_seatedRiderActive=true;s_seatedRiderIdleActive=s_seatedRiderIdleEverActive=false;
 s_seatedRiderIdleFormID=20;s_seatedRiderIdleRequests=0;s_seatedRiderIdleRetry=0;
 s_steerIdleSide=0;s_steerIdleDwell=0;s_dbDrawn=true;
 callbacks=nativeCalls=0;nativeOrder.clear();callback={};callbackAt=1;
 if(path==3){s_carAnim.active=true;callbackAt=2;}
 if(path==4){s_carAnim.active=true;s_dbDrawn=false;process.wants=true;callbackAt=3;}
 if(path==5){s_cfg.standingRider=true;s_cfg.bodyIdleLow=20;s_cfg.bodyIdleLeftLow=21;s_cfg.bodyIdleRightLow=21;s_carAnim.active=true;callbackAt=4;}
 if(path==6){s_dbDrawn=false;callbackAt=6;}
 if(path==7){s_cfg.standingRider=true;s_cfg.bodyIdleLow=20;s_cfg.bodyIdleLeftLow=21;s_cfg.bodyIdleRightLow=21;s_seatedRiderIdleFormID=kFormID_ChairDynamicIdle;callbackAt=5;}
}
void Run(){if(path==0)MaintainBicycleBodyIdle(s_player,&player,.1f);else if(path==1)MaintainBicycleRider(&player,.1f);else MaintainSeatedRider(&player,.1f);}
void RunBaseline(){if(path==0)BaselineMaintainBicycleBodyIdle(s_player,&player,.1f);else if(path==1)BaselineMaintainBicycleRider(&player,.1f);else BaselineMaintainSeatedRider(&player,.1f);}
std::uint32_t bits(float value){std::uint32_t result;std::memcpy(&result,&value,4);return result;}
std::vector<std::uint64_t> Snapshot(){return {
 s_player.bodyIdleRequests,s_player.idleRequests,bits(s_player.bodyIdleRetry),bits(s_player.idleRetry),
 s_player.bodyIdleActive,s_player.bodyIdleEverActive,s_player.idleActive,s_player.idleEverActive,
 s_seatedRiderIdleRequests,bits(s_seatedRiderIdleRetry),s_seatedRiderIdleActive,s_seatedRiderIdleEverActive,
 s_seatedRiderIdleFormID,(unsigned)s_steerIdleSide,bits(s_steerIdleDwell)};}
void Mark(){
 s_player.bodyIdleRequests=s_player.idleRequests=17;s_player.bodyIdleRetry=s_player.idleRetry=9;
 s_seatedRiderIdleRequests=17;s_seatedRiderIdleRetry=9;s_seatedRiderIdleActive=true;
 s_seatedRiderIdleFormID=99;
}
bool Untouched(){return s_player.bodyIdleRequests==17&&s_player.idleRequests==17
 &&s_player.bodyIdleRetry==9&&s_player.idleRetry==9&&s_seatedRiderIdleRequests==17
 &&s_seatedRiderIdleRetry==9&&s_seatedRiderIdleActive&&s_seatedRiderIdleFormID==99;}
int main(){
 path=1;Reset();AnimIdle foreign{&steerForm};firstPerson.idleAnim=&foreign;
 Run();Check(!nativeCalls&&s_player.idleBlocked,"foreign first-person idle is preserved");
 firstPerson.done=true;Run();Check(!nativeCalls&&!s_player.idleBlocked,"completed interaction gets a cleanup tick");
 Run();Run();Run();Check(nativeCalls==1,"riding pose resumes after cleanup");
 Reset();AnimIdle own{&idleForm};firstPerson.idleAnim=&own;firstPerson.queuedIdleAnim=&foreign;
 Run();Check(!nativeCalls&&s_player.idleBlocked&&firstPerson.queuedIdleAnim==&foreign,"foreign queued idle is preserved over our active pose");
 Reset();firstPerson.queuedIdleAnim=&own;Run();Check(!s_player.idleBlocked&&!nativeCalls,"our own queue waits without blocking the handover");
 for(path=0;path<8;++path)for(unsigned flags=0;flags<4;++flags)for(unsigned step=0;step<12;++step){
  auto seed=[&]{Reset();bank.driving=(flags&1)!=0;bank.driveActive=(flags&2)!=0;
   s_player.bodyIdleRetry=s_player.idleRetry=s_seatedRiderIdleRetry=(int(step)-5)*.1f;
   s_player.bodyIdleRequests=s_player.idleRequests=s_seatedRiderIdleRequests=step%5;
   callback=[]{};};
  seed();RunBaseline();auto expected=Snapshot();auto order=nativeOrder;
  seed();Run();Check(Snapshot()==expected&&nativeOrder==order,"valid helpers retain exact outputs and native call order");
 }
 for(path=0;path<8;++path){
  Reset();Run();Check(nativeCalls>0,"normal presentation calls native work");
  for(unsigned kind=0;kind<10;++kind){
   Reset();callback=[&]{
    if(kind==0)++s_cycleAPGeneration;
    if(kind==1)s_cur=&otherBank;
    if(kind==2)s_vehRefID=88;
    if(kind==3)forms[77]=&replacementVehicle;
    if(kind==4)forms.erase(14);
    if(kind==5)forms[14]=&replacementPlayer;
    if(kind==6)player.baseProcess=&replacementProcess;
    if(kind==7){process.data=&replacementAnimation;player.animData1stPerson=&replacementAnimation;}
    if(kind==8)s_driving=false;
    if(kind==9)s_driveActive=false;
    Mark();
   };
   Run();Check(callbacks==1&&Untouched(),"native callback cannot publish into invalidated helper state");
  }
 }
 path=0;
 for(unsigned flags=0;flags<4;++flags){
  Reset();bank.driving=(flags&1)!=0;bank.driveActive=(flags&2)!=0;
  auto token=RideContinuation::Capture(&player,&body);
  Check(RideContinuation::Current(token),"unchanged mount/dismount flags remain current");
  Run();Check(s_player.bodyIdleRequests==1&&s_player.bodyIdleRetry==.25f,"valid native work preserves retry publication during transitions");
 }
 path=2;Reset();s_cfg.driverIdleLow=20;s_cfg.driverIdleLeftLow=21;s_cfg.driverIdleRightLow=21;s_carAnim.active=true;Run();
 Check(s_steerIdleSide==1&&s_seatedRiderIdleFormID==21,"a seated driver with steer poses takes the turn pose");
 Reset();s_cfg.driverIdleLow=20;s_cfg.bodyIdleLow=20;s_cfg.bodyIdleLeftLow=21;s_cfg.bodyIdleRightLow=21;s_carAnim.active=true;Run();
 Check(s_steerIdleSide==0&&s_seatedRiderIdleFormID==20,"a seated driver never borrows the body steer poses");
 {Reset();s_cfg.driverIdleLow=20;s_cfg.driverIdleLeftLow=21;s_cfg.driverIdleRightLow=21;AnimIdle seated{&idleForm};body.idleAnim=&seated;
  s_seatedRiderIdleActive=s_seatedRiderIdleEverActive=true;unsigned before=nativeCalls;Run();
  Check(s_seatedRiderIdleFormID==21&&s_seatedRiderIdleActive&&nativeCalls>before&&s_seatedRiderIdleRetry==.25f,
   "a steer pose swap keeps the rider seated and asks for the next pose at once");
  foreignForm.refID=55;foreignForm.typeID=kFormType_TESIdleForm;AnimIdle foreign{&foreignForm};body.idleAnim=&foreign;s_seatedRiderIdleRetry=0;Run();
  Check(!s_seatedRiderIdleActive,"an idle outside the steer poses still unseats the pose");}
 std::printf("RiderHelperLifetime: %u checks, %u failures\n",checks,failures);
 return failures?1:0;
}
'''
cpp = WORK / 'helpers.cpp'
cpp.write_text(fixture)
modes = [] if args.native else [('optimized', ['-O2']),
    ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
for name, flags in modes:
    exe = WORK / name
    subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)])
    assert result.returncode == (1 if args.baseline else 0)
if args.native:
    def windows(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
    for name, flags in [('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])]:
        exe = WORK / (name + '.exe')
        bat = WORK / (name + '.bat')
        command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
            '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
        bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
            + command + '\nexit /b %errorlevel%\n')
        subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=WORK, check=True)
        result = subprocess.run([str(exe)])
        assert result.returncode == (1 if args.baseline else 0)
