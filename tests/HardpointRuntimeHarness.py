#!/usr/bin/env python3
"""Exercise the production payload trigger, burst and native spawn-argument seam."""
from pathlib import Path
import argparse
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path, default=ROOT / 'Drivables.cpp')
args = parser.parse_args()
source = args.source.read_text()
from DrivingWeaponsFixture import legacy_control_source
source = legacy_control_source(source)
ship = (ROOT / 'drivables/ShipWeapons.cpp').read_text()


def function(text, signature):
    start = text.index(signature)
    opening = text.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


fixture = r'''
#include <cstdint>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <limits>
#include <functional>
#include "dynamics/VertibirdHardpoints.h"
#include "drivables/RideControlsPolicy.h"
#include "drivables/WeaponCadence.h"
#include <strings.h>
using UInt32=uintptr_t;
#include "drivables/ShipWeapons.h"
#define __cdecl
#define __thiscall
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm{UInt32 refID=0;int typeID=1;};
struct TESObjectREFR:TESForm{NiVector3 position;float scale=1;};
struct PlayerCharacter:TESObjectREFR{static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}};
struct TESObjectWEAP:TESForm{};
struct Config{bool rotor=true;UInt32 weaponLow=1,missileLow=2,nukeBay=0,weaponTier=0,vertibirdPayload=0,vertibirdGun=0,fixedWing=0;float missileCameraChance=1,nukeMinHeight=36,gunInterval=.12f;
 char sndGunLoop[96]="gun_fire_lp.wav",sndGunShot[96]="none";};
float s_weaponGroundHeight=-1;
Config s_cfg,s_cfgGlobal;
struct Session{bool driveActive=true;UInt32 vehRefID=77;};Session s_playerSession;
struct PersistState{unsigned tier=1;} persist;
PersistState& Persist(UInt32,const Config&){return persist;}
bool UsesRotorcraftPresentation(const Config& cfg){return cfg.rotor;}
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
UInt32 SiblingFormID(TESObjectREFR*,UInt32 id){return id;}
UInt32 SharedVehicleForm(UInt32 id){return id;}
int _stricmp(const char* a,const char* b){return strcasecmp(a,b);}
int ammunition=0,removed=0,shots=0,failAfter=1000,plasmaSounds=0;bool lastTracked=false;
float lastDirection[3]={};ShipWeapons::LaunchOptions lastOptions;
UInt32 lastTarget=0,lastWeapon=0;
std::function<void()> onRemove;
unsigned s_cycleAPGeneration=0;
int RefItemCount(TESObjectREFR*,TESForm* item){return item?ammunition:0;}
void RefRemoveItem(TESObjectREFR*,TESForm*,int count){ammunition-=count;removed+=count;if(onRemove)onRemove();}
void Log(const char*,...){}
void PlayOneShotVol(const char*,float){}
void PlayAttachedVehicleSound(const char* path,float){if(std::strstr(path,"pistolplasma"))++plasmaSounds;}
void StartLoop3DAt(void*,const char*,float,const NiVector3&){}
struct SoundHandle{UInt32 soundKey=0xffffffff;};
struct MissileFlight{ShipWeapons::Shot shot;SoundHandle loop;};
MissileFlight s_missileFlights[ShipWeapons::kFlightCount];
struct {struct {SoundHandle sndGunFire;} audio;} bank;auto* s_cur=&bank;
bool s_gunLoopFed=true,s_barrelValid=true;float s_fireTimer=0,s_barrelDir[3]={0,1,0};
struct OSInputGlobals{unsigned char currButtonStates[8]={1};static OSInputGlobals* GetSingleton(){static OSInputGlobals input;return &input;}};
namespace MountInput {bool MouseHeld(unsigned button){return OSInputGlobals::GetSingleton()->currButtonStates[button]!=0;}}
namespace RideControls {using namespace Drivables::RideControls;bool Held(Action action){
 if(action==Action::Fire)return MountInput::MouseHeld(0);
 std::printf("unmapped action %u\n",unsigned(action));std::abort();}}
void StartLoopFile(SoundHandle*,const char*,float){}void SetLoopVolDb(SoundHandle,float){}
void StopLoopHandle(SoundHandle& h){h.soundKey=0xffffffff;}
void SoundPosition(SoundHandle*,float,float,float){}
void SoundVolume(SoundHandle*,float){}
const uintptr_t kAddr_SoundSetPosition=(uintptr_t)&SoundPosition,kAddr_SoundSetVolume=(uintptr_t)&SoundVolume;
constexpr uintptr_t kAddr_PlaceAtMe=0,kBackblastLow=1234;
constexpr int kFormType_TESObjectWEAP=1;
constexpr float kMissileDeniedGain=.398f;
float ListenerGain(float){return 1;}
namespace SoundPlayback { using ::StartLoop3DAt; using ::ListenerGain; }
float s_bounceVel=0,s_landCamKick=0,s_camShakeZ=0,s_camShakeX=0,s_fovPunch=0;
float s_missileTimer=0,s_mslCueTimer=0,s_missileRippleTimer=0,s_heading=0;
float s_gunAim[3]={0,1,0},s_missileRippleDir[3]={};
bool s_aiDriving=false,s_gunStowed=false,s_gunAimValid=true,s_landingGearKeyPrev=false;
unsigned s_mountPhase=0,s_missileRippleCount=0,s_missileRippleShot=0;
UInt32 s_vehRefID=77,s_missileRippleHull=0,s_missileRippleWeapon=0,s_missileRippleTarget=0;
VertibirdHardpoints::Payload s_missileRipplePayload=VertibirdHardpoints::kGuided;
int s_hudMslLamp=-1,s_hudPayload=-1,s_hudFlameMode=-1,s_hudFlameHeat=-1;
const char* s_mslCue=nullptr;
namespace ConfigMenu{bool open=false;bool IsOpen(){return open;}}
namespace TankFlamer{void Stop(){}}
namespace PlaneHUD{struct Telemetry{bool valid=false,grounded=false;};}
namespace Plane{PlaneHUD::Telemetry ReadHUD(UInt32){return {};}}
namespace NuclearRack{unsigned Capacity(const Config&){return 0;}unsigned Count(UInt32,const Config&){return 0;}
 bool Parked(const PlaneHUD::Telemetry&){return false;}bool Reload(TESObjectREFR*&,PlayerCharacter*&,const Config&){return false;}
 bool Take(UInt32,const Config&){return true;}void Refund(UInt32,const Config&){}}
float s_fixedWingTimer=0;NiVector3 s_fixedWingOrigin;
bool FixedWingAim(TESObjectREFR*,const Config&){return true;}
namespace RaceWeapons{bool blocked=false;bool Blocked(PlayerCharacter*){return blocked;}}
bool personal=false,console=false;
bool ConsoleIsOpen(){return console;}
bool DriveByArmed(PlayerCharacter*){return personal;}
NiVector3 MissilePodPosition(TESObjectREFR* vehicle){return vehicle->position;}
namespace MissileCamera{bool active=false;int launches=0;bool Active(){return active;}void Reset(const char*){active=false;}void OnLaunch(UInt32,ShipWeapons::Shot,float){++launches;}}
bool MissileCameraAllowed(){return true;}
namespace ThermalView{void NoteFire(float){}bool locked=false;bool LockAim(TESObjectREFR*,float* direction){direction[0]=1;direction[1]=direction[2]=0;return locked;}UInt32 LockTargetID(){return 99;}}
namespace ShipWeapons{bool targetLive=true;bool TargetPoint(UInt32,NiVector3& p){p={1000,1000,100};return targetLive;}bool Position(Shot,NiVector3& p){p={0,0,100};return true;}bool TakeImpactCue(UInt32){return false;}}
//the sight owns the launch state, the fixture releases straight down from under the hull
namespace BombSight{void Release(TESObjectREFR* v,NiVector3& o,float* d,float& s){o={v->position.x,v->position.y,v->position.z-30*v->scale};d[0]=d[1]=0;d[2]=-1;s=300;}void NoteRelease(UInt32){}}
ShipWeapons::Shot FireAimedVehicleWeapon(TESObjectREFR*,TESForm* weapon,const float* direction,bool valid,bool missile,UInt32 target,const ShipWeapons::LaunchOptions& options={}){
 if(!valid||shots>=failAfter)return {};lastTracked=missile;
 for(int i=0;i<3;++i)lastDirection[i]=direction[i];lastOptions=options;lastTarget=target;lastWeapon=weapon->refID;
 ++shots;return {UInt32(100+shots),UInt32(shots)};
}
'''
if 'DrivingCameraMotion::WeaponImpulse()' in source:
    camera = (ROOT / 'camera/DrivingCameraMotion.cpp').read_text()
    start = camera.index('void WeaponImpulse()')
    end = camera.index('\n\t}', start) + len('\n\t}')
    fixture += '\nusing UInt8 = unsigned char;\n' + (ROOT / 'camera/DrivingCameraMotion.h').read_text().replace('#pragma once', '').replace('#include "', '#include "camera/')
    fixture += '\nnamespace Drivables::DrivingCameraMotion { static State s_state;\n' + camera[start:end] + '\n}\n'
    fixture += 'namespace DrivingCameraMotion = Drivables::DrivingCameraMotion;\n'
    fixture += '#define s_landCamKick Drivables::DrivingCameraMotion::s_state.landingKick\n'
    fixture += '#define s_camShakeZ Drivables::DrivingCameraMotion::s_state.shakeZ\n'
    fixture += '#define s_camShakeX Drivables::DrivingCameraMotion::s_state.shakeX\n'

dashboard = (ROOT / 'drivables/DashboardRuntime.cpp').read_text()
fixture += 'namespace DashboardRuntime {\n' + function(dashboard, '\tvoid ResetWeapons()') + function(dashboard, '\tvoid MissileCue(') + '\n}\n'
for signature in ['\tstatic VertibirdHardpoints::Payload CurrentShipPayload(', '\tint PayloadStores(', '\tbool PayloadFitted(', '\tstatic UInt32 ShipPayloadWeapon(']:
    fixture += function(source, signature) + '\n'
if '\tnamespace MissileRideAccess' in source:
    from MissileFlightRuntimeFixture import append_owner
    fixture = append_owner(fixture, source)
    fixture += 'namespace MissileRideAccess = Drivables::MissileRideAccess;\n'
else:
    for signature in ['\tstatic bool FireShipMissile(', '\tstatic void StopMissileFlights()\n\t{', '\tstatic bool UpdateMissileFlights(']:
        fixture += function(source, signature) + '\n'
fixture += 'void UpdateMissileFlights(TESObjectREFR* veh,float dt){auto pc=PlayerCharacter::GetSingleton();UpdateMissileFlights(veh,pc,dt);}' + '\n'
fixture += 'bool Trigger(TESObjectREFR* veh){auto pc=PlayerCharacter::GetSingleton();bool mslPress=true;\n'
fixture += function(source, '\t\tif (mslPress &&') + '\nreturn true;\n}\n'
fixture += 'bool TriggerGun(TESObjectREFR* veh,float dt=1.f/60){auto pc=PlayerCharacter::GetSingleton();\n'
fixture += function(source, '\t\tif (!s_aiDriving && s_cfg.weaponLow && Persist') + '\nreturn true;\n}\n'
fixture += r'''
namespace SpawnTest {
struct Capture { Capture* previous=nullptr;ShipWeapons::Shot shot;UInt32 sourceID=77,weaponID=2,generation=0;float yaw=.3f,pitch=-.4f;bool claimed=false;ShipWeapons::LaunchOptions options;};
Capture* s_capture=nullptr;UInt32 s_generation=0,s_thread=1,currentThread=1;
UInt32 GetCurrentThreadId(){return currentThread;}
'''
fixture += function(ship, '\tvoid* BeginSpawn(') + '\n}\n'
fixture += r'''
unsigned checks=0;
void Check(bool pass,const char* text){if(!pass){std::printf("FAIL %s\n",text);std::exit(1);}++checks;}
int main(){
 TESObjectREFR bird;bird.refID=77;bird.position={10,20,3000};bird.scale=2;
 TESForm gatling,plasma,guided,rocket,nuke,ammo;gatling.refID=1;plasma.refID=VertibirdHardpoints::kPlasmaWeapon;guided.refID=2;rocket.refID=VertibirdHardpoints::kRocketWeapon;nuke.refID=VertibirdHardpoints::kNukeWeapon;ammo.refID=VertibirdHardpoints::kNukeAmmo;
 forms={{1,&gatling},{plasma.refID,&plasma},{77,&bird},{2,&guided},{rocket.refID,&rocket},{nuke.refID,&nuke},{ammo.refID,&ammo}};
 auto reset=[&](){StopMissileFlights();s_cfg={};s_cfgGlobal={};s_playerSession={};s_gunStowed=personal=console=ConfigMenu::open=RaceWeapons::blocked=false;s_mountPhase=0;s_missileTimer=0;shots=removed=plasmaSounds=MissileCamera::launches=0;s_fireTimer=0;failAfter=1000;ammunition=2;ThermalView::locked=false;ShipWeapons::targetLive=true;onRemove={};s_weaponGroundHeight=-1;};
 reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kRockets;ThermalView::locked=true;Trigger(&bird);
 for(int i=0;i<120;++i)UpdateMissileFlights(&bird,1.f/60);
 Check(shots==6&&lastWeapon==rocket.refID&&!lastTarget&&!s_missileRippleCount,"rocket pods fire exactly six unguided rounds despite an actor lock");
 Check(MissileCamera::launches==0&&s_missileTimer==4,"rocket salvo retains control and uses its own cooldown");
 Trigger(&bird);Check(shots==6,"cooldown cannot launch a second salvo");
 reset();s_cfg.vertibirdPayload=1;Trigger(&bird);s_cfg.vertibirdPayload=2;UpdateMissileFlights(&bird,1);
 Check(shots==1&&!s_missileRippleCount,"changing fittings cancels the old queued salvo");
 reset();s_cfg.vertibirdPayload=1;Trigger(&bird);bird.refID=88;UpdateMissileFlights(&bird,1);bird.refID=77;
 Check(shots==1&&!s_missileRippleCount,"another hull cannot inherit pending rockets");
 reset();s_cfg.vertibirdPayload=1;Trigger(&bird);s_gunStowed=true;UpdateMissileFlights(&bird,1);
 Check(shots==1&&!s_missileRippleCount,"stowing aborts a queued burst");
 reset();s_cfg.vertibirdPayload=1;Trigger(&bird);failAfter=1;UpdateMissileFlights(&bird,1);
 Check(shots==1&&!s_missileRippleCount,"a native launch failure cancels remaining rounds");
 reset();ThermalView::locked=true;Trigger(&bird);UpdateMissileFlights(&bird,.2f);
 Check(shots==2&&lastTarget==99&&MissileCamera::launches==2,"guided salvo preserves targeting and camera eligibility");
 reset();ThermalView::locked=true;Trigger(&bird);ShipWeapons::targetLive=false;UpdateMissileFlights(&bird,.2f);
 Check(shots==1&&!s_missileRippleCount,"a lost guided target cancels its second rocket");
 reset();s_cfg.vertibirdPayload=2;Trigger(&bird);
 Check(shots==1&&lastWeapon==nuke.refID&&!lastTarget&&lastDirection[2]==-1,"mini-nuke is a single downward ballistic release");
 Check(lastOptions.overrideOrigin&&lastOptions.origin.x==10&&lastOptions.origin.y==20&&lastOptions.origin.z==2940,
  "bomb spawn is below the current scaled hull without moving the aircraft");
 Check(ammunition==1&&removed==1&&s_missileTimer==12&&!s_missileRippleCount&&MissileCamera::launches==0,
  "one successful release consumes one mini-nuke and leaves no burst or camera");
 reset();s_cfg.vertibirdPayload=2;ammunition=0;Trigger(&bird);
 Check(!shots&&!removed&&std::strcmp(s_mslCue,"AMMO")==0,"empty mini-nuke inventory refuses clearly");
 reset();s_cfg.rotor=false;s_cfg.missileLow=0;s_cfg.nukeBay=1;Trigger(&bird);
 Check(shots==1&&lastWeapon==nuke.refID&&lastDirection[2]==-1&&removed==1&&s_missileTimer==12,
  "a fixed-wing bomb bay drops one mini-nuke without a missile hardpoint");
 reset();s_cfg.rotor=false;s_cfg.missileLow=0;s_cfg.nukeBay=1;ammunition=0;Trigger(&bird);
 Check(!shots&&!removed&&std::strcmp(s_mslCue,"AMMO")==0,"an empty bomb bay refuses clearly");
 reset();s_cfg.rotor=false;s_cfg.missileLow=0;Trigger(&bird);
 Check(!shots&&!removed,"an aircraft with neither hardpoint nor bay ignores q");
 reset();s_cfg.vertibirdPayload=2;s_weaponGroundHeight=20;Trigger(&bird);
 Check(!shots&&!removed&&std::strcmp(s_mslCue,"LOW")==0&&s_missileTimer==0,"a mini-nuke under the release height refuses without cost");
 reset();s_cfg.vertibirdPayload=2;s_weaponGroundHeight=36;Trigger(&bird);
 Check(shots==1&&removed==1,"a mini-nuke at the release height drops");
 reset();s_cfg.vertibirdPayload=1;s_weaponGroundHeight=5;Trigger(&bird);
 Check(shots==1,"rockets ignore the bomb release height");
 reset();s_cfg.vertibirdPayload=2;s_weaponGroundHeight=-1;Trigger(&bird);
 Check(shots==1,"an unmeasured height does not block a drop");
 reset();s_cfg.vertibirdPayload=2;failAfter=0;Trigger(&bird);
 Check(!shots&&!removed&&ammunition==2&&s_missileTimer==0,"failed native bomb creation does not consume ammo or cooldown");
 reset();s_cfg.vertibirdPayload=2;console=true;Trigger(&bird);
 Check(!shots&&!removed,"console input cannot drop a bomb");
 reset();s_cfg.vertibirdPayload=1;Trigger(&bird);StopMissileFlights();UpdateMissileFlights(&bird,1);
 Check(shots==1&&!s_missileRippleCount,"ride/world reset clears queued stores");
 reset();s_cfg.vertibirdPayload=1;Trigger(&bird);ConfigMenu::open=true;UpdateMissileFlights(&bird,1);
 Check(shots==1&&!s_missileRippleCount,"F10 cancels a pending burst before a fitting selection");
 reset();s_cfg.vertibirdPayload=2;ConfigMenu::open=true;Trigger(&bird);
 Check(!shots&&!removed,"F10 controls cannot release stores");
 reset();s_cfg.vertibirdPayload=2;onRemove=[](){s_playerSession.driveActive=false;};Check(!Trigger(&bird),"native ammo callback abort reaches the stage caller");
 Check(shots==1&&removed==1&&!s_missileRippleCount&&s_missileTimer==0,
  "world/ride loss during native ammo callbacks cannot repopulate the old firing session");
 for(unsigned mutation=0;mutation<2;++mutation){
  reset();s_cfg.vertibirdPayload=2;TESObjectREFR replacement;replacement.refID=77;
  onRemove=[&](){if(mutation==0)s_playerSession.vehRefID=88;else forms[77]=&replacement;};
  Check(!Trigger(&bird)&&s_missileTimer==0&&!s_missileRippleCount,"changed hull ID or recycled form identity aborts the weapon stage");
  forms[77]=&bird;
 }
 reset();s_cfg.vertibirdGun=1;TriggerGun(&bird);
 Check(shots==1&&lastWeapon==plasma.refID&&lastTracked&&!lastOptions.payload&&plasmaSounds==1&&s_fireTimer==.45f,
  "plasma selection fires its dedicated projectile with clearance tracking, its own sound and cadence");
 reset();TriggerGun(&bird);
 Check(shots==1&&lastWeapon==gatling.refID&&!lastTracked&&!plasmaSounds&&s_fireTimer==.12f,
  "default nose gun retains its existing weapon and firing cadence");
 reset();s_cfg.vertibirdGun=1;s_cfg.rotor=false;TriggerGun(&bird);
 Check(shots==1&&lastWeapon==gatling.refID&&!lastTracked,"other vehicle guns cannot inherit Vertibird fittings");
 reset();s_cfg.vertibirdGun=1;ConfigMenu::open=true;TriggerGun(&bird);
 Check(!shots&&!plasmaSounds,"clicking F10 cannot fire the plasma cannon");
 reset();s_cfgGlobal.vertibirdGun=1;s_cfgGlobal.vertibirdPayload=2;TriggerGun(&bird);bool normalGun=lastWeapon==gatling.refID;Trigger(&bird);
 Check(normalGun&&lastWeapon==guided.refID&&!removed,"weapon runtime reads mounted profile rather than legacy global fittings");
 reset();s_cfg.vertibirdGun=1;s_cfg.vertibirdPayload=2;RaceWeapons::blocked=true;TriggerGun(&bird);Trigger(&bird);
 Check(!shots&&!removed&&!plasmaSounds,"new fittings respect the shared race weapon gate");
 reset();
 using namespace SpawnTest;
 Capture capture;s_capture=&capture;TESObjectWEAP weapon;weapon.refID=2;
 float yaw=0,pitch=0,sy=1,sp=1,x=1,y=2,z=3;UInt32 node=999;
 auto token=BeginSpawn(&bird,&weapon,yaw,pitch,sy,sp,x,y,z,node);
 Check(token==&capture&&x==1&&y==2&&z==3&&node==999&&sy==0&&sp==0,"ordinary missile preserves native muzzle position and node arguments");
 capture={};capture.options.overrideOrigin=true;capture.options.origin={4,5,6};
 token=BeginSpawn(&bird,&weapon,yaw,pitch,sy,sp,x,y,z,node);
 Check(token==&capture&&x==4&&y==5&&z==6&&node==0,"bomb origin is supplied to the original factory before it creates 3D");
 x=42;token=BeginSpawn(&bird,&weapon,yaw,pitch,sy,sp,x,y,z,node);
 Check(!token&&x==42,"capture cannot override an unrelated second factory spawn");
 capture={};capture.options.overrideOrigin=true;currentThread=2;
 Check(!BeginSpawn(&bird,&weapon,yaw,pitch,sy,sp,x,y,z,node)&&x==42,"worker factory arguments remain unchanged");
 currentThread=1;++s_generation;
 Check(!BeginSpawn(&bird,&weapon,yaw,pitch,sy,sp,x,y,z,node),"world reset invalidates pending origin override");
 std::printf("HardpointRuntime: %u checks passed\n",checks);
}
'''
with tempfile.TemporaryDirectory(prefix='hardpoint-runtime-') as folder:
    cpp = Path(folder) / 'fixture.cpp'
    binary = Path(folder) / 'fixture'
    cpp.write_text(fixture)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I',str(ROOT),str(cpp),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
