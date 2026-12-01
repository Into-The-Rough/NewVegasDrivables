"""Exercise the production player grid readiness boundary, including a resumed live body."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/Racing.cpp').read_text()
start = source.index('static bool Ready(')
end = source.index('\n\t\tif (!r.driver)', start)
ready = source[start:end]+'\nreturn false;}\n'
fixture = r'''
#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdio>
using namespace RaceCore;
using UInt32=unsigned;
struct NiVector3{float x,y,z;};
struct TESObjectREFR {bool node=true;void* GetRefNiNode(){return node?this:nullptr;}} vehicle;
bool exists=true, bodyReady=true, road=true, living=true;
unsigned mounted=0,mounts=0,relocations=0,damageCalls=0,gridMoves=0;
bool gridReady=true;unsigned s_kickGeneration=0;
struct Session {bool driveActive=false;struct {unsigned phase=0;} transition;} s_playerSession;
struct Racer {unsigned vehicle=7;float pending=0,hp=-1,fuel=-1;bool positioned=false,mounted=false,boarded=false,returning=false;Car car;Point staging;};
TESObjectREFR* Ref(unsigned id){return exists&&id==7?&vehicle:nullptr;}
unsigned GetPlayerVehicle(){return mounted;}
bool IsLivingMountActor(TESObjectREFR*){return living;}
namespace OneBody {
 bool ReadyForDrive(unsigned){return bodyReady;}
 bool Relocate(TESObjectREFR*,NiVector3,float){++relocations;return true;}
 float Health(unsigned){return 100;}
 void Damage(unsigned,float,bool){++damageCalls;}
}
namespace RaceGrid {bool PlacePlayer(unsigned id,NiVector3 p,float h){assert(id==7);++gridMoves;return gridReady;}}
void SetAngleZ(TESObjectREFR*,float,float,float){}
bool SetVehicleFuel(unsigned,float){return true;}
bool RoadReady(const Car&,bool){return road;}
bool MountRacePlayer(unsigned){++mounts;return true;}
void reset(){exists=bodyReady=road=living=vehicle.node=true;mounted=mounts=relocations=damageCalls=gridMoves=0;gridReady=true;s_playerSession={};}
'''
cases = r'''
int main(){
 reset(); Racer r; r.positioned=r.mounted=r.boarded=true;
 mounted=7;s_playerSession.driveActive=true;bodyReady=false;
 assert(Ready(r,true,.1f));assert(!relocations&&!mounts);
 s_playerSession.transition.phase=1;assert(!Ready(r,true,.1f));
 s_playerSession.transition.phase=0;s_playerSession.driveActive=false;assert(!Ready(r,true,.1f));
 s_playerSession.driveActive=true;vehicle.node=false;assert(!Ready(r,true,.1f));
 vehicle.node=true;exists=false;assert(!Ready(r,true,.1f));
 reset();r={};r.mounted=r.boarded=true;mounted=7;s_playerSession.driveActive=true;bodyReady=false;
 road=false;assert(!Ready(r,true,.1f)&&!gridMoves&&!r.positioned);
 road=true;s_playerSession.transition.phase=1;assert(!Ready(r,true,.1f)&&!gridMoves);
 s_playerSession.transition.phase=0;gridReady=false;assert(!Ready(r,true,.1f)&&gridMoves==1&&!r.positioned);
 gridReady=true;assert(Ready(r,true,.1f)&&gridMoves==2&&r.positioned&&!relocations);
 assert(Ready(r,true,.1f)&&gridMoves==2&&!mounts);
 reset();r={};bodyReady=false;assert(!Ready(r,true,.1f)&&!mounts&&!relocations);
 bodyReady=true;road=false;assert(!Ready(r,true,.1f)&&relocations==1&&!mounts);
 road=true;assert(!Ready(r,true,.1f)&&mounts==1&&r.mounted&&!r.boarded);
 assert(!Ready(r,true,.1f)&&mounts==1);
 mounted=7;s_playerSession.driveActive=true;s_playerSession.transition.phase=1;bodyReady=false;
 assert(!Ready(r,true,.1f)&&!r.boarded);
 s_playerSession.transition.phase=0;assert(Ready(r,true,.1f)&&r.boarded&&relocations==1);
 mounted=8;assert(!Ready(r,true,.1f));
 reset();r={};r.hp=75;assert(!Ready(r,true,.1f)&&damageCalls==1);
 assert(!Ready(r,true,.1f)&&damageCalls==1);
 reset();r={};r.car.mount=true;living=false;assert(!Ready(r,true,.1f));
 puts("PASS automatic occupied grid placement, readiness retries, resumed live vehicle, loan boarding, pending parked body, missing 3d, transitions, wrong vehicle, health and dead mount");
}
'''
with TemporaryDirectory(prefix='race-readiness-') as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text(fixture+ready+cases)
    subprocess.run(['g++', '-std=c++17', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I'+str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
