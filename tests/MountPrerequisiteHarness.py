"""Replay mount requests against the production preparation and waiting code."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_body
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]
recovery = (root / 'drivables/VehicleRecovery.cpp').read_text()
main = (root / 'Drivables.cpp').read_text()
prepare = function(recovery, 'MountRightResult PrepareVehicleForMount(')
owned = 'namespace RideTransitionAccess' in main
entry = (root / 'drivables/RideEntry.cpp').read_text() if owned else main
update = (legacy_transition_body(function(entry, 'void PollReadiness(State& state)')).replace(
    'void PollReadiness(State& state)', 'static void UpdateMountRightRequest()').replace(
    'PollIdleRequest(state);', 'PollIdleRequest();') if owned
    else function(main, 'static void UpdateMountRightRequest('))
constants = recovery[recovery.index('\tconstexpr float kMountRightMaxSpeed'):recovery.index('\n\tMountRightResult RightVehicleForMount(')]
begin = legacy_transition_body(function(entry, 'void Begin(State& state,')) if owned else function(main, 'static void BeginMount(TESObjectREFR* veh, bool atDoor, bool prepared)')
accept = (legacy_transition_body(function(entry, 'bool Requested(')).replace('vehicleID', 'vehRefID') if owned
          else function(main, 'static bool MountPlayer(UInt32 vehRefID, bool atDoor)'))
accept = accept[accept.index('return (s_mountPhase'):accept.rindex('}') ]
queue = begin[begin.index('if (!prepared && mountConfig'):begin.index('\n\t\ts_mountRightRequest = MountRightRequest();')]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <initializer_list>
#include "dynamics/HavokBody.h"
using UInt32=unsigned;using UInt8=unsigned char;
constexpr int kFormType_TESObjectREFR=58;
constexpr float kHavokPerGameVel=.0699219f;
struct Matrix {float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};};
struct Vec {float x=0,y=0,z=0;};
struct hkpRigidBody {void* pWorld=(void*)1;struct {struct {struct {Matrix rotation;} transform;} motionState;Vec linVelocity,angVelocity;} motion;} body;
struct NiAVObject {Matrix rotation;Matrix& WorldRotate(){return rotation;}} node;
using NiNode=NiAVObject;
struct TESForm {unsigned refID=7,typeID=kFormType_TESObjectREFR;};
struct TESObjectREFR:TESForm {void* parentCell=(void*)1;bool deleted=false,disabled=false;Vec rotation;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}NiNode* GetRefNiNode(){return &node;}} vehicle;
struct PlayerCharacter:TESObjectREFR {bool dead=false,knocked=false;bool GetDead(){return dead;}bool GetHasKnockedState(){return knocked;}
 static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct InterfaceManager {unsigned currentMode=1,pipBoyMode=0;static InterfaceManager* GetSingleton();} ui;
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
bool console=false,menu=false,otherDriver=false,exists=true,bodyLive=true,crosshair=true,publish=true,fail=false,resetInSetter=false;
bool ConsoleIsOpen(){return console;}namespace ConfigMenu {bool IsOpen(){return menu;}}
bool AnySessionDriving(unsigned){return otherDriver;}
TESForm* LookupForm(unsigned id){return exists && id==7?&vehicle:nullptr;}
TESObjectREFR* GetCrosshairRef(){return crosshair?&vehicle:nullptr;}
struct Config {bool rights=true;} config;
Config* ProfileForVehicle(TESObjectREFR*){return &config;}
bool RightsOnEntry(const Config& c){return c.rights;}
namespace OneBody {bool IsHull(unsigned id){return id==7;}}
unsigned char wrapper;
UInt8* HkResolveBody(TESObjectREFR*,UInt8** w,NiAVObject** r){*w=&wrapper;*r=&node;return bodyLive?(UInt8*)&body:nullptr;}
struct VehicleSessionState {Config cfg;unsigned vehRefID=7,hkProxyID=7;float heading=0;bool passiveMotion=true,driving=false;
 unsigned departingRiderID=20;};
VehicleSessionState coast,playerBank,*s_cur=&playerBank;
struct BankScope {VehicleSessionState* prev;BankScope(VehicleSessionState* b):prev(s_cur){s_cur=b;}~BankScope(){s_cur=prev;}};
bool coasting=true;
VehicleSessionState* UnoccupiedCoastBank(unsigned){return coasting?&coast:nullptr;}
enum MountRightResult {kMountRightFailed,kMountRightUnchanged,kMountRightApplied,
 kMountRightWaiting,kMountRightSceneWaiting};
struct MountRightRequest {UInt32 refID=0;bool atDoor=false,waiting=false,righted=false;
 UInt8 sceneFrames=0;} s_mountRightRequest;
struct { UInt32 refID=0; } idleRequest;
void PollIdleRequest(){}
bool s_driving=false;unsigned s_mountPhase=0,s_mountVehID=0;
unsigned entries=0,rightings=0,refusals=0;
MountRightResult RightVehicleForMount(TESObjectREFR*,bool unoccupied,float* standUp){
 assert(unoccupied && !s_cur->driving && s_cur->vehRefID==7 && s_cur->hkProxyID==7 && standUp);++rightings;
 *standUp=1;
 if(resetInSetter)s_mountRightRequest={};
 if(fail)return kMountRightFailed;
 body.motion.motionState.transform.rotation=Matrix();
 body.motion.linVelocity=body.motion.angVelocity=Vec();
 if(publish)node.rotation=Matrix();
 return kMountRightApplied;
}
void Log(const char*,...){}
void CornerMessage(const char*){++refusals;}
void BeginMount(TESObjectREFR*,bool,bool prepared){
 assert(prepared && body.motion.motionState.transform.rotation.cr[2][2]>=.9f && node.rotation.cr[2][2]>=.9f);
 assert(s_cur==&playerBank && !s_driving && !s_mountPhase);++entries;
}
void Reset(){
 body={};node={};coast={};playerBank={};vehicle={};player={};ui={};config={};s_cur=&playerBank;
 coasting=exists=bodyLive=crosshair=publish=true;fail=console=menu=otherDriver=resetInSetter=false;
 s_mountRightRequest={7,false,false};entries=rightings=refusals=s_mountPhase=0;s_driving=false;
 body.motion.motionState.transform.rotation.cr[2][2]=node.rotation.cr[2][2]=.055f;
 body.motion.linVelocity.x=.32f*(kHavokPerGameVel*70);body.motion.angVelocity.x=.89f;
}
'''
checks = r'''
int main(){
 for(unsigned hz:{30u,60u,144u}){
  Reset();for(unsigned frame=0;frame<hz;++frame)UpdateMountRightRequest();
  assert(s_mountRightRequest.waiting && entries==0 && rightings==0 && !s_driving && !s_mountPhase);
  assert(coasting && coast.departingRiderID==20);
  body.motion.angVelocity.x=.1f;UpdateMountRightRequest();
  assert(entries==1 && rightings==1 && !s_mountRightRequest.refID && coasting);
  UpdateMountRightRequest();assert(entries==1);
 }
 Reset();coasting=false;body.motion.linVelocity=body.motion.angVelocity=Vec();UpdateMountRightRequest();
 assert(entries==1 && rightings==1 && s_cur==&playerBank);
 Reset();body.motion.motionState.transform.rotation=Matrix();node.rotation=Matrix();UpdateMountRightRequest();
 assert(entries==1 && rightings==0);
 Reset();body.motion.motionState.transform.rotation=Matrix();UpdateMountRightRequest();
 assert(entries==0 && s_mountRightRequest.waiting && rightings==0);
 node.rotation=Matrix();UpdateMountRightRequest();assert(entries==1);
 Reset();body.motion.angVelocity.x=.1f;publish=false;UpdateMountRightRequest();
 assert(entries==0 && refusals==0 && s_mountRightRequest.refID==7 && s_mountRightRequest.waiting
  && s_mountRightRequest.righted && rightings==1);
 crosshair=false;
 UpdateMountRightRequest();assert(entries==0 && refusals==0 && rightings==1);
 node.rotation=Matrix();UpdateMountRightRequest();
 assert(entries==1 && refusals==0 && rightings==1 && !s_mountRightRequest.refID);
 Reset();body.motion.angVelocity.x=.1f;publish=false;UpdateMountRightRequest();
 crosshair=false;for(unsigned frame=0;frame<61;++frame)UpdateMountRightRequest();
 assert(!s_mountRightRequest.refID && entries==0 && refusals==0);
 Reset();body.motion.angVelocity.x=.1f;fail=true;UpdateMountRightRequest();assert(entries==0 && refusals==1);
 Reset();body.motion.angVelocity.x=NAN;UpdateMountRightRequest();assert(entries==0 && refusals==1);
 Reset();bodyLive=false;UpdateMountRightRequest();assert(entries==0 && refusals==1);
 Reset();UpdateMountRightRequest();crosshair=false;UpdateMountRightRequest();assert(!s_mountRightRequest.refID && entries==0);
 Reset();otherDriver=true;UpdateMountRightRequest();assert(!s_mountRightRequest.refID && entries==0);
 Reset();player.knocked=true;UpdateMountRightRequest();assert(!s_mountRightRequest.refID && entries==0);
 Reset();exists=false;UpdateMountRightRequest();assert(!s_mountRightRequest.refID && entries==0);
 Reset();menu=true;body.motion.angVelocity.x=.1f;UpdateMountRightRequest();assert(rightings==0 && entries==0);
 menu=false;UpdateMountRightRequest();assert(entries==1);
 Reset();body.motion.angVelocity.x=.1f;resetInSetter=true;UpdateMountRightRequest();assert(entries==0);
 Reset();s_mountRightRequest={};Request(&vehicle,false,false);assert(s_mountRightRequest.refID==7 && entries==0);
 Reset();s_mountRightRequest={};config.rights=false;Request(&vehicle,false,false);assert(!s_mountRightRequest.refID);
 assert(!Accepted(8));s_mountRightRequest.refID=7;assert(Accepted(7));
 s_mountRightRequest={};s_mountPhase=1;s_mountVehID=7;assert(Accepted(7));
 puts("PASS mount prerequisite: logged rotation refusal, wait, native/visible readiness, parked/coast ownership, cancellation and no premature entry");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / 'mount.cpp'
    path.write_text(fixture + constants + prepare + update + '\nvoid Request(TESObjectREFR* veh,bool atDoor,bool prepared){Config* mountConfig=&config;\n' + queue + '\n}\nbool Accepted(UInt32 vehRefID){' + accept + '\n}\n' + checks)
    for flags, name in [(['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')]:
        binary = Path(temp) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(path), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
