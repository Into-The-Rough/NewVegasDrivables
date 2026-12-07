"""Exercise the boat/plane compass hook and HUD restore against native state contracts."""

from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/boat_hud_20260913'
WORK.mkdir(parents=True, exist_ok=True)
source = (ROOT / 'Drivables.cpp').read_text()
runtime = (ROOT / 'drivables/DrivingHUD.cpp').read_text()
sdk = (ROOT / 'nvse/GameUI.h').read_text()
hud = sdk[sdk.index('class HUDMainMenu :'):]
flags = re.search(r'enum VisibilityFlags\s*\{.*?\};', hud, re.S).group()
states = re.search(r'enum HUDStates\s*\{.*?\};', hud, re.S).group()
start = runtime.index('\tnamespace DrivingCompass\n')
end = runtime.index('\n\tnamespace BicycleHUD', start)
production = runtime[start:end] + '\nusing namespace DrivingHUD;\n'
start = source.index('\tstatic void HideDrivingHUD()')
end = source.index('\n\tstatic void HideDashboard()', start)
production += source[start:end]

prefix = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#define __thiscall
#define __fastcall
using UInt32 = std::uintptr_t;
using SInt32 = std::int32_t;
constexpr UInt32 kTileValue_visible = 0xFA3;
struct Tile {};
struct HUDMainMenu {
''' + flags + states + r'''
 UInt32 visibilityFlags=0, visibilityOverrides=0, state=kNormal;
 Tile* tile118=nullptr;
 static HUDMainMenu* Get();
 static void UpdateVisibilityState();
};
static HUDMainMenu* liveHud=nullptr;
static int recalculations=0, calls=0, installs=0;
static bool replaceAllowed=true;
static UInt32 originalAddress=0, lastTrait=0;
static SInt32 lastValue=0;
static Tile* lastTile=nullptr;
static UInt32 Original(Tile* tile, UInt32 trait, SInt32 value) {
 ++calls;lastTile=tile;lastTrait=trait;lastValue=value;return 0x1234;
}
struct CallDetour {
 UInt32 original=0;
 bool ReplaceCall(UInt32 source, UInt32) {
  assert(source==0x771D6D);
  if(!replaceAllowed)return false;
  ++installs;original=originalAddress;return true;
 }
 UInt32 GetOverwrittenAddr()const{return original;}
};
void Log(const char*,...) {}
HUDMainMenu* HUDMainMenu::Get(){return liveHud;}
void HUDMainMenu::UpdateVisibilityState(){++recalculations;}
struct Config { bool boat=false,fixedWing=false,bicycle=false,motorcycle=false;
 bool hoverBike=false,hoverRigidFlight=false,rotorcraftPresentation=false,riderLimbs=true;
 UInt32 vtol=0,drivingNativeCompass=0; float driveLegs=0,driveArms=0,steerArms=0,mountLegs=0; };
static Config s_cfg, s_defaults;
static int jvoRestores=0;
namespace DrivingJVO { void Restore(){++jvoRestores;} }
namespace RideTransitionAccess { const Config& DefaultConfig(){return s_defaults;} }
''' + ''.join(re.search(r'\tinline bool ' + name + r'\(.*?\n\t\}', (ROOT / 'drivables/Config.h').read_text(), re.S).group() + '\n'
              for name in ('UsesRotorcraftPresentation', 'IsVtolAircraft'))

suffix = r'''
int main() {
 originalAddress=(UInt32)Original;
 replaceAllowed=false;DrivingCompass::InitHooks();assert(!DrivingCompass::s_setVisible && !installs);
 replaceAllowed=true;DrivingCompass::InitHooks();assert(DrivingCompass::s_setVisible==Original && installs==1);
 DrivingCompass::InitHooks();assert(installs==1);
 HUDMainMenu hud;Tile hitPoints,other;liveHud=&hud;hud.tile118=&hitPoints;
 auto invoke=[&](SInt32 value=0,UInt32 trait=kTileValue_visible,Tile* tile=nullptr) {
  assert(DrivingCompass::SetHitPointsVisible(tile?tile:&hitPoints,nullptr,trait,value)==0x1234);
  assert(lastTrait==trait && lastTile==(tile?tile:&hitPoints));
 };
 constexpr UInt32 all=0x1FFFF;
 //the xp meter shows on every ride
 static_assert(!(kDrivingHUDMask & HUDMainMenu::kXpMeter));
 s_cfg.boat=true;hud.visibilityOverrides=all;
 HideDrivingHUD();assert(DrivingCompass::active && s_drivingHUDHidden);
 assert(hud.visibilityOverrides==(all & ~(kDrivingHUDMask & ~HUDMainMenu::kHitPoints)));
 int updates=recalculations;HideDrivingHUD();assert(recalculations==updates);
 //native disabled-controls mode removes hp before applying visibility overrides
 hud.state=HUDMainMenu::kPlayerDisabledControls;hud.visibilityFlags=0x1514;
 invoke();assert(lastValue==HUDMainMenu::kHitPoints && hud.visibilityFlags==(0x1514|HUDMainMenu::kHitPoints));
 for(auto state:{HUDMainMenu::kPause,HUDMainMenu::kLoading,HUDMainMenu::kPipBoy,
   HUDMainMenu::kDialog,HUDMainMenu::kVATSMenu,HUDMainMenu::kContainer}) {
  hud.state=state;hud.visibilityFlags=0;invoke();assert(!lastValue && !hud.visibilityFlags);
 }
 hud.state=HUDMainMenu::kNormal;invoke(2);assert(lastValue==2);
 hud.state=HUDMainMenu::kPlayerDisabledControls;hud.visibilityFlags=0;
 invoke(0,kTileValue_visible,&other);assert(!lastValue && !hud.visibilityFlags);
 invoke(0,0xFA9);assert(!lastValue && !hud.visibilityFlags);
 hud.visibilityOverrides&=~HUDMainMenu::kHitPoints;invoke();assert(!lastValue && !hud.visibilityFlags);
 RestoreDrivingHUD();assert(!DrivingCompass::active && !s_drivingHUDHidden);
 assert(hud.visibilityOverrides==(all & ~HUDMainMenu::kHitPoints));
 //an initially hidden compass stays hidden through boarding and leaving
 HideDrivingHUD();invoke();assert(!lastValue);RestoreDrivingHUD();
 assert(hud.visibilityOverrides==(all & ~HUDMainMenu::kHitPoints));
 //a road ride still suppresses hp/compass and restores the original enabled bits
 s_cfg.boat=false;hud.visibilityOverrides=all;HideDrivingHUD();
 assert(!DrivingCompass::active && DrivingHUD::HidesHitPoints() && hud.visibilityOverrides==(all & ~kDrivingHUDMask));
 assert(hud.visibilityOverrides & HUDMainMenu::kXpMeter);
 invoke();assert(!lastValue);
 //live toggle of native compass restores and re-hides with HitPoints kept
 s_cfg.drivingNativeCompass=1;DrivingHUD::Refresh(s_cfg);
 assert(DrivingCompass::active && !DrivingHUD::HidesHitPoints());
 assert(hud.visibilityOverrides==(all & ~(kDrivingHUDMask & ~HUDMainMenu::kHitPoints)));
 hud.state=HUDMainMenu::kPlayerDisabledControls;hud.visibilityFlags=0x1514;
 invoke();assert(lastValue==HUDMainMenu::kHitPoints);
 s_cfg.drivingNativeCompass=0;DrivingHUD::Refresh(s_cfg);
 assert(!DrivingCompass::active && DrivingHUD::HidesHitPoints());
 assert(hud.visibilityOverrides==(all & ~kDrivingHUDMask));
 RestoreDrivingHUD();assert(hud.visibilityOverrides==all && jvoRestores>=3);
 //a pedalled bicycle keeps its action points, a motorcycle does not
 s_cfg.bicycle=true;HideDrivingHUD();assert(hud.visibilityOverrides & HUDMainMenu::kActionPoints);RestoreDrivingHUD();
 s_cfg.motorcycle=true;HideDrivingHUD();assert(!(hud.visibilityOverrides & HUDMainMenu::kActionPoints));RestoreDrivingHUD();
 s_cfg.bicycle=s_cfg.motorcycle=false;assert(hud.visibilityOverrides==all);
 //a ride slowed by crippled limbs keeps the limb indicator, unless limb effects are off
 s_cfg.driveLegs=0.5f;HideDrivingHUD();assert(hud.visibilityOverrides & HUDMainMenu::kCrippledLimbIndicator);RestoreDrivingHUD();
 s_defaults.riderLimbs=false;HideDrivingHUD();assert(!(hud.visibilityOverrides & HUDMainMenu::kCrippledLimbIndicator));RestoreDrivingHUD();
 s_defaults.riderLimbs=true;s_cfg.driveLegs=0;assert(hud.visibilityOverrides==all);
 //a vtol aircraft shows the compass like a plane
 s_cfg.hoverBike=s_cfg.hoverRigidFlight=true;s_cfg.vtol=1;HideDrivingHUD();assert(DrivingCompass::active);RestoreDrivingHUD();
 s_cfg.hoverBike=s_cfg.hoverRigidFlight=false;s_cfg.vtol=0;
 //the plane uses the same native compass group and honours menu/override gates
 s_cfg.fixedWing=true;HideDrivingHUD();assert(DrivingCompass::active);
 assert(hud.visibilityOverrides==(all & ~(kDrivingHUDMask & ~HUDMainMenu::kHitPoints)));
 hud.state=HUDMainMenu::kPlayerDisabledControls;invoke();assert(lastValue==HUDMainMenu::kHitPoints);
 hud.state=HUDMainMenu::kPipBoy;hud.visibilityFlags=0;invoke();assert(!lastValue&&!hud.visibilityFlags);
 RestoreDrivingHUD();assert(hud.visibilityOverrides==all);
 s_cfg.fixedWing=false;
 //teardown with no hud leaves no boat flag for the next menu instance
 s_cfg.boat=true;HideDrivingHUD();liveHud=nullptr;RestoreDrivingHUD();
 assert(!DrivingCompass::active && !s_drivingHUDHidden);invoke(7);assert(lastValue==7);
 HideDrivingHUD();assert(!DrivingCompass::active && !s_drivingHUDHidden);
 assert(calls>10);
 std::puts("boat/plane compass native-state and HUD restoration contracts passed");
}
'''

path = WORK / 'boat_hud_harness.cpp'
path.write_text('#include <initializer_list>\n' + prefix + production + suffix)
exe = WORK / 'boat_hud_harness'
subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                '-fno-omit-frame-pointer', str(path), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
