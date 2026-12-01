"""The world clock holds exactly when the engine holds havok, and never at high frame rates.

drivables/WorldClock.cpp runs against WorldClockFixture's engine, which keeps the real frame order."""
from tempfile import TemporaryDirectory
import WorldClockFixture

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
''' + WorldClockFixture.ENGINE + r'''

std::vector<std::string> trace;
void Log(const char* format, ...)
{
 char text[300]; va_list args; va_start(args, format); vsnprintf(text, sizeof text, format, args); va_end(args);
 trace.emplace_back(text);
}
static int Count(const char* prefix) { int n = 0; for (auto& line : trace) if (line.rfind(prefix, 0) == 0) ++n; return n; }

static unsigned Run(float dt, unsigned frames)
{
 unsigned held = 0;
 for (unsigned i = 0; i < frames; ++i) {
  Drivables::WorldClock::Begin();
  held += Drivables::WorldClock::Held();
  engine.Frame(dt);
 }
 return held;
}

static void Live()
{
 ui.currentMode = 1; ui.pipBoyMode = 0; os.freezeTime = false;
}

int main()
{
 engine.Init();

 //normal play at 20, 60 and 144 fps never holds, 144 fps defers every other step
 Run(1.0f / 60, 2);
 trace.clear();
 assert(Run(1.0f / 60, 600) == 0);
 assert(Run(1.0f / 144, 1440) == 0);
 assert(Run(0.05f, 200) == 0);
 assert(Run(1.0f / 240, 2400) == 0);
 assert(Count("world:") == 0);

 struct Method { const char* name; void (*set)(); };
 Method methods[] = {
  {"esc", [] { ui.currentMode = 2; }},
  {"console", [] { ui.currentMode = 3; }},
  {"tfc 1", [] { os.freezeTime = true; }},
  {"pip-boy raising", [] { ui.pipBoyMode = 2; }},
 };
 for (auto& method : methods) {
  for (float dt : {1.0f / 60, 1.0f / 144}) {
   Live(); Run(dt, 30); trace.clear();
   float before = simA.currentTime;
   method.set();
   unsigned held = Run(dt, 600);
   assert(held == 600);
   assert(Drivables::WorldClock::Held());
   assert(simA.currentTime - before < 0.06f);
   Live();
   Run(dt, 1);
   assert(!Drivables::WorldClock::Held());
   assert(Count("world: hold begins") == 1 && Count("world: hold ends") == 1);
   assert(Count("world: hold ends after 600 frames, stepped 0.000") == 1);
   assert(Count("world: havok held") == 0);
   std::printf("%s at %.0f fps: held %u frames\n", method.name, 1 / dt, held);
  }
 }

 //menus that open or close inside the main loop, after the plugin read the gates, are never a stall
 for (int i = 0; i < 20; ++i) {
  Live(); Run(1.0f / 60, 3 + i % 2); trace.clear();
  Drivables::WorldClock::Begin(); ui.currentMode = 2; engine.Frame(1.0f / 60);
  Run(1.0f / 60, 5 + i);
  Drivables::WorldClock::Begin(); ui.currentMode = 1; engine.Frame(1.0f / 60);
  Run(1.0f / 60, 3);
  assert(!Drivables::WorldClock::Held());
  assert(Count("world: havok held") == 0 && Count("world: hold begins (mode 2 pip-boy 0 freeze 0 dt 0.0167 unexplained 0)") == 1);
 }

 //sgtm 0 leaves the frame time at zero, nothing steps and the clock holds
 Live(); Run(1.0f / 60, 30); trace.clear();
 //the plugin reads the frame time the previous main loop pass measured
 assert(Run(0, 300) == 299);
 assert(Count("world: hold begins (mode 1 pip-boy 0 freeze 0 dt 0.0000") == 1);
 assert(Run(1.0f / 60, 1) == 1 && Run(1.0f / 60, 1) == 0);
 assert(Count("world: hold ends after 300 frames, stepped 0.000") == 1);

 //pip-boy request and lowering run the world, the arm raise and the open menu hold it
 Live(); Run(1.0f / 60, 30); trace.clear();
 ui.pipBoyMode = 1; assert(Run(1.0f / 60, 20) == 0);
 ui.pipBoyMode = 2; Run(1.0f / 60, 1); assert(Run(1.0f / 60, 20) == 20);
 ui.pipBoyMode = 3; ui.currentMode = 2; assert(Run(1.0f / 60, 60) == 60);
 ui.pipBoyMode = 4; ui.currentMode = 1; Run(1.0f / 60, 1); assert(Run(1.0f / 60, 20) == 0);
 ui.pipBoyMode = 5; assert(Run(1.0f / 60, 20) == 0);
 ui.pipBoyMode = 0; assert(Run(1.0f / 60, 20) == 0);
 assert(Count("world: hold begins") == 1 && Count("world: hold continues") == 1 && Count("world: hold ends") == 1);

 //a world swap, a clock running backwards or a load gap resync and never hold
 Live(); Run(1.0f / 60, 30); trace.clear();
 cell.world = 2; assert(Run(1.0f / 60, 60) == 0);
 cell.world = 1; assert(Run(1.0f / 60, 60) == 0);
 simA.currentTime -= 50; assert(Run(1.0f / 60, 60) == 0);
 simA.currentTime += 50; assert(Run(1.0f / 60, 60) == 0);
 assert(Count("world: resync") == 4 && Count("world: hold") == 0);
 //no cell, no clock, the gates alone decide
 player.parentCell = nullptr; assert(Run(1.0f / 60, 60) == 0);
 os.freezeTime = true; Run(1.0f / 60, 1); assert(Run(1.0f / 60, 10) == 10);
 Live(); player.parentCell = &cell; Run(1.0f / 60, 30);

 //havok skipping planned steps with every gate live holds after two frames, logged once
 trace.clear();
 engine.worldEnabled = false;
 assert(!Run(1.0f / 60, 1) && !Run(1.0f / 60, 1));
 assert(Run(1.0f / 60, 1) == 1);
 assert(Run(1.0f / 60, 100) == 100);
 assert(Count("world: havok held 2 planned steps") == 1);
 assert(Count("world: hold begins (mode 1 pip-boy 0 freeze 0 dt 0.0167 unexplained 1)") == 1);
 engine.worldEnabled = true;
 Run(1.0f / 60, 2);
 assert(!Drivables::WorldClock::Held());
 engine.worldEnabled = false; Run(1.0f / 60, 10);
 assert(Drivables::WorldClock::Held());
 engine.worldEnabled = true; Run(1.0f / 60, 2);
 assert(Count("world: havok held") == 1 && Count("world: hold ends") == 2);
 //at 144 fps the deferred steps plan nothing, a stalled world is still found
 engine.worldEnabled = false; trace.clear();
 Run(1.0f / 144, 10);
 assert(Drivables::WorldClock::Held());
 engine.worldEnabled = true; Run(1.0f / 144, 4);
 assert(!Drivables::WorldClock::Held());

 //missing singletons hold
 InterfaceManager::instance = nullptr; Run(1.0f / 60, 1); assert(Drivables::WorldClock::Held());
 InterfaceManager::instance = &ui; OSGlobals::instance = nullptr; Run(1.0f / 60, 1);
 assert(Drivables::WorldClock::Held());
 OSGlobals::instance = &os; Run(1.0f / 60, 2); assert(!Drivables::WorldClock::Held());
 std::puts("world clock: 20/60/144/240 fps live, esc, console, tfc 1, pip-boy 2 and 3, sgtm 0 held, resyncs, stalled havok PASS");
}
'''

with TemporaryDirectory() as folder:
    WorldClockFixture.build(folder, fixture, [])
