"""Exercise bicycle camera initialization and the native camera-space shoulder contract."""
import csv
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'camera/DrivingCameraMotion.cpp').read_text()


def block(marker):
    match = re.search(marker, source)
    assert match, marker
    end = source.index('{', match.start()) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[match.start():end]


def between(first, last):
    start = source.index(first)
    return source[start:source.index(last, start)]


with (ROOT / 'tests/data/CycleCameraMount.csv').open() as stream:
    recorded = list(csv.DictReader(stream))
assert all(row['mouse_y'] == '0' for row in recorded)
initial_pitch = float(recorded[0]['player_pitch'])
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <initializer_list>
struct Player {struct {float x=0,y=0,z=0;}rotation;} player;
struct Config {bool bicycle=true,motorcycle=false,deckPropulsion=false,camMountBehind=false;float camOffsetZ=-30;};
void SetAngleZ(Player* p,float pitch,float,float yaw){p->rotation.x=pitch;p->rotation.z=yaw;}
namespace RideViews {float RestPitch(const Config&){return 2.6f;}}
namespace CamTrim {float Height(){return 0;}}
struct Frame {
 float dt=.02f;
 struct {float yaw=0,pitch=0;} motion;
 struct {float seatLift=0;bool roadPitch=false;} presentation;
};
struct State {
 bool initialized=false,shoulderWritten=false;
 float smoothYaw=0,previousYaw=0,smoothPitch=0,previousPitch=0;
 float lastYaw=0,lastPitch=0,lookYaw=0,lookPitch=0,lookApplied=0;
 float distance=0,shakeZ=0,landingKick=0,clipLift=0,dive=0,seatLift=0;
 struct {}recentre;
} s_state;
float setting[2]={};
const auto kSetting_OverShoulderPosZ=reinterpret_cast<uintptr_t>(setting);
constexpr float kRoadPitchFollow=15;
float WrapPi(float value){return std::remainder(value,6.283185307f);}
SEAT_PLACED
void Step(const Config& config,const Frame& frame,bool framed){
 auto& state=s_state;auto* pc=&player;float dt=frame.dt;
 DECLARATIONS
 float cameraMotionScale=1,bodyHeading=frame.motion.yaw;
 INITIALIZE
 PITCH
 bool aimHeld=false,freeView=true;float pangDelta=0;
 LOOK
 player.rotation.x=state.smoothPitch+state.lookPitch;
 float camTgt=153.5f;
 BOOM
 float verticalFollow=0,flightCameraLift=0,cameraImpactScale=1;
 SHOULDER
}
int main(){
 Config config;Frame frame;
 for(float fps:{30.f,60.f,75.f,144.f})for(float slope:{-25.f,-8.26734924f,0.f,25.f}){
  s_state={};frame.dt=1/fps;frame.motion.pitch=slope;player.rotation.x=INITIAL_PITCH;
  for(int i=0;i<int(fps*3);++i){
   frame.presentation.seatLift=i%2?-140.f:230.f;Step(config,frame,true);
   assert(std::fabs(player.rotation.x-INITIAL_PITCH)<.00002f);
   assert(std::fabs(s_state.distance-153.5f)<.00001f);
   assert(setting[1]==0);SeatPlaced(i%2?260:-160);assert(setting[1]==0);
  }
 }
 //0x94ae40 rotates (shoulderX, -zoom, shoulderZ) before adding the pivot
 for(float degrees:{-30.f,0.f,35.f,50.f,65.f,80.f})for(float yaw:{0.f,1.f,3.14f,4.7f,6.27f}){
  float pitch=degrees*.01745329252f;
  for(float lift:{-160.f,-140.f,0.f,230.f}){
   s_state={};frame.presentation.seatLift=lift;player.rotation.x=pitch;Step(config,frame,true);SeatPlaced(lift+30);
   float along=-s_state.distance*std::cos(pitch)+setting[1]*std::sin(pitch);
   float acrossX=along*std::sin(yaw),acrossY=along*std::cos(yaw);
   assert(along< -20);
   float viewYaw=std::atan2(-acrossX,-acrossY);
   assert(std::fabs(std::remainder(viewYaw-yaw,6.283185307f))<.00001f);
  }
 }
 //the old lift puts the recorded downward look within five degrees of vertical
 float oldPitch=INITIAL_PITCH,oldShoulder=120,boom=153.5f;
 float oldAlong=-boom*std::cos(oldPitch)+oldShoulder*std::sin(oldPitch);
 float oldHeight=80+boom*std::sin(oldPitch)+oldShoulder*std::cos(oldPitch);
 assert(std::atan2(oldHeight,std::fabs(oldAlong))>85*.01745329252f);
 for(int ride=0;ride<4;++ride){
  config={};config.bicycle=ride!=0;config.motorcycle=ride==1;config.deckPropulsion=ride==2;
  s_state={};frame.presentation.seatLift=230;Step(config,frame,ride!=3);
  assert(std::fabs(setting[1]+260)<.00001f);SeatPlaced(250);assert(std::fabs(setting[1]+280)<.00001f);
 }
 puts("PASS bicycle camera: recorded overhead geometry, retained look at 30/60/75/144 Hz, stable first boom, full orbit, same-frame seat changes and other ride types");
}
'''
fixture = fixture.replace('SEAT_PLACED', block(r'void SeatPlaced\('))
fixture = fixture.replace('DECLARATIONS', '\n'.join(re.findall(r'bool (?:bicycle|initializing) = [^;]+;', source)))
fixture = fixture.replace('INITIALIZE', block(r'if \(!state.initialized\) \{'))
fixture = fixture.replace('\n PITCH\n', '\n' + between('float pitchTgt =', 'LookRecentrePolicy::State& look') + '\n')
fixture = fixture.replace('LOOK', block(r'if \(aimHeld \|\| freeView\) \{'))
fixture = fixture.replace('BOOM', between('float cdr =', '*(float*)(kSetting_ChaseCameraMax'))
fixture = fixture.replace('SHOULDER', between('bool framedBicycle =', '\n\t\t}'))
fixture = fixture.replace('INITIAL_PITCH', f'{initial_pitch:.9f}f')
with tempfile.TemporaryDirectory(prefix='cycle-camera-mount-') as directory:
    cpp = Path(directory) / 'camera.cpp'
    cpp.write_text(fixture)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-no-pie'])]:
        exe = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
