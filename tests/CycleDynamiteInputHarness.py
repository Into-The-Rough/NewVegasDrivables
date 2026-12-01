"""Execute mapped Aim input from production, with IDA-backed native input boundaries."""
import subprocess
from CycleQueueHarness import extract, root
src=(root/'drivables/RaceDynamite.cpp').read_text()
code='\n'.join(extract(src,s) for s in ('static Point LookDirection(', 'static void ResetInput(', 'void CaptureInput(', 'void Paused('))
code=code.replace('((unsigned(__stdcall*)(unsigned))0xA24080)(button)','NativeButtonMask(button)').replace('(XINPUT_GAMEPAD_EX*)0x11F35A8','&pad').replace('(XINPUT_GAMEPAD_EX*)0x11F35B8','&previousPad')
fixture=r'''

#include "dynamics/RaceDynamite.h"
#include "drivables/RideControlsPolicy.h"
using namespace RaceDynamite;
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
using UInt16=std::uint16_t;
constexpr unsigned eCtrlID_AimBlock=6,kKeyState_Held=0;
enum {kXboxCtrl_LT=16,kXboxCtrl_RT=17,kXboxCtrl_LS_UP=19,kXboxCtrl_LS_DOWN=20,kXboxCtrl_LS_RIGHT=22,kXboxCtrl_LS_LEFT=23};
struct XINPUT_GAMEPAD_EX {unsigned eventCount=0;UInt16 wButtons=0;unsigned char bLeftTrigger=0,bRightTrigger=0;short sThumbLX=0,sThumbLY=0,sThumbRX=0,sThumbRY=0;};
XINPUT_GAMEPAD_EX pad,previousPad;
unsigned NativeButtonMask(unsigned code){switch(code){case 10:return 0x1000;case 11:return 0x2000;case 12:return 0x4000;default:return 0;}}
bool console=false,menu=false,controller=false;
bool ConsoleIsOpen(){return console;}
enum { Running }; unsigned s_phase=99;

unsigned GetPlayerVehicle(){return 0;}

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
  assert(action==6 && state==0);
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
OSInputGlobals input; bool available=true;
OSInputGlobals* OSInputGlobals::GetSingleton(){return available?&input:nullptr;}
namespace RideControls=Drivables::RideControls;
namespace Drivables::RideControls {
 //the action layer: the Aim control's key and mouse binds, and the bicycle layout's own pad button
 bool Held(Action action){
  assert(action==Action::Throw);
  if(ui.currentMode!=1 || console || menu)return false;
  Binding key=DefaultKey(action);assert(key.source==Source::Control && key.code==kAimBlock);
  unsigned code=input.keyBinds[key.code],mouse=input.mouseBinds[key.code];
  if(mouse<2 && input.ltrtButtonState)mouse=1-mouse;
  bool wheel=(mouse==8 && input.currMouseWheelScroll>0) || (mouse==9 && input.currMouseWheelScroll<0);
  bool keySide=(code!=255 && code && input.currKeyStates[code]) || (mouse<8 && input.currButtonStates[mouse]) || wheel;
  Layout layout=DefaultLayout(Ride::Bicycle,Mode::Riding);
  PadState state;state.buttons=pad.wButtons;state.leftTrigger=pad.bLeftTrigger;state.rightTrigger=pad.bRightTrigger;
  state.leftX=pad.sThumbLX;state.leftY=pad.sThumbLY;
  return keySide || (layout.present[(unsigned)action] && PadHeld(state,ResolvePad(layout.pad[(unsigned)action],input.controllerBinds)));
 }
}

bool s_active=true,s_down=false,s_held=false,s_latched=true,s_aimCaptured=false; int s_press=0;
Hand s_hands[kRacers];Rider s_riders[kRacers];Point s_aim;
struct NiVector3{float x,y,z;};bool camera=true;Point cameraDirection{0,1,0};
bool CameraAimRay(NiVector3&,NiVector3& dir){dir={cameraDirection.x,cameraDirection.y,cameraDirection.z};return camera;}
float s_poseAge[kRacers]{};
struct Visual{bool sound=true;}s_visual[kRacers];unsigned stops=0;
void Silence(Visual& v){v.sound=false;++stops;}
'''+code+r'''
void reset(){
 input={};memset(input.keyBinds,255,28);memset(input.mouseBinds,255,28);memset(input.controllerBinds,255,28);
 pad={};previousPad={};controller=false;s_hands[0].phase=Armed;s_hands[0].cooldown=0;
 s_aimCaptured=false;ResetInput();CaptureInput(true);
}
int main(){
 reset();input.mouseBinds[6]=1;
 input.currKeyStates[17]=input.lastKeyStates[17]=128;
 input.currButtonStates[0]=input.lastButtonStates[0]=128;
 input.currButtonStates[1]=input.lastButtonStates[1]=128;CaptureInput(true);
 assert(s_press==1 && s_held && !input.currButtonStates[1] && !input.lastButtonStates[1]);
 assert(input.currKeyStates[17] && input.lastKeyStates[17] && input.currButtonStates[0] && input.lastButtonStates[0]);
 s_press=0;input.currButtonStates[1]=128;CaptureInput(true);assert(!s_press && s_held);
 cameraDirection={-3,0,4};CaptureInput(true);
 assert(!s_held && s_aimCaptured && fabs(s_aim.x+.6f)<.0001 && fabs(s_aim.z-.8f)<.0001);
 cameraDirection={0,-1,0};CaptureInput(true);assert(fabs(s_aim.x+.6f)<.0001);
 input.currButtonStates[1]=128;CaptureInput(true);assert(s_press && !s_aimCaptured);
 s_press=0;CaptureInput(false);assert(!s_held && !stops);
 input.currButtonStates[1]=128;CaptureInput(true);assert(!s_press && s_held);
 CaptureInput(true);input.currButtonStates[1]=128;CaptureInput(true);assert(s_press);
 Paused();assert(!s_press && stops==8);
 reset();input.mouseBinds[6]=0;input.ltrtButtonState=1;
 input.currButtonStates[1]=input.lastButtonStates[1]=128;CaptureInput(true);assert(s_press && !input.currButtonStates[1] && !input.lastButtonStates[1]);
 reset();input.keyBinds[6]=45;input.currKeyStates[24]=input.currKeyStates[25]=input.currKeyStates[45]=input.lastKeyStates[45]=128;
 CaptureInput(true);assert(s_press && !input.currKeyStates[45] && !input.lastKeyStates[45] && input.currKeyStates[24] && input.currKeyStates[25]);
 //the pad throws on the bicycle layout's d-pad up, the Aim control's pad bind is still masked but no longer throws
 reset();controller=true;input.controllerBinds[6]=16;
 pad.bLeftTrigger=previousPad.bLeftTrigger=255;pad.bRightTrigger=previousPad.bRightTrigger=127;
 CaptureInput(true);assert(!s_press && !s_held && !pad.bLeftTrigger && !previousPad.bLeftTrigger && pad.bRightTrigger==127 && previousPad.bRightTrigger==127);
 reset();controller=true;input.controllerBinds[6]=10;pad.wButtons=previousPad.wButtons=0x1004;
 CaptureInput(true);assert(!s_press && pad.wButtons==4 && previousPad.wButtons==4);
 reset();controller=true;input.controllerBinds[6]=23;pad.sThumbLX=previousPad.sThumbLX=-20000;pad.sThumbLY=10000;
 CaptureInput(true);assert(!s_press && !pad.sThumbLX && !previousPad.sThumbLX && pad.sThumbLY==10000);
 reset();controller=true;input.controllerBinds[6]=16;pad.wButtons=previousPad.wButtons=RideControls::PadMask(RideControls::kPadUp);
 CaptureInput(true);assert(s_press && s_held && pad.wButtons==1 && previousPad.wButtons==1);
 pad.wButtons=0;CaptureInput(true);assert(!s_held && s_aimCaptured);
 //a wheel-bound Aim reads like the engine does, wheel up for 8, and is masked after the read
 reset();input.mouseBinds[6]=8;input.currMouseWheelScroll=input.lastMouseWheelScroll=120;
 CaptureInput(true);assert(s_press && s_held && !input.currMouseWheelScroll && !input.lastMouseWheelScroll);
 reset();input.mouseBinds[6]=9;input.currMouseWheelScroll=input.lastMouseWheelScroll=120;
 CaptureInput(true);assert(!s_press && !s_held);
 reset();input.mouseBinds[6]=1;input.currButtonStates[1]=128;console=true;CaptureInput(true);assert(!s_press && !s_held);console=false;
 reset();input.mouseBinds[6]=1;s_active=false;input.currButtonStates[1]=128;CaptureInput(true);assert(!s_press && input.currButtonStates[1]);s_active=true;
 available=false;CaptureInput(true);assert(!s_press && !s_held);available=true;
 camera=false;s_riders[0].car.heading=kPi;Point fallback=LookDirection();assert(fallback.y<-.999f);
 camera=true;cameraDirection={0,0,0};fallback=LookDirection();assert(fallback.y<-.999f);
 puts("production Aim input: RMB/remapped keyboard/mouse/swapped buttons/d-pad up throws, Aim pad bind masked without throwing, wheel binds read like the engine, current+last suppression, release camera snapshot, pause latch, riding inputs preserved");
}
'''
cam=(root/'drivables/CamTrim.cpp').read_text()
a=cam.index('void __fastcall PollDevicesHook(') if 'void __fastcall PollDevicesHook(' in cam else cam.index('PollDevicesHook(')
hook=cam[a:cam.index('InjectMountApproachInput(base)',a)]
assert hook.index('s_pollDetour.GetOverwrittenAddr()') < hook.index('Racing::CaptureFinishInput()')
out=root/'build/cycle_dynamite_fix_20260916';out.mkdir(parents=True,exist_ok=True)
cpp=out/'input.cpp';exe=out/'input';cpp.write_text(fixture)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
