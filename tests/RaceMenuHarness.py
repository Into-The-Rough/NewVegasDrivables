"""Exercise native race page navigation, edits, restore and queued Apply."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'drivables/ConfigMenu.cpp').read_text()


def function(signature):
    start = source.index(signature)
    opening = source.index('{', start)
    end, depth = opening+1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include "drivables/RaceSettings.h"
#include "drivables/ClosePromptPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace Drivables;
using UInt8=unsigned char;
using UInt32=unsigned;
using SInt32=int;
using ImU32=unsigned;
constexpr int _TRUNCATE=-1;
template<size_t N>void strncpy_s(char(&out)[N],const char* text,int){snprintf(out,N,"%s",text);}
template<size_t N,typename... T>void sprintf_s(char(&out)[N],const char* fmt,T... args){snprintf(out,N,fmt,args...);}
struct ImVec2 {};
struct ImDrawList {};
struct Canvas {};
struct Config {};
enum Face {kLarge,kGlowLarge};
constexpr float kLeft=100,kRight=1500,kSubTabY=148,kRuleY=198,kPromptY=796,kSettingRowStep=100;
struct SettingDef {const char* label;const char* shortLabel;const char* unit;const char* description;float minimum,maximum;UInt8 precision;};
enum GlobalSettingKind {kGlobalSlider,kGlobalChoice,kGlobalToggle};
struct GlobalSettingDef {SettingDef setting;GlobalSettingKind kind;const char* const* choices;UInt8 choiceCount;};
struct Prompt {const char* pad;const char* key;const char* label;bool enabled=true;};
namespace Racing {struct LiveStatus {};bool live=false;bool GetLiveStatus(LiveStatus&){return live;}}
namespace RaceCardPage {enum class Action {None};Action Draw(ImDrawList*,const Canvas&,const Racing::LiveStatus&,bool){return Action::None;}}
void RaceCardAct(RaceCardPage::Action){}
namespace HordeChallenge {bool Active(){return false;}bool Results(){return false;}int Current(){return 0;}void Queue(int){}}
namespace HordeChallengePage {int Draw(ImDrawList*,const Canvas&,int){return 0;}}
void QueueHorde(int action){HordeChallenge::Queue(action);}
namespace RaceTravel {bool canReturn=false,busy=false;bool CanReturn(){return canReturn;}bool Busy(){return busy;}bool Return(){return canReturn;}}
namespace Thunderdome {bool InArena(){return false;}bool Available(){return true;}}
bool s_raceSetupRequested=false,s_arenaPending=false,s_quietClose=false;
bool s_raceOpen=true,s_raceReady=true,s_raceApplyPending=false,s_blockMouseRelease=false;
bool s_mouseDown[3]={};
unsigned s_racePage=0,s_activeSetting=0;
int s_dragSetting=-1,s_keyCaptureSetting=-1;
RaceSettings::Values s_racePreview,s_raceSaved,s_pendingRace;
char s_status[96]={};
std::string click;
std::vector<std::string> visible;
int editRow=-1;
float editValue=0;
unsigned closes=0;
float Clamp(float v,float lo,float hi){return v<lo?lo:v>hi?hi:v;}
ImU32 Hud(float=1){return 0;}
void Text(ImDrawList*,const Canvas&,Face,float,float,float,ImU32,const char*){}
void TextFit(ImDrawList*,const Canvas&,Face,float,float,float,float,ImU32,const char*){}
void TextWrapped(ImDrawList*,const Canvas&,Face,float,float,float,float,float,ImU32,const char*){}
void Rule(ImDrawList*,const Canvas&,float,float,float,float=.45f){}
void RuleVertical(ImDrawList*,const Canvas&,float,float,float,float=.35f){}
void DrawStatus(ImDrawList*,const Canvas&,const char*,bool){}
void Close(){s_raceOpen=false;++closes;}
int Tabs(ImDrawList*,const Canvas&,Face,float,float,float,float,const char* const* labels,UInt32 count,UInt32){
 for(UInt32 i=0;i<count;++i)if(click==labels[i])return (int)i;
 return -1;
}
int Prompts(ImDrawList*,const Canvas&,float,float,const Prompt* prompts,UInt32 count){
 for(UInt32 i=0;i<count;++i)if(prompts[i].enabled&&click==prompts[i].label)return (int)i;
 return -1;
}
'''+function('struct RowView')+';'+r'''
void DrawSettingRow(ImDrawList*,const Canvas&,float,float,float,UInt32 index,RowView& row,const Config&){
 visible.emplace_back(row.def.setting.label);
 if((int)index==editRow)*row.value=editValue;
}
'''
state = source[source.index('\t\tconstexpr unsigned kRacePageStart'):source.index('\t\tbool s_applyPending')]
fixture += state
fixture += r'''
bool s_blockPadRelease=false;UInt8 s_blockKeyRelease=0;
namespace MenuNav{enum class Action{Accept};struct Binding{UInt8 key;};const Binding& Bound(Action){static Binding enter{0x1C};return enter;}}
ClosePromptPolicy::State s_closePrompt;
bool UnappliedChanges(){for(unsigned i=0;i<RaceSettings::Count;++i)if(s_racePreview.value[i]!=s_raceSaved.value[i])return true;return false;}
'''
fixture += source[source.index('\t\tenum class Via : UInt8'):source.index('\t\tvoid ResolveClose(')]
for signature in ['GlobalSettingDef RaceSetting(', 'void RacePage(', 'void EditRaceSetting(', 'void DrawRacing(']:
    fixture += function(signature)+'\n'
fixture += r'''
void render(const char* button=""){
 click=button;visible.clear();ImDrawList draw;DrawRacing(&draw,Canvas{});click.clear();editRow=-1;
}
int main(){
 for(unsigned i=0;i<RaceSettings::Count;++i)s_raceSaved.value[i]=RaceSettings::kDefinitions[i].initial;
 s_racePreview=s_raceSaved;
 render();assert(visible.size()==5&&visible[0]=="Opponents"&&visible[2]=="Player car");
 s_activeSetting=0;EditRaceSetting(-1);assert(s_racePreview.value[RaceSettings::Opponents]==6);
 render("HAZARDS");assert(s_racePage==1&&s_activeSetting==0&&visible.size()==3&&visible[0]=="Track debris");
 EditRaceSetting(1);assert(s_racePreview.value[RaceSettings::Obstacles]==3);
 EditRaceSetting(1);assert(s_racePreview.value[RaceSettings::Obstacles]==3);
 render("SOUND");assert(s_racePage==2&&visible.size()==2+RaceSettings::kAnnouncerRows&&visible[1]=="Countdown beeps");
 assert(s_racePreview.value[RaceSettings::Announcer]==RaceSettings::kAnnouncerInitial);
 //outside developer builds the announcer rows are off the page and it starts off
 if(RaceSettings::kAnnouncerRows){
  assert(RaceSettings::kAnnouncerInitial==2&&visible[2]=="Announcer"&&visible[3]=="Announcer volume");
  s_activeSetting=2;EditRaceSetting(1);assert(s_racePreview.value[RaceSettings::Announcer]==3);EditRaceSetting(1);assert(s_racePreview.value[RaceSettings::Announcer]==3);
  for(unsigned i=0;i<5;++i)EditRaceSetting(-1);assert(s_racePreview.value[RaceSettings::Announcer]==0);s_racePreview.value[RaceSettings::Announcer]=2;
 }else assert(RaceSettings::kAnnouncerInitial==0);
 render("CROWD");assert(s_racePage==3&&visible.size()==3&&visible[0]=="Crowd volume"&&visible[2]=="Crowd detail");
 //the figure count steps down to none and stops there, and up to its ceiling
 assert(s_racePreview.value[RaceSettings::CrowdFigures]==48);
 s_activeSetting=2;for(unsigned i=0;i<9;++i)EditRaceSetting(-1);assert(s_racePreview.value[RaceSettings::CrowdFigures]==0);
 for(unsigned i=0;i<30;++i)EditRaceSetting(1);assert(s_racePreview.value[RaceSettings::CrowdFigures]==160);
 for(unsigned i=0;i<14;++i)EditRaceSetting(-1);assert(s_racePreview.value[RaceSettings::CrowdFigures]==48);
 s_activeSetting=0;EditRaceSetting(-1);assert(s_racePreview.value[RaceSettings::CrowdVolume]==60);
 editRow=0;editValue=72.3f;render();assert(s_racePreview.value[RaceSettings::CrowdVolume]==70);
 render("APPLY");assert(s_raceApplyPending&&s_pendingRace.value[RaceSettings::Opponents]==6);
 assert(s_pendingRace.value[RaceSettings::Obstacles]==3&&s_pendingRace.value[RaceSettings::CrowdVolume]==70);
 assert(s_raceSaved.value[RaceSettings::Opponents]==7);
 EditRaceSetting(1);assert(s_racePreview.value[RaceSettings::CrowdVolume]==70);
 editRow=0;editValue=10;render();assert(s_racePreview.value[RaceSettings::CrowdVolume]==70);
 s_raceApplyPending=false;s_raceSaved=s_pendingRace;
 EditRaceSetting(1);render("RESTORE");assert(s_racePreview.value[RaceSettings::CrowdVolume]==70);
 render("SETUP");s_activeSetting=2;
 for(unsigned car=0;car<7;++car){
  s_racePreview.value[RaceSettings::PlayerCar]=car;render();
  assert(RaceSettings::kPlayerCarChoices[car][0]);
 }
 EditRaceSetting(1);assert(s_racePreview.value[RaceSettings::PlayerCar]==6);
 render("SET UP A RACE");assert(s_raceSetupRequested);
 s_raceReady=false;render("APPLY");assert(!s_raceApplyPending&&visible.empty());s_raceReady=true;
 s_activeSetting=1;s_dragSetting=s_keyCaptureSetting=1;render("HAZARDS");assert(s_racePage==1&&s_activeSetting==0&&s_dragSetting==-1&&s_keyCaptureSetting==-1);
 render("HORDE");auto before=s_racePreview;EditRaceSetting(1);assert(visible.empty()&&!memcmp(&before,&s_racePreview,sizeof before));
 //an unapplied race edit asks before the page closes
 RacePage(0);render("CLOSE");assert(!closes&&s_closePrompt.open&&!s_blockMouseRelease);
 s_closePrompt.Reset();s_racePreview=s_raceSaved;render("CLOSE");assert(closes==1&&s_blockMouseRelease&&!s_closePrompt.open);
 assert(RaceSettings::Normalize(RaceSettings::CrowdVolume,~0u)==0);
 assert(RaceSettings::Normalize(RaceSettings::PlayerCar,7)==0);
 puts("PASS all thirteen controls, five tabs, page bounds, seven cars, keyboard edits, slider steps, cross-page drafts, queued Apply, pending edit protection, restore, tab reset, horde lock and close");
}
'''
with tempfile.TemporaryDirectory(prefix='race-menu-') as directory:
    cpp, exe = Path(directory)/'menu.cpp', Path(directory)/'menu'
    cpp.write_text(fixture)
    for mode in (0, 1, 2):
        subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined',f'-DDRIVABLES_BUILD_MODE={mode}',
                        '-fno-omit-frame-pointer','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
