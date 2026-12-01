"""Exercise the production rider/flight gate against the verified angular setter contract."""

from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema, legacy_bank_macros
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
source = legacy_bank_schema((root / "drivables/HavokPhysics.cpp").read_text())
start = source.index("\tvoid HkShiftMotorcycleAirWeight(float dt)")
end, depth = source.index("{", start) + 1, 1
while depth:
    depth += (source[end] == "{") - (source[end] == "}")
    end += 1
prefix = r'''
#include "dynamics/MotorcycleAirControl.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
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
struct Config { bool motorcycle=true, hoverBike=false; } s_cfg;
struct Session {
    bool passiveMotion=false;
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
namespace SupportEnergyDiagnostics { enum Part { kOther, kAssist }; void Observe(Part) {} }
'''
checks = r'''
int main()
{
    HkShiftMotorcycleAirWeight(.02f);
    assert(body.motion.writes == 1 && body.motion.angVelocity.y > 0);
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
    s_actions.throttle = s_actions.brake = 1;
    HkShiftMotorcycleAirWeight(.02f); assert(body.motion.writes == 1);
    s_actions.throttle = 0;
    HkShiftMotorcycleAirWeight(.02f); assert(body.motion.writes == 2 && body.motion.angVelocity.y == 0);
    s_actions.brake = 0; s_actions.reverse = 1;
    HkShiftMotorcycleAirWeight(.02f); assert(body.motion.writes == 3 && body.motion.angVelocity.y < 0);
    puts("motorcycle air runtime: occupied player, airborne, contact, bailout and keyboard/pad routes passed");
}
'''
with tempfile.TemporaryDirectory() as temporary:
    cpp = Path(temporary) / "air.cpp"
    binary = Path(temporary) / "air"
    cpp.write_text(prefix + source[start:end] + checks)
    subprocess.run(["g++", "-std=c++17", "-O2", "-fsanitize=undefined",
                    "-fno-sanitize-recover=undefined", "-I", str(root), str(cpp),
                    "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
