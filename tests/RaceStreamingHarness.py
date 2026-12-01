"""exercise race handoff against stubbed attached cells; never launches FNV."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/Racing.cpp').read_text()


def function(name):
    start = re.search(r'\b(?:static )?(?:bool|void|float|Command) '+name+r'\([^;{}]*\)\s*\{', source).start()
    brace = source.index('{', start)
    depth = 1
    for end in range(brace+1, len(source)):
        depth += (source[end] == '{')-(source[end] == '}')
        if not depth:
            return source[start:end+1]
    raise AssertionError(name)


stall = re.search(r'if \(!r.progress.finished && !r.knockedOff && StalledOutOfView\(r, dt\)\) \{\s*GoRemote\(r, "[^"]+"\);\s*continue;\s*\}', source).group()
tunables = '\n'.join(re.search(r'constexpr float '+name+r' = [^;]+;', source).group() for name in ('kStallRemoteSeconds','kHeadwayStep','kRemoteNear'))
unloaded = re.search(r'if \(i && !r.car.present\) \{\s*GoRemote\(r, "3d unloaded"\);\s*continue;\s*\}', source).group()
assert 'approaching unloaded road' not in source
assert 'else r.roadSpeed = 0;' in source
assert 'UpdateRoad(r, dt);' in source
assert 'Command cmd = RoadCommand(r, traffic, count, dt);' in source
core = (root/'Drivables.cpp').read_text()
assert core.index('Racing::Update(dt)') < core.index('BankScope scope(&s_aiSessions[ai]);\n\t\t\tUpdateDriving(dt);')

fixture = r'''
#include "dynamics/RaceCore.h"
#include "dynamics/CarRaceNavigation.h"
#include "dynamics/RaceCycle.h"
#include "drivables/RoadWetness.h"
#include <xmmintrin.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
using namespace RaceCore;
using UInt32=unsigned;
namespace RoadWetness=Drivables::RoadWetness;
constexpr unsigned kFormType_TESWorldSpace=42;
struct TESForm { unsigned typeID=kFormType_TESWorldSpace,refID=0; };
struct NiNode { bool hidden=false;void SetHidden(bool value){hidden=value;} };
struct TESObjectREFR { TESForm* baseForm=nullptr;Point position;bool disabled=false;NiNode node;bool GetDisabled(){return disabled;}NiNode* GetRefNiNode(){return &node;} };
struct PlayerCharacter:TESObjectREFR { static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct Owned { UInt32 id,base; };
constexpr unsigned kAddr_RefrDisable=1,kRefrEnable=2;
std::map<UInt32,TESObjectREFR> refs;
TESObjectREFR* Ref(UInt32 id){auto it=refs.find(id);return it==refs.end()?nullptr:&it->second;}
template<class T>void ThisCall(unsigned address,TESObjectREFR* ref){ref->disabled=address==kAddr_RefrDisable;}
void MoveToRef(TESObjectREFR* ref,TESObjectREFR* target,float x,float y,float z){ref->position=target->position+Point{x,y,z};}
unsigned stops=0;void StopRideByVehicle(UInt32,bool){++stops;}
namespace OneBody { bool Relocate(TESObjectREFR* ref,Point p,float){ref->position=p;return true;} }
bool motionReady=true;float resumedSpeed=-1;
bool ResumeRaceMotion(UInt32,float speed,float){if(!motionReady)return false;resumedSpeed=speed;return true;}
struct TESObjectCELL { int stage=6; bool IsAttached(){return stage==6;} };
struct TESWorldSpace:TESForm {
    std::map<std::pair<int,int>,TESObjectCELL> cells;
    unsigned queries=0;
    TESObjectCELL* GetCellAtPos(__m128 point){
        ++queries; float p[4]; _mm_storeu_ps(p,point);
        auto found=cells.find({int(floor(p[0]/4096)),int(floor(p[1]/4096))});
        return found==cells.end()?nullptr:&found->second;
    }
} world;
bool haveWorld=true;
bool s_slipstream=true;
UInt32 s_world=1;
TESForm* LookupForm(UInt32){return haveWorld?&world:nullptr;}
struct Racer {
    UInt32 vehicle=10,driver=20,base=100,driverBase=200;
    Car car; Progress progress; Driver brain;CarRaceNavigation::State navigation; Point previous,staging;
    RaceCycle::Energy energy;DrivingDynamics::Parameters motionParams;DrivingDynamics::State motion;
    bool motionReady=false,knockedOff=false;
    float hp=-1,fuel=-1,retry=0,offTrack=0,roadSpeed=48,roadCheck=0,pending=0;
    bool mounted=true,positioned=false,remote=false,returning=false,recover=false,roadWaiting=false;
    double headway=-1e30;float stalled=0;
    char name[48]={};
};
struct Config {};
const Config* ProfileForForm(UInt32){assert(false && "horse pace is outside this road-vehicle fixture");return nullptr;}
float MountPaceScale(const Racer&,const Config&,float&){assert(false && "horse pace is outside this road-vehicle fixture");return 1;}
void SetAngleZ(TESObjectREFR*,float,float,float){assert(false && "horse placement is outside this road-vehicle fixture");}
Track s_track;
Racer s_racers[kRacers];
float s_time=0;
namespace Dynamite { bool Lane(unsigned,const Track&,const Car*,unsigned,float,float&){return false;} }
Command CarRoadCommand(Racer& r,const Car& car,const Car* traffic,unsigned count,float dt){
 CarRaceNavigation::Access access;access.time=s_time;access.ready=r.roadSpeed>=1;access.plan=true;
 access.query=[](void*,const CarRaceNavigation::Path& path,unsigned){return CarRaceNavigation::Hit{path.length,0,PathStop::Clear,true};};
 return CarRaceNavigation::Drive(s_track,r.navigation,r.brain,car,traffic,count,dt,access);
}

unsigned s_laps=2,retirements=0,spawns=0,s_entrants=kRacers;
enum Phase {Idle,Running};Phase s_phase=Running;
float PedalEffortScale(UInt32,float& catchup){catchup=0;return 1;}
bool CaptureCycleMotion(UInt32,DrivingDynamics::Parameters&,DrivingDynamics::State&){return false;}
float VehicleHealth(UInt32){return 75;}
float VehicleFuel(UInt32){return 40;}
const char* lastReason="";
template<class... A> void CaptureReason(A...){}
template<class... A> void CaptureReason(char*,const char* reason,A...){lastReason=reason;}
template<class... A> void Log(const char* format,A... args){if(!strncmp(format,"race: %s continuing remotely",28))CaptureReason(args...);}
void RetireCar(Racer& r){++retirements;r.vehicle=r.driver=0;r.car.present=false;r.mounted=false;}
bool Spawn(Racer& r){++spawns;r.vehicle=100+spawns;r.car.present=true;return true;}
float readyAfter=3.3f;
bool Ready(Racer& r,bool,float dt){r.pending+=dt;return r.pending>=readyAfter;}
namespace SpawnSafety { bool inView=false;bool InView(TESObjectREFR* ref){assert(ref);return inView;} }
Point Position(TESObjectREFR* ref){return ref->position;}
void attach(Point p){
    world.cells.clear();
    int cx=int(floor(p.x/4096)),cy=int(floor(p.y/4096));
    for(int x=cx-2;x<=cx+2;++x)for(int y=cy-2;y<=cy+2;++y)world.cells[{x,y}]={6};
}
'''

tests = r'''
void load(const char* path){
    FILE* f=fopen(path,"r");assert(f);char line[512];unsigned count=0;
    while(fgets(line,sizeof line,f)){
        if(sscanf(line,"track %u %f %f",&count,&s_track.length,&s_track.halfWidth)==3)continue;
        if(!strncmp(line,"point ",6)){
            auto& p=s_track.points[s_track.count++];assert(sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);
        }
        if(!strncmp(line,"gate ",5)){
            auto& g=s_track.gates[s_track.gateCount++];
            assert(sscanf(line+5,"%f %f %f %f %f %f %f",&g.distance,&g.p.x,&g.p.y,&g.p.z,&g.forward.x,&g.forward.y,&g.halfWidth)==7);
        }
    }
    fclose(f);assert(count==s_track.count);BuildLine(s_track);
}
int main(int argc,char** argv){
    assert(argc==2);load(argv[1]);
 TESForm carBase,npcBase;carBase.refID=100;npcBase.refID=200;refs[10].baseForm=&carBase;refs[20].baseForm=&npcBase;
    Car car;car.p={2048,2048,12};car.speed=28;car.present=true;attach(car.p);
    assert(RoadReady(car,false)&&RoadReady(car,true));
    world.queries=0;assert(RoadReady(car,false)&&world.queries==9);
    for(int stage=0;stage<6;++stage){world.cells[{0,0}].stage=stage;assert(!RoadReady(car,false));}
    world.cells[{0,0}].stage=6;
    world.cells.erase({0,0});assert(!RoadReady(car,false));attach(car.p);
    haveWorld=false;assert(!RoadReady(car,false));haveWorld=true;
    world.typeID=0;assert(!RoadReady(car,false));world.typeID=kFormType_TESWorldSpace;
    car.speed=std::numeric_limits<float>::quiet_NaN();assert(!RoadReady(car,false));car.speed=28;
    car.p.x=9200;assert(RoadReady(car,false)&&!RoadReady(car,true));
    car.p.x=10000;assert(car.present&&!RoadReady(car,false));
    car.p.x=30000;attach(car.p);assert(RoadReady(car,false));
    puts("PASS attached-cell contract rejects attaching/buffered/missing cells, anticipates boundary with visible car, and adds return hysteresis");

    const float logged[][4]={{65000,71356,24623,24.3f},{65000,71365,24077,24.9f},
        {65000,71406,24845,22.8f},{73000,79450,25084,27.3f}};
    for(const auto& event:logged){
        Racer r;r.car.p={event[1],event[2],-336};r.car.speed=event[3];
        r.car.distance=event[1]-65536;r.car.lateral=24576-event[2];r.car.heading=kPi/2;
        r.car.present=true;attach({event[0],24576,0});
        assert(!RoadReady(r.car,false));
        UpdateRoad(r,.1f);auto cmd=RoadCommand(r,nullptr,0,.1f);
        assert(!r.remote && r.vehicle==10 && r.driver==20 && r.car.present && !retirements);
        assert(cmd.brake>0 && !cmd.recover && cmd.reverse==0);
    }
    puts("PASS all four recorded early-handoff positions retain healthy visible cars and apply a road speed limit");

    Racer clear;clear.car.p=At(s_track,4000).p;clear.car.distance=4000;clear.car.heading=kPi/2;
    clear.car.speed=20;clear.car.topSpeed=30;clear.car.present=true;
    attach(clear.car.p);
    for(int x=10;x<35;++x)for(int y=0;y<15;++y)world.cells[{x,y}]={6};
    UpdateRoad(clear,.1f);assert(clear.roadSpeed==clear.car.topSpeed);
    Driver original=clear.brain;
    auto expected=Drive(s_track,original,clear.car,nullptr,.1f,0);
    auto actual=RoadCommand(clear,nullptr,0,.1f);
    assert(actual.throttle==expected.throttle && actual.brake==expected.brake
        && actual.steer==expected.steer && actual.reverse==expected.reverse);
    puts("PASS fully available road retains the existing driving command and pace");

    Racer lost;lost.progress.distance=-10;lost.previous=At(s_track,-10).p;
    lost.car.p=At(s_track,50).p;lost.car.speed=25;lost.car.present=false;
    lost.brain.stuck=5;lost.brain.reversing=2;lost.brain.catchup=.03f;
    lost.brain.personality={.7f,.4f,.8f,.6f};lost.car.topSpeed=30;
    unloadedBoundary(lost);
    assert(lost.remote && !lost.progress.dnf && lost.hp==75 && lost.fuel==40);
    assert(lost.brain.stuck==0 && lost.brain.reversing==0 && lost.brain.catchup==.03f);
    assert(lost.brain.personality.aggression==.7f && lost.car.speed==25);
    s_racers[0].car.p={1e7f,1e7f,0};Remote(lost,.1f);
    assert(lost.progress.started && lost.progress.next==1);
    puts("PASS abrupt 3D unload preserves pace/personality and resumes before an unaccounted checkpoint crossing");
    retirements=spawns=0;


    s_racers[0].car.p=At(s_track,-5400).p;attach(s_racers[0].car.p);
    for(unsigned i=1;i<kRacers;++i){
        auto& r=s_racers[i];r.progress.distance=-1800.0f-1200.0f*((i-1)/2);
        r.car.distance=r.progress.distance;
        r.car.p=At(s_track,r.progress.distance).p+Point{0,0,12};r.previous=r.car.p;
        r.car.heading=kPi/2;r.car.present=true;r.car.speed=0;r.car.topSpeed=24+i*.5f;
        r.brain.personality={.3f,.6f,.8f,.5f};
    }
    const float dt=.1f;
    for(unsigned frame=0;frame<300;++frame){
        s_time+=dt;
        for(unsigned i=1;i<kRacers;++i){
            auto& r=s_racers[i];UpdateRoad(r,dt);
            auto cmd=RoadCommand(r,nullptr,0,dt);
            assert(!cmd.recover && cmd.reverse==0);
            r.car.speed=Clamp(r.car.speed+(cmd.throttle*3.5f-cmd.brake*6.0f)*dt,0,48);
            Point before=r.car.p;r.progress.distance+=r.car.speed*kUnits*dt;
            r.car.distance=r.progress.distance;r.car.p=At(s_track,r.progress.distance).p+Point{0,0,12};
            Advance(s_track,r.progress,before,r.car.p,s_laps,s_time,dt);r.previous=r.car.p;
            unloadedBoundary(r);
            TESObjectCELL* cell=world.GetCellAtPos(_mm_set_ps(0,r.car.p.z,r.car.p.y,r.car.p.x+r.car.halfLength));
            assert(cell&&cell->IsAttached());
        }
    }
    assert(!retirements && !spawns);
    for(unsigned i=1;i<kRacers;++i){
        auto& r=s_racers[i];assert(!r.remote&&!r.progress.dnf&&r.progress.started);
        assert(r.vehicle==10 && r.driver==20 && r.car.present && r.car.speed<1);
    }
    puts("PASS player waits 30 seconds: all three keep their visible cars, stop before missing road, and never reverse/recover or DNF");

    for(unsigned i=1;i<kRacers;++i){
        auto& r=s_racers[i];attach(r.car.p);r.roadCheck=0;UpdateRoad(r,dt);
        auto cmd=RoadCommand(r,nullptr,0,dt);
        assert(cmd.throttle>.9f && cmd.brake==0 && !r.roadWaiting && !r.remote);
    }
    puts("PASS loading the next road resumes acceleration immediately without respawning cars");

    for(unsigned i=1;i<kRacers;++i){
        s_racers[i].car.present=false;unloadedBoundary(s_racers[i]);
        assert(s_racers[i].remote && s_racers[i].hp==75 && s_racers[i].fuel==40);
    }
    assert(!retirements && !spawns);
    for(unsigned i=1;i<kRacers;++i)assert(s_racers[i].vehicle==10 && s_racers[i].driver==20);
    puts("PASS distant simulation begins only after the models unload");

    Racer returning=s_racers[1];s_racers[0].car.p=returning.car.p+Point{0,3500,0};
    world.cells.clear();returning.retry=0;Remote(returning,dt);assert(!spawns&&returning.remote);
    attach(returning.car.p);for(auto& entry:world.cells)entry.second.stage=5;
    returning.retry=0;Remote(returning,dt);assert(!spawns&&returning.remote);
    attach(returning.car.p);returning.retry=0;Remote(returning,dt);
    assert(!spawns && returning.remote && returning.returning && returning.hp==75 && returning.fuel==40);
    float entered=returning.progress.distance; returning.car.speed=25;
    motionReady=false;
    for(unsigned i=0;i<35;++i){attach(returning.car.p);Remote(returning,dt);}
    assert(returning.remote && returning.returning && returning.progress.distance>entered+25*70*3);
    assert(refs[10].node.hidden && refs[20].node.hidden && resumedSpeed<0);
    motionReady=true;attach(returning.car.p);float beforeResume=returning.car.speed;Remote(returning,dt);
    assert(!returning.remote && !returning.returning && returning.vehicle==10 && returning.driver==20);
    assert(resumedSpeed>beforeResume-.6f && resumedSpeed>20 && !refs[10].node.hidden && !refs[20].node.hidden);
    assert(Distance(refs[10].position,returning.car.p)<.1f && !spawns && !retirements);
    assert(RoadReady(returning.car,false));
    Racer delayed=returning;GoRemote(delayed,"test repeat unload");attach(delayed.car.p);
    assert(Wake(delayed));motionReady=false;float initial=delayed.progress.distance;
    for(unsigned i=0;i<121;++i){attach(delayed.car.p);Remote(delayed,dt);}
    assert(delayed.remote && !delayed.returning && delayed.retry>0 && delayed.progress.distance>initial);
    assert(delayed.vehicle==10 && delayed.driver==20 && refs[10].disabled && refs[20].disabled);
    assert(!retirements && !spawns);motionReady=true;
    puts("PASS deferred model return keeps both references and progress after its bounded timeout");
    puts("PASS same references return at speed after 3.3s model load; progress continues during mount and rejected velocity seed, no recreation or frozen progress");

    {
        //a dead car out of view goes remote after the stall time, by the existing remote path
        auto place=[](Racer& r,float d){
            r=Racer();r.progress.started=true;r.progress.distance=r.car.distance=d;unsigned n=0;
            while(n<s_track.gateCount&&s_track.gates[n].distance<=d)++n;r.progress.next=n%s_track.gateCount;
            r.car.p=At(s_track,d).p+Point{0,0,12};r.previous=r.car.p;r.car.present=true;r.car.topSpeed=30;
            refs[10].position=r.car.p;refs[10].disabled=refs[20].disabled=false;
        };
        auto run=[dt](Racer& r,float seconds,float speed){
            for(float t=0;t<seconds&&!r.remote;t+=dt){
                r.progress.distance+=speed*kUnits*dt;r.car.distance=r.progress.distance;
                r.car.p=At(s_track,r.progress.distance).p+Point{0,0,12};refs[10].position=r.car.p;stallBoundary(r,dt);
            }
        };
        float d=s_track.length*.5f;Racer r;
        place(r,d);player.position=r.car.p+Point{0,6000,0};s_racers[0].car.p=player.position;SpawnSafety::inView=false;
        run(r,kStallRemoteSeconds-.5f,0);assert(!r.remote&&!refs[10].disabled);
        run(r,1,0);assert(r.remote&&refs[10].disabled&&refs[20].disabled&&r.stalled==0&&!strcmp(lastReason,"no headway out of view"));
        place(r,d);SpawnSafety::inView=true;run(r,kStallRemoteSeconds*3,0);assert(!r.remote&&r.stalled>kStallRemoteSeconds);
        place(r,d);SpawnSafety::inView=false;player.position=r.car.p+Point{0,kRemoteNear-100,0};
        run(r,kStallRemoteSeconds*3,0);assert(!r.remote);
        player.position=r.car.p+Point{0,6000,0};run(r,1,0);assert(r.remote);
        place(r,d);run(r,kStallRemoteSeconds*4,1);assert(!r.remote);
        place(r,d);
        for(float t=0;t<kStallRemoteSeconds+1&&!r.remote;t+=dt){
            float back=std::fabs(std::fmod(t,9.0f)-4.5f)/4.5f;
            r.progress.distance=d-480*(1-back);refs[10].position=At(s_track,r.progress.distance).p;stallBoundary(r,dt);
        }
        assert(r.remote);
        place(r,d);r.roadWaiting=true;run(r,kStallRemoteSeconds*2,0);assert(!r.remote);r.roadWaiting=false;run(r,kStallRemoteSeconds+.5f,0);assert(r.remote);
        place(r,d);r.knockedOff=true;run(r,kStallRemoteSeconds*2,0);assert(!r.remote);
        place(r,d);r.progress.finished=true;run(r,kStallRemoteSeconds*2,0);assert(!r.remote);
        puts("PASS a racer with no headway goes remote only out of view and beyond the near distance, never while it gains ground, backs and retries in place too long, is held for its road, or is knocked off or finished");
        place(r,d);run(r,kStallRemoteSeconds+1,0);assert(r.remote);float entered=r.progress.distance;
        s_racers[0].car.p=r.car.p+Point{0,3500,0};motionReady=true;
        for(unsigned i=0;i<200&&r.remote;++i){attach(r.car.p);Remote(r,dt);}
        assert(!r.remote&&!r.returning&&r.progress.distance>entered&&resumedSpeed>0&&!refs[10].node.hidden);
        assert(Distance(refs[10].position,r.car.p)<.1f);
        puts("PASS a stalled racer rejoins further along the route at its remote speed through the existing return");
    }
    s_racers[0].car.p={1e7f,1e7f,0};
    for(unsigned frame=0;frame<10000;++frame){
        s_time+=dt;
        for(unsigned i=1;i<kRacers;++i)if(!s_racers[i].progress.finished)Remote(s_racers[i],dt);
    }
    for(unsigned i=1;i<kRacers;++i)assert(s_racers[i].progress.finished&&!s_racers[i].progress.dnf);
    puts("PASS all three finish two laps remotely without dropping out or skipping checkpoint order");
}
'''

with TemporaryDirectory(prefix='race-streaming-') as tmp:
    cpp=Path(tmp)/'test.cpp'
    exe=Path(tmp)/'test'
    cpp.write_text(fixture+'\n#include <cstring>\n'+tunables+'\n'+function('CycleFinish')+function('WantsCycleSprint')+function('StepCycleSprint')+function('GoRemote')+function('RoadReady')+function('RoadSpeed')+function('UpdateRoad')+function('RoadCommand')+function('HideReturning')+function('Wake')+function('Remote')+
                   function('StalledOutOfView')+'\nvoid unloadedBoundary(Racer& r){for(unsigned i=1;i<2;++i){'+unloaded+'}}\n'+'void stallBoundary(Racer& r,float dt){for(unsigned i=1;i<2;++i){'+stall+'}}\n'+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
                    '-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe),'/mnt/d/Modding/VNV/mods/Ivanpah Raceway/config/drivables/races/ivanpah.txt'],check=True)
