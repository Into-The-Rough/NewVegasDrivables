#!/usr/bin/env python3
"""check sensor dispatch without enabling aircraft target acquisition."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/ThermalView.cpp").read_text()
start = source.index("\tvoid UpdateSensor(")
sensor = source[start:source.index("\n\tvoid Update(TESObjectREFR*", start)]
fixture = r'''
#include <cassert>
struct TESObjectREFR {};
bool missileCamera=false, pressed=false;
unsigned toggles=0, updates=0;
TESObjectREFR vehicle;
namespace MissileCamera { bool Active() { return missileCamera; } }
namespace Drivables { namespace RideControls {
enum class Action { Thermal };
bool Pressed(Action action) { assert(action==Action::Thermal); return pressed; }
} }
void Toggle(TESObjectREFR* veh) { assert(veh==&vehicle); ++toggles; }
void Update(TESObjectREFR* veh, const float* aim, bool aimValid, float dt) {
 assert(veh==&vehicle && !aim && !aimValid && dt==0.02f);
 ++updates;
}
'''
checks = r'''
int main() {
 UpdateSensor(&vehicle, 0.02f);
 assert(updates==1 && toggles==0);
 pressed=true;
 UpdateSensor(&vehicle, 0.02f);
 assert(updates==2 && toggles==1);
 pressed=false;
 UpdateSensor(&vehicle, 0.02f);
 assert(updates==3 && toggles==1);
 missileCamera=true;
 pressed=true;
 UpdateSensor(&vehicle, 0.02f);
 assert(updates==3 && toggles==1);
}
'''
with TemporaryDirectory(prefix="thermal-sensor-") as tmp:
    cpp = Path(tmp) / "test.cpp"
    exe = Path(tmp) / "test"
    cpp.write_text(fixture + sensor + checks)
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("thermal sensor dispatch passed: independent toggle, no aim/lock acquisition, camera suppression")
