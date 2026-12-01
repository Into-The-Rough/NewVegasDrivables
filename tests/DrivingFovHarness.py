"""Exercise vehicle FOV against the native aim-update and restore contracts."""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/fov_restore'
WORK.mkdir(parents=True, exist_ok=True)
owner = (ROOT / 'camera/DrivingFov.cpp').read_text()
camera_source = (ROOT / 'drivables/DriveCamera.cpp').read_text()
core = (ROOT / 'Drivables.cpp').read_text()
begin = camera_source[camera_source.index('void BeginRideCamera('):]
assert begin.index('DrivingFov::BeginRide(pc)') < begin.index('RequestThirdPerson(pc)')
end = camera_source[camera_source.index('void RestoreCameraState('):]
assert end.index('MissileCamera::Reset(') < end.index('DrivingFov::EndRide(pc)')
assert 'DrivingFov::EndRide(PlayerCharacter::GetSingleton());' in core
camera_input = camera_source[camera_source.index('void UpdateRideCameraInput('):]
assert camera_input.index('DrivingFov::HandBack(') < camera_input.index('if (!RideCameraInputOwner())')
assert 'DrivingFov::Save(ser);' in core
assert 'type == DrivingFov::kRecordType' in core
postload = core[core.index('void OnPostLoad('):]
assert postload.index('DrivingFov::RestoreLoaded(succeeded)') < postload.index('StartDriving(')

prefix = r'''
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "drivables/Config.h"
#include "camera/CameraMotionPolicy.h"
#include "camera/DrivingFov.h"
#include "drivables/SightView.h"
#ifndef _MSC_VER
#define __thiscall
#define __cdecl
#endif
struct PlayerCharacter {
 unsigned char bytes[0x64A]={};
 bool is3rdPerson=false, byte64B=false, byte64C=false;
 unsigned char pad[0x670-0x64D]={};
 float worldFOV=75, firstPersonFOV=55, overShoulderFOV=55;
 bool third=false;
 static PlayerCharacter* GetSingleton();
 bool IsThirdPerson() const {return third;}
};
static_assert(offsetof(PlayerCharacter,worldFOV)==0x670);
static_assert(offsetof(PlayerCharacter,firstPersonFOV)==0x674);
static_assert(offsetof(PlayerCharacter,is3rdPerson)==0x64A && offsetof(PlayerCharacter,byte64C)==0x64C);
static_assert(offsetof(PlayerCharacter,overShoulderFOV)==0x678);
struct Setting { struct { float f; } data; } defaultWorld{{75}}, defaultFirst{{55}};
struct SceneGraph { void SetCameraFOV(float,bool,void*,bool); } scene;
PlayerCharacter player;
bool playerPresent=true, scenePresent=true, aim=false, missile=false;
float sceneFov=75, lodFov=75;
unsigned nativeCalls=0, recordType=0, recordVersion=0;
std::vector<unsigned char> record;
bool recordOpen=true, shortRead=false;
struct NVSESerializationInterface {
 bool OpenRecord(unsigned type,unsigned version) {
  recordType=type;recordVersion=version;record.clear();return recordOpen;
 }
 bool WriteRecordData(const void* bytes,unsigned size) {
  auto first=static_cast<const unsigned char*>(bytes);record.assign(first,first+size);return true;
 }
 unsigned ReadRecordData(void* bytes,unsigned size) {
  if(shortRead || size>record.size())return 0;
  std::memcpy(bytes,record.data(),size);return size;
 }
} serialization;
void Log(const char*,...) {}
namespace Drivables::FovProbe {void Arm(const char*) {}}
PlayerCharacter* PlayerCharacter::GetSingleton(){return playerPresent?&player:nullptr;}
SceneGraph* SceneGet(){return scenePresent?&scene:nullptr;}
void SceneGraph::SetCameraFOV(float fov,bool force,void* camera,bool lod){
 assert(this==&scene && !force && !camera && !lod);++nativeCalls;sceneFov=fov;
}
void LodSet(float fov){++nativeCalls;lodFov=fov;}
#ifdef _MSC_VER
void __fastcall PlayerSet(PlayerCharacter* pc,void*,float fov)
#else
void PlayerSet(PlayerCharacter* pc,float fov)
#endif
{assert(pc==&player);++nativeCalls;pc->worldFOV=fov;}
struct OSInputGlobals {
 static OSInputGlobals* GetSingleton(){static OSInputGlobals input;return &input;}
};
namespace Drivables::MissileCamera {bool Active(){return missile;}}
namespace Drivables::MountInput {bool MouseHeld(unsigned button){assert(button==1);return aim;}}
Drivables::SightView::Mode sight=Drivables::SightView::Mode::None;
namespace Drivables::SightView {Mode Current(){return sight;}}
'''
production = re.sub(r'^#include[^\n]*\n', '', owner, flags=re.M)
for address,replacement in {
    '0x45C670':'(std::uintptr_t)&SceneGet',
    '0xB54000':'(std::uintptr_t)&LodSet',
    '0x5C59C0':'(std::uintptr_t)&PlayerSet',
    '0x120315C':'(std::uintptr_t)&defaultWorld',
    '0x1203168':'(std::uintptr_t)&defaultFirst',
}.items():
    production = production.replace(address,replacement)

checks = r'''
using namespace Drivables;
Config config;
DrivingFov::Motion motion={};
struct Snapshot {float world,first,worldDefault,firstDefault;};
Snapshot capture(){return {player.worldFOV,player.firstPersonFOV,defaultWorld.data.f,defaultFirst.data.f};}
bool exact(float a,float b){return std::memcmp(&a,&b,sizeof(a))==0;}
void expect(const Snapshot& expected){
 assert(exact(player.worldFOV,expected.world));assert(exact(player.firstPersonFOV,expected.first));
 assert(exact(defaultWorld.data.f,expected.worldDefault));assert(exact(defaultFirst.data.f,expected.firstDefault));
 assert(exact(sceneFov,expected.world));assert(exact(lodFov,expected.world));
}
void settle(bool third){
 player.is3rdPerson=player.byte64C=third;
 for(unsigned i=0;i<600;++i)DrivingFov::HandBack(&player,motion.dt,false);
}
void reset(float world=75,float first=55,float worldDefault=75,float firstDefault=55,float shoulder=55){
 player.is3rdPerson=player.byte64C=false;
 DrivingFov::EndRide(PlayerCharacter::GetSingleton());DrivingFov::HandBack(&player,0,false);DrivingFov::ClearLoaded();
 config={};config.topSpeed=100;config.speedFov=12;config.camSurgeFov=4;config.boostFov=9;
 motion={};motion.dt=1.f/60;motion.swingScale=1;
 player={};player.worldFOV=world;player.firstPersonFOV=first;player.overShoulderFOV=shoulder;
 defaultWorld.data.f=worldDefault;defaultFirst.data.f=firstDefault;
 sceneFov=lodFov=world;nativeCalls=0;
 playerPresent=scenePresent=true;aim=missile=false;sight=SightView::Mode::None;
 recordOpen=true;shortRead=false;
}
void nativeAimUpdate(){
 //0x95de30 moves each field towards its separate default each frame
 auto approach=[](float from,float to){float step=2;return from<to?std::fmin(from+step,to):std::fmax(from-step,to);};
 player.worldFOV=approach(player.worldFOV,defaultWorld.data.f);
 player.firstPersonFOV=approach(player.firstPersonFOV,defaultFirst.data.f);
}
void tick(unsigned count=1){
 for(unsigned i=0;i<count;++i){nativeAimUpdate();DrivingFov::Update(&player,config,motion);}
}
int main(){
 //different native defaults and custom FOVs must round-trip independently
 for(float world:{55.f,75.f,83.25f,90.f,105.f})for(float first:{55.f,67.5f,90.f})
 for(bool third:{false,true})for(unsigned mode=0;mode<8;++mode){
  reset(world,first,world,first,52.5f);player.third=third;player.is3rdPerson=player.byte64C=true;
  const Snapshot saved=capture();DrivingFov::BeginRide(&player);
  motion.speed=100;motion.acceleration=150;motion.boosting=mode==3;
  config.fixedWing=mode==1;config.weaponLow=mode<3?123:0;
  if(mode==4)config.cameraDynamicFovEnabled=0;
  if(mode==5)config.cameraMotion=CameraMotionPolicy::kOff;
  for(unsigned frame=0;frame<480;++frame){
   aim=mode<3 && frame>120;sight=mode==6 && frame>120?SightView::Mode::Gunner:SightView::Mode::None;
   missile=mode==7 && frame>200;
   if(frame==90)DrivingFov::WeaponImpulse();
   tick();
   assert(exact(player.overShoulderFOV,player.worldFOV));
   if(!DrivingFov::Read().zoomOn && !missile){
    assert(player.worldFOV>=world);assert(player.worldFOV<=world+30);
   }
  }
  DrivingFov::EndRide(&player);expect(saved);
  assert(!DrivingFov::Read().zoomOn && DrivingFov::Read().applied==0 && DrivingFov::Read().punch==0);
  assert(exact(player.overShoulderFOV,saved.world));
  DrivingFov::EndZoom();DrivingFov::EndRide(&player);expect(saved);
  tick(30);expect(saved);
  //deferred pov restore and camera glide keep the exit frames on the world fov
  for(unsigned frame=0;frame<20;++frame){DrivingFov::HandBack(&player,motion.dt,true);assert(exact(player.overShoulderFOV,saved.world));}
  player.byte64C=false;DrivingFov::HandBack(&player,motion.dt,false);assert(exact(player.overShoulderFOV,saved.world));
  if(third){
   player.byte64C=true;DrivingFov::HandBack(&player,motion.dt,false);
   assert(player.overShoulderFOV!=52.5f || std::fabs(saved.world-52.5f)<=2);
   unsigned frames=1;
   while(player.overShoulderFOV!=52.5f){assert(++frames<120);DrivingFov::HandBack(&player,motion.dt,false);}
  }else{player.is3rdPerson=false;DrivingFov::HandBack(&player,motion.dt,false);assert(player.overShoulderFOV==52.5f);}
  player.worldFOV=101;DrivingFov::HandBack(&player,motion.dt,false);assert(player.overShoulderFOV==52.5f);
 }
 puts("PASS 240 rides: planes, ground vehicles, gunner/missile views, first/third person, zoom, speed, surge, boost, disabled effects and third-person fov hand-back");
 reset(90,55,90,55,55);player.is3rdPerson=player.byte64C=true;DrivingFov::BeginRide(&player);motion.speed=100;tick(200);
 DrivingFov::EndRide(&player);assert(player.overShoulderFOV==90);
 DrivingFov::BeginRide(&player);tick(200);assert(player.overShoulderFOV==player.worldFOV);
 DrivingFov::EndRide(&player);settle(false);assert(player.overShoulderFOV==55);
 puts("PASS remount inside the hand-back keeps the original third-person fov");
 reset(81.25f,64.5f,77.5f,58.75f);
 auto saved=capture();DrivingFov::BeginRide(&player);motion.speed=100;tick(300);
 DrivingFov::BeginRide(&player); //duplicate mount must not replace the boarding snapshot
 player.worldFOV=55;player.firstPersonFOV=99;defaultWorld.data.f=90;defaultFirst.data.f=91;
 DrivingFov::EndRide(&player);expect(saved);
 puts("PASS exact independent player/default restoration, duplicate begin, unrelated 55/90 writes and idempotent exit");
 reset();config.cameraDynamicFovEnabled=0;config.fixedWing=1;config.weaponLow=123;
 DrivingFov::BeginRide(&player);aim=true;
 tick(180);assert(!DrivingFov::Read().zoomOn && player.worldFOV==75);
 player.third=true;tick(180);assert(DrivingFov::Read().zoomOn && std::fabs(player.worldFOV-25)<.001f);
 player.third=false;tick(180);assert(!DrivingFov::Read().zoomOn && player.worldFOV==75 && defaultWorld.data.f==75);
 config.fixedWing=0;tick(180);assert(DrivingFov::Read().zoomOn);
 aim=false;tick(180);assert(!DrivingFov::Read().zoomOn && player.worldFOV==75);
 puts("PASS cockpit freelook excludes zoom, third-person and other vehicles retain zoom, held-aim POV changes restore defaults");
 reset();saved=capture();DrivingFov::BeginRide(&player);
 motion.aiDriving=true;motion.speed=100;config.weaponLow=123;aim=true;tick(100);expect(saved);
 assert(exact(player.overShoulderFOV,player.worldFOV));
 motion.aiDriving=false;tick(100);DrivingFov::EndRide(&player);expect(saved);
 reset(96,62,96,62);DrivingFov::BeginRide(&player);motion.speed=100;tick(100);DrivingFov::EndRide(&player);
 expect({96,62,96,62});
 puts("PASS AI has no player FOV writes and each new ride captures fresh values");
 reset(87.5f,61.25f,87.5f,61.25f);saved=capture();DrivingFov::BeginRide(&player);
 motion.speed=100;config.weaponLow=123;aim=true;tick(180);
 DrivingFov::Save(&serialization);assert(recordType==DrivingFov::kRecordType && recordVersion==2 && record.size()==20);
 auto savedRecord=record;DrivingFov::EndRide(&player);
 settle(false);player.worldFOV=27;player.firstPersonFOV=32;player.overShoulderFOV=40;defaultWorld.data.f=75;defaultFirst.data.f=55;
 DrivingFov::Load(&serialization,2,20);DrivingFov::RestoreLoaded(true);expect(saved);assert(player.overShoulderFOV==55);
 DrivingFov::BeginRide(&player);tick(180);DrivingFov::EndRide(&player);expect(saved);
 for(unsigned invalid=0;invalid<6;++invalid){
  record=savedRecord;shortRead=invalid==0;
  if(invalid==1){float nan=NAN;std::memcpy(record.data(),&nan,4);}
  if(invalid==2){float zero=0;std::memcpy(record.data()+8,&zero,4);}
  DrivingFov::Load(&serialization,invalid==3?3:2,invalid==4?19:20);
  nativeCalls=0;DrivingFov::RestoreLoaded(invalid!=5);assert(nativeCalls==0);
 }
 record=savedRecord;{float wide=200;std::memcpy(record.data()+16,&wide,4);}
 DrivingFov::Load(&serialization,2,20);nativeCalls=0;DrivingFov::RestoreLoaded(true);assert(nativeCalls==0);
 shortRead=false;record=savedRecord;DrivingFov::Load(&serialization,2,20);DrivingFov::ClearLoaded();
 DrivingFov::RestoreLoaded(true);assert(nativeCalls==0);
 settle(false);record.assign(savedRecord.begin(),savedRecord.begin()+16);
 player.worldFOV=27;player.firstPersonFOV=32;player.overShoulderFOV=40;defaultWorld.data.f=75;defaultFirst.data.f=55;
 DrivingFov::Load(&serialization,1,16);DrivingFov::RestoreLoaded(true);expect(saved);assert(player.overShoulderFOV==40);
 puts("PASS mid-ride saves retain boarding FOV, load resumes cleanly, failed/corrupt loads and new-game clear do not leak snapshots");
 reset();saved=capture();DrivingFov::BeginRide(&player);config.weaponLow=123;aim=true;tick(180);
 scenePresent=false;DrivingFov::EndRide(&player);
 assert(player.worldFOV==saved.world && defaultWorld.data.f==saved.worldDefault);
 scenePresent=true;DrivingFov::BeginRide(&player);tick(180);playerPresent=false;DrivingFov::EndRide(nullptr);
 assert(defaultWorld.data.f==saved.worldDefault && defaultFirst.data.f==saved.firstDefault);
 playerPresent=true;nativeCalls=0;DrivingFov::EndRide(&player);assert(nativeCalls==0);
 puts("PASS missing scene/player teardown restores defaults and drops stale session state");
}
'''
cpp = WORK / 'fov.cpp'
cpp.write_text(prefix + production + checks)
modes = [] if '--native' in sys.argv else [
    ('optimized', ['-O2']),
    ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']),
]
for name, flags in modes:
    exe = WORK / name
    subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

if '--native' in sys.argv:
    def windows(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()

    for name, flags in [('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])]:
        exe = WORK / (name + '.exe')
        bat = WORK / (name + '.bat')
        command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
            '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
        bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
            + command + '\nexit /b %errorlevel%\n')
        subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=WORK, check=True)
        subprocess.run([str(exe)], check=True)
