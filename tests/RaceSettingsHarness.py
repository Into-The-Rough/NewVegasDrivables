"""Exercise production settings reload and HUD against controlled INI/UI boundaries."""
from pathlib import Path
import json
import re
import subprocess
from tempfile import TemporaryDirectory

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/Racing.cpp').read_text()
def function(name):
    start=re.search(r'\b(?:static )?(?:void|UInt32|bool|RaceFinish::Action) '+name+r'\([^;{}]*\)\s*\{',source).start()
    brace=source.index('{',start);depth=1
    for end in range(brace+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[start:end+1]
    raise AssertionError(name)

fixture=r'''
#include "dynamics/RaceCore.h"
#include "dynamics/RaceFinish.h"
#include "dynamics/CarTransitionProfile.h"
#include "drivables/RaceSettings.h"
using namespace Drivables;
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
using namespace RaceCore;
using UInt8=unsigned char;
using UInt32=unsigned;
constexpr unsigned MAX_PATH=260,kEntrants=kRacers;
constexpr int _TRUNCATE=-1;
template<size_t N> void strcpy_s(char(&d)[N],const char*s){std::snprintf(d,N,"%s",s);}
template<size_t N> void strncpy_s(char(&d)[N],const char*s,int){strcpy_s(d,s);}
template<size_t N> void strcat_s(char(&d)[N],const char*s){assert(strlen(d)+strlen(s)<N);strcat(d,s);}
void strcat_s(char* d,size_t n,const char* s){assert(strlen(d)+strlen(s)<n);strcat(d,s);}
std::map<std::string,unsigned> ini,temporary;
constexpr unsigned FALSE=0,ERROR_FILE_NOT_FOUND=2,MOVEFILE_REPLACE_EXISTING=1,MOVEFILE_WRITE_THROUGH=2;
unsigned lastError=0,writes=0,failWrite=0;
bool exists=true,failCopy=false,failMove=false;
unsigned GetLastError(){return lastError;}
bool DeleteFileA(const char* p){assert(std::string(p).find(".tmp")!=std::string::npos);temporary.clear();return true;}
bool CopyFileA(const char*,const char*,unsigned){
 if(failCopy){lastError=5;return false;}if(!exists){lastError=ERROR_FILE_NOT_FOUND;return false;}
 temporary=ini;return true;
}
bool WritePrivateProfileStringA(const char* section,const char* key,const char* value,const char*){
 if(!section)return true;
 assert(!strcmp(section,"Race"));++writes;
 if(writes==failWrite){lastError=5;return false;}temporary[key]=std::stoul(value);return true;
}
bool MoveFileExA(const char*,const char*,unsigned flags){
 assert(flags==(MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH));if(failMove){lastError=5;return false;}
 ini=temporary;exists=true;return true;
}
unsigned GetModuleFileNameA(void*,char* path,unsigned){strcpy(path,"D:\\Game\\FalloutNV.exe");return strlen(path);}
unsigned GetPrivateProfileIntA(const char* section,const char* key,unsigned def,const char* path){
 assert(!strcmp(section,"Race") && !strcmp(path,"D:\\Game\\Data\\config\\DrivablesRacing.ini"));
 auto it=ini.find(key);return it==ini.end()?def:it->second;
}
std::string notice;
void CornerMessage(const char* s){notice=s;}
void Log(const char*,...){}
enum Phase {Idle,Preparing,Countdown,Running,Results};
Phase s_phase=Idle;
bool Active(){return s_phase==Preparing || s_phase==Countdown || s_phase==Running;}
unsigned s_entrants=kEntrants,s_opponents=kEntrants-1,s_settingLaps=2,s_driverCount=7,s_laps=2;
bool s_settingsLoaded=false,s_loadRoad=true,s_raceRoad=true,s_catchup=true,s_hudVisible=false;
bool s_slipstream=true,s_checkpointBeep=true;
unsigned s_obstacleLevel=2,s_raiderLevel=2,s_aiCornerPercent=115,s_rivalCornerPercent=125;
constexpr unsigned kNavigationCastBudget=192;
constexpr float kNavigationMicroBudget=1200,kNavigationMicroCeiling=4800;
constexpr unsigned kMaxCourseLevel=3;
namespace RaceAudio {void ReloadSettings(const char*){}}
namespace RaceCrowd {void ReloadSettings(const char*){}}
namespace RaceTravel {bool CanReturn(){return false;}}
namespace Dynamite {void ReloadSettings(const char*){} void Hud(char*,unsigned){}}
namespace RaceAnnouncerCore { enum class Moment { Kick, Fence, Dynamite, Record }; }
namespace RaceAnnouncer { void Moment(RaceAnnouncerCore::Moment, unsigned) {} void Reset() {} void ReloadSettings(const char*) {} }
bool s_resultsOpen=false;
constexpr unsigned eCtrlID_Activate=5;
void ControlPushText(unsigned,char(&out)[256]){strcpy_s(out,"E");}
float s_hudTime=0,s_phaseTime=0,s_flashTime=0,s_time=0;
char s_notice[128]={};
struct Racer {UInt32 base=0;Car car;Progress progress;float remountUntil=0;char name[48]={};char carName[48]={};const char* dnfReason="";};
Racer s_racers[kEntrants];
struct Course {const char* name;bool routeDefaults;};
const Course kCourses[]={{"Ivanpah",false},{"Mojave Oval",false}};
constexpr unsigned kCourseCount=2,kCycleCourse=2,kIvanpahBuggyCourse=3;
unsigned s_defaultLaps=2;unsigned s_courseIndex=0;
Track s_track;
struct Tile {std::string text;};
Tile status,detail,rootTile;
struct HUDMainMenu {Tile* tile=&rootTile;static HUDMainMenu* Get(){static HUDMainMenu hud;return &hud;}};
Tile* TileChild(Tile*,const char* name){return !strcmp(name,"drvRaceStatus")?&status:&detail;}
void TileString(UInt8* tile,const char*,const char* s){((Tile*)tile)->text=s;}
void TileFloat(UInt8*,const char*,float){}
namespace RaceRoad {bool ready=false;bool Ready(){return ready;}}
struct Config {bool havokDrive=true,bicycle=false,motorcycle=false,hoverBike=false,livingMount=false;};
Config profile;
bool modulePresent=true,profilePresent=true;
enum VehicleKind {InvalidVehicle,Cars,Bicycles};
VehicleKind VehicleForBase(UInt32 base){return base && profilePresent && profile.havokDrive && !profile.bicycle && !profile.motorcycle && !profile.hoverBike && !profile.livingMount ? Cars : InvalidVehicle;}
unsigned resolutions=0;
UInt32 Resolve(const char* mod,unsigned low){assert(!strcmp(mod,"New Vegas Drivables.esm"));++resolutions;return modulePresent?0x2B000000|low:0;}
Config* ProfileForForm(UInt32 id){assert((id & 0xFF000000)==0x2B000000);return profilePresent?&profile:nullptr;}
'''
tests=r'''
int main(){
 ReloadSettings();assert(s_settingsLoaded && s_opponents==7 && s_settingLaps==2 && s_loadRoad && s_catchup);
 assert(s_slipstream && s_checkpointBeep && s_obstacleLevel==2 && s_raiderLevel==2);
 ini={{"bSlipstream",0},{"bCheckpointBeep",0}};ReloadSettings();assert(!s_slipstream && !s_checkpointBeep);
 ini={{"iObstacles",0},{"iRaiders",3}};ReloadSettings();assert(s_obstacleLevel==0 && s_raiderLevel==3);
 ini={{"iObstacles",900},{"iRaiders",900}};ReloadSettings();assert(s_obstacleLevel==3 && s_raiderLevel==3);
 ini={};ReloadSettings();assert(s_aiCornerPercent==115 && s_rivalCornerPercent==125);
 ini={{"iRivalCornerPercent",140}};ReloadSettings();assert(s_rivalCornerPercent==140 && s_aiCornerPercent==115);
 ini={{"iAiCornerPercent",130}};ReloadSettings();assert(s_aiCornerPercent==130);
 ini={{"iAiCornerPercent",900}};ReloadSettings();assert(s_aiCornerPercent==200);
 ini={{"iAiCornerPercent",0}};ReloadSettings();assert(s_aiCornerPercent==50);
 ini.clear();ReloadSettings();assert(s_slipstream && s_checkpointBeep);
 assert(s_playerCar==kDefaultPlayerCar && LoanCarBase()==0x2B000ADF);
 Hud(true);assert(status.text.find("8 RACERS")!=std::string::npos && detail.text.find("choose vehicles and laps")!=std::string::npos);
 assert(detail.text.find("Saved car: Hotrod")!=std::string::npos);
 s_courseIndex=1;Hud(true);assert(status.text.find("Mojave Oval")!=std::string::npos);
 s_courseIndex=0;Hud(true);assert(status.text.find("Ivanpah")!=std::string::npos);
 s_entrants=2;s_laps=4;s_phase=Running;
 s_racers[0].base=LoanCarBase();
 ini={{"iOpponents",3},{"iLaps",9},{"bLoadDistantRoad",0},{"bLightCatchup",0},{"iPlayerCar",1}};
 ReloadSettings();assert(s_opponents==3 && s_settingLaps==9 && !s_loadRoad && !s_catchup);
 assert(s_entrants==2 && s_laps==4 && s_raceRoad && notice.find("next race")!=std::string::npos);
 assert(s_racers[0].base==0x2B000ADF && LoanCarBase()==0x2B000B03);
 s_phase=Idle;s_racers[0].progress.finished=true;
 Hud(true);assert(status.text.find("4 RACERS")!=std::string::npos && status.text.find("9 LAPS")!=std::string::npos);
 assert(detail.text.find("choose vehicles and laps")!=std::string::npos && detail.text.find("Catch-up OFF")!=std::string::npos);
 assert(detail.text.find("Saved car: Highwayman")!=std::string::npos);
 ini={{"iOpponents",999},{"iLaps",0}};ReloadSettings();assert(s_opponents==7 && s_settingLaps==1);
 s_phase=Preparing;strcpy(s_racers[0].carName,"Corvega");s_racers[0].progress.finished=false;Hud(true);assert(status.text.find("LOADING ROAD")!=std::string::npos);
 //the grid assembling names the ride, the countdown gives the rule that fits it
 assert(detail.text=="Driving Corvega");
 s_phase=Countdown;Hud(true);assert(detail.text.find("Exit = DNF")!=std::string::npos);
 s_racers[0].car.mount=true;Hud(true);assert(detail.text.find("25 s to remount")!=std::string::npos && detail.text.find("DNF")==std::string::npos);
 s_racers[0].car.mount=false;s_racers[0].car.cycle=true;Hud(true);assert(detail.text.find("25 s to get back on")!=std::string::npos);
 s_racers[0].car.cycle=false;s_racers[0].progress.finished=true;s_phase=Preparing;
 RaceRoad::ready=true;Hud(true);assert(status.text.find("MOUNTING DRIVERS")!=std::string::npos);
 s_phase=Results;s_entrants=kEntrants;s_time=400;s_racers[0].progress.finished=true;
 for(unsigned i=0;i<kEntrants;++i){std::snprintf(s_racers[i].name,sizeof s_racers[i].name,"Racer%u",i+1);s_racers[i].progress.finished=true;s_racers[i].progress.finishTime=200+i;}
 Hud(true);assert(detail.text=="Press E to view results");
 s_racers[7].progress.finished=false;s_racers[7].progress.dnf=true;s_racers[7].dnfReason="Car wrecked";
 Hud(true);assert(detail.text=="Press E to view results");
 s_resultsOpen=true;Hud(true);assert(detail.text=="Press E to close results");
 s_resultsOpen=false;
 for(unsigned choice=0;choice<kPlayerCarCount;++choice){
  ini={{"iPlayerCar",choice}};ReloadSettings();assert(s_playerCar==choice);
  assert(!strcmp(kPlayerCars[choice].name,menuNames[choice]));
  assert(LoanCarBase()==(0x2B000000|menuBases[choice]));
  assert(CarTransitionProfile::Supported(menuBases[choice]));
  unsigned lookups=resolutions;Hud(true);assert(resolutions==lookups);
  assert(detail.text=="Press E to view results");
 }
 for(unsigned invalid:{kPlayerCarCount,999u,~0u}){
  ini={{"iPlayerCar",invalid}};ReloadSettings();assert(s_playerCar==kDefaultPlayerCar && LoanCarBase()==0x2B000ADF);
 }
 modulePresent=false;assert(!LoanCarBase());modulePresent=true;
 profilePresent=false;assert(!LoanCarBase());profilePresent=true;
 for(bool* invalid:{&profile.bicycle,&profile.motorcycle,&profile.hoverBike,&profile.livingMount}){
  *invalid=true;assert(!LoanCarBase());*invalid=false;
 }
 profile.havokDrive=false;assert(!LoanCarBase());profile.havokDrive=true;
 ini={{"iOpponents",0}};s_phase=Idle;ReloadSettings();assert(s_opponents==1);Hud(true);assert(status.text.find("2 RACERS")!=std::string::npos);
 ini.clear();RaceSettings::Values values;assert(GetSettings(values));
 assert(values.value[RaceSettings::Opponents]==7 && values.value[RaceSettings::CrowdVolume]==65);
 for(unsigned i=0;i<RaceSettings::Count;++i)assert(values.value[i]==RaceSettings::kDefinitions[i].initial);
 values.value[RaceSettings::Opponents]=4;values.value[RaceSettings::Laps]=3;
 values.value[RaceSettings::PlayerCar]=6;values.value[RaceSettings::Obstacles]=3;values.value[RaceSettings::Raiders]=0;
 values.value[RaceSettings::CrowdVolume]=40;
 ini["unknown_option"]=987;ini["another_section:saved"]=654;
 assert(SaveSettings(values));
 assert(s_opponents==4 && s_settingLaps==3 && s_playerCar==6 && s_obstacleLevel==3 && s_raiderLevel==0);
 assert(ini["unknown_option"]==987 && ini["another_section:saved"]==654);
 RaceSettings::Values loaded;assert(GetSettings(loaded));
 for(unsigned i=0;i<RaceSettings::Count;++i)assert(loaded.value[i]==values.value[i]);
 auto saved=ini;auto rejected=values;rejected.value[RaceSettings::PlayerCar]=7;
 unsigned oldWrites=writes;assert(!SaveSettings(rejected)&&ini==saved&&writes==oldWrites);
 values.value[RaceSettings::Laps]=5;
 failCopy=true;assert(!SaveSettings(values)&&ini==saved&&s_settingLaps==3);failCopy=false;
 failWrite=writes+4;assert(!SaveSettings(values)&&ini==saved&&s_settingLaps==3);failWrite=0;
 failMove=true;assert(!SaveSettings(values)&&ini==saved&&s_settingLaps==3);failMove=false;
 assert(SaveSettings(values)&&s_settingLaps==5);
 exists=false;ini.clear();assert(SaveSettings(values)&&ini.size()==RaceSettings::Count);
 puts("PASS native settings round trip, existing values and unknown keys retained, invalid input/copy/write/replace failures preserve saved and active state, absent INI creation");
 puts("PASS seven player cars, Hotrod default, native menu labels/forms, load-order resolution, invalid/missing/incompatible choices, current-race car preserved, next-race prompts, bounded settings and standalone standings prompts");
}
'''
catalog=(root/'drivables/RaceSettings.h').read_text()
names=json.loads('['+re.search(r'kPlayerCarChoices\[\]=\{(.*?)\};',catalog).group(1)+']')
import configparser
profiles=configparser.ConfigParser(interpolation=None,strict=False)
profiles.read(root/'config/NewVegasDrivables.ini')
by_name={p.get('sPrompt','').removeprefix('Drive '):p for p in profiles.values()}
bases=[]
for name in names:
    p=by_name['Old Rusty Car' if name=='Old Rusty' else name]
    assert p.getint('bHavokDrive')==1
    module,low=p['sForm'].split('|');assert module=='New Vegas Drivables.esm'
    bases.append(int(low,16))
car_data=source[source.index('\tstruct PlayerCar '):source.index('\n\tconstexpr UInt32 kSetRefPersists')]
menu_data='\nconst char* menuNames[]={'+','.join(json.dumps(n) for n in names)+'};\n'
menu_data+='const unsigned menuBases[]={'+','.join(hex(b) for b in bases)+'};\n'
assert not (root/'mod/MCM/DrivablesRacing.json').exists()
assert 'Racing::ReloadSettings();' in (root/'Drivables.cpp').read_text().split('void OnReloadConfig()')[1].split('void OnSaveGame()')[0]
with TemporaryDirectory(prefix='race-settings-') as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
    cpp.write_text(fixture+car_data+menu_data+function('LoanCarBase')+function('SettingsPath')+function('GetSettings')+'void ReloadSettings();'+function('SaveSettings')+function('ReloadSettings')+function('FinishAction')+function('FinishPrompt')+function('RouteDefaults')+function('Hud')+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
