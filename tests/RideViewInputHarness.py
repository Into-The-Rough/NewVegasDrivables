"""Replay the production action evaluator and suppression routing without the game."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/RideControls.cpp').read_text()
def function(signature):
    start = source.index(signature)
    while ';' in source[start:source.index('{', start)]:
        start = source.index(signature, start + 1)
    opening = source.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]
prefix = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "drivables/RideControlsPolicy.h"
#include "drivables/RideViewPolicy.h"
using UInt8=unsigned char;using UInt16=unsigned short;using UInt32=unsigned;using ControlCode=unsigned;
constexpr unsigned MAX_CONTROL_BIND=28;
struct PlayerCharacter {float killCamTimer=0;static PlayerCharacter* GetSingleton(){static PlayerCharacter player;return &player;}};
enum {kXboxCtrl_LT=16,kXboxCtrl_RT=17,kXboxCtrl_LS_UP=19,
 kXboxCtrl_LS_DOWN=20,kXboxCtrl_LS_LEFT=23,kXboxCtrl_LS_RIGHT=22};
struct XINPUT_GAMEPAD_EX {unsigned short wButtons=0;unsigned char bLeftTrigger=0,bRightTrigger=0;
 short sThumbLX=0,sThumbLY=0;unsigned eventCount=0;} pad,lastPad;
struct DialogMenu {static inline bool active=false;static bool Get(){return active;}};
struct InterfaceManager {unsigned currentMode=1;static InterfaceManager* GetSingleton(){static InterfaceManager ui;return &ui;}};
namespace ConfigMenu {bool IsOpen(){return false;}}
static bool open=true;
bool ConsoleIsOpen(){return !open;}
constexpr unsigned kGameMode=1;
UInt8 padReady=0;
auto kCurrentPad=reinterpret_cast<std::uintptr_t>(&pad);
auto kPadReady=reinterpret_cast<std::uintptr_t>(&padReady);
namespace PadOwnership {
 XINPUT_GAMEPAD_EX sample;
 bool fresh=true;
 bool RawPad(XINPUT_GAMEPAD_EX& out){out=sample;return fresh;}
}
auto kHorseCommandGameXInput=reinterpret_cast<std::uintptr_t>(&pad);
auto kHorsePetPreviousXInput=reinterpret_cast<std::uintptr_t>(&lastPad);
struct OSInputGlobals {
 UInt8 currKeyStates[256]{},lastKeyStates[256]{},currButtonStates[8]{},lastButtonStates[8]{};
 UInt8 keyBinds[28]{},mouseBinds[28]{},controllerBinds[28]{};
 int currMouseWheelScroll=0,lastMouseWheelScroll=0;bool ltrtButtonState=false;
};
namespace Drivables::BoardShortcut { void Reset(){} }
namespace Drivables { namespace RideControls {
static unsigned clockMs=0, owner=1;


unsigned GetTickCount(){return clockMs;}
unsigned RideCameraInputOwner(){return owner;}
static UInt8 vatsWaiting=0;static const std::uintptr_t kVatsWaiting=reinterpret_cast<std::uintptr_t>(&vatsWaiting);
static void Log(const char*,...){}

'''
start = source.index('\tstruct Snapshot')
end = source.index('\n\tstatic void Evaluate(bool edges);', start)
body = source[start:end]
pet = (root / 'drivables/HorsePetting.cpp').read_text()
helper = pet[pet.index('\tvoid SuppressMappedControlDevices('):pet.index('\n\tvoid InjectHorsePettingInput(')]
helper = helper.replace('((unsigned(__stdcall*)(unsigned))0xA24080)(button)', 'PadMask((UInt8)button)')
body += '\n' + helper + function('static bool InputOpen(')
for sig in ['\tstatic bool KeyDown(', '\tstatic bool MouseDown(', '\tstatic bool KeySideHeld(', '\tstatic UInt8 KeySideKey(', '\tstatic bool PadSideHeld(', '\tstatic void CapturePad(', '\tstatic bool ViewControlOwned(', '\tstatic bool WheelOwned(', '\tstatic void Evaluate(bool edges)\n', '\tvoid CancelCameraInput()', '\tint TakeWheelSteps()', '\tint TakeWeaponWheelSteps()', '\tvoid SuppressWheel(', '\tbool TakeCameraTap()', '\tvoid Suppress(', '\tvoid ConsumeMenuInput(']:
    body += '\n' + function(sig)
tests = r'''
static void LayoutFor(Ride ride, Mode mode) {
 s_now={};s_before={};s_ride=ride;s_mode=mode;s_layout=DefaultLayout(ride,mode);
 memset(s_held,0,sizeof(s_held));memset(s_wasHeld,0,sizeof(s_wasHeld));
 memset(s_padRaw,0,sizeof(s_padRaw));memset(s_padHeld,0,sizeof(s_padHeld));
 memset(s_padLatched,0,sizeof(s_padLatched));CancelCameraInput();
 memset(s_now.keyBinds,255,sizeof(s_now.keyBinds));memset(s_now.mouseBinds,255,sizeof(s_now.mouseBinds));
 memset(s_now.padBinds,255,sizeof(s_now.padBinds));
 s_now.padBinds[kTogglePOV]=kPadLB;s_now.padBinds[kSleepWait]=kPadBack;
 s_now.padBinds[kActivate]=kPadA;s_now.padBinds[kReadyItem]=kPadX;
 s_now.padBinds[kAimBlock]=kPadLT;s_now.padBinds[kAttack]=kPadRT;
 s_now.keyBinds[kTogglePOV]=33;s_now.mouseBinds[kTogglePOV]=2;
 for(unsigned i=0;i<kActionCount;++i)s_keys[i]=DefaultKey((Action)i);
 open=true;owner=ride==Ride::OnFoot?0:1;s_now.live=true;
}
static void Poll(bool down,unsigned now,bool connected=true){
 s_before=s_now;s_now.pad.buttons=down?PadMask(kPadBack):0;
 s_now.padConnected=connected;clockMs=now;Evaluate(true);
}
static OSInputGlobals EngineInput(){
 OSInputGlobals input;
 memcpy(input.keyBinds,s_now.keyBinds,sizeof(input.keyBinds));
 memcpy(input.mouseBinds,s_now.mouseBinds,sizeof(input.mouseBinds));
 memcpy(input.controllerBinds,s_now.padBinds,sizeof(input.controllerBinds));
 memset(input.currKeyStates,128,sizeof(input.currKeyStates));
 memset(input.lastKeyStates,128,sizeof(input.lastKeyStates));
 memset(input.currButtonStates,128,sizeof(input.currButtonStates));
 memset(input.lastButtonStates,128,sizeof(input.lastButtonStates));
 pad={};pad.wButtons=PadMask(kPadBack)|PadMask(kPadLB)|PadMask(kPadStart);lastPad=pad;
 return input;
}
static bool Recover(){return s_padHeld[(unsigned)Action::Recover];}
static void KeyPoll(unsigned key,unsigned button,bool down,unsigned now){
 s_before=s_now;s_now.keys[key]=down?128:0;s_now.mouse[button]=down?128:0;clockMs=now;Evaluate(true);
}
//the keyboard view key shares nothing with recover (T), so it switches as it goes down and a hold is one switch
static void KeyboardCamera(Ride ride,unsigned key,unsigned button){
 bool owned=ride!=Ride::Horse;
 LayoutFor(ride,Mode::Riding);if(key)s_now.keyBinds[kTogglePOV]=key;KeyPoll(key,button,false,0);KeyPoll(key,button,true,10);
 assert(TakeCameraTap()==owned&&!TakeCameraTap());KeyPoll(key,button,false,200);assert(!TakeCameraTap());
 KeyPoll(key,button,true,300);assert(TakeCameraTap()==owned);KeyPoll(key,button,true,1100);KeyPoll(key,button,true,2300);
 KeyPoll(key,button,false,2400);assert(!TakeCameraTap()&&!Recover());
 KeyPoll(key,button,true,2500);assert(TakeCameraTap()==owned);open=false;KeyPoll(key,button,false,2600);assert(!TakeCameraTap());
 open=true;KeyPoll(key,button,true,2700);assert(!TakeCameraTap());KeyPoll(key,button,false,2800);assert(!TakeCameraTap());
 KeyPoll(key,button,true,2900);assert(TakeCameraTap()==owned);KeyPoll(key,button,false,3000);
 //recover rebound onto the view key: the short release taps and the hold is left to recover
 LayoutFor(ride,Mode::Riding);if(key)s_now.keyBinds[kTogglePOV]=key;
 s_keys[(unsigned)Action::Recover]=FromKey((UInt8)(key?key:33));KeyPoll(key,button,false,0);KeyPoll(key,button,true,10);
 assert(!TakeCameraTap());KeyPoll(key,button,false,200);assert(TakeCameraTap()==owned);
}
static void PlaneWeapons(){
 for(Mode mode:{Mode::Riding,Mode::WeaponDrawn}){
  LayoutFor(Ride::Plane,mode);
  s_now.mouseBinds[kAttack]=0;s_now.keyBinds[kReadyItem]=19;
  s_now.mouse[0]=128;Evaluate(true);
  assert(s_held[(unsigned)Action::Fire]&&!s_held[(unsigned)Action::Reload]);
  s_now.mouse[0]=0;s_now.keys[19]=128;Evaluate(true);
  assert(!s_held[(unsigned)Action::Fire]&&s_held[(unsigned)Action::Reload]);
  s_now.keys[19]=0;s_now.mouseBinds[kAttack]=255;s_now.keyBinds[kAttack]=45;
  s_now.keys[45]=128;Evaluate(true);assert(s_held[(unsigned)Action::Fire]);
  s_now.keys[45]=0;s_now.pad.rightTrigger=255;Evaluate(true);
  assert(!s_held[(unsigned)Action::Fire]&&s_held[(unsigned)Action::MoveForward]);
  s_now.pad.buttons=PadMask(kPadX);Evaluate(true);
  assert(s_held[(unsigned)Action::Fire]&&!s_held[(unsigned)Action::Reload]);
  open=false;Evaluate(true);assert(!s_held[(unsigned)Action::Fire]);
  open=true;ConsumeMenuInput(true,true,true);assert(!s_held[(unsigned)Action::Fire]);
 }
 puts("production plane input: mouse/rebound Fire, R arming, X cannon, independent throttle and menu gates PASS");
}
static void MountedDialogue(){
 const auto exit=PadMask(kPadA),boost=PadMask(kPadRB);
 auto held=[](Action a){return s_held[(unsigned)a];};
 auto poll=[](unsigned buttons,bool ready,bool fresh=true,bool matches=true){
  padReady=ready;pad.wButtons=buttons;pad.bRightTrigger=230;pad.sThumbLX=28000;++pad.eventCount;
  PadOwnership::sample=pad;PadOwnership::fresh=fresh;
  if(!matches)--PadOwnership::sample.eventCount;
  pad.wButtons&=~ConsumedButtons(s_ride,s_layout);
  s_before=s_now;CapturePad();Evaluate(true);
 };
 LayoutFor(Ride::Horse,Mode::Riding);
 poll(boost,true);assert(held(Action::Boost));
 DialogMenu::active=true;poll(exit,true);
 assert(!held(Action::Exit)&&!held(Action::Boost));
 InterfaceManager::GetSingleton()->currentMode=2;poll(exit,true);
 DialogMenu::active=false;poll(exit,true);
 InterfaceManager::GetSingleton()->currentMode=1;
 poll(exit,true);assert(!held(Action::Exit)&&held(Action::MoveForward)&&held(Action::MoveRight));
 poll(exit,true);assert(!held(Action::Exit));
 poll(0,true);poll(boost,true);assert(held(Action::Boost));
 poll(exit,true);assert(held(Action::Exit)&&!held(Action::Boost));
 for(bool initiallyReady:{false,true})for(bool readyInMenu:{false,true}){
  LayoutFor(Ride::Horse,Mode::Riding);
  poll(0,initiallyReady);
  DialogMenu::active=true;poll(exit,readyInMenu);
  assert(s_now.padConnected==readyInMenu&&!held(Action::Exit));
  DialogMenu::active=false;
  poll(boost,false);assert(!s_now.padConnected&&!held(Action::Boost));
  poll(exit,false);assert(!held(Action::Exit)&&!s_now.rawPad.wButtons);
  poll(boost,false,true,false);assert(!held(Action::Boost));
  poll(boost,false,false);assert(!held(Action::Boost));
  poll(0,true);poll(boost,true);assert(held(Action::Boost));
  poll(exit,true,false);assert(held(Action::Exit));
 }
 s_ride=Ride::OnFoot;poll(boost,false);assert(!s_now.padConnected);
 puts("PASS mounted dialogue: held goodbye, movement, disabled pad, stale packets, disconnect and recovery");
}
static void Run(){
 MountedDialogue();
 PlaneWeapons();
 for(unsigned r=1;r<kRideCount;++r)for(unsigned m=0;m<(unsigned)Mode::Count;++m){
  LayoutFor((Ride)r,(Mode)m);
  UInt8 cameraCode=ResolvePad(s_layout.pad[(unsigned)Action::Camera],s_now.padBinds);
  bool shared=cameraCode!=kPadNone&&cameraCode==ResolvePad(s_layout.pad[(unsigned)Action::Recover],s_now.padBinds);
  bool sharedRide=(Ride)r==Ride::Car||(Ride)r==Ride::Motorbike||(Ride)r==Ride::Bicycle||(Ride)r==Ride::Skateboard
   ||(Ride)r==Ride::Hopper||(Ride)r==Ride::Industrial||(Ride)r==Ride::Tank;
  assert(shared==(sharedRide&&s_layout.present[(unsigned)Action::Recover]));
  Poll(false,0);Poll(true,10);
  if(shared){
   assert(!TakeCameraTap()&&!Recover());Poll(false,200);assert(TakeCameraTap()&&!TakeCameraTap()&&!Recover());
   Poll(true,300);Poll(true,999);assert(!Recover()&&!TakeCameraTap());
   Poll(true,1000);assert(Recover());assert(!TakeCameraTap());
   Poll(true,2000);assert(!Recover());Poll(false,2100);assert(!TakeCameraTap()&&!Recover());
   Poll(true,2200);open=false;Poll(false,2300);assert(!TakeCameraTap()&&!Recover());
   open=true;Poll(true,2400);Poll(true,3400);assert(!TakeCameraTap()&&!Recover());
   Poll(false,3500);Poll(true,3600);Poll(false,3700,false);assert(!TakeCameraTap()&&!Recover());
  }else{
   //nothing shares the view button: it switches on press, a 2 s hold is one switch and never a recovery
   assert(TakeCameraTap()&&!TakeCameraTap()&&!Recover());Poll(false,200);assert(!TakeCameraTap()&&!Recover());
   Poll(true,300);assert(TakeCameraTap());Poll(true,1000);Poll(true,2300);assert(!TakeCameraTap()&&!Recover());
   Poll(false,2400);assert(!TakeCameraTap()&&!Recover());
   Poll(true,2500);assert(TakeCameraTap());open=false;Poll(false,2600);assert(!TakeCameraTap()&&!Recover());
   open=true;Poll(true,2700);Poll(true,3400);assert(!TakeCameraTap()&&!Recover());
   Poll(false,3500);Poll(true,3600);assert(TakeCameraTap());Poll(false,3700,false);assert(!TakeCameraTap()&&!Recover());
  }
  Poll(true,3800);Poll(true,4800);assert(!TakeCameraTap()&&!Recover());Poll(false,4900);
  auto input=EngineInput();Suppress(&input);
  UInt8 native=(Ride)r==Ride::Horse?128:0;
  assert(!(pad.wButtons&PadMask(kPadBack))&&!(lastPad.wButtons&PadMask(kPadBack)));
  assert(input.currKeyStates[33]==native&&input.lastKeyStates[33]==native);
  assert(input.currButtonStates[2]==native&&input.lastButtonStates[2]==native);
  bool lbNative=false;
  assert(bool(pad.wButtons&PadMask(kPadLB))==lbNative&&bool(lastPad.wButtons&PadMask(kPadLB))==lbNative);
  assert(pad.wButtons&PadMask(kPadStart));
  s_now.padConnected=false;input=EngineInput();Suppress(&input);
  assert(input.currKeyStates[33]==native&&input.lastKeyStates[33]==native);
  assert(input.currButtonStates[2]==native&&input.lastButtonStates[2]==native);
  KeyboardCamera((Ride)r,33,0);KeyboardCamera((Ride)r,0,2);
 }
 LayoutFor(Ride::Car,Mode::Riding);Poll(false,0);s_now.keys[20]=128;Poll(false,1);
 assert(s_held[(unsigned)Action::Recover]&&!Recover());
 LayoutFor(Ride::OnFoot,Mode::Riding);Poll(false,0);Poll(true,10);Poll(false,100);
 assert(!TakeCameraTap()&&!Recover());auto input=EngineInput();Suppress(&input);
 assert(pad.wButtons&PadMask(kPadBack));
 assert(input.currKeyStates[33]==128&&input.currButtonStates[2]==128);
 //V, T and Q: no horse action owns them, the ride still withholds the game's VATS, wait and auto move and drops a waiting request
 for(Ride ride:{Ride::Horse,Ride::Car,Ride::Bicycle}){
  LayoutFor(ride,Mode::Riding);s_now.keyBinds[kVATS]=47;s_now.keyBinds[kSleepWait]=20;s_now.keyBinds[kAutoMove]=16;s_now.padBinds[kVATS]=kPadRB;
  input=EngineInput();pad.wButtons|=PadMask(kPadRB);lastPad=pad;vatsWaiting=1;Suppress(&input);
  for(unsigned key:{47u,20u,16u})assert(input.currKeyStates[key]==0&&input.lastKeyStates[key]==0);
  assert(!(pad.wButtons&PadMask(kPadRB))&&!(lastPad.wButtons&PadMask(kPadRB))&&!vatsWaiting);
  assert(input.currKeyStates[48]==128);
 }
 LayoutFor(Ride::OnFoot,Mode::Riding);s_now.keyBinds[kVATS]=47;input=EngineInput();vatsWaiting=1;Suppress(&input);
 assert(input.currKeyStates[47]==128&&vatsWaiting==1);vatsWaiting=0;
 LayoutFor(Ride::Car,Mode::Riding);
 s_now.keyBinds[27]=56;s_now.mouseBinds[27]=1;s_now.padBinds[27]=kPadStart;
 input=EngineInput();Suppress(&input);
 assert(input.currKeyStates[56]==0&&input.lastKeyStates[56]==0);
 assert(input.currButtonStates[1]==128&&input.lastButtonStates[1]==128);
 assert((pad.wButtons&PadMask(kPadStart))&&(lastPad.wButtons&PadMask(kPadStart)));
 s_now.keyBinds[kTogglePOV]=34;input=EngineInput();Suppress(&input);
 assert(input.currKeyStates[34]==0&&input.lastKeyStates[34]==0&&input.currKeyStates[33]==128);
 KeyboardCamera(Ride::Car,34,0);
 for(Ride ride:{Ride::Horse,Ride::Car,Ride::Bicycle}){
  LayoutFor(ride,Mode::WeaponDrawn);
  input=EngineInput();input.currMouseWheelScroll=50;input.lastMouseWheelScroll=-1;
  SuppressWheel(&input);assert(!input.currMouseWheelScroll&&!input.lastMouseWheelScroll);
  open=false;input.currMouseWheelScroll=50;SuppressWheel(&input);assert(input.currMouseWheelScroll==50);open=true;
 }
 for(Ride ride:{Ride::OnFoot,Ride::Parachute}){
  LayoutFor(ride,Mode::Riding);
  input=EngineInput();input.currMouseWheelScroll=1;input.lastMouseWheelScroll=-1;
  SuppressWheel(&input);assert(input.currMouseWheelScroll==1&&input.lastMouseWheelScroll==-1);
 }
 s_wheelSteps=2;s_weaponWheelSteps=-1;assert(TakeWheelSteps()==2&&!TakeWheelSteps()&&TakeWeaponWheelSteps()==-1&&!TakeWeaponWheelSteps());
 s_wheelSteps=1;s_weaponWheelSteps=1;CancelCameraInput();assert(!TakeWheelSteps()&&!TakeWeaponWheelSteps());
 puts("production input: every ride/mode, device-specific suppression, ride-owned F/mouse/LB/remapped POV, horse POV preservation, keyboard recovery, menu/disconnect and tap/hold PASS");
}
}}
void CheckMenuConsumption(){
 using namespace Drivables::RideControls;
 LayoutFor(Ride::Car,Mode::Riding);
 s_now.mouseBinds[kAttack]=0;s_before=s_now;
 s_now.mouse[0]=s_before.mouse[0]=128;s_now.pad.rightTrigger=255;
 s_now.rawPad.bRightTrigger=255;s_before.rawPad.wButtons=PadMask(kPadL3)|PadMask(kPadR3);
 Evaluate(true);assert(s_held[(unsigned)Action::Fire]);
 ConsumeMenuInput(true,true,true);
 assert(!s_held[(unsigned)Action::Fire]&&!s_wasHeld[(unsigned)Action::Fire]);
 assert(!s_now.mouse[0]&&!s_before.mouse[0]&&!s_now.pad.rightTrigger);
 assert(s_now.rawPad.bRightTrigger==255&&s_before.rawPad.wButtons==(PadMask(kPadL3)|PadMask(kPadR3)));
 Evaluate(false);assert(!s_held[(unsigned)Action::Fire]);
 s_now.mouse[0]=128;s_now.keys[17]=128;ConsumeMenuInput(false,true,false);
 assert(!s_now.mouse[0]&&s_now.keys[17]==128);
 s_now.mouse[0]=128;Evaluate(true);assert(s_held[(unsigned)Action::Fire]);
 puts("PASS menu consumption: both snapshots, no close-click fire, raw UI pad retained, fresh clicks resume");
}
int main(){
 CheckMenuConsumption();Drivables::RideControls::Run();}
'''
with TemporaryDirectory() as folder:
    cpp=Path(folder)/'view-input.cpp';cpp.write_text(prefix+body+tests)
    exe=Path(folder)/'view-input'
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
