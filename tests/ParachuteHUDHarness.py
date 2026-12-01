"""Exercise the production parachute HUD against native tile/controller boundaries."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "build/parachute_hud"
WORK.mkdir(parents=True, exist_ok=True)
source = (ROOT / "drivables/ParachuteRuntime.cpp").read_text() + (ROOT / "drivables/ParachutePresentation.cpp").read_text()

def block(text, marker):
    start = text.index(marker)
    brace = text.index("{", start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]

cache = block((ROOT / "drivables/AircraftDashboard.h").read_text(), "namespace AircraftDashboard")
cache = cache[cache.index("\t\ttemplate<class View>"):]
presentation = block(source, "namespace ParachuteHUD\n")
gate = block(source, "void UpdateParachuteHUD(float dt)")
velocity = block(source, "hkVector4 ChuteVelocity(bhkCharacterController* controller)")

prefix = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <string>
using UInt32 = std::uintptr_t;
using UInt8 = unsigned char;
template<size_t N> void strcpy_s(char (&out)[N], const char* text) {
 assert(strlen(text)<N); std::strcpy(out,text);
}
template<size_t N, class... Args> void sprintf_s(char (&out)[N], const char* fmt, Args... args) {
 int count=std::snprintf(out,N,fmt,args...); assert(count>=0&&size_t(count)<N);
}
struct Tile { std::map<std::string,Tile*> children; std::string text; float visible=0; };
static Tile* root=nullptr;
static int writes=0, lookups=0;
static UInt8* HudRootTile(){return reinterpret_cast<UInt8*>(root);}
static void TileFloat(UInt8* t,const char*,float v){if(t){reinterpret_cast<Tile*>(t)->visible=v;++writes;}}
static void TileString(UInt8* t,const char*,const char* v){assert(t);reinterpret_cast<Tile*>(t)->text=v;++writes;}
static void Log(const char*,...){}
namespace AircraftDashboard {
static Tile* Child(Tile* tile,const char* name){++lookups;auto it=tile->children.find(name);return it==tile->children.end()?nullptr:it->second;}
'''

engine = r'''
struct hkVector4 { float x=0,y=0,z=0,w=0; };
struct hkpCharacterProxy { hkVector4 velocity; };
struct bhkCharacterController { hkpCharacterProxy* refObject=nullptr; hkVector4 velocity; struct { int supportedState=0; } surfaceInfo; };
struct PlayerCharacter {
 UInt32 refID=0x14;bool dead=false,swimming=false;void* actorMover=this;
 bool GetDead(){return dead;}bool IsPlayerSwimming(){return swimming;}
 static PlayerCharacter* GetSingleton();
};
static PlayerCharacter player;
static bool playerPresent=true;
PlayerCharacter* PlayerCharacter::GetSingleton(){return playerPresent?&player:nullptr;}
static bhkCharacterController controller;
static bool controllerPresent=true;
static UInt8* GetCharCtrl(PlayerCharacter*){return controllerPresent?reinterpret_cast<UInt8*>(&controller):nullptr;}
struct InterfaceManager { unsigned currentMode=1; static InterfaceManager* GetSingleton(); };
static InterfaceManager ui;
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
static bool console=false,config=false;
static bool ConsoleIsOpen(){return console;}
namespace ConfigMenu {static bool IsOpen(){return config;}}
static struct {bool driving=false;} s_playerSession;
static bool s_mountPhase=false,s_chuteCutAway=false,s_chuteDiving=false;
enum {kChuteNone,kChuteStocked,kChuteOpen};
enum {kChuteAnimNone,kChuteAnimFreefall,kChuteAnimOpen,kChuteAnimHang,kChuteAnimCrouch};
static int s_chuteState=kChuteOpen,s_chuteAnimSet=kChuteAnimHang;
static float s_chuteFlare=0;
'''

checks = r'''
int main(){
 Tile hud,panel,mode,speed,descent;root=&hud;
 hud.children["vehParachuteHUD"]=&panel;
 panel.children={{"chuteMode",&mode},{"chuteSpeed",&speed},{"chuteDescent",&descent}};
 hkpCharacterProxy proxy;controller.refObject=&proxy;
 constexpr float units=70.0f*.0699219f;
 auto tick=[](){UpdateParachuteHUD(.051f);};
 proxy.velocity.z=-3.5f*units;controller.velocity.z=-1000;
 tick();assert(panel.visible==1&&speed.text=="3.5 m/s"&&descent.text=="3.5 m/s"&&mode.text=="CANOPY");
 int old=writes;tick();assert(writes==old);
 old=lookups;UpdateParachuteHUD(.001f);assert(lookups==old);
 proxy.velocity.z=-8*units;s_chuteAnimSet=kChuteAnimCrouch;tick();
 assert(speed.text=="8.0 m/s"&&descent.text=="8.0 m/s"&&mode.text=="FAST DESCENT");
 proxy.velocity.x=6*units;tick();assert(speed.text=="10.0 m/s"&&descent.text=="8.0 m/s");
 s_chuteFlare=1;proxy.velocity={0,0,-1.5f*units,0};tick();
 assert(mode.text=="FLARE"&&descent.text=="1.5 m/s");s_chuteFlare=0;
 s_chuteState=kChuteStocked;s_chuteAnimSet=kChuteAnimFreefall;s_chuteDiving=true;tick();assert(mode.text=="DIVE");
 s_chuteDiving=false;s_chuteCutAway=true;tick();assert(mode.text=="CUT AWAY");
 s_chuteCutAway=false;tick();assert(mode.text=="FREEFALL");
 proxy.velocity={0,0,2*units,0};tick();assert(speed.text=="2.0 m/s"&&descent.text=="0.0 m/s");
 proxy.velocity.x=std::numeric_limits<float>::quiet_NaN();tick();assert(speed.text=="-- m/s"&&descent.text=="-- m/s");
 proxy.velocity.x=std::numeric_limits<float>::infinity();tick();assert(speed.text=="-- m/s");
 proxy.velocity={0,0,-10000*units,0};tick();assert(speed.text=="-- m/s");
 controller.refObject=nullptr;controller.velocity={0,0,-3.5f*units,0};tick();assert(speed.text=="3.5 m/s");
 for(bool* flag:{&console,&config,&s_playerSession.driving,&s_mountPhase,&player.dead,&player.swimming}){
  *flag=true;tick();assert(panel.visible==0);*flag=false;tick();assert(panel.visible==1);
 }
 ui.currentMode=2;tick();assert(panel.visible==0);ui.currentMode=1;tick();assert(panel.visible==1);
 for(int support:{1,2}){controller.surfaceInfo.supportedState=support;tick();assert(panel.visible==0);controller.surfaceInfo.supportedState=0;tick();}
 controllerPresent=false;tick();assert(panel.visible==0);controllerPresent=true;tick();
 playerPresent=false;tick();assert(panel.visible==0);playerPresent=true;tick();
 s_chuteState=kChuteNone;s_chuteAnimSet=kChuteAnimNone;tick();assert(panel.visible==0);
 old=lookups;tick();assert(lookups==old);
 s_chuteState=kChuteOpen;tick();assert(panel.visible==1);
 ParachuteHUD::Hide();assert(panel.visible==0);tick();assert(panel.visible==1);
 Tile replacement,newMode,newSpeed,newDescent;
 replacement.children={{"chuteMode",&newMode},{"chuteSpeed",&newSpeed},{"chuteDescent",&newDescent}};
 hud.children["vehParachuteHUD"]=&replacement;tick();assert(replacement.visible==1&&newSpeed.text=="3.5 m/s");
 hud.children.clear();tick();assert(!ParachuteHUD::cache.valid);
 hud.children["vehParachuteHUD"]=&replacement;replacement.children.erase("chuteDescent");tick();assert(replacement.visible==0);
 replacement.children["chuteDescent"]=&newDescent;tick();assert(replacement.visible==1);
 root=nullptr;tick();assert(!ParachuteHUD::cache.valid);
 root=&hud;tick();assert(replacement.visible==1);
 puts("PASS parachute HUD: measured proxy speed, units, finite bounds, cached writes, cadence, lifecycle and rebuilt/missing tiles");
}
'''

unit = WORK / "harness.cpp"
unit.write_text(prefix + cache + engine + '\nbool ChutePlayerDriving(){return s_playerSession.driving;}\nbool ChutePlayerMounting(){return s_mountPhase!=0;}\n' + velocity + presentation + gate + checks)
binary = WORK / "harness"
subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                "-fno-omit-frame-pointer", "-no-pie", str(unit), "-o", str(binary)], check=True)
subprocess.run([str(binary)], check=True)
