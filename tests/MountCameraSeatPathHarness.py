"""Run the production mount camera transition start against car, bicycle and horse mounts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/DriveCamera.cpp').read_text()
begin = source[source.index('\tbool BeginCameraTransition(UInt8 mode'):source.index('\n\tstatic NiVector3 CameraTransitionCollisionOffset')]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
using UInt8=std::uint8_t; using UInt32=std::uint32_t;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiMatrix33 {float m[9]={1,0,0,0,1,0,0,0,1}; operator float*(){return m;}};
namespace CameraTransitionMotion { template<class T> struct CollisionCorrection {T offset;}; }
CAMERA_STATE
using namespace Drivables;
struct Config {UInt32 bicycle=0,livingMount=0,oneBody=0,motorcycle=0,deckPropulsion=0,riderViewModel=0,bicycleAnimPack=0; float seat1stFwd=10,seat1stZ=40;};
struct TESObjectREFR {NiVector3 position,rotation;};
struct PlayerCharacter {NiVector3 position; static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
struct Session {} s_playerSession; Session* s_cur=&s_playerSession;
CameraTransitionState s_cameraTransition;
NiVector3 s_lastCameraPosition={0,0,120}; NiMatrix33 s_lastCameraRotation; bool s_lastCameraValid=true;
template<class... T> void Log(const char*,T...){}
'''
state = (root / 'drivables/CameraTransitionApi.h').read_text()
state = state[state.index('\tstruct CameraTransitionState'):state.index('\n\textern CameraTransitionState')]
fixture = fixture.replace('CAMERA_STATE', 'namespace Drivables {\n' + state + '\n}')
checks = r'''
int main(){
 TESObjectREFR ride; Config car, bike, horse; bike.bicycle=1; horse.livingMount=1;
 assert(BeginCameraTransition(1,&ride,car,true) && s_cameraTransition.seatPath);
 assert(BeginCameraTransition(1,&ride,car,false) && !s_cameraTransition.seatPath);
 assert(BeginCameraTransition(1,&ride,bike,true) && !s_cameraTransition.seatPath);
 //the horse climb ends in the third-person chase, from either view one continuous blend
 assert(BeginCameraTransition(1,&ride,horse,true) && !s_cameraTransition.seatPath);
 assert(BeginCameraTransition(1,&ride,horse,false) && !s_cameraTransition.seatPath);
 assert(BeginCameraTransition(2,&ride,car,true) && !s_cameraTransition.seatPath);
 //a horse rides the native orbit aimed by the look, car and bicycle cameras are not
 assert(BeginCameraTransition(1,&ride,horse,false) && s_cameraTransition.carriesSource && !s_cameraTransition.sourceCarried);
 assert(BeginCameraTransition(2,&ride,horse,true) && s_cameraTransition.carriesSource);
 assert(BeginCameraTransition(1,&ride,car,false) && !s_cameraTransition.carriesSource);
 assert(BeginCameraTransition(1,&ride,bike,false) && !s_cameraTransition.carriesSource);
 puts("mount camera seat path: cars mounted in first person pass through the seat, horses and bicycles blend straight to the ride camera, horse blends carry the look");
}
'''
with TemporaryDirectory() as directory:
    cpp = Path(directory) / 'seat.cpp'
    cpp.write_text(fixture + 'namespace Drivables {\n' + begin + '\n}\nusing namespace Drivables;\n' + checks)
    for flags, name in ((['-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')):
        binary = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
