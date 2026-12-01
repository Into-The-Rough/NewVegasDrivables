"""exercise production course switching at native worldspace and teardown boundaries."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/Racing.cpp').read_text()
header = (root/'drivables/Racing.h').read_text()
kinds = header[header.index('enum VehicleKind'):header.index(';', header.index('enum VehicleKind'))+1]
courses = source[source.index('struct Course {'):source.index('\n\tstatic volatile LONG s_request')]
select = source[source.index('static void SelectTrack()'):source.index('\n\tvoid Update(float dt)')]
update = source[source.index('void Update(float dt)'):source.index('\n\tvoid Reset()')]
assert update.index('s_mutating = true') < update.index('SelectTrack()') < update.index('UpdateCourse(dt)')
assert update.index('if (!playing)') < update.index('SelectTrack()') < update.index('if (request > 0)')
fixture = r'''
#include "dynamics/RaceFinish.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <vector>
#include "drivables/RepconnArenaRace.h"
using namespace Drivables;
using UInt32=unsigned;
KINDS
constexpr UInt32 kGetRefWorldspace=0x575D70;
COURSES
struct TESWorldSpace {UInt32 refID=0;};
struct PlayerCharacter {static PlayerCharacter* GetSingleton();};
PlayerCharacter pc;PlayerCharacter* PlayerCharacter::GetSingleton(){return &pc;}
TESWorldSpace world;
template<class R>R ThisCall(unsigned address,PlayerCharacter*){assert(address==0x575D70);return world.refID?&world:nullptr;}
enum Phase {Idle,Preparing,Countdown,Running,Results};
Phase s_phase=Idle;
bool s_attempted=false,s_loaded=false,s_resetGraphics=false;
bool s_resultsOpen=false,s_resultsOffered=false;
RaceFinish::Board s_results;
RaceFinish::PromptInput s_finishInput;
RaceFinish::Action s_finishRequest=RaceFinish::None;
namespace ConfigMenu {void SetRaceResults(const RaceFinish::Board&,bool visible){assert(!visible);}}
unsigned s_graphicCount=0,s_courseCount=0,s_world=0;
namespace RaceActorPreload{unsigned releases=0;void Release(){++releases;}}
namespace RacePodium{unsigned releases=0;void Release(){++releases;}}
float s_hudTime=0,s_coursePoll=0;
struct Owned {UInt32 id=0,base=0;};Owned s_graphics[96][2];
unsigned resolutions=0,loads=0,stops=0,hides=0;
bool corridor=false,weapons=false,loadOK=true,pluginInstalled=true;
UInt32 Resolve(const char* mod,unsigned low){
 ++resolutions;assert(!strcmp(mod,"New Vegas Drivables.esm"));
 return pluginInstalled?0x2C000000|low:0;
}
bool Active(){return s_phase==Preparing || s_phase==Countdown || s_phase==Running;}
void Stop(const char*){assert(Active());++stops;corridor=weapons=false;s_phase=Results;}
void HideGraphic(Owned& g){assert(g.base>>24==s_world>>24);++hides;g={};}
void Hud(bool show){assert(!show);}
bool LoadTrack(){
 assert(!corridor && !weapons && s_phase==Idle && !s_graphicCount && !s_courseCount && RaceActorPreload::releases && RacePodium::releases);
 ++loads;s_world=Resolve(kCourses[s_courseIndex].plugin,kCourses[s_courseIndex].world);
 s_graphicCount=2;s_courseCount=3;
 for(unsigned i=0;i<2;++i)for(unsigned j=0;j<2;++j)s_graphics[i][j]={s_world+10+i*2+j,s_world+1};
 return s_loaded=loadOK;
}
'''.replace('COURSES', courses).replace('KINDS', kinds)
tests = r'''
unsigned Course(const char* name){for(unsigned i=0;i<kCourseCount;++i)if(!strcmp(kCourses[i].name,name))return i;assert(false);return kCourseCount;}
UInt32 World(const char* name){return 0x2C000000|kCourses[Course(name)].world;}
int main(){
 SelectTrack();assert(!loads && !s_loaded && s_courseIndex==kCourseCount);
 world.refID=0x000DA726;SelectTrack();assert(!loads && !s_loaded);
 world.refID=World("Nuka-Cola Speedway");SelectTrack();assert(loads==1 && s_courseIndex==Course("Nuka-Cola Speedway") && s_loaded && s_resetGraphics);
 unsigned before=resolutions;
 for(unsigned i=0;i<10000;++i)SelectTrack();
 assert(resolutions==before && loads==1 && !hides);
 s_phase=Running;corridor=weapons=true;s_resultsOpen=true;s_finishRequest=RaceFinish::End;s_finishInput.consuming=true;
 world.refID=World("Mojave Oval");SelectTrack();
 assert(stops==1 && hides==4 && loads==2 && s_courseIndex==Course("Mojave Oval") && !s_resultsOpen && s_finishRequest==RaceFinish::None && !s_finishInput.Blocks());
 assert(s_world==World("Mojave Oval") && s_loaded);
 s_phase=Results;world.refID=0x000DA726;SelectTrack();
 assert(stops==1 && hides==8 && loads==2 && s_phase==Idle && !s_loaded && !s_world);
 loadOK=false;world.refID=World("Mojave Oval");SelectTrack();assert(loads==3 && !s_loaded);
 before=resolutions;for(unsigned i=0;i<10000;++i)SelectTrack();
 assert(loads==3 && resolutions==before);
 //a save load invalidates selection even if the incoming world has the same id.
 s_observedWorld=~0u;s_attempted=false;s_loaded=false;loadOK=true;
 SelectTrack();assert(loads==4 && s_loaded && hides==12);
 world.refID=0;SelectTrack();assert(hides==16 && !s_loaded);
 pluginInstalled=false;world.refID=World("Mojave Oval");SelectTrack();
 assert(loads==4 && !s_loaded && s_courseIndex==kCourseCount);
 pluginInstalled=true;s_observedWorld=~0u;world.refID=World("Ivanpah Buggy Race");SelectTrack();
 assert(loads==5 && s_loaded && s_courseIndex==kIvanpahBuggyCourse && s_world==World("Ivanpah Buggy Race"));
 world.refID=World("The Repconn Arena");SelectTrack();
 assert(loads==6 && s_loaded && s_courseIndex==Course("The Repconn Arena"));
 before=resolutions;for(unsigned i=0;i<10000;++i)SelectTrack();assert(resolutions==before && loads==6);
 puts("PASS world transitions, active teardown, same-world load, missing plugin, idle cost and failed-load retry boundaries");
}
'''
with TemporaryDirectory(prefix='race-world-') as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text(fixture+select+tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I'+str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
