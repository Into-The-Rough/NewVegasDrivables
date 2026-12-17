"""Exercise production ride POV handoffs and delivery placement without the game."""
from pathlib import Path
import json
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def block(source, marker):
    start = source.index(marker)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


camera = (ROOT / "drivables/DriveCamera.cpp").read_text()
core = (ROOT / "Drivables.cpp").read_text()
camera_source = r'''
#include <cassert>
#include <cstdint>
#include "camera/VehicleCameraState.h"
using UInt8 = unsigned char;
using UInt32 = unsigned;
struct Vec { float x=0,y=0,z=0; };
struct PlayerCharacter {
    bool byte64C=false;
    bool worldHidden=true, firstPersonHidden=false;
    Vec rotation;
    unsigned calls=0;
    void ToggleFirstPerson(bool first) {
        byte64C=!first; ++calls;
        if (!first) { worldHidden=false; firstPersonHidden=true; }
    }
    static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
void RequestThirdPerson(PlayerCharacter* pc){pc->ToggleFirstPerson(false);}
namespace Drivables {using ::RequestThirdPerson;}
bool s_was3rd=false, s_forced3rd=false, s_aiDriving=false;
unsigned s_povRestoreFrames=0;
bool s_savedPlayerRotationValid=false;
Vec s_savedPlayerRotation;
unsigned s_missileProbeFrame=0;
bool s_missileProbeValid=false;
float s_cameraTraceRemaining=0;
int s_cameraTraceReason=0, kCameraTraceDismount=1;
struct { bool controlsHeld=false; } s_cameraTransition;
struct { bool camExitKeepsLook=false,livingMount=false; } s_cfg;
struct { unsigned vehRefID=42; } s_playerSession;
struct { bool rememberVehiclePOV=false; } s_cfgGlobal;
namespace RideViews {
    int saved=-1;
    bool EntryThirdPerson(bool fallback) { return saved<0 ? fallback : saved!=0; }
    void RememberPov(bool third) { saved=third; }
    void Flush() {}
}
float distanceA=0, distanceB=0;
namespace RiderFirstPerson { void Reset() {} }
namespace SightView { unsigned resets=0; void Reset() { ++resets; } }
namespace DrivingCameraClearance { unsigned lastHorse=0; void HorseExit(unsigned id){lastHorse=id;} void Reset() {} }
namespace DrivingCameraHandoff { void Reset() {} void FinishRide(unsigned,unsigned) {} }
unsigned DrivablesFrame(){return 1;}
namespace HorseLook { int state=0; }
namespace MissileCamera { void Reset(const char*) {} }
namespace CameraLookDiagnostics { void End() {} }
namespace DrivingFov { void BeginRide(PlayerCharacter*) {} void EndRide(PlayerCharacter*) {} }
namespace DrivingCameraMotion { void EndFollow() {} }
void AppendTransitionState(const char*, PlayerCharacter*, void*) {}
void FlushCameraTrace(const char*) {}
void RestoreCameraPin() {}
void SetAngleZ(PlayerCharacter* pc, float x, float y, float z) { pc->rotation={x,y,z}; }
void SetPlayerTransitionCulled(PlayerCharacter* pc, bool culled) {
    auto visibility=VehicleCamera::PlayerVisibilityFor(culled, pc->byte64C);
    pc->worldHidden=visibility.worldHidden;
    pc->firstPersonHidden=visibility.firstPersonHidden;
}
#define Log(...) ((void)0)
void BeginRideCamera(PlayerCharacter* pc, bool preservePov = false);
'''
camera_source += block(camera, "\tvoid BeginRideCamera(") + "\n"
camera_source += block(camera, "\tvoid RestoreCameraState(") + "\n"
pump = block(core, "\t\t\tif (s_povRestoreFrames) {")
pump = pump.replace("*(float*)0x11E0768", "distanceA")
pump = pump.replace("*(float*)0x11E07DC", "distanceB")
camera_source += "void PumpRestore() {\n" + pump + "\n}\n"
camera_source += r'''
void Reset(bool third) {
    player={}; player.byte64C=third;
    player.worldHidden=!third; player.firstPersonHidden=third;
    s_cameraTransition.controlsHeld=false;
    s_povRestoreFrames=0; s_forced3rd=false; s_was3rd=false;
}
int main() {
    for (bool original : {false,true}) for (bool riding : {false,true}) {
        Reset(original);
        BeginRideCamera(&player);
        assert(player.byte64C && s_was3rd==original && s_forced3rd);
        player.byte64C=riding;
        RestoreCameraState(&player, VehicleCamera::kNormalExit);
        if (original) assert(player.byte64C && !s_povRestoreFrames);
        else {
            assert(s_povRestoreFrames==7);
            for (unsigned i=0; i<7; ++i) PumpRestore();
            assert(!player.byte64C && !s_povRestoreFrames);
        }
        assert(!s_forced3rd);
    }
    assert(SightView::resets==4);
    for (bool initial : {false,true}) for (bool last : {false,true}) {
        Reset(initial);s_cfg.livingMount=true;s_savedPlayerRotationValid=true;
        BeginRideCamera(&player,true);player.byte64C=last;player.rotation={.4f,0,2.7f};
        RestoreCameraState(&player,VehicleCamera::kNormalExit);
        assert(player.rotation.x==.4f && player.rotation.z==2.7f && player.byte64C==last);
        assert(player.calls==0 && !s_povRestoreFrames && DrivingCameraClearance::lastHorse==(last?42u:0u));
    }
    s_cfg.livingMount=false;
    for (bool held : {false,true}) {
        Reset(false);
        BeginRideCamera(&player);
        s_cameraTransition.controlsHeld=held;
        SetPlayerTransitionCulled(&player, held);
        RestoreCameraState(&player, VehicleCamera::kNormalExit);
        distanceA=distanceB=80;
        for (unsigned i=0; i<6; ++i) PumpRestore();
        assert(player.byte64C && player.firstPersonHidden);
        PumpRestore();
        assert(!player.byte64C && !s_povRestoreFrames);
        assert(distanceA==0 && distanceB==0);
        //0x951a10 skips the handover if only the first-person node is visible
        assert(player.firstPersonHidden && player.worldHidden==held);
    }
    Reset(false);
    BeginRideCamera(&player);
    RestoreCameraState(&player, VehicleCamera::kNormalExit);
    PumpRestore();
    BeginRideCamera(&player);
    assert(player.byte64C && !s_was3rd && !s_povRestoreFrames);
    RestoreCameraState(&player, VehicleCamera::kNormalExit);
    for (unsigned i=0; i<7; ++i) PumpRestore();
    assert(!player.byte64C);
    for (bool savedOriginal : {false,true}) {
        Reset(true);
        BeginRideCamera(&player);
        s_was3rd=savedOriginal;
        player.byte64C=!savedOriginal;
        RestoreCameraState(&player, VehicleCamera::kNormalExit);
        for (unsigned i=0; i<7; ++i) PumpRestore();
        assert(player.byte64C==savedOriginal);
    }
    for (auto reason : {VehicleCamera::kWorldReset, VehicleCamera::kDeath}) {
        Reset(false);
        BeginRideCamera(&player);
        unsigned before=player.calls;
        RestoreCameraState(&player, reason);
        assert(player.calls==before && !s_povRestoreFrames && !s_forced3rd);
    }
    Reset(false);
    BeginRideCamera(nullptr);
    assert(!s_forced3rd && !player.calls);
    s_cfgGlobal.rememberVehiclePOV=true;
    for (bool foot : {false,true}) for (bool last : {false,true}) {
        Reset(foot);
        RideViews::saved=-1;
        BeginRideCamera(&player);
        assert(player.byte64C==foot && player.calls==0);
        player.byte64C=last;
        RestoreCameraState(&player, VehicleCamera::kNormalExit);
        assert(RideViews::saved==last);
        for (unsigned i=0; i<7; ++i) PumpRestore();
        assert(player.byte64C==foot);
        Reset(!last);
        BeginRideCamera(&player);
        assert(player.byte64C==last);
        player.byte64C=!last;
        RestoreCameraState(&player, VehicleCamera::kWorldReset);
        assert(RideViews::saved==last);
        RestoreCameraState(&player, VehicleCamera::kDeath);
        assert(RideViews::saved==last);
    }
    Reset(false);
    RideViews::saved=true;
    BeginRideCamera(&player);
    RestoreCameraState(&player, VehicleCamera::kNormalExit);
    assert(s_povRestoreFrames);
    BeginRideCamera(&player);
    assert(player.byte64C && !s_was3rd && !s_povRestoreFrames);
    Reset(true);
    RideViews::saved=false;
    BeginRideCamera(&player,true);
    assert(!player.byte64C && !s_forced3rd);
    s_cfgGlobal.rememberVehiclePOV=false;
    //horse preservePov keeps the latest explicit perspective through ride and exit
    for (bool original : {false, true}) for (bool riding : {false, true}) {
        Reset(original);
        BeginRideCamera(&player, true);
        assert(player.byte64C == original && !s_forced3rd && !player.calls);
        player.byte64C = riding;
        RestoreCameraState(&player, VehicleCamera::kNormalExit);
        assert(!s_povRestoreFrames && player.byte64C == riding && !player.calls);
    }
}
'''
camera_source = "#include <initializer_list>\n" + camera_source


def records(node):
    if isinstance(node, dict):
        if node.get("editor_id") == "DrvVertibird":
            yield node
        for value in node.values():
            yield from records(value)
    elif isinstance(node, list):
        for value in node:
            yield from records(value)


record, = records(json.loads((ROOT / "tools/esp_manifest.json").read_text()))
obnd, = [sub["hex"] for sub in record["subrecords"] if sub["type"] == "OBND"]
bounds = struct.unpack("<6h", bytes.fromhex(obnd))
delivery_source = r'''
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include "drivables/Config.h"
#include "dynamics/VertibirdGear.h"
#include "dynamics/FlightShellTypes.h"
using SInt16 = short;
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default;
    NiVector3(float a,float b,float c):x(a),y(b),z(c) {} };
struct TESForm { unsigned refID=1; bool IsBoundObject() { return true; } bool GetIsReference() { return true; } };
struct TESBoundObject : TESForm { SInt16 bounds[6]; } base;
struct TESObjectREFR : TESForm {
    TESObjectREFR() { refID=123; }
    TESForm* baseForm=nullptr;
    bool deleted=false;
    bool IsDeleted() { return deleted; }
    void* parentCell=this; NiVector3 position,rotation;
} vehicle;
struct PlayerCharacter : TESObjectREFR { static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
float floorZ=100, waterZ=0;
bool floorValid=true;
unsigned spawnCalls=0, relocateCalls=0;
namespace Drivables {
Config config;
namespace ArenaVehicleAccess { const char* Refusal(UInt32) { return nullptr; } }
namespace RaceRewards { bool IsFormula(UInt32) { return false; } }
namespace Thunderdome { bool InArena() { return false; } }
namespace ConfigMenu { bool GetGlobalConfig(Config& out) { out.spawnDebug=1; out.worldVehicleSpawning=1; return true; } }
Config* ProfileForForm(UInt32) { return &config; }
UInt32 SpawnedActorWorld() { return 1; }
bool SafeDeleteSpawnedRef(TESObjectREFR* ref) { ref->deleted=true; return true; }
unsigned GetPlayerVehicle() { return 0; }
TESForm* LookupForm(unsigned id) { return id==1 ? static_cast<TESForm*>(&base) : &vehicle; }
bool RecoveryFloorAt(PlayerCharacter*,float,float,float,float* out) { *out=floorZ; return floorValid; }
bool FindClearGround(PlayerCharacter*,const Config&,UInt32,NiVector3 point,float,float,float,
                     NiVector3,float,NiVector3* out,float* floor,float*,float*,float* plane,float,UInt32,float) {
    if(plane)*plane=floorZ;
    *out=point; *floor=floorZ; return floorValid;
}
namespace FlightQuery { bool ReadShapeAabb(TESObjectREFR*,FlightShell::Vec3&,FlightShell::Vec3&){return false;} }
namespace VehicleDelivery {
 float RestZ(TESForm*,const Config&,float,TESObjectREFR* =nullptr);
 bool ClearGround(PlayerCharacter*,TESForm*,const Config&,NiVector3&,float,float,float,float*,float*,float*,float=0,bool=false,float=0);
}
namespace CrashMarker { enum { kDelivery }; void Place(unsigned,int) {} }
namespace SceneQueries {
bool ProbeWaterHeight(NiVector3,void*,float& out) { out=waterZ; return waterZ>floorZ; }
}
unsigned SpawnVehicle(unsigned,PlayerCharacter*) { ++spawnCalls; return vehicle.refID; }
void MoveToRefRaw(TESObjectREFR* ref,TESObjectREFR* at,float x,float y,float z) {
    ref->position={at->position.x+x,at->position.y+y,at->position.z+z};
}
void SetAngleZ(TESObjectREFR*,float,float,float) {}
namespace OneBody {
UInt32 WalkerProbeFilter() { return 37; }
bool IsHull(unsigned) { return true; }
bool Relocate(TESObjectREFR* ref,NiVector3 point,float,float,float) {
    ++relocateCalls; assert(point.z==ref->position.z); return true;
}
bool SettleWhenConfigured(unsigned) { return true; }
}
bool RefuelVehicle(unsigned) { return true; }
bool RepairVehicle(unsigned) { return true; }
namespace DeliveryCue {
const char* Select(const Config&) { return "cue"; }
void Play(const char*,unsigned,NiVector3 at) { assert(at.z==vehicle.position.z); }
}
}
#define Log(...) ((void)0)
'''
delivery_source += "\n".join(line for line in (ROOT / "drivables/VehicleDelivery.cpp").read_text().splitlines()
                             if not line.startswith("#include"))
delivery_source += "\nint main() { base = {{}, {" + ",".join(map(str, bounds)) + "}};\n"
delivery_source += r'''
    using namespace Drivables;
    vehicle.baseForm=&base;
    config.hoverBike=config.hoverRigidFlight=config.rotorcraftPresentation=1;
    for (float ground : {-800.0f, 0.0f, 100.0f, 7500.0f}) {
        floorZ=ground; waterZ=ground-10;
        player.position={300,400,ground+80};
        assert(VehicleDelivery::Deliver(1,nullptr)==123);
        assert(vehicle.position.z==ground+32.0f);
        VertibirdGear::Input support;
        support.support=true; support.gap=vehicle.position.z-ground;
        assert(VertibirdGear::InitialDown(support));
        assert(support.gap<60.0f);
    }
    floorZ=100; waterZ=0;
    config={};
    assert(VehicleDelivery::Deliver(1,nullptr)==123);
    assert(vehicle.position.z==347.0f);
    config.boat=1; waterZ=150;
    assert(VehicleDelivery::Deliver(1,nullptr)==123);
    assert(vehicle.position.z==154.0f);
    unsigned before=spawnCalls;
    config.boat=0;
    const char* failure=nullptr;
    assert(!VehicleDelivery::Deliver(1,&failure) && failure && spawnCalls==before);
    floorValid=false;
    assert(!VehicleDelivery::Deliver(1,&failure) && spawnCalls==before);
    assert(relocateCalls==spawnCalls);
}
'''

with tempfile.TemporaryDirectory(prefix="drivables-camera-delivery-") as directory:
    work = Path(directory)
    for name, source in (("camera", camera_source), ("delivery", delivery_source)):
        path = work / (name + ".cpp")
        path.write_text(source)
        for mode, flags in (("release", ["-O2"]),
                            ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"])):
            output = work / (name + "-" + mode)
            subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(path), "-o", str(output)], check=True)
            subprocess.run([str(output)], check=True)
            print(f"PASS production {name}: {mode}")
