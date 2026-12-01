"""Replay complete production deferred queues against the frozen core owner."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BASELINE = '98e05d6b'
parser = argparse.ArgumentParser()
parser.add_argument('--native', action='store_true')
args = parser.parse_args()


def block(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    for end in range(opening + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(marker)


old = subprocess.check_output(['git', 'show', BASELINE + ':Drivables.cpp'], cwd=ROOT, text=True)
owner = (ROOT / 'drivables/RideEvents.cpp').read_text()
assert 'static std::vector<VehicleEvent> s_vehicleEvents;' in owner
fixture = r'''
#include <cassert>
#include <cstdio>
#include <functional>
#include <vector>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
#else
using UInt32=unsigned;using UInt8=unsigned char;
#endif
#include "drivables/RideEvents.h"
struct PlayerCharacter {UInt32 refID=20;static PlayerCharacter* GetSingleton();} player;
bool present=true;
PlayerCharacter* PlayerCharacter::GetSingleton(){return present?&player:nullptr;}
namespace Drivables {
std::function<void()> onClaim;
namespace VehicleAccess {void Mounted(UInt32 id){std::printf("mount %lu\n",(unsigned long)id);}}
namespace WorldDistribution {void Claim(UInt32 id){std::printf("claim %lu\n",(unsigned long)id);if(onClaim)onClaim();}}
namespace CapturedFuel {void PlayerMounts(UInt32){}}
}
'''
baseline = fixture + '''namespace Drivables {
static std::vector<VehicleEvent> s_vehicleEvents;
static RideEndEvent s_rideEndEvents[16];
static UInt32 s_rideEndCount=0;
'''
for signature in ['void QueueVehicleEvent(', 'UInt32 DrainVehicleEvents(', 'UInt32 DrainRideEndEvents(']:
    baseline += block(old, signature) + '\n'
queue = block(block(old, 'static void QueueRideEnd('), 'if (s_rideEndCount < 16)')
queue = queue.replace('s_vehRefID', 'vehicle').replace('driverID', 'driver')
baseline += 'void RideEvents::QueueEnd(UInt32 vehicle,UInt32 driver,UInt8 reason){' + queue + '}\n'
baseline += '''void RideEvents::ClearEnds(){s_rideEndCount=0;}
void RideEvents::ClearVehicles(){s_vehicleEvents.clear();}
}
'''
current = fixture + owner[owner.index('namespace Drivables'):]
scenarios = r'''
using namespace Drivables;
void drain(UInt32 max){
 VehicleEvent vehicles[80]{};RideEndEvent ends[80]{};
 UInt32 n=DrainVehicleEvents(vehicles,max),m=DrainRideEndEvents(ends,max);
 std::printf("drain %lu %lu %lu\n",(unsigned long)max,(unsigned long)n,(unsigned long)m);
 for(UInt32 i=0;i<n;++i)std::printf("v %lu %lu %u\n",(unsigned long)vehicles[i].vehRefID,(unsigned long)vehicles[i].actorRefID,unsigned(vehicles[i].kind));
 for(UInt32 i=0;i<m;++i)std::printf("e %lu %lu %u\n",(unsigned long)ends[i].vehRefID,(unsigned long)ends[i].driverRefID,unsigned(ends[i].reason));
}
int main(){
 unsigned seed=77;
 for(unsigned episode=0;episode<160;++episode){
  RideEvents::ClearVehicles();RideEvents::ClearEnds();
  present=episode%2;
  for(unsigned i=0;i<95;++i){
   seed=seed*1664525u+1013904223u;
   QueueVehicleEvent(seed%7,i%3?20:0,UInt8(i%3));
   RideEvents::QueueEnd(seed%7,i%6,UInt8(i%8));
   if(i%23==episode%23)drain(episode%11);
  }
  if(episode%3==0)RideEvents::ClearVehicles();
  if(episode%5==0)RideEvents::ClearEnds();
  drain(0);drain(8);drain(80);drain(80);
 }
 present=true;unsigned entered=0;
 onClaim=[&]{if(entered++)return;QueueVehicleEvent(99,20,kVev_Mount);RideEvents::QueueEnd(99,20,3);};
 QueueVehicleEvent(1,20,kVev_Mount);onClaim={};drain(80);
 for(unsigned i=0;i<70;++i)QueueVehicleEvent(i,20,kVev_Mount);
 drain(8);QueueVehicleEvent(900,0,kVev_Dismount);drain(80);
}
'''
work = ROOT / 'build/core_to_5000/ride_events'
work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='replay-', dir=work if args.native else None) as folder:
    folder = Path(folder)
    modes = ([('win32', ['/O2']), ('win32_rtc', ['/Od', '/RTC1'])] if args.native else
             [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])])
    for mode, flags in modes:
        outputs = []
        for name, code in [('baseline', baseline), ('owner', current)]:
            cpp = folder / (name + '.cpp')
            exe = folder / (name + '-' + mode + ('.exe' if args.native else ''))
            cpp.write_text(code + scenarios)
            if args.native:
                def windows(path):
                    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
                bat = folder / (name + '-' + mode + '.bat')
                command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
                                                 '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
                bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community'
                               '\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
                subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=folder, check=True)
            else:
                subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
            outputs.append(subprocess.check_output([str(exe)]))
        assert outputs[0] == outputs[1], mode + ' ordered queue/ownership replay differs'
        print(mode + ': complete queue replay matches ' + BASELINE + ', ' + str(len(outputs[0].splitlines())) + ' records')
