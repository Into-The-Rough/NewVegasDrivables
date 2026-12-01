"""Exercise production bicycle HUD hooks against the native visibility-state contract."""
from pathlib import Path
import os
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/cycle_hud_20260916"
OUT.mkdir(parents=True, exist_ok=True)
source = Path(os.environ.get("CYCLE_HUD_SOURCE", ROOT / "Drivables.cpp")).read_text()
sdk = (ROOT / "nvse/GameUI.h").read_text().split("class HUDMainMenu :", 1)[1]
enums = "\n".join(re.search(r"enum " + name + r"\s*\{.*?\};", sdk, re.S).group()
                  for name in ("VisibilityFlags", "HUDStates"))
runtime = source if "CYCLE_HUD_SOURCE" in os.environ else (ROOT / 'drivables/DrivingHUD.cpp').read_text()
match = re.search(r"\tnamespace BicycleHUD\n\t\{.*?\n\t\}", runtime, re.S)
production = match.group() if match else "namespace BicycleHUD {void InitHooks(){} void Update(){}}"
if 'DrivingHudAccess::BicycleMovementOwned' in production:
    gate = re.search(r'\t\tbool BicycleMovementOwned\(\)\n\t\t\{.*?\n\t\t\}', source, re.S).group()
    seat = 'bool PassengerSeated(){return passengerSeat;}\n' if 'DrivingHudAccess::PassengerSeated' in production else ''
    production = 'namespace DrivingHudAccess {\n' + gate + '\n' + seat + '}\n' + production
if match:
    update = source[source.index("\n\tvoid Update()\n"):]
    assert update.index("BicycleHUD::Update();") < update.index("if (!std::isfinite(dt)")
    assert "\t\tBicycleHUD::InitHooks();" in source

fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#define __thiscall
#define __fastcall
using UInt32=std::uintptr_t;
struct Tile {bool visible=false;};
struct HUDMainMenu {
''' + enums + r'''
 UInt32 visibilityFlags=0x1FFFF,visibilityOverrides=0x1FFFF,state=kNormal;
 Tile* tile=nullptr;
 static HUDMainMenu* Get();static void UpdateVisibilityState();
};
HUDMainMenu* liveHud=nullptr;
struct InterfaceManager {unsigned currentMode=1;static InterfaceManager* GetSingleton();} ui;
bool haveUI=true,console=false,config=false;
InterfaceManager* InterfaceManager::GetSingleton(){return haveUI?&ui:nullptr;}
HUDMainMenu* HUDMainMenu::Get(){return liveHud;}
bool ConsoleIsOpen(){return console;}
namespace ConfigMenu {bool IsOpen(){return config;}}
struct PlayerCharacter {
 enum {kControlFlag_Movement=1,kControlFlag_RolloverText=32};
 unsigned pcControlFlags=0;static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
unsigned s_savedControlFlags=0;
bool passengerSeat=false;
struct Config {bool bicycle=true,motorcycle=false,livingMount=false;};
struct VehicleSessionState {bool driving=false,driveActive=false;Config cfg;};
VehicleSessionState s_playerSession,aiSession;VehicleSessionState* s_cur=&s_playerSession;
using Hook=bool(*)(PlayerCharacter*,void*,UInt32);
Hook installed[2]={};unsigned calls[2]={},installs[2]={};
bool allowed[2]={};bool reenter=false;
unsigned refreshes=0,logs=0;
std::function<void()> onQuery,onRefresh;
bool OriginalA(PlayerCharacter* pc,UInt32 mask){++calls[0];if(onQuery)onQuery();return (pc->pcControlFlags&mask)!=0;}
bool OriginalB(PlayerCharacter* pc,UInt32 mask){++calls[1];if(onQuery)onQuery();return (pc->pcControlFlags&mask)!=0;}
struct CallDetour {
 UInt32 original=0;
 bool ReplaceCall(UInt32 site,UInt32 hook){
  assert(site==0x771836 || site==0x771902);unsigned i=site==0x771836?0:1;
  if(!allowed[i])return false;++installs[i];installed[i]=(Hook)hook;
  original=i?(UInt32)OriginalB:(UInt32)OriginalA;return true;
 }
 UInt32 GetOverwrittenAddr()const{return original;}
};
template<class... T>void Log(const char*,T...){++logs;}
bool Query(unsigned i,PlayerCharacter* pc,UInt32 mask){
 return installed[i]?installed[i](pc,nullptr,mask):(i?OriginalB:OriginalA)(pc,mask);
}
'''

cases = r'''
void HUDMainMenu::UpdateVisibilityState(){
 ++refreshes;if(!liveHud)return;
 //pc 0x771700 opens the hud root, then evaluates both walking-control queries
 liveHud->tile->visible=true;
 UInt32 state=kNormal;
 if(console || config || ui.currentMode!=1)state=kPipBoy;
 else if(Query(0,&player,PlayerCharacter::kControlFlag_Movement))state=kPlayerDisabledControls;
 if(Query(1,&player,PlayerCharacter::kControlFlag_Movement))state=kPlayerDisabledControls;
 liveHud->state=state;
 liveHud->visibilityFlags=(state==kNormal?0x1FFFFu:state==kPlayerDisabledControls?0x1514u:0x100u)
  &liveHud->visibilityOverrides;
 if(onRefresh)onRefresh();if(reenter)BicycleHUD::Update();
}
bool visible(){return liveHud && liveHud->tile->visible
 && (liveHud->visibilityFlags&(HUDMainMenu::kActionPoints|HUDMainMenu::kHitPoints))==3;}
int main(){
 HUDMainMenu hud;Tile root;liveHud=&hud;hud.tile=&root;
 s_playerSession.driving=s_playerSession.driveActive=true;player.pcControlFlags=1;
 BicycleHUD::InitHooks();assert(!installed[0] && !installed[1]);
 allowed[0]=true;BicycleHUD::InitHooks();HUDMainMenu::UpdateVisibilityState();assert(!visible());
 allowed[1]=true;BicycleHUD::InitHooks();bool baseline=!installed[0];
 if(!baseline){assert(installs[0]==1 && installs[1]==1);BicycleHUD::InitHooks();assert(installs[0]==1 && installs[1]==1);}
 BicycleHUD::Update();console=true;HUDMainMenu::UpdateVisibilityState();BicycleHUD::Update();assert(!visible());
 root.visible=false;console=false;HUDMainMenu::UpdateVisibilityState();BicycleHUD::Update();
 bool consoleRestored=visible();printf("console close: full HUD %s\n",consoleRestored?"visible":"MISSING");
 s_playerSession.driving=s_playerSession.driveActive=false;BicycleHUD::Update();assert(!visible());
 player.pcControlFlags=0;HUDMainMenu::UpdateVisibilityState();assert(visible());
 s_playerSession.driving=s_playerSession.driveActive=true;player.pcControlFlags=1;root.visible=false;
 HUDMainMenu::UpdateVisibilityState();BicycleHUD::Update();
 bool remountRestored=visible();printf("fall / remount: full HUD %s\n",remountRestored?"visible":"MISSING");
 fflush(stdout);assert(consoleRestored && remountRestored && player.pcControlFlags==1);
 unsigned before=refreshes;
 for(unsigned i=0;i<1000;++i)BicycleHUD::Update();assert(refreshes==before);
 //console closes after native recalculation, with no intervening game-loop tick
 console=true;HUDMainMenu::UpdateVisibilityState();assert(!visible());
 console=false;BicycleHUD::Update();assert(visible());
 for(unsigned repeat=0;repeat<12;++repeat){
  console=true;BicycleHUD::Update();assert(!visible());console=false;BicycleHUD::Update();assert(visible());
  s_playerSession.driving=false;BicycleHUD::Update();assert(!visible());
  s_playerSession.driving=true;BicycleHUD::Update();assert(visible());
 }
 for(unsigned gate=0;gate<8;++gate){
  switch(gate){case 0:ui.currentMode=2;break;case 1:config=true;break;
   case 2:haveUI=false;break;case 3:s_playerSession.driveActive=false;break;
   case 4:s_playerSession.cfg.bicycle=false;break;case 5:s_playerSession.cfg.motorcycle=true;break;
   case 6:s_playerSession.cfg.livingMount=true;break;case 7:s_savedControlFlags=1;break;}
  HUDMainMenu::UpdateVisibilityState();BicycleHUD::Update();assert(!visible());
  ui.currentMode=1;config=false;haveUI=true;s_savedControlFlags=0;
  s_playerSession.driveActive=true;s_playerSession.cfg={};BicycleHUD::Update();assert(visible());
 }
 s_cur=&aiSession;aiSession={};BicycleHUD::Update();HUDMainMenu::UpdateVisibilityState();assert(visible());
 s_playerSession.driving=false;aiSession.driving=aiSession.driveActive=true;
 BicycleHUD::Update();HUDMainMenu::UpdateVisibilityState();assert(!visible());
 s_playerSession.driving=true;BicycleHUD::Update();assert(visible());
 hud.visibilityOverrides&=~HUDMainMenu::kActionPoints;HUDMainMenu::UpdateVisibilityState();BicycleHUD::Update();
 assert(!visible() && !(hud.visibilityOverrides&HUDMainMenu::kActionPoints));
 hud.visibilityOverrides|=HUDMainMenu::kActionPoints;HUDMainMenu::UpdateVisibilityState();assert(visible());
 for(unsigned i=0;i<2;++i){
  auto a=calls[0],b=calls[1];assert(!Query(i,&player,1));
  assert(calls[0]==a+(i==0) && calls[1]==b+(i==1));
  PlayerCharacter other;other.pcControlFlags=1;assert(Query(i,&other,1));
  player.pcControlFlags=32;assert(Query(i,&player,32));assert(!Query(i,&player,1));
  player.pcControlFlags=1;
 }
 liveHud=nullptr;BicycleHUD::Update();liveHud=&hud;Tile rebuilt;hud.tile=&rebuilt;
 BicycleHUD::Update();assert(visible());
 onQuery=[](){s_playerSession.driving=false;};assert(Query(0,&player,1));onQuery={};
 BicycleHUD::Update();s_playerSession.driving=true;reenter=true;BicycleHUD::Update();assert(visible());
 //if a later plugin keeps its own hidden mode, attempt one repair without a per-frame loop
 BicycleHUD::Update();reenter=false;onRefresh=[&](){hud.state=HUDMainMenu::kPlayerDisabledControls;hud.visibilityFlags=0;};
 HUDMainMenu::UpdateVisibilityState();before=refreshes;
 for(unsigned i=0;i<1000;++i)BicycleHUD::Update();assert(refreshes==before+1 && !visible());
 onRefresh={};console=true;BicycleHUD::Update();console=false;BicycleHUD::Update();assert(visible());
 s_playerSession.driving=false;player.pcControlFlags=0;BicycleHUD::Update();assert(visible());
 //a passenger seat gives up the walking controls and keeps the fight's hud, on foot again the restriction hides it
 player.pcControlFlags=1;HUDMainMenu::UpdateVisibilityState();BicycleHUD::Update();assert(!visible());
 passengerSeat=true;BicycleHUD::Update();assert(visible() && !Query(0,&player,1) && !Query(1,&player,1));
 console=true;BicycleHUD::Update();assert(!visible());console=false;BicycleHUD::Update();assert(visible());
 passengerSeat=false;BicycleHUD::Update();assert(!visible() && Query(0,&player,1));
 puts("PASS full bicycle HUD lifecycle, console/menu gates, original chains, native overrides, UI rebuild, reentry and bounded repair");
}
'''

cpp, exe = OUT / "cycle_hud.cpp", OUT / "cycle_hud"
cpp.write_text(fixture + production + cases)
subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                "-fno-omit-frame-pointer", str(cpp), "-o", str(exe)], check=True)
subprocess.run([str(exe)], check=True)
