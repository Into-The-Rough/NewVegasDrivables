"""Check production race text visibility through console and remount transitions."""
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/cycle_hud_20260916"
OUT.mkdir(parents=True, exist_ok=True)
source = (ROOT / "drivables/Racing.cpp").read_text()
hud = re.search(r"\tstatic void Hud\(bool visible\)\n\t\{.*?\n\t\}", source, re.S).group()
route_defaults = re.search(r"\tstatic bool RouteDefaults\(\).*\n", source).group()

fixture = r'''
#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace RaceCore;
using UInt8=unsigned char;
constexpr int _TRUNCATE=-1;
template<size_t N>void strcpy_s(char(&d)[N],const char*s){std::snprintf(d,N,"%s",s);}
template<size_t N>void strncpy_s(char(&d)[N],const char*s,int){strcpy_s(d,s);}
struct Tile {bool visible=false;std::string text;};
Tile root,status,detail;
struct HUDMainMenu {Tile* tile=&root;static HUDMainMenu* Get();} menu;
bool haveHUD=true,haveStatus=true;
HUDMainMenu* HUDMainMenu::Get(){return haveHUD?&menu:nullptr;}
Tile* TileChild(Tile*,const char* name){return !strcmp(name,"drvRaceStatus")?(haveStatus?&status:nullptr):&detail;}
void TileFloat(UInt8* raw,const char* trait,float value){if(raw&&!strcmp(trait,"visible"))((Tile*)raw)->visible=value!=0;}
void TileString(UInt8* raw,const char*,const char* value){if(raw)((Tile*)raw)->text=value;}
enum {Idle,Preparing,Countdown,Running,Results};
unsigned s_phase=Running,s_courseIndex=0,s_opponents=7,s_driverCount=7,s_settingLaps=2;
unsigned s_entrants=2,s_laps=2,s_playerCar=0;
float s_time=20,s_phaseTime=1,s_flashTime=0;
bool s_hudVisible=false,s_raceRoad=false,s_catchup=true,s_loadRoad=true;
const unsigned kCourseCount=2,kCycleCourse=0,kIvanpahBuggyCourse=1;
unsigned s_defaultLaps=3;
struct {const char* name;bool routeDefaults;} kCourses[]={{"Cycle track",true},{"Ivanpah Buggy Race",true}};
struct {const char* name;} kPlayerCars[]={{"Bicycle"}};
namespace RaceRoad {bool Ready(){return true;}}
char s_notice[128]="Finished";
struct Racer {Progress progress;Car car;float remountUntil=0;const char* name="Rider";char carName[48]="Race car";const char* dnfReason="";};
Racer s_racers[8];Track s_track;
int FinishAction(){return 0;}
void FinishPrompt(char* out,size_t size,int){std::snprintf(out,size,"Race complete");}
'''
tests = r'''
int main(){
 s_phase=Idle;s_courseIndex=kIvanpahBuggyCourse;Hud(true);
 assert(status.text=="Ivanpah Buggy Race  |  4 RACERS  |  3 LAPS");
 s_phase=Running;s_courseIndex=0;
 s_track.length=2000;s_track.count=2;s_track.gateCount=2;
 s_track.points[1]={0,1000,0};s_track.gates[1].p={0,1000,0};
 s_racers[0].progress.next=1;
 root.visible=true;Hud(true);assert(status.visible && status.text.find("CHECKPOINT")!=std::string::npos);
 for(unsigned i=0;i<12;++i){
  Hud(false);assert(!status.visible && !s_hudVisible);
  Hud(true);assert(status.visible && s_hudVisible && status.text.find("CHECKPOINT")!=std::string::npos);
  s_racers[0].remountUntil=s_time+25;Hud(true);
  assert(status.visible && status.text=="GET BACK ON YOUR BICYCLE  |  25 s");
  s_racers[0].remountUntil=0;Hud(true);
  assert(status.visible && status.text.find("CHECKPOINT")!=std::string::npos);
 }
 haveHUD=false;Hud(false);haveHUD=true;status={};detail={false,"stale"};Hud(true);assert(status.visible && detail.text.empty());
 haveStatus=false;Hud(true);haveStatus=true;status={};Hud(true);assert(status.visible);
 puts("PASS production race HUD console hide/show, fall/remount prompt, checkpoint restoration and recreated tiles");
}
'''
cpp, exe = OUT / "race_hud.cpp", OUT / "race_hud"
cpp.write_text(fixture + route_defaults + hud + tests)
subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                "-fno-omit-frame-pointer", "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
subprocess.run([str(exe)], check=True)
