"""Exercise production input routing and HUD teardown; native map/menu rendering stays untested."""
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/driving_map_20260917'
WORK.mkdir(parents=True, exist_ok=True)
source = (ROOT / 'Drivables.cpp').read_text()
map_source = (ROOT / 'drivables/DrivingMap.cpp').read_text()
start = map_source.index('\tnamespace DrivingMap\n')
code = map_source[start:map_source.index('\n\t\tvoid InitHooks()', start)] + '\n}\n'
access = 'namespace DrivingHudAccess {\n' + '\n'.join(
    re.search(r'\t\t(?:bool|UInt32) ' + name + r'\(\) \{[^\n]*\}', source).group()
    for name in ['Driving', 'VehicleID']) + ('\nbool FlyingVehicle() { return s_playerSession.driving && s_playerSession.aircraft; }\n'
    'bool ChartVehicle() { return FlyingVehicle() || (s_playerSession.driving && s_playerSession.tracked); }\n}\n')
flying = source[source.index('\t\tbool FlyingVehicle()'):]
flying = flying[:flying.index('\n\t\t}\n') + 4]
#the map keeps the pip-boy control only on fixed-wing and rotorcraft rides
assert 's_playerSession.cfg.fixedWing' in flying and 'IsVtolAircraft(s_playerSession.cfg)' in flying
#a tank opens the same chart as an aircraft
chart = source[source.index('\t\tbool ChartVehicle()'):]
chart = ' '.join(chart[:chart.index('\n\t\t}\n') + 4].split())
assert 'return FlyingVehicle() || (s_playerSession.driving && s_playerSession.cfg.tracked != 0);' in chart
assert 'DrivingHudAccess::FlyingVehicle()' in code and 'DrivingHudAccess::Driving()' not in code
assert 'MountedPipboy' not in source
assert '0x70EB04' not in source
assert not re.search(r'pipBoyMode\s*=(?!=)', source)

prefix = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <map>
#include <limits>
#include "drivables/DrivingMapPolicy.h"
#define __thiscall
#define __fastcall
#define sprintf_s std::sprintf
using UInt8=unsigned char; using UInt32=unsigned; using SInt32=int;
enum {eCtrlID_MenuMode=14, kKeyState_Held=0, kKeyState_Pressed=1, kKeyState_Released=2};
struct CallDetour {};
struct NiVector3 {float x=0,y=0,z=0;};
struct TESWorldSpace {
 struct Pair {int X,Y;};
 struct MapData {Pair usableDimensions{1024,1024},cellNWCoordinates{-10,9},cellSECoordinates{9,-10};} data;
 UInt32 refID=60; const char* texture="native-world.dds"; int transforms=0;
 const MapData* GetMapData(){return &data;}
 const char* GetMapTexture(){return texture;}
 void ToMapPosition(NiVector3& p){++transforms; p.x+=4096;}
};
struct Cell {TESWorldSpace* worldSpace=nullptr;};
struct PlayerCharacter {
 Cell* parentCell=nullptr; NiVector3 position,rotation; bool dead=false;
 bool GetDead(){return dead;} static PlayerCharacter* GetSingleton();
};
struct InterfaceManager {
 unsigned currentMode=1,pipBoyMode=0; static InterfaceManager* GetSingleton();
};
PlayerCharacter* pcInstance=nullptr; InterfaceManager* uiInstance=nullptr;
PlayerCharacter* PlayerCharacter::GetSingleton(){return pcInstance;}
InterfaceManager* InterfaceManager::GetSingleton(){return uiInstance;}
static struct {bool driving=true, aircraft=true, tracked=false; UInt32 vehRefID=42;} s_playerSession;
static bool configOpen=false,consoleOpen=false;
namespace ConfigMenu {bool IsOpen(){return configOpen;}}
bool ConsoleIsOpen(){return consoleOpen;}
static bool haveHud=true,haveTile=true; static int nativeCalls[3]={};
static std::map<std::string,float> values;
static std::map<std::string,std::string> strings;
void Log(const char*,...){}
UInt8* HudRootTile(){return haveHud?(UInt8*)1:nullptr;}
template<class T> T ThisCall(UInt32 address,UInt8* root,const char* name){
 assert(address==0xA03DA0 && root==(UInt8*)1 && !strcmp(name,"vehDrivingMap"));
 return haveTile?(T)2:nullptr;
}
void TileFloat(UInt8* tile,const char* key,float value){if(tile) values[key]=value;}
void TileString(UInt8* tile,const char* key,const char* value){if(tile) strings[key]=value;}
void ControlPushText(unsigned control,char(&text)[256]){assert(control==14); strcpy(text,"[mapped input]");}
struct OSInputGlobals {int result=0; bool dropRide=false;};
template<unsigned Site> SInt32 NativeControl(OSInputGlobals* input,UInt32,UInt32){
 ++nativeCalls[Site]; if(input->dropRide)s_playerSession.driving=false; return input->result;
}
using Drivables::DrivingMap::MapPoint;
using Drivables::DrivingMap::Project;
'''
suffix = r'''
int main(){
 using namespace DrivingMap;
 MapPoint point;
 assert(Project(-40960,40960,-10,9,9,-10,point) && point.x==0.1015625f && point.y==0.1015625f);
 assert(Project(40960,-40960,-10,9,9,-10,point) && point.x==0.8984375f && point.y==0.8984375f);
 assert(Project(0,0,-10,9,9,-10,point) && point.x==0.5f && point.y==0.5f);
 assert(Project(-20480,20480,-10,9,9,-10,point) && point.x==0.30078125f && point.y==0.30078125f);
 assert(Project(1e8f,0,-10,9,9,-10,point) && !point.inside);
 assert(!Project(0,0,10,9,-10,-10,point));
 assert(!Project(0,0,-10,-10,9,9,point));
 assert(!Project(std::numeric_limits<float>::quiet_NaN(),0,-10,9,9,-10,point));
 InterfaceManager ui; uiInstance=&ui; PlayerCharacter pc; pcInstance=&pc;
 TESWorldSpace world; Cell cell; cell.worldSpace=&world; pc.parentCell=&cell;
 pc.rotation.z=1.25f;
 OSInputGlobals input;
 s_original[0]=NativeControl<0>; s_original[1]=NativeControl<1>; s_original[2]=NativeControl<2>;
 input.result=7;
 //each call site chains its own target exactly once, preserving the full integer result on foot
 s_playerSession.driving=false;
 assert(ReadControl<0>(&input,nullptr,14,2)==7 && nativeCalls[0]==1);
 assert(ReadControl<1>(&input,nullptr,14,1)==7 && nativeCalls[1]==1);
 assert(ReadControl<2>(&input,nullptr,14,0)==7 && nativeCalls[2]==1);
 assert(!s_pending);
 s_playerSession.driving=true;
 //a car, bike or horse leaves the pip-boy control to the native menu
 s_playerSession.aircraft=false; input.result=1;
 assert(ReadControl<1>(&input,nullptr,14,1)==1 && !s_pending); Update(); assert(!s_open);
 s_playerSession.aircraft=true;
 //a suppressed/remapped device's zero result cannot open the overlay
 input.result=0; ReadControl<1>(&input,nullptr,14,1); Update(); assert(!s_open);
 input.result=1;
 assert(ReadControl<1>(&input,nullptr,14,1)==0); Update();
 assert(s_open && values["visible"]==1 && strings["filename"]=="native-world.dds");
 assert(strings["string"].find("[mapped input]")!=std::string::npos);
 assert(values["user0"]>0.5f && values["user1"]==0.5f && values["user2"]==-1.25f);
 assert(world.transforms==1 && ui.currentMode==1 && ui.pipBoyMode==0);
 for(int i=0;i<10;++i) {ReadControl<2>(&input,nullptr,14,0); Update(); assert(s_open);}
 ReadControl<0>(&input,nullptr,14,2); Update(); assert(s_open && !s_pending);
 ReadControl<1>(&input,nullptr,14,1); Update(); assert(!s_open && values["visible"]==0);
 //pause, native pip-boy, config menu, console, dismount and world reset all dismiss the hud
 for(int reason=0;reason<6;++reason){
  ReadControl<1>(&input,nullptr,14,1); Update(); assert(s_open);
  if(reason==0)ui.currentMode=2;
  if(reason==1)ui.pipBoyMode=1;
  if(reason==2)configOpen=true;
  if(reason==3)consoleOpen=true;
  if(reason==4)s_playerSession.driving=false;
  if(reason==5)Reset();
  Update(); assert(!s_open && values["visible"]==0);
  if(reason<5)assert(ReadControl<1>(&input,nullptr,14,1)==1 && !s_pending);
  ui.currentMode=1; ui.pipBoyMode=0; configOpen=consoleOpen=false; s_playerSession.driving=true;
 }
 //no pointer captured before the original is reused after it can change session state
 input.dropRide=true; assert(ReadControl<1>(&input,nullptr,14,1)==1 && !s_pending);
 input.dropRide=false; s_playerSession.driving=true;
 haveTile=false; ReadControl<1>(&input,nullptr,14,1); Update(); assert(!s_open);
 haveTile=true; cell.worldSpace=nullptr; ReadControl<1>(&input,nullptr,14,1); Update(); assert(!s_open);
 cell.worldSpace=&world; world.texture=""; ReadControl<1>(&input,nullptr,14,1); Update(); assert(!s_open);
 world.texture="native-world.dds"; ReadControl<1>(&input,nullptr,14,1); Update(); assert(s_open);
 ++s_playerSession.vehRefID; Update(); assert(!s_open && values["visible"]==0);
 uiInstance=nullptr; assert(ReadControl<1>(&input,nullptr,14,1)==1);
 uiInstance=&ui; pcInstance=nullptr; assert(ReadControl<1>(&input,nullptr,14,1)==1);
 //a tank opens the chart with its drive controls
 pcInstance=&pc; s_playerSession.aircraft=false; s_playerSession.tracked=true;
 assert(ReadControl<1>(&input,nullptr,14,1)==0); Update();
 assert(s_open && strings["string"].find("drive controls")!=std::string::npos);
 ReadControl<1>(&input,nullptr,14,1); Update(); assert(!s_open);
 s_playerSession.tracked=false; assert(ReadControl<1>(&input,nullptr,14,1)==1 && !s_pending);
 std::puts("driving map: input chaining, toggle/hold/release, teardown, tank chart and native chart projection passed");
}
'''
path = WORK / 'driving_map_harness.cpp'
path.write_text(prefix + access + code + suffix)
exe = WORK / 'driving_map_harness'
subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                '-fno-omit-frame-pointer', '-I', str(ROOT), str(path), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
xml = (ROOT / 'mod/menus/prefabs/Drivables/DrivablesMap.xml').read_text()
tree = ET.fromstring(xml.replace('&nosystemcolor;', '0'))
assert tree.attrib['name']=='vehDrivingMap' and tree.findtext('visible')=='0'
assert tree.find("image[@name='vehMapPlayer']/rotateangle/copy").attrib['trait']=='user2'
assert tree.find("image[@name='vehMapPlayer']/filename").text==r'Interface\Icons\Misc\glow_cursor.dds'
assert not tree.findall('.//hotrect') and not tree.findall('.//menu')
print('UIO map XML parsed; no menu or mouse-capture tiles')
