"""Exercise the production distant-start handoff without launching New Vegas."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/Racing.cpp').read_text()
start = source[source.index('static void Start()'):source.index('static bool SettingsPath(')]
a = start.index('if (Distance(anchor, s_track.gates[0].p) > 7000)')
b = start.index('s_raceObstacles =', a)
assert 'Enter the race from the pits or starting grid.' not in start
assert start.index('if (stageOwn &&') < a < start.index('ApplyCourse()')
assert start.index('if (kind == InvalidVehicle)') < a
assert 'UInt32 playerBase = own ? ownBase : s_start.playerBase;' in start[:a]

fixture = r'''
#include "drivables/Racing.h"
#include <cassert>
#include <cstdio>
using namespace RaceCore;
using namespace Drivables::Racing;
Track s_track;
StartRequest s_start, received;
unsigned s_requestedLaps=4, s_courseIndex=3, trips=0, closes=0, errors=0, grids=0;
bool available=true;
namespace RaceTravel {
 bool Begin(unsigned course,const StartRequest& request){
  assert(course==s_courseIndex);++trips;received=request;return available;
 }
}
namespace ConfigMenu {void Close(){++closes;}}
void CornerMessage(const char*){++errors;}
void StartAt(Point anchor,unsigned playerBase){
'''+start[a:b]+r'''
 ++grids;
}
int main(){
 s_track.gates[0].p={10000,20000,300};
 s_start.setup=true;s_start.laps=4;s_start.playerBase=77;s_start.opponents=5;
 s_start.count=2;s_start.vehicles[0]=80;s_start.vehicles[1]=81;
 s_start.obstacles=2;s_start.raiders=1;s_start.world=123;
 StartAt({18000,20000,300},99);
 assert(trips==1&&closes==1&&!errors&&!grids);
 assert(received.playerBase==99&&received.laps==4&&received.setup);
 assert(received.opponents==5&&received.count==2&&received.vehicles[0]==80&&received.vehicles[1]==81);
 assert(received.obstacles==2&&received.raiders==1&&received.world==123);
 assert(s_start.playerBase==77);
 //arrival can assemble the grid without another trip
 StartAt(s_track.gates[0].p,99);
 assert(grids==1&&trips==1);
 StartAt({17000,20000,300},99);
 assert(grids==2&&trips==1);
 //an on-foot start retains its selected loan
 StartAt({50000,20000,300},77);
 assert(received.playerBase==77&&trips==2&&closes==2&&grids==2);
 available=false;
 StartAt({50000,20000,300},99);
 assert(errors==1&&trips==3&&closes==2&&grids==2);
 puts("PASS distant own/loan handoff, retained event settings, near-grid staging, arrival without retravel, failed travel without field spawn");
}
'''
with TemporaryDirectory(prefix='race-distant-start-') as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I'+str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
