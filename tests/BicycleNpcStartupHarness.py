"""Exercise production driver startup against the native queued-idle contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/RiderAnim.cpp").read_text()
axis = source.index("\tstatic void SetSeatedRiderAxis()")
axis = source[axis:source.index("\n\t}\n", axis) + 4]
start = source.index("\tvoid StartSeatedRider(")
brace = source.index("{", start)
depth = 1
for end in range(brace + 1, len(source)):
    depth += (source[end] == "{") - (source[end] == "}")
    if not depth:
        production = axis + source[start:end + 1]
        break

fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#define __thiscall
using UInt32 = uint32_t;
struct Vec {float x=0,y=0,z=0;};
struct NiMatrix33 {float data[9];};
struct TESForm {UInt32 refID=0,typeID=0;};
struct TESIdleForm:TESForm {};
struct TESObjectREFR:TESForm {TESForm* baseForm=nullptr;};
struct AnimData {
 TESIdleForm* queuedIdleAnim=nullptr;unsigned requests=0;
 void PlayIdle(TESIdleForm* form){queuedIdleAnim=form;++requests;}
};
struct Process {
 AnimData* data=nullptr;bool wants=false,out=false;
 bool GetWantsWeaponOut(){return wants;}bool IsWeaponOut(){return out;}
 AnimData* GetAnimData(){return data;}
};
struct Actor:TESObjectREFR {Process* baseProcess=nullptr;};
struct PlayerCharacter:Actor {static PlayerCharacter* GetSingleton();};
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
bool IsPlayerRider(Actor* actor){return actor==&player;}
struct Config {bool livingMount=false,bicycle=false,riderViewModel=false,boat=false,fixedWing=false;UInt32 driverIdleLow=0;}s_cfg;
struct DriverIdle {
 bool Ready(AnimData* data, Actor*){return data && !data->queuedIdleAnim;}
 void Submit(AnimData* data,TESIdleForm* form){assert(!data->queuedIdleAnim);data->PlayIdle(form);}
};
struct Session {DriverIdle driverIdle;UInt32 rootMotionDriverRefID=0;struct {bool enteringCar=false;}transition;}session,*s_cur=&session;
namespace SeatNodeEpoch {unsigned epochs=0;void Begin(){++epochs;}}
void ClearDriverExitBlend(Actor*){}void ResetHopperSeatPose(){}void CaptureSeatedRiderRest(Actor*){}
UInt32 rootMotionDriver=0;void AddAiRootMotionDriver(UInt32 id){rootMotionDriver=id;}
bool seatAvailable=true,standing=false,carProfile=false,carStarted=false;
bool ResolveDriverBodySeat(TESObjectREFR*,Vec& seat){seat={0,-26,-8};return seatAvailable;}
bool StandingDriverBody(){return standing;}
namespace OneBody {bool IsHull(UInt32){return false;}UInt32 ProfileFormForHull(UInt32){return 0;}}
UInt32 BuiltinVehicleLow(UInt32 id){return id;}
constexpr UInt32 kFormID_ChairDynamicIdle=0x3BCB,kFormType_TESIdleForm=1;
constexpr UInt32 kFormID_GolfCartBaseLow=1,kFormID_TruckFlatbedBaseLow=3,
 kFormID_TruckArmyBaseLow=4,kFormID_TruckFireBaseLow=5;
TESIdleForm chair;
TESForm* LookupForm(UInt32 id){return id==chair.refID?&chair:nullptr;}
bool SupportsCarInteractionPack(UInt32){return carProfile;}
bool HasExposedRider(const Config& cfg){return cfg.bicycle||cfg.livingMount;}
namespace CarAnim {struct Rider {};
 bool BeginProfile(Rider&,Actor*,TESIdleForm*,UInt32,const Config&,bool){return carStarted;}}
CarAnim::Rider s_carAnim;
namespace RideContinuation {struct Token {};Token Capture(Actor*){return {};}bool Current(Token){return true;}}
unsigned holsters=0;
void HolsterSeatedRiderWeapon(Actor* actor,bool){++holsters;if(actor&&actor->baseProcess){actor->baseProcess->wants=false;actor->baseProcess->out=false;}}
void Log(const char*,...){}
void MakeZRotation(NiMatrix33*,float){}
const auto kAddr_MakeZRotation=reinterpret_cast<uintptr_t>(&MakeZRotation);
bool s_seatedRiderActive=false,s_seatedRiderIdleActive=false,s_seatedRiderIdleEverActive=false,
 s_seatedRiderWorldValid=false,s_seatedRiderVehicleFrameMissingLogged=false,
 s_seatedRiderVisualActive=false,s_seatedRiderVisualMissingLogged=false,s_seatedRiderRootRefValid=false,
 s_seatedRiderWeaponStateSaved=false,s_seatedRiderSavedWantsWeaponOut=false,s_seatedRiderSavedWeaponOut=false;
UInt32 s_seatedRiderBaseLow=0,s_seatedRiderIdleFormID=0,s_seatedRiderIdleRequests=0,s_seatedRiderVehicleRefID=0;
float s_seatedRiderIdleRetry=0,s_steerIdleDwell=0;int s_steerIdleSide=0;
Vec s_seatedRiderSeatLocal,s_seatedRiderWorld;
NiMatrix33 s_seatedRiderRotation,s_seatedRiderAxisCorrection;
void* s_seatedRiderVehicleSceneRoot=nullptr;void* s_seatedRiderVehicleFrame=nullptr;
void* s_seatedRiderSceneRoot=nullptr;void* s_seatedRiderVisualPivot=nullptr;
PRODUCTION
int main(){
 chair.refID=kFormID_ChairDynamicIdle;chair.typeID=kFormType_TESIdleForm;
 TESForm base;base.refID=0xAE6;TESObjectREFR vehicle;vehicle.refID=0xFF002220;vehicle.baseForm=&base;
 AnimData data;Process process;process.data=&data;Actor npc;npc.refID=0xFF002221;npc.baseProcess=&process;
 for(bool procedural:{false,true}){
  s_cfg={};s_cfg.bicycle=true;s_cfg.riderViewModel=procedural;data={};
  process.wants=true;process.out=true;rootMotionDriver=0;
  unsigned before=holsters;StartSeatedRider(&npc,&vehicle,false);
  assert(s_seatedRiderActive && rootMotionDriver==npc.refID && session.rootMotionDriverRefID==npc.refID);
  assert(holsters==before+1 && s_seatedRiderSavedWantsWeaponOut && s_seatedRiderSavedWeaponOut);
  assert(!process.wants && !process.out);
  if(procedural){assert(data.requests==0 && !data.queuedIdleAnim && !s_seatedRiderIdleFormID);}
  else {assert(data.requests==1 && data.queuedIdleAnim==&chair && s_seatedRiderIdleFormID==chair.refID);}
 }
 //a real foreign idle survives procedural startup
 TESIdleForm foreign;data={};data.queuedIdleAnim=&foreign;
 StartSeatedRider(&npc,&vehicle,false);assert(data.requests==0 && data.queuedIdleAnim==&foreign);
 s_cfg={};StartSeatedRider(&npc,&vehicle,false);assert(!data.requests&&data.queuedIdleAnim==&foreign);
 data={};StartSeatedRider(&npc,&vehicle,false);
 assert(data.requests==1 && data.queuedIdleAnim==&chair);
 s_cfg.livingMount=true;data={};StartSeatedRider(&npc,&vehicle,false);
 assert(data.requests==0 && !s_seatedRiderIdleFormID);
 s_cfg={};standing=true;data={};StartSeatedRider(&npc,&vehicle,false);
 assert(data.requests==0 && !s_seatedRiderIdleFormID);
 standing=false;carProfile=carStarted=true;data={};StartSeatedRider(&npc,&vehicle,true);
 assert(data.requests==0 && s_seatedRiderIdleFormID==chair.refID);
 puts("PASS production NPC startup: procedural bicycles retain seat/holster/root ownership without a chair request; foreign idles, ordinary seats, horses and car packs preserved");
}
'''

with TemporaryDirectory(prefix="bicycle-npc-startup-") as directory:
    cpp = Path(directory) / "test.cpp"
    exe = Path(directory) / "test"
    cpp.write_text("#include <initializer_list>\n" + fixture.replace("PRODUCTION", production))
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                    "-fno-omit-frame-pointer", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
