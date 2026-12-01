"""Run production dashboard cleanup across interleaved player and AI sessions."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source_root = Path(sys.argv[1]) if len(sys.argv) > 1 else root
source = (source_root / 'Drivables.cpp').read_text()


def function(name):
    start = source.index('\tstatic void ' + name + '()')
    return source[start:source.index('\n\t}', start) + 3]


code = r'''
#include "drivables/DashboardPolicy.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using UInt8=unsigned char;
struct Session {};
static Session s_playerSession, ai;
static Session* s_cur=&s_playerSession;
static bool s_hudShown=true, s_hudFlightOn=true, rootPresent=true;
static unsigned writes=0, resets=0, hides=0, overlayHides=0;
static UInt8 root;
static UInt8* HudRootTile() { return rootPresent ? &root : nullptr; }
static UInt8* HudTileChild(UInt8* value,const char*) { return value; }
static void TileFloat(UInt8*,const char*,float) { ++writes; }
namespace PlaneDashboard {
 static void Hide(UInt8*) { ++hides; }
 static void Reset() { ++resets; }
}
namespace VertibirdDashboard {
 static void Hide(UInt8*) { ++hides; }
 static void Reset() { ++resets; }
}
namespace FixedWingGunSight { static void Hide() { ++hides; } }
namespace RoadInstruments { static void Reset() { ++resets; } }
namespace DrivingHeadingStrip {
 static void Hide() { ++overlayHides; }
 static void Reset() { ++resets; }
}
namespace BombSight { static void Hide() { ++overlayHides; } }
namespace FlightPathMarker { static void Hide() { ++overlayHides; } }
static char s_flightPaneText[7][80];
constexpr float kDialD0=0, kFuelD0=0, kCondD0=0, kCondSweep=100;
static float s_hudSpeedAng=1, s_hudRpmAng=1, s_hudFuelAng=1, s_hudCondAng=1;
static int s_hudGearState=1, s_hudSpeedValue=1, s_hudLamps=1, s_hudBootAlpha=1;
static int s_hudTankPane=1, s_hudTankMsl=1, s_hudFlameMode=1, s_hudFlameHeat=1;
static float s_hudTankFill=1;
static int s_hudReticle=1, s_hudMslLamp=1, s_hudAltCache=1, s_hudSpdCache=1, s_hudHdgCache=1;
static DashboardPolicy::BootState s_dashboardBoot;
CLEANUP
int main() {
 for(unsigned i=0;i<1000;++i) {
  s_cur=&ai;HideDashboard();ResetClusterState();
  s_cur=&s_playerSession;
  assert(s_hudShown && s_hudFlightOn && !writes && !hides && !resets && !overlayHides);
 }
 rootPresent=false;HideDashboard();assert(s_hudShown && !hides && !writes && overlayHides==3);
 rootPresent=true;HideDashboard();assert(!s_hudShown && !s_hudFlightOn && hides==3 && writes>0 && s_hudTankPane==-1 && s_hudFlameHeat==-1);
 auto oldWrites=writes;HideDashboard();assert(writes==oldWrites && hides==3);
 ResetClusterState();assert(resets==4 && s_hudSpeedValue==-1 && s_hudTankMsl==-99);
 puts("PASS AI updates cannot hide or reset the player's aircraft HUD; player exit clears it; missing UI retries and repeated cleanup is idle");
}
'''
code = code.replace('CLEANUP', function('HideDashboard') + '\n' + function('ResetClusterState'))
runtime_path = source_root / 'drivables/DashboardRuntime.cpp'
if runtime_path.exists():
    runtime = runtime_path.read_text()
    def runtime_function(name):
        start = runtime.index('\n\tvoid ' + name + '()\n') + 1
        return runtime[start:runtime.index('\n\t}', start) + 3]
    code = code.replace('static bool s_hudShown=', 'namespace DashboardRuntime {\nstatic bool s_hudShown=')
    code = code.replace(function('HideDashboard'),
                        runtime_function('Hide') + '\n' + runtime_function('Reset')
                        + '\n}\nusing namespace DashboardRuntime;\n' + function('HideDashboard'))
with TemporaryDirectory(prefix='aircraft-hud-ownership-') as temp:
    cpp, exe = Path(temp) / 'test.cpp', Path(temp) / 'test'
    cpp.write_text(code)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I' + str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
