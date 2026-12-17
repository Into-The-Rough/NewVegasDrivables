"""exercise held horse look input and return without running the game."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
camera = (root / "drivables/DriveCamera.cpp").read_text()
main = (root / "Drivables.cpp").read_text()
poll = (root / "drivables/CamTrim.cpp").read_text()
start = main.index("\tvoid HorseLook::CaptureInput()")
end = main.index("{", start) + 1
depth = 1
while depth:
    depth += (main[end] == "{") - (main[end] == "}")
    end += 1
capture = main[start:end].replace("HorseLook::", "Drivables::HorseLook::")
pet = (root / "drivables/HorsePetting.cpp").read_text()
start = pet.index("\tvoid SuppressMappedControlDevices(")
suppression = pet[start:pet.index("\n\tvoid InjectHorsePettingInput", start)]
suppression = suppression.replace("((unsigned(__stdcall*)(unsigned))0xA24080)(button)", "MappedMask(button)")
assert poll.index("GetOverwrittenAddr())(input)") < poll.index("HorseLook::CaptureInput();")
assert poll.index("HorseLook::CaptureInput();") < poll.index("if (HorseLook::state.TakeDrop()) Log(")
assert "bool viewSteer = !lookKey && s_cfg.mountViewSteer" in main
assert "LivingMount::ViewSteer(intentYaw, s_heading" in main
assert "HorseLook::state.Intent(pc->rotation.z)" in main
assert "HorseLook::state.owner == mount->refID" in main
motion = (root / "camera/DrivingCameraMotion.cpp").read_text()
start = motion.index("void FollowMount(")
end = motion.index("\n\tvoid MountBoom(", start)
start_call = main.index("bool steppingOff =", main.index("static void UpdateLivingMount(Actor* mount, PlayerCharacter* pc, float dt)\n"))
end_call = main.index('TraceCameraHandoff("mount-seat")', start_call)
follow_call = main[start_call:end_call]
assert 'DrivingCameraMotion::FollowMount(' in follow_call

assert "LivingMount::ViewRecentreRate(pc->rotation.z, heading, viewAims, state.mountLookHold, yawFollowRate)" in motion[start:end]
assert "HorseLook::state.View(yaw, pitch);" in motion[start:end]
assert "HorseLook::state.Return(pc->rotation.z, state.lastYaw, pitch, state.lastPitch, dt)" in motion[start:end]
assert "if (!viewSteer) HorseLook::state.EndReturn();" in motion[start:end]
assert "HorseLook::state = {};" in camera[camera.index("void RestoreCameraState("):]
assert "ApplyMountedRidersAfterAnimation" not in camera

fixture = r'''
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <cstdint>
#include <algorithm>
#include <cmath>
#include "drivables/HorseLook.h"
using namespace Drivables::HorseLook;
using UInt32=unsigned;using UInt16=unsigned short;
enum ControlCode {eCtrlID_TogglePOV=13};
enum {kKeyState_Held=0,kXboxCtrl_LT=16,kXboxCtrl_RT=17,kXboxCtrl_LS_UP=19,
 kXboxCtrl_LS_DOWN=20,kXboxCtrl_LS_LEFT=23,kXboxCtrl_LS_RIGHT=22};
struct XINPUT_GAMEPAD_EX {unsigned short wButtons=0;unsigned char bLeftTrigger=0,bRightTrigger=0;
 short sThumbLX=0,sThumbLY=0,sThumbRX=1000,sThumbRY=-2000;} pad,lastPad;
auto kHorseCommandGameXInput=reinterpret_cast<std::uintptr_t>(&pad);
auto kHorsePetPreviousXInput=reinterpret_cast<std::uintptr_t>(&lastPad);
unsigned MappedMask(unsigned code){return code==8?64:code==9?128:code==15?256:0;}
bool controller=false;
unsigned clockMs=1000;
unsigned GetTickCount(){return clockMs;}
constexpr unsigned kMiddleButton=2;
struct OSInputGlobals {
 unsigned char currKeyStates[256]{},lastKeyStates[256]{};
 unsigned char currButtonStates[8]{},lastButtonStates[8]{};
 unsigned char keyBinds[28],mouseBinds[28],controllerBinds[28];
 int currMouseWheelScroll=0,lastMouseWheelScroll=0;
 bool ltrtButtonState=false;
 int currMouseMovementX=42,currMouseMovementY=-7;
 OSInputGlobals(){std::fill_n(keyBinds,28,255);std::fill_n(mouseBinds,28,255);
  std::fill_n(controllerBinds,28,255);mouseBinds[13]=2;}
 bool GetControlState(ControlCode control,int kind){
  assert(control==eCtrlID_TogglePOV&&kind==kKeyState_Held);
  if(controller){auto c=controllerBinds[control];return c==16?pad.bLeftTrigger!=0:
   c==17?pad.bRightTrigger!=0:(pad.wButtons&MappedMask(c))!=0;}
  auto key=keyBinds[control],mouse=mouseBinds[control];if(mouse<2&&ltrtButtonState)mouse=1-mouse;
  return (key!=255&&(currKeyStates[key]&128))||(mouse<8&&(currButtonStates[mouse]&128));
 }
 static OSInputGlobals* GetSingleton();
} input;
bool haveInput=true;
OSInputGlobals* OSInputGlobals::GetSingleton(){return haveInput?&input:nullptr;}
struct InterfaceManager {int currentMode=1;static InterfaceManager* GetSingleton();} ui;
struct VATSCameraData {int mode=0;static VATSCameraData* Get(){static VATSCameraData data;return &data;}};
struct {bool active=false;} s_cameraTransition;
using UInt32=unsigned;
bool haveUI=true,console=false,menu=false;
InterfaceManager* InterfaceManager::GetSingleton(){return haveUI?&ui:nullptr;}
bool ConsoleIsOpen(){return console;}
namespace ConfigMenu {bool IsOpen(){return menu;}}
struct {bool driving=true;struct {bool livingMount=true;} cfg;struct {unsigned phase=0;} transition;unsigned vehRefID=42;} s_playerSession;
namespace RideControls {enum class Action {FreeLook}; bool Held(Action){return input.GetControlState(eCtrlID_TogglePOV,kKeyState_Held);}}
namespace Drivables::HorseLook {State state;}
unsigned logs=0;
void Log(const char*,const char*){++logs;}
'''
tests = r'''
int main(){
 for(auto& b:input.currButtonStates)b=128;
 for(auto& b:input.lastButtonStates)b=128;
 CaptureInput();assert(state.held&&state.owner==42&&logs==1);
 for(unsigned i=0;i<8;++i){
  assert(input.currButtonStates[i]==(i==kMiddleButton?0:128));
  assert(input.lastButtonStates[i]==(i==kMiddleButton?0:128));
 }
 assert(input.currMouseMovementX==42&&input.currMouseMovementY==-7);
 float yaw=2,pitch=.3f;
 state.View(yaw,pitch);assert(yaw==2&&pitch==.3f);
 input.currButtonStates[2]=128;CaptureInput();assert(logs==1);
 yaw=-2.8f;pitch=-.8f;state.View(yaw,pitch);
 assert(yaw==-2.8f&&pitch==-.8f); //holding never follows the horse
 CaptureInput();assert(!state.held&&!state.Detached()&&logs==2);
 state.View(yaw,pitch);assert(yaw==-2.8f&&pitch==-.8f);
 State s;s.Capture(5,true);yaw=3;pitch=.2f;s.View(yaw,pitch);
 yaw=-3;pitch=-.4f;s.Capture(5,false);
 assert(!s.Detached()&&yaw==-3&&pitch==-.4f);
 s.Capture(5,true);yaw=1;s.View(yaw,pitch);s.Capture(5,false);
 s.Capture(5,true);assert(s.held);
 s.Capture(6,false);assert(!s.Detached()&&s.owner==6);
 s.Capture(0,true);assert(!s.Detached()&&!s.owner);
 for(int blocked=0;blocked<10;++blocked){
  input.currButtonStates[2]=input.lastButtonStates[2]=128;
  s_playerSession.driving=blocked!=0;s_playerSession.cfg.livingMount=blocked!=1;
  s_playerSession.transition.phase=blocked==2;console=blocked==3;menu=blocked==4;
  ui.currentMode=blocked==5?2:1;haveInput=blocked!=6;haveUI=blocked!=7;
  VATSCameraData::Get()->mode=blocked==8;s_cameraTransition.active=blocked==9;
  CaptureInput();assert(!state.Detached());
  assert(state.owner==(blocked<3?0:42));
  assert(input.currButtonStates[2]==128&&input.lastButtonStates[2]==128);
 }
 haveUI=true;s_cameraTransition.active=false;state.Capture(42,true);menu=true;
 CaptureInput();assert(!state.held&&state.owner==42);
 menu=false;input.currButtonStates[2]=0;CaptureInput();assert(!state.Detached());
 yaw=2;pitch=.1f;state.View(yaw,pitch);
 assert(yaw==2&&pitch==.1f);
 for(unsigned key:{33u,44u}){
  state={};input=OSInputGlobals();input.mouseBinds[13]=255;input.keyBinds[13]=key;
  input.currKeyStates[key]=input.lastKeyStates[key]=128;input.currKeyStates[17]=128;
  CaptureInput();assert(state.held&&!input.currKeyStates[key]&&!input.lastKeyStates[key]);
  assert(input.currKeyStates[17]==128);clockMs+=50;CaptureInput();
  assert(state.TakeTap()&&!state.TakeTap()&&!state.Detached());
 }
 for(unsigned mouse:{0u,2u,4u}){
  state={};input=OSInputGlobals();input.mouseBinds[13]=mouse;input.ltrtButtonState=true;
  unsigned physical=mouse==0?1:mouse;
  input.currButtonStates[physical]=input.lastButtonStates[physical]=128;
  input.currButtonStates[7]=128;CaptureInput();assert(state.held);
  assert(!input.currButtonStates[physical]&&!input.lastButtonStates[physical]);
  assert(input.currButtonStates[7]==128&&input.currMouseMovementX==42&&input.currMouseMovementY==-7);
  clockMs+=300;CaptureInput();assert(!state.TakeTap()&&!state.Detached());
 }
 controller=true;
 for(unsigned code:{8u,9u,15u,16u,17u}){
  state={};input=OSInputGlobals();pad={};lastPad={};input.controllerBinds[13]=code;
  pad.wButtons=lastPad.wButtons=MappedMask(code)|4096;
  if(code==16)pad.bLeftTrigger=lastPad.bLeftTrigger=128;
  if(code==17)pad.bRightTrigger=lastPad.bRightTrigger=128;
  CaptureInput();assert(state.held&&pad.wButtons==4096&&lastPad.wButtons==4096);
  assert(!pad.bLeftTrigger&&!lastPad.bLeftTrigger&&!pad.bRightTrigger&&!lastPad.bRightTrigger);
  assert(pad.sThumbRX==1000&&pad.sThumbRY==-2000);
  clockMs+=300;CaptureInput();assert(!state.TakeTap()&&!state.Detached());
 }
 State wrap;wrap.Capture(7,true,0xfffffff0u,true);wrap.Capture(7,false,20,true);assert(wrap.TakeTap());
 //a hand resting on the mouse still taps, a real look drops the tap and says so, a long hold is free look only
 for(float drift:{0.1f,0.2f}){
  State t;t.Capture(9,true,100,true);float y=1,pt=0;t.View(y,pt);y=1+drift;t.View(y,pt);t.Capture(9,false,200,true);
  bool kept=drift<kTapLookTolerance;assert(t.TakeTap()==kept&&t.TakeDrop()==!kept&&!t.TakeDrop());
 }
 assert(kTapLookTolerance>0.14f&&kTapLookTolerance<0.16f);
 State hold;hold.Capture(9,true,100,true);float hy=1,hp=0;hold.View(hy,hp);hy=2;hold.View(hy,hp);
 hold.Capture(9,false,100+kTapMilliseconds,true);assert(!hold.TakeTap()&&!hold.TakeDrop());
 const float deg=0.01745329f;
 LivingMount::Params ride={708.75f,91.875f,183.75f,75,216.7685f,140,708.75f,620,336,260,84.375f,.8f,.5f,.65f,507.2f,420,.5f,.3f};
 for(float fps:{30.f,60.f,144.f}){
  State look;look.Capture(9,false);
  LivingMount::State horse={336,0,false,false,false,0,0,false};
  float dt=1/fps,camera=0,last=0,pitch=0,drift=0,driftAfter=0,released=-1;
  for(int i=0;i<(int)std::lround(9.5f*fps);++i){
   float t=i*dt;bool down=t<1.5f;
   look.Capture(9,down,unsigned(t*1000),true);
   if(down)camera=std::fmin(t/.3f,1.f)*90*deg;
   LivingMount::Input in={1,0,0,LivingMount::ViewSteer(look.Intent(camera),horse.heading,1,0,35),false,true,0,0};
   LivingMount::Step(horse,ride,in,91.875f,dt);
   if(look.Detached())look.View(camera,pitch);
   else{if(released<0)released=t;camera=look.Return(camera,last,dt);}
   last=camera;
   drift=std::fmax(drift,std::fabs(horse.heading));
   if(released>=0&&t-released<=2)driftAfter=std::fmax(driftAfter,std::fabs(horse.heading));
  }
  assert(drift<1*deg&&driftAfter<1*deg);
  assert(!look.returning&&std::fabs(camera)<.002f);
  printf("free look at %.0f fps: heading drift %.3f deg held and released\n",fps,drift/deg);
 }
 {
  //a look already turning the horse finishes on the frozen intent
  State look;look.Capture(9,false);
  LivingMount::State horse={336,0,false,false,false,0,0,false};
  float dt=1/60.f,camera=60*deg,last=camera,pitch=0;
  for(int i=0;i<600;++i){
   float t=i*dt;bool down=t>=.3f&&t<4;
   look.Capture(9,down,unsigned(t*1000),true);
   if(down&&t>=.35f)camera=-90*deg;
   LivingMount::Input in={1,0,0,LivingMount::ViewSteer(look.Intent(camera),horse.heading,1,0,35),false,true,0,0};
   LivingMount::Step(horse,ride,in,91.875f,dt);
   if(look.Detached())look.View(camera,pitch);else camera=look.Return(camera,last,dt);
   last=camera;
  }
  assert(std::fabs(horse.heading-60*deg)<3*deg);
 }
 {
  //mouse travel during the return moves the reins and the camera together
  State look;look.Capture(9,true,0,true);float yaw=0,pitch=0;look.View(yaw,pitch);
  look.Capture(9,false,1000,true);assert(look.returning&&look.Intent(1.f)==0);
  float camera=look.Return(1.f,1.f,1/60.f);
  float offset=LivingMount::WrapAngle(camera-look.holdYaw);
  float moved=look.Return(camera+.2f,camera,1/60.f);
  assert(std::fabs(look.holdYaw-.2f)<1e-5f&&LivingMount::WrapAngle(moved-look.holdYaw)<offset);
  look.EndReturn();assert(look.Intent(2.f)==2.f);
  State tap;tap.Capture(9,true,0,true);yaw=.5f;tap.View(yaw,pitch);tap.Capture(9,false,100,true);
  assert(tap.returning&&tap.Return(.5f,.5f,1/60.f)==.5f&&!tap.returning&&tap.TakeTap());
 }
 puts("horse look: held orbit, release eases back to the frozen intent without a veer, both-edge consumption, ownership and menus passed");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / "horse-look.cpp"
    gate = """
namespace DrivingCameraMotion {
 void FollowMount(float& camera,int,float heading,float,bool,bool,bool,bool) {camera=heading;}
}
float CameraAtExit(unsigned s_mountPhase,float pc){
 int s_cfg=0;float s_heading=1,dt=.016f;bool freeLook=false,lookKey=false,viewSteer=true,viewAims=false;
""" + follow_call + """
 return pc;
}
"""
    gate_tests = """
 assert(CameraAtExit(0,-1.f)==1.f);
 for(float yaw:{-2.f,0.f,2.f})for(unsigned phase:{6u,2u})assert(CameraAtExit(phase,yaw)==yaw);
"""
    path.write_text(fixture + suppression + capture + gate + tests.replace('int main(){', 'int main(){' + gate_tests))
    exe = Path(temp) / "horse-look"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-fsanitize=address,undefined",
                    "-I", str(root), str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
