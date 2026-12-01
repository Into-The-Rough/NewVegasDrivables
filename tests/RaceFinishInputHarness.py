"""Run the production finish-input adapter with inert native boundaries, never FNV."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root=Path(__file__).resolve().parents[1]
s=(root/'drivables/Racing.cpp').read_text()
a=s.index('\tvoid CaptureFinishInput()');b=s.index('\tstatic void ResultsInput()',a)
code=s[a:b].replace('((unsigned(__stdcall*)(unsigned))0xA24080)(button)','NativeButtonMask(button)').replace('(XINPUT_GAMEPAD_EX*)0x11F35A8','&pad').replace('(XINPUT_GAMEPAD_EX*)0x11F35B8','&previousPad')
fixture=r'''
#include "dynamics/RaceFinish.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
using UInt16=std::uint16_t;
constexpr unsigned eCtrlID_Activate=5,kKeyState_Held=0;
enum {kXboxCtrl_LT=16,kXboxCtrl_RT=17,kXboxCtrl_LS_UP=19,kXboxCtrl_LS_DOWN=20,kXboxCtrl_LS_RIGHT=22,kXboxCtrl_LS_LEFT=23};
struct XINPUT_GAMEPAD_EX {unsigned eventCount=0;UInt16 wButtons=0;unsigned char bLeftTrigger=0,bRightTrigger=0;short sThumbLX=0,sThumbLY=0,sThumbRX=0,sThumbRY=0;};
XINPUT_GAMEPAD_EX pad,previousPad;
unsigned NativeButtonMask(unsigned code){switch(code){case 10:return 0x1000;case 11:return 0x2000;case 12:return 0x4000;default:return 0;}}
bool console=false,menu=false,controller=false;
bool ConsoleIsOpen(){return console;}
enum { Running }; unsigned s_phase=99;
struct Racer { struct { bool cycle=false,mount=false; } car; unsigned vehicle=0; } s_racers[1];
unsigned GetPlayerVehicle(){return 0;}
namespace Dynamite { void CaptureInput(bool){} }
namespace ConfigMenu {bool IsOpen(){return menu;}}
struct InterfaceManager {unsigned currentMode=1;static InterfaceManager* GetSingleton();};
InterfaceManager ui;
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
struct OSInputGlobals {
 unsigned char keyBinds[28],mouseBinds[28],controllerBinds[28];
 unsigned char currKeyStates[256]{},lastKeyStates[256]{},currButtonStates[8]{},lastButtonStates[8]{};
 int currMouseWheelScroll=0,lastMouseWheelScroll=0;unsigned ltrtButtonState=0;
 static OSInputGlobals* GetSingleton();
 bool GetControlState(unsigned action,unsigned state){
  assert(action==5 && state==0);
  if(controller){
   unsigned code=controllerBinds[action];
   if(code==16)return pad.bLeftTrigger!=0;if(code==17)return pad.bRightTrigger!=0;
   if(code==19)return pad.sThumbLY>7849;if(code==20)return pad.sThumbLY< -7849;
   if(code==22)return pad.sThumbLX>7849;if(code==23)return pad.sThumbLX< -7849;
   return (pad.wButtons&NativeButtonMask(code))!=0;
  }
  unsigned key=keyBinds[action],mouse=mouseBinds[action];
  bool down=key!=255 && (currKeyStates[key]&0x80);
  if(mouse<2 && ltrtButtonState)mouse=1-mouse;
  if(mouse<8)down|=(currButtonStates[mouse]&0x80)!=0;
  if(mouse==8)down|=currMouseWheelScroll>0;if(mouse==9)down|=currMouseWheelScroll<0;
  return down;
 }
};
OSInputGlobals input;
OSInputGlobals* OSInputGlobals::GetSingleton(){return &input;}
RaceFinish::PromptInput s_finishInput;
RaceFinish::Action action=RaceFinish::None,s_finishRequest=RaceFinish::None;
RaceFinish::Action FinishAction(){return action;}
void Reset(){
 input={};memset(input.keyBinds,255,28);memset(input.mouseBinds,255,28);memset(input.controllerBinds,255,28);
 s_finishInput={};s_finishRequest=RaceFinish::None;action=RaceFinish::None;
 pad={};previousPad={};ui.currentMode=1;console=menu=controller=false;
}
'''
tests=r'''
int main(){
 Reset();input.keyBinds[5]=18;
 input.currKeyStates[18]=input.currKeyStates[64]=input.currKeyStates[65]=input.currKeyStates[66]=128;
 CaptureFinishInput();assert(input.currKeyStates[18] && !s_finishRequest);
 action=RaceFinish::End;CaptureFinishInput();assert(!input.currKeyStates[18]&&!s_finishRequest);
 assert(input.currKeyStates[64]&&input.currKeyStates[65]&&input.currKeyStates[66]);
 CaptureFinishInput();input.currKeyStates[18]=input.lastKeyStates[18]=128;CaptureFinishInput();
 assert(s_finishRequest==RaceFinish::End&&!input.currKeyStates[18]&&!input.lastKeyStates[18]);
 s_finishRequest=RaceFinish::None;
 for(unsigned i=0;i<30;++i){input.currKeyStates[18]=128;CaptureFinishInput();assert(!s_finishRequest);}
 action=RaceFinish::Close;input.currKeyStates[18]=128;CaptureFinishInput();assert(!s_finishRequest);
 CaptureFinishInput();input.currKeyStates[18]=128;CaptureFinishInput();assert(s_finishRequest==RaceFinish::Close);
 s_finishRequest=RaceFinish::None;action=RaceFinish::None;
 input.currKeyStates[18]=128;CaptureFinishInput();assert(!input.currKeyStates[18]&&!s_finishRequest);
 CaptureFinishInput();input.currKeyStates[18]=128;CaptureFinishInput();assert(input.currKeyStates[18]);
 Reset();action=RaceFinish::End;input.keyBinds[5]=19;CaptureFinishInput();
 input.currKeyStates[18]=input.currKeyStates[19]=128;CaptureFinishInput();
 assert(input.currKeyStates[18]&&!input.currKeyStates[19]&&s_finishRequest==RaceFinish::End);
 Reset();action=RaceFinish::End;input.mouseBinds[5]=0;input.ltrtButtonState=1;CaptureFinishInput();
 input.currButtonStates[0]=input.currButtonStates[1]=input.lastButtonStates[1]=128;CaptureFinishInput();
 assert(input.currButtonStates[0]&&!input.currButtonStates[1]&&!input.lastButtonStates[1]&&s_finishRequest==RaceFinish::End);
 Reset();action=RaceFinish::End;input.mouseBinds[5]=8;CaptureFinishInput();
 input.currMouseWheelScroll=-120;CaptureFinishInput();assert(input.currMouseWheelScroll==-120&&!s_finishRequest);
 input.currMouseWheelScroll=input.lastMouseWheelScroll=120;CaptureFinishInput();assert(!input.currMouseWheelScroll&&!input.lastMouseWheelScroll&&s_finishRequest==RaceFinish::End);
 Reset();action=RaceFinish::End;controller=true;input.controllerBinds[5]=12;CaptureFinishInput();
 pad.wButtons=previousPad.wButtons=0x7000;CaptureFinishInput();
 assert(pad.wButtons==0x3000 && previousPad.wButtons==0x3000 && s_finishRequest==RaceFinish::End);
 Reset();action=RaceFinish::End;controller=true;input.controllerBinds[5]=16;CaptureFinishInput();
 pad.bLeftTrigger=previousPad.bLeftTrigger=100;pad.bRightTrigger=100;CaptureFinishInput();
 assert(!pad.bLeftTrigger&&!previousPad.bLeftTrigger&&pad.bRightTrigger==100&&s_finishRequest==RaceFinish::End);
 Reset();action=RaceFinish::End;controller=true;input.controllerBinds[5]=19;CaptureFinishInput();
 pad.sThumbLY=-20000;CaptureFinishInput();assert(pad.sThumbLY==-20000&&!s_finishRequest);
 pad.sThumbLY=previousPad.sThumbLY=20000;CaptureFinishInput();assert(!pad.sThumbLY&&!previousPad.sThumbLY&&s_finishRequest==RaceFinish::End);
 for(unsigned kind=0;kind<3;++kind){
  Reset();action=RaceFinish::End;input.keyBinds[5]=18;CaptureFinishInput();
  input.currKeyStates[18]=128;
  if(kind==0)menu=true;if(kind==1)console=true;if(kind==2)ui.currentMode=2;
  CaptureFinishInput();assert(input.currKeyStates[18]&&!s_finishRequest&&!s_finishInput.Blocks());
 }
 puts("PASS rebound keyboard/mouse/controller Activate, native mouse swap and wheel direction, button/trigger/stick masks, unrelated keys preserved, hold/release/close latches and menu exclusions");
}
'''
with TemporaryDirectory(prefix='race-finish-input-') as tmp:
 cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(fixture+code+tests)
 subprocess.run(['g++','-std=c++17','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
