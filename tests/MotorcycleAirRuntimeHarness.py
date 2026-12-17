"""Exercise the production rider/flight gate against the verified angular setter contract."""

from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema, legacy_bank_macros
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
def function(path, signature):
    text = (root / 'drivables' / path).read_text()
    start = text.index(signature)
    end, depth = text.index('{', start) + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


source = legacy_bank_schema((root / "drivables/HavokPhysics.cpp").read_text())
start = source.index("\tvoid HkShiftMotorcycleAirWeight(float dt)")
end, depth = source.index("{", start) + 1, 1
while depth:
    depth += (source[end] == "{") - (source[end] == "}")
    end += 1
prefix = r'''
#include "dynamics/MotorcycleAirControl.h"
#include "dynamics/JumpAssistCore.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include "drivables/RideControlsPolicy.h"
using namespace Drivables;
using UInt8 = uint8_t;
''' + function('PlayerDriveInput.cpp', 'float ShapePadAxis(') + r'''
namespace Drivables::RideControls {
    struct Snapshot { UInt8 keys[256]{}; PadState pad{}; } s_now;
    UInt8 boost = 42, forward = 42, back = 29;
    UInt8 KeyFor(Action a) { return a == Action::Boost ? boost : a == Action::AirLeanForward ? forward : back; }
    bool PadHeldAction(Action a) { return MovePadHeld(Ride::Motorbike, s_now.pad, a); }
    bool KeyboardHeld(Action a) { return KeyFor(a) && s_now.keys[KeyFor(a)]; }
''' + function('RideControls.cpp', 'static bool KeyDown(') + function('RideControls.cpp', 'float MotorcycleAirLean(') + r'''
}
struct hkVector4 {
    float x, y, z, w;
    hkVector4(float a=0,float b=0,float c=0,float d=0):x(a),y(b),z(c),w(d){}
};
struct Matrix { float cr[3][4] = {{1,0,0,0},{0,1,0,0},{0,0,1,0}}; };
struct Transform { Matrix rotation; };
struct MotionState { Transform transform; };
struct Motion {
    MotionState motionState;
    hkVector4 angVelocity;
    int writes = 0;
    void SetAngularVelocity(hkVector4* value) { angVelocity = *value; ++writes; }
};
struct hkpRigidBody { Motion motion; } body;
hkpRigidBody* s_hkBody = &body;
bool HkActive() { return s_hkBody != nullptr; }
struct Config { bool motorcycle=true, hoverBike=false, easyRoads=false, bicycle=true, fixedWing=false, hopper=false, boat=false, livingMount=false; unsigned jumpAssist=0; } s_cfg, s_cfgGlobal;
struct Session {
    bool passiveMotion=false, flightAuthority=false, motorcycleAirBoostReleased=false;
    struct {bool air=false;} motorcycleLanding;
    float motorcycleAirPitchInput=0, motorcycleAirPitchDelta=0;
} s_playerSession, otherSession;
Session* s_cur = &s_playerSession;
bool s_driving=true, s_aiDriving=false, s_airborne=true, s_rollover=false;
bool s_impactBailoutPending=false;
int s_mountPhase=0;
struct Landing { bool flight=true; } s_landingGate;
struct Rollover { bool active=false; } s_hkRollover;
bool s_fWheelGnd[4] = {};
float s_fWheelSupport[4] = {};
struct Actions { float throttle=1, reverse=0, brake=0; } s_actions;
namespace DeckSlopeRuntime { bool AirHeld(){return false;} bool Turning(){return false;} }
namespace EasyBikes { bool Active(){return s_cfgGlobal.easyRoads;} }
void Log(const char*,...){}
namespace SupportEnergyDiagnostics { enum Part { kOther, kAssist }; void Observe(Part) {} }
'''
checks = r'''
int main()
{
    using namespace RideControls;
    auto& keys = s_now.keys;
    auto& pad = s_now.pad;
    auto step = [](float expected) {
        int writes = body.motion.writes;
        HkShiftMotorcycleAirWeight(.02f);
        assert(std::fabs(s_cur->motorcycleAirPitchInput - expected) < .0001f);
        assert(body.motion.writes == writes + (expected != 0));
    };
    pad.rightTrigger = 255;
    step(0);
    s_actions.throttle = 0;
    pad.rightTrigger = 0;
    pad.leftTrigger = 255;
    s_actions.brake = 1;
    step(0);
    s_actions.brake = 0;
    s_actions.reverse = 1;
    step(0);
    s_actions.reverse = 0;
    pad.leftTrigger = 0;
    s_actions.throttle = 1;
    keys[42] = 1;
    s_airborne = false;
    step(0);
    s_airborne = true;
    for (int i = 0; i < 30; ++i) step(0);
    keys[42] = 0;
    step(0);
    keys[42] = 1;
    step(1);
    assert(body.motion.angVelocity.y > 0);
    for (bool* gate : {&s_cfg.hoverBike, &s_cur->passiveMotion, &s_aiDriving,
                      &s_rollover, &s_hkRollover.active, &s_impactBailoutPending}) {
        *gate = true; HkShiftMotorcycleAirWeight(.02f); *gate = false;
        assert(body.motion.writes == 1 && s_cur->motorcycleAirPitchInput == 0);
    }
    for (bool* gate : {&s_cfg.motorcycle, &s_driving, &s_airborne, &s_landingGate.flight}) {
        *gate = false; HkShiftMotorcycleAirWeight(.02f); *gate = true;
        assert(body.motion.writes == 1);
    }
    s_mountPhase = 1; HkShiftMotorcycleAirWeight(.02f); s_mountPhase = 0;
    s_cur = &otherSession; HkShiftMotorcycleAirWeight(.02f); s_cur = &s_playerSession;
    s_hkBody = nullptr; HkShiftMotorcycleAirWeight(.02f); s_hkBody = &body;
    assert(body.motion.writes == 1);
    for (int w = 0; w < 4; ++w) {
        s_fWheelGnd[w] = true; HkShiftMotorcycleAirWeight(.02f); s_fWheelGnd[w] = false;
        s_fWheelSupport[w] = .5f; HkShiftMotorcycleAirWeight(.02f); s_fWheelSupport[w] = 0;
        assert(body.motion.writes == 1);
    }
    step(0);
    keys[29] = 1;
    step(-1);
    keys[42] = 0;
    step(-1);
    assert(body.motion.angVelocity.y < 0);
    keys[42] = 1;
    step(0);
    keys[29] = keys[42] = 0;
    s_cfgGlobal.easyRoads = true;
    pad.leftY = kStickThreshold;
    step(0);
    pad.leftY = 16384;
    step(ShapePadAxis(16384.f / 32767.f));
    assert(s_cur->motorcycleAirPitchInput > 0 && s_cur->motorcycleAirPitchInput < 1);
    pad.leftY = -32768;
    step(-1);
    pad.leftY = 32767;
    step(1);
    pad.leftY = 0;
    s_cfgGlobal.easyRoads = false;
    s_cur->motorcycleLanding.air=true;
    s_airborne = false;
    boost = back = 54;
    forward = 33;
    keys[54] = keys[33] = 1;
    step(0);
    s_airborne = true;
    step(1);
    keys[33] = 0;
    step(0);
    keys[54] = 0;
    step(0);
    keys[54] = 1;
    step(-1);
    keys[54] = 0;
    s_actions.brake = 1;
    body.motion.angVelocity={0,1.27f,.2f};
    for(int i=0;i<45;++i) {
        HkShiftMotorcycleAirWeight(1.f/75);
        Drivables::JumpAssist::Update(1.f/75);
    }
    assert(body.motion.angVelocity.y < 1 && body.motion.angVelocity.z == .2f);
    s_actions.brake = 0;
    for (auto key : {forward, back}) {
        keys[key] = 1;
        step(key == forward ? 1 : -1);
        int writes = body.motion.writes;
        Drivables::JumpAssist::Update(.02f);
        assert(body.motion.writes == writes);
        keys[key] = 0;
    }
    step(0);
    s_cur->motorcycleLanding.air=false;
    int writes = body.motion.writes;
    Drivables::JumpAssist::Update(.02f);
    assert(body.motion.writes == writes);
    puts("motorcycle air runtime: occupied player, airborne, contact, bailout and keyboard/pad routes passed");
}
'''
with tempfile.TemporaryDirectory() as temporary:
    cpp = Path(temporary) / "air.cpp"
    binary = Path(temporary) / "air"
    assist = legacy_bank_schema((root / "drivables/JumpAssist.cpp").read_text())
    cpp.write_text(prefix + source[start:end] + assist[assist.index("namespace Drivables::JumpAssist"):] + checks)
    subprocess.run(["g++", "-std=c++17", "-O2", "-fsanitize=undefined",
                    "-fno-sanitize-recover=undefined", "-I", str(root), str(cpp),
                    "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
