"""Verify rigid-frame bump-stop gating and wheel-unloaded landing hysteresis in SuspensionSprings.cpp."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
src = (ROOT / 'drivables' / 'SuspensionSprings.cpp').read_text(encoding='utf-8')


def function_body(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    depth = 1
    i = brace + 1
    while depth:
        depth += (text[i] == '{') - (text[i] == '}')
        i += 1
    return text[start:i]


assert 'if (support < 0.25f) state.wheelUnloaded[w] = true;' in src
assert 'bool landed = state.wheelUnloaded[w] && support >= 0.9999f;' in src
assert 'if (landed) state.wheelUnloaded[w] = false;' in src


def reset_loop(text, sibling):
    at = text.index(sibling)
    start = text.rindex('for (int w = 0; w < 4; w++)', 0, at)
    return ''.join(function_body(text[start:], 'for').split())


#a ride start or recovery must not carry a previous lift-off into its first settled frame
core = (ROOT / 'Drivables.cpp').read_text(encoding='utf-8')
recovery = function_body((ROOT / 'drivables' / 'VehicleRecovery.cpp').read_text(encoding='utf-8'),
                         'void ResetDriveCommonState(')
for text, sibling in [(core, 's_cur->springs.prevStopHit[w] = false;'),
                      (recovery, 's_cur->springs.fWheelSupport[w] = 1.0f;')]:
    assert 's_cur->springs.wheelUnloaded[w]=false;' in reset_loop(text, sibling), sibling

present_src = function_body(src, 'void PresentWheel(')

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
using UInt32 = uint32_t;
namespace Drivables {
 struct Config { bool rigidDeck = false; float travelF = 16.0f, travelR = 16.0f; };
 enum { kSuspension_Bump = 0, kSuspension_HardBump = 1 };
 static int bumps = 0, hardBumps = 0;
 static void PlaySuspensionThud(float, int kind) { if (kind == kSuspension_HardBump) ++hardBumps; else ++bumps; }
 static float Remap(float v, float a, float b, float c, float d) {
  float t = (v - a) / (b - a);
  if (t < 0) t = 0; else if (t > 1) t = 1;
  return c + (d - c) * t;
 }
 namespace ChassisAttitude { struct State { float fAddPitchF = 0, fAddPitchR = 0, fAddRollL = 0, fAddRollR = 0, fVertTimer = 0; }; }
 namespace WheelSurfacePresentation { struct State { float tireFxPulse[4] = {}; }; }
 namespace WheelSurfaceFx { static void TriggerPulse(float& p, float v) { p = v; } }
 namespace DynamicsDiagnostics { static void NoteSuspensionStop() {} static void NoteSuspensionThud() {} }
 namespace SuspensionSprings {
  struct State {
   float fSpringLen[4] = {}, fLastLen[4] = {}, fPlus[4] = {}, thudCooldown = 0, suspThudCool[4] = {};
   bool prevStopHit[4] = {}, wheelUnloaded[4] = {};
  };
  struct WheelResult { bool landed, onGround, kick; };
''' + present_src + r'''
 }
}
int main() {
 using namespace Drivables;
 using namespace Drivables::SuspensionSprings;
 Config rigid; rigid.rigidDeck = true; rigid.travelF = rigid.travelR = 2.0f;
 State st; ChassisAttitude::State att; WheelSurfacePresentation::State surf;
 float jumpGrace = 0, dt = 1.0f / 60.0f;

 //1. 5-second replay: support flickers 0.9998 <-> 1.0 while descending at -1 m/s -> 0 landing cues
 for (int i = 0; i < 300; ++i) {
  float support = (i % 2 == 0) ? 0.9998f : 1.0f;
  if (support < 0.25f) st.wheelUnloaded[0] = true;
  bool landed = st.wheelUnloaded[0] && support >= 0.9999f;
  if (landed) st.wheelUnloaded[0] = false;
  if (st.thudCooldown > 0) st.thudCooldown -= dt;
  PresentWheel(st, att, surf, rigid, 0, {landed, true, false}, dt, -1.0f, jumpGrace);
 }
 assert(bumps == 0 && hardBumps == 0);

 //2. Rigid-frame micro-jitter across 2-unit travel (fPlus <= 4 and fast step) -> 0 cues
 for (int i = 0; i < 120; ++i) {
  st.fPlus[0] = (i % 2 == 0) ? 1.5f : 0.0f;
  st.fLastLen[0] = 20.0f; st.fSpringLen[0] = 18.0f;
  if (st.thudCooldown > 0) st.thudCooldown -= dt;
  PresentWheel(st, att, surf, rigid, 0, {false, true, false}, dt, 0.0f, jumpGrace);
 }
 assert(bumps == 0 && hardBumps == 0);

 //3. Genuine liftoff (<0.25) then touchdown (>=0.9999) while descending -> 1 bump cue
 st.wheelUnloaded[0] = true;
 st.thudCooldown = 0;
 PresentWheel(st, att, surf, rigid, 0, {true, true, false}, dt, -1.5f, jumpGrace);
 assert(bumps == 1 && hardBumps == 0);

 //4. Genuine hard impact on rigid frame (fPlus > 4) -> 1 hard bump cue
 st.fPlus[0] = 5.0f; st.prevStopHit[0] = false; st.thudCooldown = 0; st.suspThudCool[0] = 0;
 PresentWheel(st, att, surf, rigid, 0, {false, true, false}, dt, 0.0f, jumpGrace);
 assert(hardBumps == 1);

 //5. Sprung car (travel 16) still triggers normal stopHit on fPlus > 0
 Config sprung; sprung.rigidDeck = false; sprung.travelF = sprung.travelR = 16.0f;
 st.fPlus[1] = 0.5f; st.prevStopHit[1] = false; st.thudCooldown = 0; st.suspThudCool[1] = 0;
 PresentWheel(st, att, surf, sprung, 1, {false, true, false}, dt, 0.0f, jumpGrace);
 assert(hardBumps == 2);

 std::puts("PASS: rigid landing hysteresis (0 cues on 5s 99.98%<->100% flicker), rigid micro-jitter gate, real liftoff/impact and sprung parity");
}
'''

with tempfile.TemporaryDirectory(prefix='suspension-thud-') as tmp:
    cpp = Path(tmp) / 'thud.cpp'
    exe = Path(tmp) / 'thud'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
