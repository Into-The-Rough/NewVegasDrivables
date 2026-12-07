"""Exercise DrivingJVO render hook against JVO's _JVOVisible visibility contract."""

from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/driving_jvo_20261205'
WORK.mkdir(parents=True, exist_ok=True)
runtime = (ROOT / 'drivables/DrivingHUD.cpp').read_text()
sdk = (ROOT / 'nvse/GameUI.h').read_text().split('class HUDMainMenu :', 1)[1]
states = re.search(r'enum HUDStates\s*\{.*?\};', sdk, re.S).group()
match = re.search(r'\tnamespace DrivingJVO\s*\{.*?\n\t\}', runtime, re.S)
assert match, 'DrivingJVO namespace not found'
production = match.group()
#the name-adding lookup must never run from the per-frame path
assert '0xA00940' not in production and 'TraitNameToIDAdd' not in production
api = (ROOT / 'drivables/HudApi.h').read_text()
missing = re.search(r'constexpr UInt32 kTileTraitMissing = (0x[0-9A-Fa-f]+);', api)
assert missing, 'kTileTraitMissing not found'

code = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#define __thiscall
#define __fastcall
using UInt32 = std::uintptr_t;
using UInt8 = std::uint8_t;
struct Tile { bool hasTrait = true; float jvoVisible = 1.0f; };
struct HUDMainMenu {
''' + states + r'''
 Tile* tile = nullptr;
 UInt32 state = kNormal;
 static HUDMainMenu* Get();
};
static HUDMainMenu* liveHud = nullptr;
HUDMainMenu* HUDMainMenu::Get() { return liveHud; }
struct InterfaceManager {
 UInt32 currentMode = 1, pipBoyMode = 0;
 static InterfaceManager* GetSingleton();
} ui;
static bool haveUI = true, consoleOpen = false, configOpen = false, hidesHitPoints = false;
InterfaceManager* InterfaceManager::GetSingleton() { return haveUI ? &ui : nullptr; }
bool ConsoleIsOpen() { return consoleOpen; }
namespace ConfigMenu { bool IsOpen() { return configOpen; } }
namespace DrivingHUD { bool HidesHitPoints() { return hidesHitPoints; } }
static Tile* jvoTile = nullptr;
static int tileReads = 0, tileWrites = 0, renderCalls = 0, installs = 0, traitLookups = 0, childScans = 0;
constexpr UInt32 kTileTraitMissing = ''' + missing.group(1) + r''';
constexpr UInt32 kJvoTrait = 10042;
static bool traitRegistered = true;
UInt32 TileTraitID(const char* trait)
{
 ++traitLookups;
 assert(std::strcmp(trait, "_JVOVisible") == 0);
 return traitRegistered ? kJvoTrait : kTileTraitMissing;
}
static bool replaceAllowed = true;
static std::function<void()> onWrite;
UInt8* HudTileChild(UInt8* root, const char* name)
{
 assert(root && std::strcmp(name, "JVO") == 0);
 ++childScans;
 return reinterpret_cast<UInt8*>(jvoTile);
}
bool TileGetFloat(UInt8* tile, UInt32 trait, float& out)
{
 ++tileReads;
 assert(trait == kJvoTrait);
 Tile* t = reinterpret_cast<Tile*>(tile);
 if (!t || !t->hasTrait) return false;
 out = t->jvoVisible;
 return true;
}
void TileFloat(UInt8* tile, UInt32 trait, float value)
{
 ++tileWrites;
 assert(trait == kJvoTrait);
 Tile* t = reinterpret_cast<Tile*>(tile);
 assert(t);
 t->jvoVisible = value;
 if (onWrite) onWrite();
}
static UInt32 OriginalRenderMain(void* self)
{
 ++renderCalls;
 return reinterpret_cast<UInt32>(self) + 7;
}
struct CallDetour {
 UInt32 original = 0;
 bool ReplaceCall(UInt32 site, UInt32)
 {
  assert(site == 0x86EDE8);
  if (!replaceAllowed) return false;
  ++installs;
  original = reinterpret_cast<UInt32>(OriginalRenderMain);
  return true;
 }
 UInt32 GetOverwrittenAddr() const { return original; }
};
template<class... T> void Log(const char*, T...) {}
''' + production + r'''
int main()
{
 replaceAllowed = false; DrivingJVO::InitHooks(); assert(!DrivingJVO::s_renderMain && !installs);
 replaceAllowed = true; DrivingJVO::InitHooks(); assert(DrivingJVO::s_renderMain == OriginalRenderMain && installs == 1);
 DrivingJVO::InitHooks(); assert(installs == 1);

 HUDMainMenu hud; Tile root, jvo; liveHud = &hud; hud.tile = &root; jvoTile = &jvo;
 int mainObj = 0;
 auto render = [&]() { assert(DrivingJVO::RenderHook(&mainObj, nullptr) == reinterpret_cast<UInt32>(&mainObj) + 7); };

 //no JVO installed: one read-only lookup when the mask goes up, then no per-frame tile work
 traitRegistered = false;
 render();
 assert(traitLookups == 0 && childScans == 0);
 hidesHitPoints = true; hud.state = HUDMainMenu::kPlayerDisabledControls;
 for (int frame = 0; frame < 120; ++frame) render();
 assert(traitLookups == 1 && childScans == 0 && tileReads == 0 && tileWrites == 0);
 DrivingJVO::Restore();
 assert(traitLookups == 1 && childScans == 0 && tileReads == 0 && jvo.jvoVisible == 1.0f);
 //trait registered by a later hud load mid-ride: still no per-frame lookup
 traitRegistered = true;
 for (int frame = 0; frame < 120; ++frame) render();
 assert(traitLookups == 1 && childScans == 0 && tileReads == 0 && !DrivingJVO::s_promoted);
 //dismount then remount: the next mask edge picks the trait up and promotes
 hidesHitPoints = false; DrivingJVO::Restore(); render();
 assert(traitLookups == 1 && childScans == 0);
 hidesHitPoints = true;
 render();
 assert(traitLookups == 2 && DrivingJVO::s_promoted && jvo.jvoVisible == -1.0f && tileWrites == 1);
 hidesHitPoints = false; DrivingJVO::Restore();
 assert(jvo.jvoVisible == 1.0f && !DrivingJVO::s_promoted);
 tileReads = tileWrites = childScans = 0;

 //on foot: zero tile reads, writes or child scans
 hidesHitPoints = false; hud.state = HUDMainMenu::kNormal;
 render();
 assert(tileReads == 0 && tileWrites == 0 && childScans == 0 && jvo.jvoVisible == 1.0f);

 //driving with HUD hidden: promotes 1 -> -1 before render (works for both JAM per-frame 1 and cached standalone JVO)
 hidesHitPoints = true; hud.state = HUDMainMenu::kPlayerDisabledControls;
 render();
 assert(jvo.jvoVisible == -1.0f && DrivingJVO::s_promoted && tileWrites == 1);
 //cached standalone JVO: steady -1 needs no redundant write
 render();
 assert(jvo.jvoVisible == -1.0f && tileWrites == 1);
 //JAM per-frame write back to 1: promoted again right before render
 jvo.jvoVisible = 1.0f;
 render();
 assert(jvo.jvoVisible == -1.0f && tileWrites == 2);

 //JVO hotkey toggled off (0): never overridden
 jvo.jvoVisible = 0.0f;
 render();
 assert(jvo.jvoVisible == 0.0f && !DrivingJVO::s_promoted && tileWrites == 2);
 //toggled back on (1): promoted again
 jvo.jvoVisible = 1.0f;
 render();
 assert(jvo.jvoVisible == -1.0f && DrivingJVO::s_promoted);

 //every menu/pip-boy/console/config gate restores -1 -> 1 so JVO hides cleanly
 for (int gate = 0; gate < 6; ++gate) {
  jvo.jvoVisible = 1.0f; render(); assert(jvo.jvoVisible == -1.0f);
  switch (gate) {
   case 0: ui.currentMode = 2; break;
   case 1: ui.pipBoyMode = 2; break;
   case 2: consoleOpen = true; break;
   case 3: configOpen = true; break;
   case 4: hud.state = HUDMainMenu::kDialog; break;
   case 5: hud.state = HUDMainMenu::kPause; break;
  }
  render();
  assert(jvo.jvoVisible == 1.0f && !DrivingJVO::s_promoted);
  ui.currentMode = 1; ui.pipBoyMode = 0; consoleOpen = configOpen = false;
  hud.state = HUDMainMenu::kNormal;
 }

 //entering scope while promoted leaves JVO's own -1 (iModeScope=1) untouched
 jvo.jvoVisible = 1.0f; render(); assert(jvo.jvoVisible == -1.0f);
 hud.state = HUDMainMenu::kAimingScope;
 render();
 assert(jvo.jvoVisible == -1.0f && !DrivingJVO::s_promoted);
 hud.state = HUDMainMenu::kNormal;

 //native compass / dismount restores immediately via Restore()
 jvo.jvoVisible = 1.0f; render(); assert(jvo.jvoVisible == -1.0f);
 hidesHitPoints = false;
 DrivingJVO::Restore();
 assert(jvo.jvoVisible == 1.0f && !DrivingJVO::s_promoted);

 //missing JVO tile or missing trait does nothing safely
 hidesHitPoints = true; jvoTile = nullptr;
 render();
 assert(!DrivingJVO::s_promoted);
 jvoTile = &jvo; jvo.hasTrait = false;
 render();
 assert(!DrivingJVO::s_promoted);
 jvo.hasTrait = true;

 //reentrancy during TileFloat does not recurse
 jvo.jvoVisible = 1.0f;
 onWrite = [&]() { DrivingJVO::Restore(); };
 render();
 onWrite = {};
 assert(jvo.jvoVisible == -1.0f && DrivingJVO::s_promoted);
 DrivingJVO::Restore();
 assert(jvo.jvoVisible == 1.0f && !DrivingJVO::s_promoted);

 //a resolved trait is never looked up again
 assert(traitLookups == 2);

 std::puts("driving JVO trait cache and retry edge, render hook, menu/scope/hotkey gates, restore and reentrancy contracts passed");
}
'''

cpp = WORK / 'driving_jvo.cpp'
exe = WORK / 'driving_jvo'
cpp.write_text(code)
subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                '-fno-omit-frame-pointer', str(cpp), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
