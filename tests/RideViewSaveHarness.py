"""Run the production ride view memory: a change waits in memory, one write after the views rest, at ride end or on exit. An aircraft with a far boom steps near and far."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
flat = lambda name: re.sub(r"\s+", "", (root / name).read_text())
views = flat("camera/RideViews.cpp")
assert "UserConfigFile" not in views and "WRITE_THROUGH" not in views and "ofstream" not in views
assert "s_dirty=true;s_changedAt=GetTickCount();" in views
assert "voidUpdateRideCameraInput(){RideViews::Tick(GetTickCount());" in flat("drivables/DriveCamera.cpp")
assert "voidEndDrive(){if(s_dirty)Save();RideViews::Flush();" in flat("drivables/CamTrim.cpp")
main = flat("main.cpp")
exit = main[main.index("kMessage_ExitGame_Console)"):]
assert exit.index("Drivables::RideViews::Flush();") < exit.index("kMessage_ExitToMainMenu")

windows = r'''
#pragma once
#include <cstring>
#include <cstdio>
constexpr unsigned MAX_PATH = 260;
extern unsigned clockMs;
inline unsigned GetTickCount() { return clockMs; }
'''

program = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include "camera/RideViews.h"
#include "drivables/Config.h"
#include "drivables/UserSettings.h"
unsigned clockMs = 1000, writes = 0;
bool failWrite = false;
std::string written;
void Log(const char*, ...) {}
namespace Drivables::UserSettings {
 bool ConfigPath(const char* name, char* path, size_t size) { snprintf(path, size, "%s", name); return true; }
 bool WriteText(const char* path, const std::string& text) { ++writes; if (failWrite) return false; written = text; return bool(std::ofstream(path) << text); }
}
using namespace Drivables;
int main(int argc, char** argv)
{
 if (argc > 1) {
  std::string mode = argv[1];
  assert(RideViews::EntryThirdPerson(false) == (mode == "third"));
  assert(RideViews::EntryThirdPerson(true) == (mode != "first"));
  if (mode != "unset") {
   Config car; Config horse; horse.livingMount = 1;
   assert(!strcmp(RideViews::Name(car), "far") && !strcmp(RideViews::Name(horse), "near"));
   RideViews::RememberPov(mode == "third");
  }
  RideViews::Flush(); assert(!writes);
  if (argc > 2) {
   RideViews::RememberPov(true);
   RideViews::Flush(); assert(writes == 1);
  }
  return 0;
 }
 std::ofstream("NewVegasDrivables_views.ini") << ";old\n[Views]\ncar=far\nhorse=near\n";
 Config car; Config horse; horse.livingMount = 1;
 assert(!strcmp(RideViews::Name(car), "far") && !strcmp(RideViews::Name(horse), "near"));
 assert(!RideViews::EntryThirdPerson(false) && RideViews::EntryThirdPerson(true));
 //twenty taps through the near, mid, far, first cycle and wheel steps write nothing
 for (int i = 0; i < 20; i++) {
  clockMs += 150;
  if (!RideViews::Advance(car)) RideViews::EnterFromFirst(car);
  RideViews::Step(horse, i % 2 ? 1 : -1);
  RideViews::Tick(clockMs);
 }
 assert(!writes);
 unsigned last = clockMs;
 RideViews::Tick(last + 1999); assert(!writes);
 RideViews::Tick(last + 2000); assert(writes == 1 && written.find("[Views]\n") != std::string::npos);
 assert(written.find(std::string("car=") + RideViews::Name(car) + "\n") != std::string::npos);
 RideViews::Tick(last + 9000); RideViews::Flush(); assert(writes == 1);
 //an unchanged view marks nothing
 RideViews::Step(car, 1); RideViews::Step(car, 1); RideViews::Step(car, 1); RideViews::Flush();
 unsigned after = writes; assert(!RideViews::Step(car, 1)); RideViews::Flush(); RideViews::Tick(clockMs + 5000); assert(writes == after);
 clockMs += 10; bool moved = RideViews::Step(car, -1); RideViews::Flush(); assert(moved && writes == after + 1);
 //ride end or exit writes at once, a failed write stays marked and is tried again
 clockMs += 10; RideViews::Step(car, 1); failWrite = true; RideViews::Flush(); assert(writes == after + 2);
 failWrite = false; RideViews::Tick(clockMs + 2000); assert(writes == after + 3); RideViews::Flush(); assert(writes == after + 3);
 assert(!strcmp(RideViews::Name(car), "far"));
 //a vtol with a far boom steps near and far on its own line from a far start, a vtol without one keeps its one boom
 Config bird; bird.hoverBike = 1; bird.hoverRigidFlight = 1; bird.vtol = 1; bird.camDistMin = 900; bird.camFrameGap = 0;
 assert(!RideViews::Cycles(bird) && RideViews::Boom(bird) == 900 && !strcmp(RideViews::Name(bird), "mid"));
 bird.camDistFar = 900; assert(!RideViews::Cycles(bird) && RideViews::Boom(bird) == 900);
 bird.camDistFar = 1600; assert(RideViews::Cycles(bird) && !RideViews::FramesHull(bird));
 assert(!strcmp(RideViews::Name(bird), "far") && RideViews::Boom(bird) == 1600 && !RideViews::Advance(bird));
 RideViews::EnterFromFirst(bird); assert(!strcmp(RideViews::Name(bird), "near") && RideViews::Boom(bird) == 900);
 assert(RideViews::Advance(bird) && RideViews::Boom(bird) == 1600 && !RideViews::Advance(bird));
 assert(RideViews::Step(bird, -1) && !strcmp(RideViews::Name(bird), "near") && !RideViews::Step(bird, -1));
 assert(RideViews::Step(bird, 1) && !strcmp(RideViews::Name(bird), "far") && !RideViews::Step(bird, 1));
 RideViews::Flush(); assert(written.find("aircraft=far\n") != std::string::npos && written.find("car=far\n") != std::string::npos);
 //fixed wing stays out, ground rides frame the hull and keep camDistMin as their unframed boom in every view
 Config plane = bird; plane.fixedWing = 1; assert(!RideViews::Cycles(plane));
 Config farCar; farCar.camDistFar = 1600; assert(!strcmp(RideViews::Name(farCar), "far") && RideViews::Boom(farCar) == farCar.camDistMin);
 assert(RideViews::FramesHull(car) && !RideViews::FramesHull(horse));
 //a boat starts mid and steps both ways with the wheel
 Config boat; boat.boat = 1; assert(!strcmp(RideViews::Name(boat), "mid"));
 assert(RideViews::Step(boat, 1) && !strcmp(RideViews::Name(boat), "far") && !RideViews::Step(boat, 1));
 assert(RideViews::Step(boat, -1) && RideViews::Step(boat, -1) && !strcmp(RideViews::Name(boat), "near") && !RideViews::Step(boat, -1));
 //a chase-distance save must leave an unspecified pov alone
 RideViews::EnterFromFirst(horse);
 RideViews::Flush(); assert(written.find("pov=") == std::string::npos);
 auto beforePov = writes;
 clockMs += 10;
 RideViews::RememberPov(true);
 clockMs += 700;
 RideViews::RememberPov(false);
 assert(!RideViews::EntryThirdPerson(true) && !RideViews::EntryThirdPerson(false));
 RideViews::Tick(clockMs + 1999); assert(writes == beforePov);
 RideViews::Tick(clockMs + 2000); assert(writes == beforePov + 1);
 assert(written.find("pov=first\n") != std::string::npos);
 puts("ride views: no write per change, one after 2 s of rest, flush at ride end and exit, retry after a failed write, aircraft near and far booms PASS");
}
'''

with TemporaryDirectory() as temp:
    work = Path(temp)
    (work / "stub").mkdir()
    (work / "stub" / "windows.h").write_text(windows)
    cpp = work / "ride-views.cpp"
    cpp.write_text(program)
    exe = work / "ride-views"
    subprocess.run(["g++", "-std=c++20", "-Wall", "-fsanitize=address,undefined", "-I", str(work / "stub"), "-I", str(root),
                    str(cpp), str(root / "camera/RideViews.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe), "unset"], cwd=work, check=True)
    settings = work / "NewVegasDrivables_views.ini"
    assert not settings.exists()
    settings.write_text("[Views]\npov=mistyped\n")
    subprocess.run([str(exe), "unset"], cwd=work, check=True)
    subprocess.run([str(exe)], cwd=work, check=True)
    subprocess.run([str(exe), "first", "set-third"], cwd=work, check=True)
    subprocess.run([str(exe), "third"], cwd=work, check=True)
