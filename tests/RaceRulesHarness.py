"""Run production race rules and results against native I/O adapters; never starts FNV."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
source = legacy_transition_schema((root/'drivables/Racing.cpp').read_text())

def extract(start, text=source):
    pos = text.index(start)
    brace = text.index('{', pos)
    depth = 1
    for end in range(brace+1, len(text)):
        depth += (text[end] == '{') - (text[end] == '}')
        if not depth:
            return text[pos:end+1]
    raise AssertionError(start)

fixture = r'''
#include "dynamics/RaceCore.h"
#include "dynamics/RaceFinish.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <map>
#include <limits>
using namespace RaceCore;
using UInt32=unsigned long;
constexpr unsigned kEntrants=kRacers;
constexpr int _TRUNCATE=-1;
template<size_t N>void strcpy_s(char(&d)[N],const char*s){std::snprintf(d,N,"%s",s);}
template<size_t N>void strncpy_s(char(&d)[N],const char*s,int){strcpy_s(d,s);}
RaceFinish::Board s_results;
char s_notice[128]={};
struct Course{const char* name;};
constexpr Course kCourses[]={{"Mojave Oval"}};
constexpr unsigned kCourseCount=1;unsigned s_courseIndex=0;
struct Racer { RaceFinish::PaceHistory pace; Car car; bool estimated=false; bool mounted=false,boarded=false,knockedOff=false,remote=false;float remountWait=0; UInt32 vehicle=0,driver=0,base=0; Progress progress; float fuelStopped=0; char name[64]="Driver",carName[64]="Hotrod"; const char* dnfReason=""; };
struct VehicleSessionState {
 struct {bool fuelOn=true,livingMount=false,reactorCoolant=false;} cfg;
 bool driving=true;unsigned mountPhase=0;
 float trueHorizMS=0,trueVzMS=0,trueWX=0,trueWY=0;
 struct {float fvWX=0,fvWY=0;} planarMotion;
};
struct VehPersist {float fuel=0;};
std::map<UInt32,VehPersist> s_persist;
Racer s_racers[kRacers]; unsigned s_entrants=kRacers,s_laps=2;
Track s_track;
enum {Idle,Preparing,Countdown,Running,Results};
int s_phase=Running; float s_time=0,s_playerDoneTime=-1,s_hudTime=0;
bool s_resultsOpen=false,s_resultsOffered=false,s_hudVisible=true;
RaceFinish::Action s_finishRequest=RaceFinish::None;
constexpr unsigned eCtrlID_Activate=5;
const char* binding="E";
void ControlPushText(unsigned control,char(&out)[256]){assert(control==eCtrlID_Activate);strcpy_s(out,binding);}
namespace ConfigMenu {void SetRaceResults(const RaceFinish::Board&,bool){}}
UInt32 mounted=100; unsigned queued=0,exits=0,stops=0;
VehicleSessionState s_playerSession;
namespace Dynamite {void Stop(bool=false){}}
namespace RaceRewards {bool RecordFinish(bool,bool,unsigned,unsigned){return false;}}
struct Config {bool motorcycle=false;};
Config* ProfileForForm(UInt32){static Config profile;return &profile;}
namespace VehicleAwards {void RecordFinish(const char*,bool,bool,bool,bool,unsigned,unsigned){}}
namespace StuntXPPolicy {unsigned NameHash(const char*){return 0;}}
namespace StuntXP {void Carded(){} void Race(unsigned,unsigned){}}
namespace RaceTravel {bool canReturn=false;bool CanReturn(){return canReturn;}}
namespace RacePresentation {void BestLap(char* out,unsigned size){if(size)*out=0;}}
struct PlayerCharacter {
 UInt32 refID=20;Point p;bool knocked=false;bool GetHasKnockedState(){return knocked;}
 static PlayerCharacter* GetSingleton();
};
bool pushPending=false;bool PlayerPushPending(){return pushPending;}
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
Point Position(PlayerCharacter* p){return p->p;}
UInt32 GetPlayerVehicle(){return mounted;}
bool DismountPlayer(){++exits;s_playerSession.mountPhase=2;return true;}
bool QueueStart(unsigned laps){assert(laps==s_laps);++queued;return true;}
void Hud(bool){}
std::string notice;
void CornerMessage(const char* s){notice=s;}
template<class... A>void Log(const char*,A...){}
void Stop(const char* message){++stops;s_phase=Results;notice=message;}
namespace RacePodium {
 unsigned offers=0,finishers=0,players=0,captures=0,stopsAtCapture=0,releases=0;
 void Offer(UInt32,const char*,bool player,bool finished,bool,float){++offers;finishers+=finished;players+=player;}
 void Capture(){++captures;stopsAtCapture=stops;}
 void Release(){++releases;}
}
constexpr unsigned DIK_F7=65,DIK_F8=66;
struct OSInputGlobals {unsigned char currKeyStates[256]{},lastKeyStates[256]{}; static OSInputGlobals* GetSingleton();};
OSInputGlobals keys;OSInputGlobals* OSInputGlobals::GetSingleton(){return &keys;}
'''
if 'VehiclePersistence::EmptyFuel(r.vehicle)' in source:
    fixture += 'namespace VehiclePersistence {\n' + extract('bool VehiclePersistence::EmptyFuel(',
        (root/'drivables/VehiclePersistence.cpp').read_text()).replace('VehiclePersistence::', '', 1) + '\n}\n'
code = '\n'.join(extract(s) for s in [
    'static void BankVelocity(',
    'bool Active()', 'bool MayUse(', 'bool ServiceBlocked(', 'static void Fail(', 'static void CheckFuel(',
    'static void Complete(', 'static void FormatRaceTime(', 'static RaceFinish::Action FinishAction(', 'static void FinishPrompt(', 'static void PublishResults(', 'static void ResultsInput('])
preparing = extract('if (s_racers[0].mounted && !s_playerSession.mountPhase')
settle = extract('if (s_phase == Running && (s_racers[0].progress.finished || s_racers[0].progress.dnf)) {')
tests = r'''
void settle(){SETTLE}
void preparing(){PREPARING}
void reset(){
 s_phase=Running;s_time=0;s_playerDoneTime=-1;s_finishRequest=RaceFinish::None;s_hudVisible=true;s_resultsOpen=s_resultsOffered=false;
 queued=exits=stops=0;mounted=100;keys={};player.p={};s_playerSession={};s_persist.clear();
 for(unsigned i=0;i<kRacers;++i){s_racers[i]=Racer{};s_racers[i].vehicle=100+i;s_racers[i].driver=i?200+i:0;}
}
int main(){
 reset();s_racers[0].mounted=true;mounted=0;s_playerSession.mountPhase=1;preparing();assert(!stops);
 s_playerSession.mountPhase=0;preparing();assert(stops==1 && !s_racers[0].progress.dnf && notice.find("could not enter")!=std::string::npos);
 reset();s_racers[0].mounted=s_racers[0].boarded=true;mounted=0;preparing();assert(stops==1 && s_racers[0].progress.dnf);
 reset();
 for(int phase:{Preparing,Countdown,Running}){
  s_phase=phase;
  assert(MayUse(100,20) && !MayUse(101,20) && !MayUse(999,20) && !MayUse(0,20));
  for(unsigned i=1;i<kRacers;++i){
   assert(MayUse(100+i,200+i) && !MayUse(999,200+i));
   assert(!MayUse(100+i,999) && !MayUse(100+i,0));
   for(unsigned j=1;j<kRacers;++j)assert(MayUse(100+j,200+i)==(i==j));
  }
  assert(MayUse(999,999));
  s_racers[0].knockedOff=true;s_racers[0].remountWait=1;assert(!MayUse(100,20));
  s_racers[0].remountWait=0;player.knocked=true;assert(!MayUse(100,20));
  player.knocked=false;pushPending=true;assert(!MayUse(100,20));
  pushPending=false;assert(MayUse(100,20) && !MayUse(101,20));s_racers[0].knockedOff=false;
  for(unsigned i=0;i<kRacers;++i)assert(ServiceBlocked(100+i));
  assert(!ServiceBlocked(999) && !ServiceBlocked(0));
 }
 s_phase=Results;assert(MayUse(101,20) && !ServiceBlocked(101));
 reset();s_racers[0].progress.dnf=true;s_racers[1].progress.finished=true;
 assert(!ServiceBlocked(100) && !ServiceBlocked(101) && ServiceBlocked(102));
 assert(!MayUse(101,20));
 reset();VehicleSessionState bank;
 auto tick=[&](unsigned frames){for(unsigned i=0;i<frames;++i)CheckFuel(s_racers[0],&bank,.05f);};
 tick(60);assert(!s_racers[0].progress.dnf);
 s_persist[100].fuel=-1;tick(60);assert(!s_racers[0].progress.dnf);
 s_persist[100].fuel=std::numeric_limits<float>::quiet_NaN();tick(60);assert(!s_racers[0].progress.dnf);
 s_persist[100].fuel=0;bank.cfg.fuelOn=false;tick(60);assert(!s_racers[0].progress.dnf);
 bank.cfg.fuelOn=true;bank.trueHorizMS=12;tick(60);assert(!s_racers[0].progress.dnf);
 bank.trueHorizMS=0;bank.planarMotion.fvWX=10;tick(60);assert(!s_racers[0].progress.dnf);
 bank.planarMotion.fvWX=0;bank.trueVzMS=-4;tick(60);assert(!s_racers[0].progress.dnf);
 bank.trueVzMS=0;bank.mountPhase=3;tick(60);assert(!s_racers[0].progress.dnf);
 bank.mountPhase=0;tick(20);assert(!s_racers[0].progress.dnf && s_racers[0].fuelStopped>.9f);
 s_persist[100].fuel=10;tick(1);assert(s_racers[0].fuelStopped==0);
 s_persist[100].fuel=0;tick(39);assert(!s_racers[0].progress.dnf);
 tick(2);assert(s_racers[0].progress.dnf && !strcmp(s_racers[0].dnfReason,"Out of fuel"));
 reset();s_persist[100].fuel=0;bank.cfg.reactorCoolant=true;tick(41);
 assert(s_racers[0].progress.dnf && !strcmp(s_racers[0].dnfReason,"Coolant depleted"));
 bank.cfg.reactorCoolant=false;reset();s_persist[100].fuel=0;tick(41);
 assert(!ServiceBlocked(100) && ServiceBlocked(101));
 s_persist[100].fuel=100;tick(60);assert(s_racers[0].progress.dnf);
 reset();s_persist[100].fuel=0;tick(39);s_racers[0].progress.finished=true;tick(60);
 assert(s_racers[0].progress.finished && !s_racers[0].progress.dnf);
 reset();s_persist[101].fuel=0;
 for(unsigned i=0;i<41;++i)CheckFuel(s_racers[1],&bank,.05f);
 assert(s_racers[1].progress.dnf && !s_racers[0].progress.dnf);
 reset();s_persist[100].fuel=0;
 CheckFuel(s_racers[0],nullptr,.05f);CheckFuel(s_racers[0],&bank,100);
 assert(s_racers[0].fuelStopped==0);
 bank.trueHorizMS=std::numeric_limits<float>::quiet_NaN();tick(60);assert(!s_racers[0].progress.dnf);bank={};
 reset();
 Fail(s_racers[0],"Left the car");Fail(s_racers[0],"Car lost");
 assert(s_racers[0].progress.dnf && !strcmp(s_racers[0].dnfReason,"Left the car"));
 mounted=100;assert(s_racers[0].progress.dnf);
 settle();assert(!stops);
 s_time=59;settle();assert(!stops);
 s_time=61;settle();assert(stops==1 && notice.find("Left the car")!=std::string::npos);
 for(unsigned i=1;i<kRacers;++i)assert(s_racers[i].progress.dnf && !strcmp(s_racers[i].dnfReason,"Time limit"));
 reset();
 for(unsigned i=0;i<kRacers;++i){s_racers[i].progress.finished=true;s_racers[i].progress.finishTime=100-i;}
 Fail(s_racers[0],"Left the car");assert(!s_racers[0].progress.dnf);
 settle();assert(stops==1 && notice.find("8 / 8")!=std::string::npos);
 reset();Fail(s_racers[0],"Left the car");
 for(unsigned i=1;i<kRacers;++i)s_racers[i].progress.finished=true;
 settle();assert(stops==1);
 reset();s_phase=Results;s_playerSession.planarMotion.fvWX=15;
 keys.currKeyStates[64]=keys.currKeyStates[DIK_F7]=keys.currKeyStates[DIK_F8]=0x80;
 ResultsInput();assert(!exits && !queued && !s_resultsOpen);
 s_finishRequest=RaceFinish::Show;ResultsInput();assert(s_resultsOpen);
 unsigned podiumReleases=RacePodium::releases;
 s_finishRequest=RaceFinish::Close;ResultsInput();assert(!s_resultsOpen && s_phase==Idle && !queued && !exits);
 //closing the results drops the podium's faces
 assert(RacePodium::releases==podiumReleases+1);
 reset();s_time=100;s_track.length=20000;s_track.gateCount=4;
 for(unsigned i=0;i<4;++i)s_track.gates[i].distance=i*5000;
 s_finishRequest=RaceFinish::End;ResultsInput();assert(!stops);
 s_racers[0].progress.finished=true;s_racers[0].progress.finishTime=98;
 s_racers[1].progress.finished=true;s_racers[1].progress.finishTime=95;
 s_racers[2].progress.dnf=true;s_racers[2].dnfReason="Car wrecked";
 s_racers[3].progress.started=true;s_racers[3].progress.laps=1;s_racers[3].progress.next=0;s_racers[3].progress.distance=37000;
 RacePodium::offers=RacePodium::finishers=RacePodium::players=RacePodium::captures=0;
 s_finishRequest=RaceFinish::End;ResultsInput();assert(stops==1 && s_phase==Results && s_resultsOpen);
 //every racer is offered to the podium and it is photographed before Stop retires the drivers, the DNF stays off it
 assert(RacePodium::offers==kRacers && RacePodium::finishers==kRacers-1 && RacePodium::players==1);
 assert(RacePodium::captures==1 && RacePodium::stopsAtCapture==0);
 assert(s_racers[0].progress.finishTime==98 && !s_racers[0].estimated);
 assert(s_racers[1].progress.finishTime==95 && !s_racers[1].estimated);
 assert(s_racers[2].progress.dnf && !s_racers[2].estimated);
 for(unsigned i=3;i<kRacers;++i)assert(s_racers[i].estimated && s_racers[i].progress.finishTime>100);
 PublishResults();
 assert(s_results.final && !s_results.quickFinish && s_results.estimated && s_results.count==8);
 assert(!s_results.rows[0].player && !strcmp(s_results.rows[0].gap,"WINNER"));
 assert(s_results.rows[1].player && !strcmp(s_results.rows[1].time,"01:38.00") && !strcmp(s_results.rows[1].gap,"+3.00s"));
 assert(s_results.rows[2].estimated && !strcmp(s_results.rows[2].state,"ESTIMATED"));
 assert(s_results.rows[7].dnf && !strcmp(s_results.rows[7].time,"DNF") && !strcmp(s_results.rows[7].state,"Car wrecked"));
 assert(!strcmp(s_results.rows[1].car,"Hotrod"));
 assert(!strcmp(s_results.prompt,"Press E to close results"));
 RaceTravel::canReturn=true;PublishResults();assert(!strcmp(s_results.prompt,"Press E to close results. Return home from the F10 Racing page"));
 RaceTravel::canReturn=false;
 binding="Mouse 4";PublishResults();assert(!strcmp(s_results.prompt,"Press Mouse 4 to close results"));
 auto estimate=s_racers[3].progress.finishTime;ResultsInput();
 assert(stops==1 && estimate==s_racers[3].progress.finishTime);
 reset();s_racers[0].progress.finished=true;
 ResultsInput();assert(s_phase==Running && !s_resultsOpen);
 Fail(s_racers[0],"Left the car");assert(!s_racers[0].progress.dnf);
 PublishResults();assert(!s_results.final && s_results.quickFinish);
 assert(!strcmp(s_results.rows[1].gap,"ETA") && !s_results.rows[1].estimated);
 assert(!strcmp(s_results.prompt,"Press Mouse 4 to end race"));
 s_hudVisible=false;assert(FinishAction()==RaceFinish::None);
 reset();s_time=100;Fail(s_racers[0],"Out of fuel");
 s_racers[1].progress.finished=true;s_racers[1].progress.finishTime=90;
 s_racers[2].progress.dnf=true;s_racers[2].dnfReason="Car wrecked";
 assert(FinishAction()==RaceFinish::End);PublishResults();
 assert(s_results.quickFinish && !strcmp(s_results.prompt,"Press Mouse 4 to end race"));
 s_finishRequest=RaceFinish::End;ResultsInput();
 assert(stops==1 && s_phase==Results && s_resultsOpen);
 assert(s_racers[0].progress.dnf && !s_racers[0].progress.finished && !s_racers[0].estimated);
 assert(!strcmp(s_racers[0].dnfReason,"Out of fuel") && !ServiceBlocked(100));
 assert(s_racers[1].progress.finishTime==90 && !s_racers[1].estimated && s_racers[2].progress.dnf);
 for(unsigned i=3;i<kRacers;++i)assert(s_racers[i].estimated && s_racers[i].progress.finishTime>100);
 puts("PASS empty stopped tank retires player/AI after grace, coasting finish wins, refill resets grace, invalid/disabled fuel excluded, servicing unlocks only settled entrants, DNF can end race with Activate without changing recorded results");
 puts("PASS assigned-car matrix, service scope, permanent exit DNF, finished result preserved, full field/timeout settlement, named results, function keys do nothing, contextual Activate, live binding labels, results close without rematch, quick finish preserves actual results/DNFs and cannot finish an active player");
}
'''.replace('SETTLE', settle).replace('PREPARING', preparing)
with TemporaryDirectory(prefix='race-rules-') as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
    cpp.write_text(fixture+code+tests)
    subprocess.run(['g++','-std=c++17','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
