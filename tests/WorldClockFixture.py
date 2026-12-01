"""A fake engine for drivables/WorldClock.cpp that follows the real frame order.

The plugin runs from the main loop hook before 0x86E650, so Begin() reads the gates and the
simulation clock left by the previous pass. The pass then plans the havok step the way 0xC66760
does (fixed 1/60 steps, at most 3, a remainder below half a step deferred with a planned time of 0)
and steps the clock only when 0x86FC60 would: not menu mode, not pip-boy raising, no freeze flag,
a positive frame time."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]

HEADERS = {
    'nvse/GameObjects.h': r'''
#pragma once
#include <cstdint>
using UInt32 = uint32_t;
using UInt8 = uint8_t;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiNode {};
struct TESForm { UInt32 refID = 0; };
struct TESObjectCELL : TESForm { enum { kState_Attached = 6 }; UInt8 loadingStage = 6; int world = 0; };
struct BaseProcess { UInt32 processLevel = 0; };
struct TESObjectREFR : TESForm {
 NiVector3 position;
 TESObjectCELL* parentCell = nullptr;
 NiNode* GetRefNiNode() { static NiNode node; return &node; }
};
struct PlayerCharacter : TESObjectREFR {
 BaseProcess* baseProcess = nullptr;
 static PlayerCharacter* instance;
 static PlayerCharacter* GetSingleton() { return instance; }
};
''',
    'nvse/GameUI.h': r'''
#pragma once
struct Menu { UInt32 id = 0; };
struct InterfaceManager {
 UInt32 currentMode = 1, pipBoyMode = 0;
 Menu* activeMenu = nullptr;
 static InterfaceManager* instance;
 static InterfaceManager* GetSingleton() { return instance; }
};
''',
    'nvse/GameData.h': r'''
#pragma once
struct TimeGlobal { float secondsPassed = 0; static TimeGlobal* Get(); };
''',
    'nvse/GameOSDepend.h': r'''
#pragma once
struct OSGlobals {
 bool freezeTime = false;
 static OSGlobals* instance;
 static OSGlobals* GetSingleton() { return instance; }
};
''',
    'internal/havok.h': r'''
#pragma once
#include <cassert>
struct hkReferencedObject { virtual ~hkReferencedObject() = default; };
struct hkpContinuousSimulation : hkReferencedObject { float currentTime = 0; };
struct hkpWorld : hkReferencedObject { hkpContinuousSimulation* simulation = nullptr; };
struct bhkWorld { hkReferencedObject* refObject = nullptr; };
bhkWorld* CellHavokWorld(TESObjectCELL* cell);
template<class R, class T> R ThisCall(UInt32 address, T* self)
{
 assert(address == 0x4543C0);
 return CellHavokWorld(self);
}
''',
}

ENGINE = r'''
#include <sys/mman.h>
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "nvse/GameData.h"
#include "nvse/GameOSDepend.h"
#include "internal/havok.h"
#include "drivables/WorldClock.h"
#include "drivables/WorldClockPolicy.h"

InterfaceManager ui; OSGlobals os; TimeGlobal timer; PlayerCharacter player; TESObjectCELL cell;
InterfaceManager* InterfaceManager::instance = &ui;
OSGlobals* OSGlobals::instance = &os;
PlayerCharacter* PlayerCharacter::instance = &player;
TimeGlobal* TimeGlobal::Get() { return &timer; }
hkpContinuousSimulation simA, simB; hkpWorld worldA, worldB; bhkWorld wrapA, wrapB;
bhkWorld* CellHavokWorld(TESObjectCELL* c) { return c->world == 1 ? &wrapA : c->world == 2 ? &wrapB : nullptr; }

struct Engine {
 float remainder = 0;
 float* planned = nullptr;
 bool worldEnabled = true;
 void Init()
 {
  void* page = mmap(reinterpret_cast<void*>(0x11AF000), 0x1000, PROT_READ | PROT_WRITE,
   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
  assert(page == reinterpret_cast<void*>(0x11AF000));
  planned = reinterpret_cast<float*>(0x11AFE64);
  worldA.simulation = &simA; worldB.simulation = &simB;
  wrapA.refObject = &worldA; wrapB.refObject = &worldB;
  simA.currentTime = 100; simB.currentTime = 7;
  cell.world = 1; player.parentCell = &cell;
 }
 hkpContinuousSimulation* sim() { return cell.world == 2 ? &simB : &simA; }
 //returns the simulated time havok stepped this pass
 template<class Step> float Frame(float dt, Step&& step)
 {
  timer.secondsPassed = dt;
  const float fixed = 1.0f / 60;
  float total = remainder + dt;
  *planned = total;
  if (total <= 0) { remainder = 0; *planned = 0; }
  else {
   unsigned steps = unsigned(total / fixed);
   if (steps > 3) steps = 3;
   if (steps) { remainder = total - fixed * steps; *planned = total - remainder; }
   else if (fixed * 0.5f <= total) remainder = 0;
   else { remainder = total; *planned = 0; }
  }
  bool menu = ui.currentMode != 1 || ui.pipBoyMode == 2;
  if (menu || os.freezeTime || !(dt > 0) || !worldEnabled || !(*planned > 0)) return 0;
  sim()->currentTime += *planned;
  step(*planned);
  return *planned;
 }
 float Frame(float dt) { return Frame(dt, [](float) {}); }
} engine;
'''


def build(folder, fixture, sources, flags=()):
    folder = Path(folder)
    for name, text in HEADERS.items():
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_text(text)
    cpp = folder / 'fixture.cpp'
    cpp.write_text(fixture)
    exe = folder / 'fixture'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-no-pie', *flags, '-I', str(folder), '-I', str(ROOT),
                    str(cpp), str(ROOT / 'drivables/WorldClock.cpp'), *[str(ROOT / s) for s in sources],
                    '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
