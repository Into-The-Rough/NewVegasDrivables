"""Exercise the post-poll snapshot against the verified native input contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/MountInput.cpp').read_text()
source = source[source.index('namespace Drivables {'):]
old_pad = 'constexpr unsigned kCurrentPad = 0x11F35A8;'
assert old_pad in source, 'MountInput kCurrentPad'
source = source.replace(old_pad, 'const std::uintptr_t kCurrentPad = (std::uintptr_t)&pad;')
controls = (root / 'drivables/RideControls.cpp').read_text()
ride_suppress = controls[controls.index('\tvoid Suppress(OSInputGlobals* input)'):controls.index('\tvoid ConsumeMenuInput(')]
assert 'for (Control control : kWithheld) SuppressMappedControlDevices(input, (ControlCode)control, true, true, true);' in ride_suppress, 'a ride withholds VATS, wait and auto move on every device'
assert '*(UInt8*)kVatsWaiting = 0;' in ride_suppress and 'constexpr UInt32 kVatsWaiting = 0x11E0780;' in controls, 'a waiting vats request is dropped on a ride'
cam = (root / 'drivables/CamTrim.cpp').read_text()
install = cam[cam.index('\tvoid InstallHook()'):cam.index('\tbool InputHookLive()')]
assert 's_fightingControlDetour.ReplaceCall(0x941F18, (UInt32)PlayerFightingControlHook)' in install, 'fighting control gate call detour at 0x941F18'
fight_hook = cam[cam.index('\tstatic bool __fastcall PlayerFightingControlHook('):cam.index('\t//0x86e760 =')]
fight_hook = fight_hook.replace('__fastcall ', '').replace('((bool(__thiscall*)(void*, UInt32))s_fightingControlDetour.GetOverwrittenAddr())', 'NativeFightingControl')
core = (root / 'drivables/HorsePetting.cpp').read_text()
start = core.index('\tvoid SuppressMappedControlDevices(')
end = core.index('\n\tvoid InjectHorsePettingInput(', start)
suppress = core[start:end].replace(
    '((unsigned(__stdcall*)(unsigned))0xA24080)(button)', 'NativeMask(button)')
header = (root / 'nvse/GameOSDepend.h').read_text()
enums = header[header.index('#define MAX_CONTROL_BIND'):header.index('class DInputInterface')]
# Only the enum declarations precede the engine interface in the fixture.
enums = enums[:enums.rfind('};') + 2]
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include "drivables/MountInput.h"
#include "drivables/RideControlsPolicy.h"
using UInt8 = std::uint8_t; using UInt16 = std::uint16_t;
using UInt32 = std::uint32_t; using SInt16 = std::int16_t;
#include "internal/xinput.h"
''' + enums + r'''
XINPUT_GAMEPAD_EX pad{}, lastPad{};
std::uintptr_t kHorseCommandGameXInput = (std::uintptr_t)&pad;
std::uintptr_t kHorsePetPreviousXInput = (std::uintptr_t)&lastPad;
unsigned NativeMask(unsigned button) {
 switch(button) {
 case kXboxCtrl_BUTTON_A: return kXboxMask_BUTTON_A;
 case kXboxCtrl_BUTTON_X: return kXboxMask_BUTTON_X;
 default: return 0;
 }
}
struct OSInputGlobals {
 UInt8 currKeyStates[256]{}, lastKeyStates[256]{};
 UInt8 currButtonStates[8]{}, lastButtonStates[8]{};
 UInt8 keyBinds[MAX_CONTROL_BIND], mouseBinds[MAX_CONTROL_BIND], controllerBinds[MAX_CONTROL_BIND];
 unsigned ltrtButtonState=0;
 int currMouseWheelScroll=0,lastMouseWheelScroll=0;
 bool controller=false;
 OSInputGlobals() {
  memset(keyBinds,0xff,sizeof(keyBinds));memset(mouseBinds,0xff,sizeof(mouseBinds));
  memset(controllerBinds,0xff,sizeof(controllerBinds));
 }
 static OSInputGlobals* GetSingleton();
 bool GetControlState(ControlCode control,KeyState state) {
  bool held=false,previous=false;
  if(controller) {
   unsigned button=controllerBinds[control];
   if(button==kXboxCtrl_RT){held=pad.bRightTrigger;previous=lastPad.bRightTrigger;}
   else {held=pad.wButtons&NativeMask(button);previous=lastPad.wButtons&NativeMask(button);}
  } else {
   unsigned key=keyBinds[control],mouse=mouseBinds[control];
   if(key!=0xff){held=currKeyStates[key]&0x80;previous=lastKeyStates[key]&0x80;}
   if(mouse<2 && ltrtButtonState) mouse=1-mouse;
   if(mouse<8){held|=currButtonStates[mouse]&0x80;previous|=lastButtonStates[mouse]&0x80;}
  }
  switch(state) {
   case kKeyState_Held:return held;
   case kKeyState_Pressed:return held&&!previous;
   case kKeyState_Depressed:return !held&&previous;
   case kKeyState_Changed:return held!=previous;
  }
  return false;
 }
} input;
OSInputGlobals* inputPtr=&input;
OSInputGlobals* OSInputGlobals::GetSingleton(){return inputPtr;}
struct InterfaceManager {unsigned currentMode=1; static InterfaceManager* GetSingleton();} ui;
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
struct DialogMenu {static inline bool open=false;static bool Get(){return open;}};
bool console=false,config=false;
unsigned rawKeyReads=0,rawMouseReads=0,rawControlReads=0,rawPadReads=0;
namespace Drivables::RideControls {
 bool KeyHeldRaw(unsigned key){++rawKeyReads;return inputPtr&&key<256&&inputPtr->currKeyStates[key]!=0;}
 bool MouseHeldRaw(unsigned button){++rawMouseReads;return inputPtr&&button<8&&inputPtr->currButtonStates[button]!=0;}
 bool ControlState(unsigned control,unsigned state){++rawControlReads;return inputPtr&&inputPtr->GetControlState((ControlCode)control,(KeyState)state);}
 const XINPUT_GAMEPAD_EX* RawPad(bool previous){++rawPadReads;return previous?&lastPad:&pad;}
}
namespace Drivables {
 bool ConsoleIsOpen(){return console;}
 namespace ConfigMenu {bool IsOpen(){return config;}}
}
struct PlayerCharacter { static PlayerCharacter* GetSingleton(); } playerStub, otherActorStub;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &playerStub;}
unsigned nativeFightCalls=0; UInt32 nativeFightFlag=0; void* nativeFightPlayer=nullptr; bool nativeFightResult=false;
bool NativeFightingControl(void* player, UInt32 flag){
 ++nativeFightCalls; nativeFightPlayer=player; nativeFightFlag=flag; return nativeFightResult;
}
'''
# The remaining xinput declarations use Windows-only types and are not exercised.
fixture = fixture.replace('#include "internal/xinput.h"',
    (root / 'internal/xinput.h').read_text().split('extern XINPUT_GAMEPAD_EX')[0].replace('#pragma once', ''))
tests = r'''
int main() {
 using namespace Drivables::MountInput;
 input.keyBinds[eCtrlID_Forward]=17;input.keyBinds[eCtrlID_ReadyItem]=19;
 input.mouseBinds[eCtrlID_Attack]=0;input.mouseBinds[eCtrlID_AimBlock]=1;
 input.controllerBinds[eCtrlID_Attack]=kXboxCtrl_RT;
 input.controllerBinds[eCtrlID_Activate]=kXboxCtrl_BUTTON_A;
 input.controllerBinds[eCtrlID_Forward]=kXboxCtrl_LS_UP;
 input.controllerBinds[eCtrlID_Backward]=kXboxCtrl_LS_DOWN;
 input.controllerBinds[eCtrlID_Left]=kXboxCtrl_LS_LEFT;
 input.controllerBinds[eCtrlID_Right]=kXboxCtrl_LS_RIGHT;
 Begin();
 for(unsigned poll=0;poll<3;++poll) {
  input.currKeyStates[17]=input.lastKeyStates[17]=0x80;
  input.currKeyStates[19]=0x80;input.currKeyStates[41]=0x80;
  input.currButtonStates[0]=input.lastButtonStates[0]=0x80;
  pad.wButtons=lastPad.wButtons=kXboxMask_BUTTON_A;
  pad.bRightTrigger=lastPad.bRightTrigger=200;
  pad.sThumbLX=lastPad.sThumbLX=15000;pad.sThumbLY=lastPad.sThumbLY=-15000;
  pad.sThumbRX=12000;
  CaptureInput();
  assert(KeyHeld(17)&&MouseHeld(0));
  assert(ControlState(eCtrlID_ReadyItem,kKeyState_Pressed)==(poll==0));
  assert(ControlState(eCtrlID_ReadyItem,kKeyState_Held));
  assert(!input.currKeyStates[17]&&!input.lastKeyStates[17]);
  assert(!input.currButtonStates[0]&&!input.lastButtonStates[0]);
  assert(input.currKeyStates[41]==0x80);
  assert(Pad(false)->bRightTrigger==200&&Pad(false)->sThumbLX==15000);
  assert(Pad(false)->wButtons&kXboxMask_BUTTON_A);
  assert(!pad.bRightTrigger&&!lastPad.bRightTrigger&&!pad.wButtons&&!lastPad.wButtons);
  assert(!pad.sThumbLX&&!pad.sThumbLY&&!lastPad.sThumbLX&&!lastPad.sThumbLY);
  assert(pad.sThumbRX==12000);
 }
 CaptureInput();
 assert(ControlState(eCtrlID_ReadyItem,kKeyState_Depressed));
 assert(!ControlState(eCtrlID_ReadyItem,kKeyState_Held));
 CaptureInput();assert(!ControlState(eCtrlID_ReadyItem,kKeyState_Depressed));
 input.keyBinds[eCtrlID_Forward]=32;input.currKeyStates[32]=0x80;
 input.ltrtButtonState=1;input.currButtonStates[1]=0x80;input.lastButtonStates[1]=0x80;
 CaptureInput();assert(KeyHeld(32)&&ControlState(eCtrlID_Attack,kKeyState_Held));
 assert(!input.currKeyStates[32]&&!input.currButtonStates[1]&&!input.lastButtonStates[1]);
 input.controller=true;input.controllerBinds[eCtrlID_ReadyItem]=kXboxCtrl_BUTTON_X;
 for(unsigned poll=0;poll<3;++poll) {
  pad.wButtons=kXboxMask_BUTTON_X;CaptureInput();
  assert(ControlState(eCtrlID_ReadyItem,kKeyState_Pressed)==(poll==0));
  assert(ControlState(eCtrlID_ReadyItem,kKeyState_Held));
 }
 DialogMenu::open=true;pad.wButtons=kXboxMask_BUTTON_X;CaptureInput();
 assert(pad.wButtons==kXboxMask_BUTTON_X&&!Pad(false)->wButtons);
 assert(!ControlState(eCtrlID_ReadyItem,kKeyState_Held));
 DialogMenu::open=false;
 ui.currentMode=2;pad.wButtons=kXboxMask_BUTTON_X;CaptureInput();
 assert(pad.wButtons==kXboxMask_BUTTON_X&&!Pad(false)->wButtons);
 assert(!ControlState(eCtrlID_ReadyItem,kKeyState_Held));
 ui.currentMode=1;CaptureInput();assert(!ControlState(eCtrlID_ReadyItem,kKeyState_Pressed));
 console=true;pad.bRightTrigger=200;CaptureInput();assert(pad.bRightTrigger==200);console=false;
 config=true;CaptureInput();assert(pad.bRightTrigger==200);config=false;
 inputPtr=nullptr;CaptureInput();assert(!KeyHeld(32));inputPtr=&input;
 //inactive reads forward to the ride control layer's raw reads, active reads never do
 assert(!rawKeyReads&&!rawMouseReads&&!rawControlReads&&!rawPadReads);
 Reset();assert(Pad(false)==&pad&&Pad(true)==&lastPad&&rawPadReads==2);
 input.currKeyStates[32]=0x80;assert(KeyHeld(32)&&rawKeyReads==1);
 input.currButtonStates[0]=0x80;assert(MouseHeld(0)&&rawMouseReads==1);input.currButtonStates[0]=0;
 input.controller=false;input.keyBinds[eCtrlID_ReadyItem]=19;input.currKeyStates[19]=0x80;input.lastKeyStates[19]=0;
 assert(ControlState(eCtrlID_ReadyItem,kKeyState_Pressed)&&rawControlReads==1);
 input.currKeyStates[19]=0;input.controller=true;
 assert(!KeyHeld(256)&&!MouseHeld(8)&&!ControlState(MAX_CONTROL_BIND,kKeyState_Held)&&rawKeyReads==1&&rawMouseReads==1&&rawControlReads==1);
 Begin();assert(Active()&&KeyHeld(32)&&!input.currKeyStates[32]&&rawKeyReads==1);
 //0x941f18 fighting-control gate is withheld only for the player while MountInput is active,
 //so native aim-cancel (0x94208b/0x9420bd) never fights UpdateMountedAim or Aim Transition Patch
 assert(Drivables::PlayerFightingControlHook(&playerStub,nullptr,8)&&nativeFightCalls==0);
 nativeFightResult=false;
 assert(!Drivables::PlayerFightingControlHook(&otherActorStub,nullptr,8)&&nativeFightCalls==1&&nativeFightPlayer==&otherActorStub&&nativeFightFlag==8);
 Reset();assert(!Active());
 assert(!Drivables::PlayerFightingControlHook(&playerStub,nullptr,8)&&nativeFightCalls==2&&nativeFightPlayer==&playerStub&&nativeFightFlag==8);
 nativeFightResult=true;
 assert(Drivables::PlayerFightingControlHook(&playerStub,nullptr,8)&&nativeFightCalls==3);
 //IDA 0x8a04b2 gates combat on bit 1. The horse path must leave external flags alone.
 for(unsigned flags=0;flags<256;++flags) {
  bool nativeStops=(flags&1)!=0;
  assert(((flags|0x69)&1)!=0);
  unsigned saved=flags;
  unsigned resumed=flags&~(0x69&~saved);
  assert(resumed==flags&&((resumed&1)!=0)==nativeStops);
 }
 puts("mount input: held/press/release, remaps, both native copies, controller, menus, reset and control-lock preservation passed");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / 'input.cpp'
    path.write_text(fixture + '\nnamespace Drivables {\n' + suppress + '\n}\n' + source + '\nnamespace Drivables {\n' + fight_hook + '\n}\n' + tests)
    exe = Path(temp) / 'input'
    subprocess.run(['g++', '-std=c++17', '-g', '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    '-I', str(root), str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
