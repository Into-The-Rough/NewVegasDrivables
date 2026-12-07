"""A ride on its springs stores no impulse through any pause, and resumes where it stopped.

The real DrivingPause::Prepare, WorldClock and HoldStill run a 1-D sprung body in the real step
order: the plugin reads the world, adds its spring impulse (force * dt with the gravity preload)
when Prepare lets the ride run, then the engine steps gravity only when it would step havok.
Each pause method holds for 600 frames. Before the clock, tfc 1 kept the ride running and the
whole hold's impulse came out on resume."""
from pathlib import Path
from tempfile import TemporaryDirectory
import DrivingPauseFixture
import WorldClockFixture

root = Path(__file__).resolve().parents[1]
core = (root / 'Drivables.cpp').read_text()
hold_still = DrivingPauseFixture.block(core, 'void HoldStill(bool begin, float dt)')

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
''' + WorldClockFixture.ENGINE + r'''
#include "drivables/DrivingPause.h"
#include "audio/PostLoadFade.h"
#include "tests/DrivingPausePhysicsFixture.h"

std::vector<std::string> trace;
void Log(const char* format, ...)
{
 char text[300]; va_list args; va_start(args, format); vsnprintf(text, sizeof text, format, args); va_end(args);
 trace.emplace_back(text);
}
static int Count(const char* prefix) { int n = 0; for (auto& line : trace) if (line.rfind(prefix, 0) == 0) ++n; return n; }

static TESObjectREFR vehicle;
namespace VehicleAudio { void UpdatePaused(float) {} }
namespace Drivables {
 TESObjectREFR* ResolveVehicleRef(UInt32) { return &vehicle; }
 void ResetAfterPlayerTravel(TESObjectREFR*, PlayerCharacter*) {}
 namespace NpcEngineAudio { void Pause(unsigned, float) {} }
 namespace ArenaLoans { bool MayFollow(unsigned, PlayerCharacter*) { return true; } }
 namespace HorseFalls { void SetRidden(unsigned) {} }
 namespace VehicleRadio { void DisarmInput() {} }
 namespace DrivingPauseAccess {
  ''' + hold_still + r'''
  void Becalm(TESObjectREFR*) {}
  void TrackTravel(TESObjectREFR*) {}
  void BeginTravel() {}
  void VehicleMissing() {}
 }
}
''' + DrivingPauseFixture.strip((root / 'drivables/DrivingPause.cpp').read_text()) + r'''
using namespace Drivables;

constexpr float kGravity = 9.81f, kStiffness = 400, kDamping = 40, kRest = 1.0f, kDt = 1.0f / 60;
static VehicleAudio::PostLoadFade fade;
static float s_sampled = kRest;
static unsigned s_forgets = 0;
static hkVector4& Position() { return pauseBody.motion.motionState.transform.translation; }
static hkVector4& Velocity() { return pauseBody.motion.linVelocity; }

//one plugin pass, then one main loop pass
static void Frame(float dt = kDt, bool ai = false, bool clock = true, void (*inLoop)() = nullptr)
{
 if (clock) WorldClock::Begin();
 //Drivables::Update returns before any ride frame on a zero frame time
 if (timer.secondsPassed > 0.0001f && DrivingPause::Prepare(timer.secondsPassed, &player, &ui, {ai, false, 7}, fade)) {
  //the damper reads compression rate from the last sampled position, as the suspension does,
  //and HkForgetRates drops that sample
  if (pauseForgets != s_forgets) s_sampled = Position().z;
  s_forgets = pauseForgets;
  float rate = (Position().z - s_sampled) / timer.secondsPassed;
  s_sampled = Position().z;
  float spring = kGravity + kStiffness * (kRest - Position().z) - kDamping * rate;
  Velocity().z += spring * timer.secondsPassed;
 }
 if (inLoop) inLoop();
 engine.Frame(dt, [](float step) {
  Velocity().z -= kGravity * step;
  Position().x += Velocity().x * step;
  Position().y += Velocity().y * step;
  Position().z += Velocity().z * step;
 });
}

static void Settle()
{
 ui.currentMode = 1; ui.pipBoyMode = 0; ui.activeMenu = nullptr; os.freezeTime = false; engine.worldEnabled = true;
 Position() = {0, 0, kRest, 0};
 s_sampled = kRest;
 Velocity() = {5, 0, 0, 0};
 pauseBody.motion.angVelocity = {};
 for (int i = 0; i < 120; ++i) Frame();
 assert(!DrivingPause::Paused());
 assert(std::fabs(Velocity().z) < 1e-4f && std::fabs(Position().z - kRest) < 1e-4f && Velocity().x == 5);
 trace.clear();
 pauseForgets = s_forgets = 0;
}

struct After { float rise = 0, dv = 0; };
static After Resume(bool paused = true)
{
 After after;
 for (int i = 0; i < 120; ++i) {
  Frame();
  after.rise = std::fmax(after.rise, Position().z - kRest);
  after.dv = std::fmax(after.dv, std::fabs(Velocity().z));
 }
 assert(!DrivingPause::Paused() && Count("sim: menu resume") == (paused ? 1 : 0));
 return after;
}

struct Method { const char* name; void (*hold)(); void (*release)(); };

int main()
{
 engine.Init();
 player.baseProcess = new BaseProcess;
 player.parentCell = &cell;
 pausePhysics = pauseHull = true;
 s_hkBody = &pauseBody;

 Method methods[] = {
  {"esc", [] { ui.currentMode = 2; }, [] { ui.currentMode = 1; }},
  {"console", [] { ui.currentMode = 3; }, [] { ui.currentMode = 1; }},
  {"tfc 1", [] { os.freezeTime = true; }, [] { os.freezeTime = false; }},
  {"sgtm 0", [] {}, [] {}},
 };
 for (auto& method : methods) {
  for (bool midLoop : {false, true}) {
   Settle();
   //sgtm 0 stops the frame time, Drivables::Update returns before the ride and nothing pauses
   bool stopped = std::string(method.name) == "sgtm 0";
   float sgtm = stopped ? 0 : kDt;
   //mid-loop, the gates change inside the main loop pass after the plugin read them
   if (midLoop) Frame(sgtm, false, true, method.hold);
   else method.hold();
   for (int i = 0; i < 600; ++i) {
    Frame(sgtm);
    //at most the frame the hold began on is stored
    assert(std::fabs(Velocity().z) <= kGravity * kDt * 1.001f);
   }
   assert(DrivingPause::Paused() == !stopped && Count("sim: menu pause") == (stopped ? 0 : 1));
   assert(Count("world: hold begins") == 1);
   assert(Velocity().x == 5);
   if (midLoop) Frame(kDt, false, true, method.release);
   else method.release();
   After after = Resume(!stopped);
   std::printf("%s%s: rise %.5f m, vertical speed %.5f m/s after resume\n", method.name, midLoop ? " mid-loop" : "", after.rise, after.dv);
   assert(after.rise < 0.002f && after.dv < 1e-3f);
   assert(Velocity().x == 5 && pauseForgets == 0);
   assert(Count("sim: menu resume (stepped 0.000)") == (stopped ? 0 : 1));
   assert(Count("world: hold ends after") == 1 && Count("world: havok held") == 0);
  }
 }

 //the pip-boy request and lower run the world under the held ride, the raise and the menu hold it
 Settle();
 ui.pipBoyMode = 1; for (int i = 0; i < 10; ++i) Frame();
 ui.pipBoyMode = 2; for (int i = 0; i < 20; ++i) Frame();
 ui.pipBoyMode = 3; ui.currentMode = 2; for (int i = 0; i < 600; ++i) Frame();
 ui.pipBoyMode = 4; ui.currentMode = 1;
 for (int i = 0; i < 15; ++i) Frame();
 //an ai ride drives while the world runs
 assert(DrivingPause::Prepare(kDt, &player, &ui, {true, false, 9}, fade));
 ui.pipBoyMode = 5; for (int i = 0; i < 15; ++i) Frame();
 ui.pipBoyMode = 0;
 {
  After after = Resume();
  std::printf("pip-boy: rise %.5f m, vertical speed %.5f m/s after resume\n", after.rise, after.dv);
  assert(after.rise < 0.002f && after.dv < 0.03f);
  assert(Velocity().x == 5 && pauseForgets == 1);
  assert(Count("sim: pip-boy momentum restored") == 1);
 }
 ui.pipBoyMode = 2; Frame();
 assert(!DrivingPause::Prepare(kDt, &player, &ui, {true, false, 9}, fade));
 ui.pipBoyMode = 0; for (int i = 0; i < 10; ++i) Frame();

 //second pip-boy 70m away entering directly at mode 2 (no action-13 stall) re-anchors on close instead of catapulting back
 Settle();
 Position().x = 70.0f;
 ui.pipBoyMode = 2; for (int i = 0; i < 10; ++i) Frame();
 ui.pipBoyMode = 3; ui.currentMode = 2; for (int i = 0; i < 60; ++i) Frame();
 ui.pipBoyMode = 4; ui.currentMode = 1;
 for (int i = 0; i < 15; ++i) {
  Frame();
  assert(std::fabs(Position().x - 70.0f) < 0.05f && std::fabs(Velocity().x) < 0.5f);
 }
 ui.pipBoyMode = 5;
 for (int i = 0; i < 15; ++i) {
  Frame();
  assert(std::fabs(Position().x - 70.0f) < 0.05f && std::fabs(Velocity().x) < 0.5f);
 }
 ui.pipBoyMode = 0;
 {
  After after = Resume();
  std::printf("pip-boy mode 2 (70m): rise %.5f m, vertical speed %.5f m/s after resume\n", after.rise, after.dv);
  assert(after.rise < 0.002f && after.dv < 0.03f && Velocity().x == 5);
 }

 //high-fps (240 Hz) and micro-dt frames during pip-boy close stay damped against havok's fixed 1/60 step
 Settle();
 ui.pipBoyMode = 2; Frame(1.0f / 240);
 ui.pipBoyMode = 3; ui.currentMode = 2; Frame(1.0f / 240);
 ui.pipBoyMode = 4; ui.currentMode = 1;
 Frame(0.0005f);
 for (int i = 0; i < 120; ++i) {
  Frame(1.0f / 240);
  assert(std::fabs(Position().z - kRest) < 0.05f && std::fabs(Velocity().z) < 0.5f);
 }
 ui.pipBoyMode = 0;
 {
  After after;
  for (int i = 0; i < 480; ++i) {
   Frame(1.0f / 240);
   after.rise = std::fmax(after.rise, Position().z - kRest);
   after.dv = std::fmax(after.dv, std::fabs(Velocity().z));
  }
  std::printf("pip-boy 240Hz: rise %.5f m, vertical speed %.5f m/s after resume\n", after.rise, after.dv);
  std::fflush(stdout);
  assert(!DrivingPause::Paused() && after.rise < 0.01f && after.dv < 0.25f && Velocity().x == 5);
 }

 //havok stalling with every gate live is caught after two frames and stores at most one frame
 Settle();
 engine.worldEnabled = false;
 for (int i = 0; i < 600; ++i) {
  Frame();
  assert(std::fabs(Velocity().z) <= 2 * kGravity * kDt * 1.001f);
 }
 engine.worldEnabled = true;
 for (int i = 0; i < 3; ++i) Frame();
 assert(std::fabs(Velocity().z) <= kGravity * kDt * 1.001f);
 for (int i = 0; i < 240; ++i) Frame();
 assert(std::fabs(Velocity().z) < 1e-3f);

 //the ride gate before the world clock: tfc 1 left the ride running and the hold came out on resume
 Settle();
 os.freezeTime = true;
 for (int i = 0; i < 600; ++i) Frame(kDt, false, false);
 assert(Velocity().z > 90);
 std::printf("without the world clock tfc 1 stores %.1f m/s\n", Velocity().z);
 std::puts("frozen world banking: esc, console, tfc 1, sgtm 0, pip-boy and a stalled havok store nothing PASS");
}
'''

with TemporaryDirectory() as folder:
    WorldClockFixture.build(folder, fixture, [])
