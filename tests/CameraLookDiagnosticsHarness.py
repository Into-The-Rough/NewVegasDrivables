"""Run the production recorder against input, scene and ride boundary stubs."""
import csv
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "camera/CameraLookDiagnostics.cpp").read_text()
source = re.sub(r'^#include "[^"]+"\n', '', source, flags=re.M)
assert source.count('*(SceneGraph**)0x11DEB7C') == 1
source = source.replace('*(SceneGraph**)0x11DEB7C', 'sceneBoundary')
stubs = r'''
#include <cassert>
#include "drivables/HorseAnimTrace.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using UInt32 = uint32_t;
using UInt8 = uint8_t;
struct NiVector3 { float x=0,y=0,z=0; };
struct NiTransform { float rotate[9]{}; NiVector3 translate; float scale=1; };
class NiAVObject { public: NiAVObject* m_parent=nullptr; NiTransform m_transformLocal,m_transformWorld; };
struct SceneGraph { NiAVObject* camera=nullptr; };
static SceneGraph scene, *sceneBoundary=&scene;
class PlayerCharacter { public:
 NiVector3 position,rotation; bool byte64C=true,third=true; float worldFOV=90;
 bool IsThirdPerson() const { return third; }
 static PlayerCharacter* GetSingleton();
};
static PlayerCharacter player, *playerBoundary=&player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return playerBoundary;}
struct OSInputGlobals {
 int currMouseMovementX=0,currMouseMovementY=0;
 static OSInputGlobals* GetSingleton();
};
static OSInputGlobals mouse;
OSInputGlobals* OSInputGlobals::GetSingleton(){return &mouse;}
struct VATSCameraData { unsigned mode=0; static VATSCameraData* Get(){static VATSCameraData data;return &data;} };
#include "camera/CameraLookDiagnostics.h"
#include "camera/DrivingCameraMotion.h"
#include "camera/DrivingCameraClearance.h"
#include "camera/ChaseOrbit.h"
static uint32_t owner=42,frameNumber=1;
namespace Drivables {
 namespace MountInput { bool MouseHeld(unsigned){return false;} }
 uint32_t DrivablesFrame(){return frameNumber;}
 uint32_t GetPlayerVehicle(){return owner;}
 struct Config {
  bool fixedWing=true; float camRecentreDelay=2,camRecentreRate=1.5f,camRecentreMaxRate=90,camYawFollowRate=4;
  uint32_t cameraMotion=0,camHeadingFollow=1;
 };
 namespace RideControls {
  enum class Action { Aim }; static bool aim=false;
  struct Pad { int16_t sThumbRX=0,sThumbRY=0; }; static Pad pad;
  bool Held(Action){return aim;}
  const Pad* RawPad(){return &pad;}
 }
 namespace DrivingCameraMotion {
  static State state;
  const State& Read(){return state;}
  bool LookHeld(const Config& c){return state.recentre.stick || (state.recentre.holdOpen&&state.recentre.idle<c.camRecentreDelay);}
 }
 namespace DrivingCameraClearance {
  static Sample sample;
  const Sample& Read(){return sample;}
  unsigned ActorSkips(){return 123;}
 }
 namespace ChaseOrbit {
  static Plan plan;
  const Plan& LastPlan(){return plan;}
 }
}
namespace HorseAnimTrace {
 static Frame active{};
 Frame* Current(unsigned id){return id==42 ? &active : nullptr;}
 void RecordCamera(Frame& frame,unsigned flags){++frame.cameraCalls; frame.cameraFlags=flags;}
}
void Log(const char*, ...) {}
'''
exercise = r'''
int main() {
 using namespace Drivables;
 using namespace CameraLookDiagnostics;
 NiAVObject boom,view,replacement;
 boom.m_transformLocal.translate={10,20,30};
 view.m_transformWorld.translate={40,50,60};
 replacement.m_transformWorld.translate={70,80,90};
 scene.camera=&view;
 Camera(Stage::CameraAfter,nullptr,Shot);
 assert(HorseAnimTrace::active.cameraCalls==1 && HorseAnimTrace::active.camera.x==40);
 owner=43;
 Camera(Stage::CameraAfter,nullptr,Shot);
 assert(HorseAnimTrace::active.cameraCalls==1);
 owner=42;
 Config config;
 DrivingCameraClearance::sample.hitRef=0xFF00214D;
 DrivingCameraClearance::sample.nativeHitRef=0x001711EA;
 DrivingCameraClearance::sample.requested=596;
 DrivingCameraClearance::sample.nativeDistance=5;
 DrivingCameraMotion::Frame motion{};
 motion.player=&player; motion.vehicleID=owner; motion.dt=1.0f/60;
 auto& state=DrivingCameraMotion::state;
 state.initialized=true; state.recentre.holdOpen=true; state.recentre.idle=3;
 mouse.currMouseMovementX=240; mouse.currMouseMovementY=-180;
 //off until asked for: a ride, its camera stages and its end record nothing and write nothing
 Tick(owner,false);
 Motion(config,motion,false);
 Camera(Stage::CameraBefore,&boom);
 assert(!s_enabled&&!s_recording&&!s_count&&!s_owner);
 Tick(owner,true);
 End();
 assert(!s_serial);
 //switched off again it drops what it holds unwritten
 SetEnabled(true);
 Tick(owner,false);
 Camera(Stage::CameraBefore,&boom);
 assert(s_count==1);
 SetEnabled(false);
 assert(!s_count&&!s_recording&&!s_owner&&!s_serial);
 SetEnabled(true);
 Tick(owner,false);
 Motion(config,motion,false);
 state.lookYaw=0.25f;
 Motion(config,motion,true);
 VATSCameraData::Get()->mode=4;
 ChaseOrbit::plan.hull[2]=8300; ChaseOrbit::plan.pivotIn[2]=8400; ChaseOrbit::plan.pivotOut[2]=8390;
 ChaseOrbit::plan.orbitZ=8500; ChaseOrbit::plan.floorLift=2; ChaseOrbit::plan.frame=frameNumber;
 Camera(Stage::CameraBefore,&boom,Vats);
 ChaseOrbit::plan.frame=frameNumber+1;
 VATSCameraData::Get()->mode=0;
 scene.camera=&replacement;
 Camera(Stage::CameraAfter,nullptr,Shot|LoopShot);
 assert(HorseAnimTrace::active.camera.x==70 && HorseAnimTrace::active.cameraFlags==(Shot|LoopShot));
 assert(player.rotation.x==0&&player.rotation.z==0);
 assert(mouse.currMouseMovementX==240&&mouse.currMouseMovementY==-180);
 assert(boom.m_transformLocal.translate.x==10&&view.m_transformWorld.translate.x==40);
 Tick(owner,true);
 Camera(Stage::CameraBefore,&boom);
 motion.aiDriving=true;
 Motion(config,motion,false);
 Tick(owner,true);
 Tick(owner,false);
 owner=99;
 Camera(Stage::CameraBefore,&boom);
 owner=42;
 playerBoundary=nullptr;
 Camera(Stage::CameraBefore,&boom);
 playerBoundary=&player;
 assert(s_count==0);
 for (frameNumber=0;frameNumber<kCapacity+3;++frameNumber) {
  mouse.currMouseMovementX=static_cast<int>(frameNumber);
  Camera(Stage::CameraBefore,&boom);
 }
 std::printf("recorder memory %zu bytes\n",sizeof(s_rows));
 End();
 Tick(99,false);
 owner=99;
 frameNumber=50000;
 player.third=player.byte64C=false;
 Camera(Stage::CameraBefore,&boom);
 End();
}
'''
with tempfile.TemporaryDirectory(prefix="drivables-camera-") as directory:
    work = Path(directory)
    cpp = work / "recorder.cpp"
    cpp.write_text(stubs + source + exercise)
    exe = work / "recorder"
    subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], cwd=work, check=True)
    files = sorted(work.glob("drivables_camera_*.csv"))
    assert len(files) == 3, "pause and dismount each flush once, paused frames never record"
    traces = []
    for path in files:
        lines = path.read_text().splitlines()
        rows = list(csv.DictReader(line for line in lines if not line.startswith('#')))
        assert all(None not in row and None not in row.values() for row in rows), "CSV schema matches rows"
        traces.append((lines, rows))
    first = traces[0][1]
    assert len(first) == 4
    assert [r['stage'] for r in first] == ['motion_before', 'motion_after', 'camera_before', 'camera_after']
    assert all(int(r['mouse_x']) == 240 and int(r['mouse_y']) == -180 for r in first)
    assert float(first[0]['look_yaw']) == 0 and float(first[1]['look_yaw']) == .25
    assert int(first[0]['flags']) & 8 and not int(first[0]['flags']) & 16, "expired plane look hold is not active"
    assert float(first[2]['local_x']) == 10
    assert '#camera_look_trace,5' in traces[0][0]
    assert [float(first[2][k]) for k in ('hull_z', 'pivot_in_z', 'pivot_out_z', 'orbit_z', 'floor_lift')] == [8300, 8400, 8390, 8500, 2]
    assert float(first[3]['hull_z']) == 0 and float(first[3]['orbit_z']) == 0, "a plan from another frame reads zero"
    assert int(first[2]['actor_skips']) == 123
    assert int(first[2]['vats_mode']) == 4 and int(first[2]['camera_flags']) == 16
    assert int(first[3]['vats_mode']) == 0 and int(first[3]['camera_flags']) == 2 | 512
    assert first[2]['hit_ref'] == 'FF00214D' and first[2]['native_hit_ref'] == '001711EA'
    assert float(first[2]['clearance_requested']) == 596 and float(first[2]['clearance_native']) == 5
    assert float(first[2]['rendered_x']) == 40 and float(first[3]['rendered_x']) == 70, "render camera is reacquired"
    assert first[3]['node'] == '0', "post-callback sampling does not dereference the old camera node"
    lines, ring = traces[1]
    assert '#overwritten,3' in lines
    assert len(ring) == 32768
    assert [int(r['frame']) for r in ring] == list(range(3, 32771)), "ring retains newest samples in order"
    assert all(int(r['mouse_x']) == int(r['frame']) for r in ring)
    assert all(float(b['elapsed_s']) >= float(a['elapsed_s']) for a,b in zip(ring,ring[1:]))
    lines, last = traces[2]
    assert '#vehicle,00000063' in lines and len(last) == 1
    assert not int(last[0]['flags']) & 3 and last[0]['logic'] == '0', "new ride resets cached data and records first person"
print("PASS camera recorder: immutable inputs, live camera replacement, pause, owner changes, bounded ring and CSV")

for mode in (1, 2):
    with tempfile.TemporaryDirectory(prefix="drivables-camera-disabled-") as directory:
        work = Path(directory)
        exercise = r'''
int main() {
 using namespace Drivables;
 using namespace CameraLookDiagnostics;
 Config config;
 DrivingCameraMotion::Frame motion{};
 playerBoundary=nullptr;
 sceneBoundary=nullptr;
 SetEnabled(true);
 for (unsigned n=0;n<10000;++n) {
  Tick(42,false);
  Motion(config,motion,false);
  Camera(Stage::CameraBefore,reinterpret_cast<NiAVObject*>(1));
  Tick(42,true);
  End();
 }
 assert(!s_count&&!s_recording&&!s_owner);
}
'''
        cpp = work / "disabled.cpp"
        cpp.write_text(stubs + source + exercise)
        exe = work / "disabled"
        subprocess.run(["g++", "-std=c++17", "-O2", f"-DDRIVABLES_BUILD_MODE={mode}",
                        "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], cwd=work, check=True)
        assert not list(work.glob("*.csv")), "tester and production must not capture or flush"
print("PASS tester/production: camera diagnostics never sample engine state or create CSVs")
