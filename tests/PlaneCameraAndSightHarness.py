"""Exercise production camera and bomb-sight boundaries without running the game."""
import csv
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def function(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth = 1
    for end in range(brace + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(marker)


motion = (ROOT / 'camera/DrivingCameraMotion.cpp').read_text()
drive = (ROOT / 'drivables/DriveCamera.cpp').read_text()
framing = drive[drive.index("static float s_savedChaseZoom ="):drive.index("void BeginRideCamera(")]
camera = function(drive, '\tdouble __fastcall CameraRiderPrepareHook(')
trace = function(camera, '\t\tif (pc && s_cameraTraceRemaining')
camera = camera.replace(trace, '')
camera = camera.replace('*(float*)kEngineCameraPitchOffset', 'nativePitchOffset')
camera = camera.replace('*(float*)kEngineCameraYawOffset', 'nativeYawOffset')
camera = camera.replace('*(float*)kEngineCameraYaw', 'nativeYaw')
camera = camera.replace('*(UInt8*)kEngineCameraCut', 'cameraCut')
camera_prefix = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#define __fastcall
using UInt8=uint8_t;
struct Config { bool fixedWing=true,bicycle=false,riderViewModel=false,livingMount=false; };
struct DialogMenu {static inline bool open=false; static bool Get(){return open;}};
namespace ChaseOrbit {unsigned disarmed=0;void Disarm(){++disarmed;}}
struct Vec { float x=0,y=0,z=0; };
struct PlayerCharacter {
 Vec rotation; bool byte64C=true; float worldFOV=90,overShoulderFOV=55;
 static PlayerCharacter* GetSingleton();
};
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct { bool driving=true; Config cfg; struct { unsigned phase=0; } transition; } s_playerSession;
Config s_cfg;
bool s_aiDriving=false,s_driving=true,s_requestedThirdPerson=true;
bool mouseAim=false,mappedAim=false,lookHold=false;
unsigned s_bicycleCameraPrepareCount=0,generation=1;
float nativeYaw=0,nativePitchOffset=0,nativeYawOffset=0; UInt8 cameraCut=0;
struct { bool active=false; } s_cameraTransition;
struct VATSCameraData { unsigned mode=0; static VATSCameraData* Get(){static VATSCameraData data;return &data;} };
namespace MountInput { bool MouseHeld(unsigned){return mouseAim;} }
namespace Plane { bool AimHeld(){return mappedAim;} }
namespace SeatNodeEpoch { void Begin(){} }
namespace RideContinuation {
 unsigned Capture(PlayerCharacter*){return generation;}
 bool Current(unsigned token){return token==generation;}
}
void NeutralizeBicycleRiderVisual(PlayerCharacter*){}
double CameraRiderPrepareHook(PlayerCharacter*,void*);
bool invalidate=false,reenter=false;
double Original(PlayerCharacter* pc) {
 if(invalidate) ++generation;
 if(reenter){reenter=false;return CameraRiderPrepareHook(pc,nullptr);}
 return pc->rotation.x+.025;
}
double (*s_originalCameraRiderPrepare)(PlayerCharacter*)=Original;
bool s_dialogueCamera=false,s_camPinned=false;
float s_savedChaseMax,s_savedVanityMin,s_savedShoulderX,s_savedShoulderZ;
float zoom=0,maxDist[2],minDist[2],sx[2],sz[2];
auto kEngine_ChaseZoom=(uintptr_t)&zoom,kSetting_ChaseCameraMax=(uintptr_t)maxDist,
 kSetting_VanityWheelMin=(uintptr_t)minDist,kSetting_OverShoulderPosX=(uintptr_t)sx,
 kSetting_OverShoulderPosZ=(uintptr_t)sz;
void Log(const char*,...){}
namespace DrivingCameraMotion {
 void ResetClipLift(){}
 struct { bool initialized=true,lookBack=false; float lastYaw=1,lastPitch=-.3f,lookApplied=.02f; } s_state;
 bool LookHeld(const Config&){return lookHold;}
'''
camera_source = camera_prefix + function(motion, '\tbool PilotView(') + '\n}\n' + framing + camera
camera_source += r'''
bool near(double a,double b){return std::fabs(a-b)<.000002;}
void exercise(float baseYaw,float basePitch,float lookApplied,float yaw,float pitch) {
 auto& s=DrivingCameraMotion::s_state;
 s.lastYaw=baseYaw;s.lastPitch=basePitch;s.lookApplied=lookApplied;
 player.rotation={pitch,0,yaw};
 nativeYaw=yaw+.035f;
 double rendered=CameraRiderPrepareHook(&player,nullptr);
 assert(near(rendered,basePitch+.025));
 assert(near(std::remainder(nativeYaw-(baseYaw+lookApplied+.035f),6.2831853f),0));
 assert(player.rotation.x==pitch&&player.rotation.z==yaw);
}
int main(){
 for(int direction:{-1,1}) for(int size:{1,7,50,102,1000})
  exercise(1,-.3f,.02f,1.02f+direction*size*.002f,-.3f+direction*size*.002f);
 exercise(6.27f,.3f,0,.02f,.5f);
 reenter=true;exercise(1,.2f,.02f,1.15f,.4f);
 auto native=[&](){nativeYaw=player.rotation.z+.035f;return CameraRiderPrepareHook(&player,nullptr);};
 auto unchanged=[&](){assert(near(native(),player.rotation.x+.025));assert(near(nativeYaw,player.rotation.z+.035f));};
 for(bool* gate:{&mouseAim,&mappedAim,&lookHold,&DrivingCameraMotion::s_state.lookBack,&s_aiDriving,&s_cameraTransition.active}){
  *gate=true;unchanged();*gate=false;
 }
 for(bool third:{false,true}) {
  player.byte64C=third;s_requestedThirdPerson=third;mappedAim=true;
  for(float yaw:{-2.0f,0.0f,2.0f}) for(float pitch:{-1.4f,0.0f,1.4f}) {
   player.rotation={pitch,0,yaw};unchanged();
  }
  mappedAim=false;
 }
 s_playerSession.cfg.fixedWing=false;unchanged();s_playerSession.cfg.fixedWing=true;
 s_playerSession.driving=false;unchanged();s_playerSession.driving=true;
 DrivingCameraMotion::s_state.initialized=false;unchanged();DrivingCameraMotion::s_state.initialized=true;
 s_playerSession.transition.phase=1;unchanged();s_playerSession.transition.phase=0;
 VATSCameraData::Get()->mode=4;unchanged();VATSCameraData::Get()->mode=0;
 s_playerSession.cfg.livingMount=true;DialogMenu::open=true;
 player.byte64C=false;s_requestedThirdPerson=true;cameraCut=0;
 nativePitchOffset=.4f;nativeYawOffset=.6f;player.overShoulderFOV=55;
 unchanged();assert(ChaseOrbit::disarmed==1&&s_requestedThirdPerson&&!cameraCut);
 assert(nativePitchOffset==.4f&&nativeYawOffset==.6f&&player.overShoulderFOV==55);
 assert(zoom==0&&!s_camPinned);
 s_playerSession.cfg.livingMount=false;
 for(bool mount:{false,true}){
  s_playerSession.cfg.livingMount=mount;
  zoom=120;maxDist[1]=120;minDist[1]=119;sx[1]=24;sz[1]=6;
  PinRideCamera();
  zoom=maxDist[1]=minDist[1]=340;sx[1]=0;sz[1]=79;
  reenter=true;unchanged();
  assert(s_camPinned&&zoom==120&&maxDist[1]==120&&minDist[1]==119&&sx[1]==24&&sz[1]==6);
  zoom=64;sx[1]=-18;unchanged();assert(zoom==64&&sx[1]==-18);
  DialogMenu::open=false;player.byte64C=true;mappedAim=true;unchanged();mappedAim=false;
  zoom=340;DialogMenu::open=true;unchanged();assert(zoom==120);
  zoom=340;RestoreCameraPin();assert(!s_camPinned&&zoom==120);
 }
 DialogMenu::open=false;s_playerSession.cfg.livingMount=false;player.byte64C=true;
 invalidate=true;unchanged();invalidate=false;
 DrivingCameraMotion::s_state.lastPitch=std::numeric_limits<float>::quiet_NaN();unchanged();
'''
replay_count = 0
if len(sys.argv) > 1:
    with Path(sys.argv[1]).open() as capture:
        for row in csv.DictReader(line for line in capture if not line.startswith('#')):
            if row['stage'] != 'camera_after' or not int(row['flags']) & 8:
                continue
            if int(row['flags']) & (4 | 16 | 64):
                continue
            fields = ['last_yaw', 'last_pitch', 'look_applied', 'player_yaw', 'player_pitch']
            values = ','.join(format(float(row[name]), '.9g') for name in fields)
            camera_source += f'exercise({values});\n'
            replay_count += 1
camera_source += 'puts("PASS pilot view: input preserved, native offsets, look gates, reentry and ride invalidation");}\n'
camera_source = '#include <initializer_list>\n' + camera_source

header = (ROOT / 'drivables/SceneQueries.h').read_text()
context = header[header.index('\tstruct Context'):header.index('\n\tstruct GroundRequest')]
records = header[header.index('\tstruct RayRequest'):header.index('\n\tbool ProbeGroundSelected')]
queries = (ROOT / 'drivables/SceneQueries.cpp').read_text()
ray = queries[queries.index('\tconstexpr int kRayPasses'):queries.index('\n\tbool ProbeWaterHeight(')]
ray_prefix = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <limits>
#define __thiscall
using UInt8=uint8_t;using UInt32=uint32_t;using SInt32=int32_t;
struct NiVector3{float x,y,z;NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}};
struct TESForm{};
struct TESObjectREFR{UInt32 refID;bool IsActor(){return false;}};
struct hkCdBody{TESObjectREFR* GetParentRef() const;};
struct NiAVObject{TESObjectREFR* GetParentRef() const;};
struct bhkPickData{NiVector3 normal;float fraction=1;SInt32 shapeKeys[8];hkCdBody* rootCollidable=nullptr;bool budgetExceeded=false;};
UInt8 world,storage[5][64];
TESObjectREFR owners[]={{42},{43},{44},{45},{46}};
int chain[16],chainSize=0,calls=0;bool fallback=false;
float hitFraction=.25f;
struct TES{static TES* GetSingleton(){return (TES*)&world;}};
TESObjectREFR* HkWorldObjGetParentRef(UInt8* body){for(unsigned i=0;i<5;i++)if(body==storage[i])return &owners[i];return nullptr;}
TESObjectREFR* hkCdBody::GetParentRef() const{return fallback?nullptr:HkWorldObjGetParentRef((UInt8*)this-16);}
TESObjectREFR* NiAVObject::GetParentRef() const{return HkWorldObjGetParentRef((UInt8*)this);}
TESObjectREFR* SceneNodeGetParentRef(UInt8* node){return HkWorldObjGetParentRef(node);}
template<class T> T CdeclCall(uintptr_t address,UInt8* node){assert(address==0x56F930);return SceneNodeGetParentRef(node);}
void Ctor(bhkPickData* p){*p={};}
void Point(bhkPickData*,NiVector3*){}
void Filter(bhkPickData*,UInt32){}
UInt8* Cast(UInt8*,bhkPickData* p){
 assert(calls<chainSize);int which=chain[calls++];
 if(which==-2){p->budgetExceeded=true;return nullptr;}
 if(which<0)return nullptr;
 p->fraction=hitFraction;p->rootCollidable=(hkCdBody*)(storage[which]+16);
 return fallback?storage[which]:nullptr;
}
uintptr_t kAddr_PickDataCtor=(uintptr_t)&Ctor,kAddr_PickSetFrom=(uintptr_t)&Point,kAddr_PickSetTo=(uintptr_t)&Point,kAddr_PickSetFilter=(uintptr_t)&Filter,kAddr_TESCastPick=(uintptr_t)&Cast;
bool StruckFaceSupports(hkCdBody*,NiVector3,float,float,float,float,float,float){return false;}
int PickMaterialFromResult(UInt8*,hkCdBody*,const SInt32*,float,float,float,bool*,UInt32*){return 0;}
struct { unsigned budget=0; } s_groundQueryStats;
bool Loose(UInt8*,TESObjectREFR* owner){return owner&&owner->refID==45;}
'''
support_stub = 'bool PickSupportRay(UInt8*,const Context&,const RayRequest&,bhkPickData&){assert(false);return false;}\n'
ray_source = ray_prefix + 'namespace SceneQueries {\n' + context + records + support_stub + ray + '\n}\n'
ray_source += r'''
int main(){
 using namespace SceneQueries;
 Context ctx;ctx.driveBody=storage[0];ctx.looseBody=Loose;
 RayRequest req{{0,0,0},{100,0,0},37,true,42,43};
 float fraction=1;bool complete=false;TESObjectREFR* owner=nullptr;
 auto query=[&](std::initializer_list<int> sequence){
  chainSize=0;calls=0;for(int value:sequence)chain[chainSize++]=value;
  return ProbeRay(ctx,req,{&fraction,nullptr,&owner,nullptr,nullptr,nullptr,&complete});
 };
 assert(query({0,1,3,2})&&complete&&calls==4&&owner==&owners[2]);
 float expected=.25f;for(int i=0;i<3;i++)expected=.26f+.74f*expected;
 assert(std::fabs(fraction-expected)<.00001f);
 fallback=true;assert(query({1,2})&&complete&&calls==2&&owner==&owners[2]);fallback=false;
 assert(!query({0,1,-1})&&complete&&calls==3);
 assert(!query({0,1,-2})&&!complete&&calls==3);
 assert(!query({1,1,1,1,1,1,1,1})&&!complete&&calls==8);
 hitFraction=.99f;assert(!query({1})&&complete&&calls==1);
 hitFraction=std::numeric_limits<float>::quiet_NaN();assert(!query({1})&&!complete);
 hitFraction=.25f;req.ignoreB=0;owners[4].refID=0;
 assert(query({4})&&complete&&calls==1&&owner==&owners[4]);
 req.ignoreA=0;
 assert(query({1})&&complete&&calls==1&&owner==&owners[1]);
 puts("PASS ray ownership: hull, gear, loose bodies, fallback, bounded retries and incomplete casts");
}
'''

bomb = (ROOT / 'drivables/BombSight.cpp').read_text()
bomb_prefix = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "dynamics/BombBallistics.h"
#include "dynamics/VertibirdHardpoints.h"
using UInt8=uint8_t;using UInt32=uint32_t;
struct NiVector3{float x,y,z;NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}};
struct TESForm{};struct TESObjectREFR{UInt32 refID=42;NiVector3 position={0,0,10000};};
namespace SceneQueries {
'''
bomb_source = bomb_prefix + context + records + r'''
}
struct Config{unsigned weaponTier=0;float nukeMinHeight=36;};
bool stowed=false,shown=false;unsigned queriesMade=0,presented=0,caseID=0;
constexpr unsigned kSegments=24;
constexpr float kHorizon=60,kSolveInterval=.1f,kMinDisplayEta=.05f;
float s_eta=-1,s_solveTimer=0;NiVector3 s_impact;
namespace DrivingWeapons {
 bool PayloadFitted(const Config&){return true;}
 auto Payload(const Config&){return VertibirdHardpoints::kNuke;}
 bool Stowed(){return stowed;}
}
namespace DashboardAccess{unsigned Tier(UInt32,const Config&){return 1;}}
namespace MissileCamera{bool Active(){return false;}}
namespace PlaneGearCollision{UInt32 ProxyID(UInt32 id){assert(id==42);return 43;}}
UInt32 VehicleFilterInfo(TESObjectREFR*,unsigned layer){assert(layer==37);return layer;}
BombBallistics::Launch LaunchNow(TESObjectREFR*){return {{0,0,9970},{1000,0,-300},68.6f};}
void MeasureVelocity(TESObjectREFR*,float){}
void FollowRelease(float){}
void Show(bool value){shown=value;}
void Hide(){shown=false;s_eta=-1;}
void Present(){shown=true;++presented;}
namespace SceneQueries {
 bool ProbeRay(const Context&,const RayRequest& req,const RayOutputs& out){
  assert(req.ignoreA==42&&req.ignoreB==43&&req.skipDriveBody);
  ++queriesMade;
  *out.complete=caseID!=3;
  if(caseID==3)return false;
  if(caseID==4&&queriesMade<3)return false;
  *out.fraction=caseID==1?.001f:caseID==2?0:.5f;
  return true;
 }
}
'''
bomb_source += function(bomb, '\tstatic bool Solve(') + '\n' + function(bomb, '\tvoid Update(')
bomb_source += r'''
int main(){
 Config c;TESObjectREFR vehicle;SceneQueries::Context ctx;
 auto update=[&](float height){queriesMade=presented=0;s_solveTimer=0;Update(&vehicle,c,.02f,true,height,ctx);};
 update(30);assert(!shown&&!queriesMade&&!presented);
 stowed=true;update(500);assert(!shown&&!queriesMade);stowed=false;
 update(500);assert(shown&&presented==1&&s_eta>.05f&&queriesMade==1);
 caseID=1;update(500);assert(!shown&&!presented&&queriesMade==1);
 caseID=2;update(500);assert(!shown&&!presented&&queriesMade==1);
 caseID=3;update(500);assert(!shown&&s_eta<0&&queriesMade==1);
 caseID=4;update(500);assert(shown&&queriesMade==3);
 puts("PASS bomb sight: release height, stowed weapons, owner exclusions, zero ETA and query failure");
}
'''
with tempfile.TemporaryDirectory(prefix='plane-camera-sight-') as directory:
    work = Path(directory)
    for name, source in [('camera', camera_source), ('ray', ray_source), ('bomb', bomb_source)]:
        cpp = work / f'{name}.cpp'
        exe = work / name
        cpp.write_text(source)
        subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
if replay_count:
    print(f'PASS {replay_count} captured plane frames preserve pilot input and remove the transient view offset')
