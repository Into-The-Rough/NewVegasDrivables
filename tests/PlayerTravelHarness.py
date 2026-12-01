"""Run the production menu/travel gate across successive streaming frames."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import DrivingPauseFixture

root = Path(__file__).resolve().parents[1]
source = Path(sys.argv[1]).read_text() if len(sys.argv) > 1 else (root / "Drivables.cpp").read_text()
marker = "\tstatic bool PrepareDrivingFrame(" if "static bool PrepareDrivingFrame(" in source else "\tstatic void UpdateDriving(float dt)"
start = source.index(marker)
end = source.index("\t\tif (s_recoveryCooldown > 0)", start)
function = source[start:end].replace("static bool PrepareDrivingFrame(DrivingFrame& frame)", "static void UpdateDriving(float dt)").replace("\n\t\tfloat dt = frame.dt;", "").replace("PlayerCharacter*& pc = frame.player;\n\t\tpc =", "PlayerCharacter* pc =").replace("return false;", "return;") + "++seatTicks;\n}\n"

fixture = r'''
#include <cassert>
#include <cstdio>
#include "audio/PostLoadFade.h"
static VehicleAudio::PostLoadFade s_loadAudioFade;
using UInt8 = unsigned char;
using UInt32 = unsigned;
struct NiVector3 { float x=0, y=0, z=0; };
using Point = NiVector3;
struct TESObjectCELL { enum { kState_Attached=6 }; UInt32 refID=1; UInt8 loadingStage=6; } origin, destination;
struct Process { UInt32 processLevel=0; } process;
struct TESObjectREFR { Point position; } vehicle;
struct PlayerCharacter {
    Point position;
    TESObjectCELL* parentCell=&origin;
    Process* baseProcess=&process;
    bool node=true;
    void* GetRefNiNode() { return node ? this : nullptr; }
    static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
struct Menu { UInt32 id=0; };
struct InterfaceManager {
    UInt32 currentMode=1, pipBoyMode=0; Menu* activeMenu=nullptr;
    static InterfaceManager* GetSingleton();
} ui;
InterfaceManager* InterfaceManager::GetSingleton() { return &ui; }
struct { bool livingMount=false, hopper=false; } s_cfg;
UInt32 s_vehRefID=1;
namespace HorseFalls { void SetRidden(UInt32) {} }
struct PlayerCharacter;
namespace HorseGateTransit { bool Hold(PlayerCharacter*, float) { return false; } }
namespace HopperGateTransit { bool Active() { return false; } }
namespace TankFlamer { void Stop() {} }
namespace IndustrialControls { void Pause() {} }
bool s_aiDriving=false, s_menuPaused=false, haveVehicle=true;
Point s_menuPlayerPos, s_prevPos;
UInt32 s_menuPlayerCellID=0;
float s_prevVehZ=0, s_prevTrueVel=0, s_crashSpeed=0, s_leanPrevSpeed=0, s_speed=0;
float s_travelResetDelay=0;
unsigned s_crashFrames=0, seatTicks=0, followCalls=0, stopCalls=0;
namespace RecoveryPolicy { struct State {}; }
struct Session { RecoveryPolicy::State recovery; bool recoveryNearGround=false, recoveryNoFloor=false; struct { float speed=0; } planarMotion; } session;
Session* s_cur=&session;
namespace VehicleRadio { void DisarmInput() {} }
namespace VehicleAudio { void UpdatePaused(float) {} }
template<class... T> void Log(const char*, T...) {}
TESObjectREFR* ResolveVehicleRef() { return haveVehicle ? &vehicle : nullptr; }
void StopDriving(bool place) { assert(!place); ++stopCalls; }
void ResetAfterPlayerTravel(TESObjectREFR* ref, PlayerCharacter* pc) {
    assert(pc->parentCell && pc->parentCell->loadingStage==6);
    assert(pc->baseProcess && pc->baseProcess->processLevel==0 && pc->GetRefNiNode());
    ref->position=pc->position;
    ++followCalls;
}
'''

tests = r'''
void Tick(float dt=.02f) { UpdateDriving(dt); }
void BeginTravel(bool sameCell) {
    ui.currentMode=0; Tick();
    if (sameCell) player.position.x+=2000;
    else player.parentCell=&destination;
    ui.currentMode=1;
}
int main() {
    destination.refID=2;
    ui.currentMode=1;
    Tick(); assert(seatTicks==1);
    ui.currentMode=0; Tick(); Tick();
    ui.currentMode=1; Tick();
    assert(seatTicks==2 && followCalls==0);
    seatTicks=0;
    BeginTravel(false);
    destination.loadingStage=2;
    process.processLevel=1;
    for (unsigned frame=0;frame<100;++frame) {
        float held=s_travelResetDelay;
        s_aiDriving=true; Tick(); s_aiDriving=false;
        assert(s_travelResetDelay==held);
        seatTicks=0; Tick();
        assert(seatTicks==0 && followCalls==0);
    }
    for (unsigned stage=0;stage<6;++stage) {
        destination.loadingStage=stage; Tick(.1f);
        assert(seatTicks==0 && followCalls==0);
    }
    destination.loadingStage=6;
    for (unsigned level=1;level<=3;++level) {
        process.processLevel=level; Tick(.1f);
        assert(seatTicks==0 && followCalls==0);
    }
    player.baseProcess=nullptr; Tick(.1f); assert(followCalls==0);
    player.baseProcess=&process; process.processLevel=0;
    player.node=false; Tick(.1f); assert(followCalls==0);
    player.node=true; Tick(.1f);
    assert(followCalls==1 && seatTicks==0 && s_travelResetDelay==0);
    Tick(); assert(followCalls==1 && seatTicks==1);
    seatTicks=0;
    BeginTravel(true); Tick();
    for (unsigned frame=0;frame<20;++frame) Tick();
    assert(followCalls==1 && seatTicks==0);
    Tick(1); assert(followCalls==2 && seatTicks==0);
    BeginTravel(true); Tick();
    haveVehicle=false; Tick();
    assert(stopCalls==1 && s_travelResetDelay==0 && seatTicks==0);
    puts("PASS: menu resume, every streaming frame, cell/process/3D readiness, AI isolation, same-cell travel and missing vehicle");
}
'''

with TemporaryDirectory(prefix="player-travel-") as tmp:
    cpp = Path(tmp) / "test.cpp"
    exe = Path(tmp) / "test"
    pause = DrivingPauseFixture.owner(source)
    cpp.write_text(fixture + pause + function
                   + (DrivingPauseFixture.aliases() if pause else '') + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=undefined",
                    "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
