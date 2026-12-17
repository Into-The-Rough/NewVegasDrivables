"""Exercise the production keyboard/controller sampler and donut eligibility gates."""
from pathlib import Path
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'Drivables.cpp').read_text()
core=(root/'drivables/DriveActions.h').read_text()
def extract(text,start,end):
    a=text.index(start)
    return text[a:text.index(end,a)]
module=(root/'drivables/PlayerDriveInput.cpp').read_text()
def block(source,marker):
 a=source.index(marker);b=source.index('{',a)+1;depth=1
 while depth:
  depth+=(source[b]=='{')-(source[b]=='}');b+=1
 return source[a:b]
sampler='namespace PlayerDriveInput {DriveActions Sample(const decltype(s_cfg)&,bool,float);}'
sampler+='unsigned DrivablesFrame(){return 0;}\n'+extract(module,'\tstatic float s_testDriveMps','\n\n').replace('UInt32','unsigned')+'\n'
sampler+=block(module,'\tfloat ShapePadAxis(')
sampler+=block(module,'\tDriveActions PlayerDriveInput::Sample(').replace('const Config& config','const decltype(s_cfg)& config')
sampler+=block(source,'\tstatic DriveActions SampleDriveActions()')
sampler=sampler.replace('MountInput::Pad()','&padFixture')
actions=extract(core,'\tenum DriveInputSource', '\n}\n')
allowed=extract(source,'\t\tbool riddenBike =','\n\t\tinput.loadTargetLong')
stub=r"""
#include <cassert>
#include <cmath>
#include <cstdint>
#include "dynamics/DynamicsCore.h"
#include "drivables/RideControlsPolicy.h"
using UInt8=unsigned char;
bool keys[256]={};bool KeyHeld(unsigned key){return keys[key];}
struct {unsigned keyForward=17,keyBack=31,keyLeft=30,keyRight=32,keyHandbrake=56,keyBoost=42;bool boostOn=false,boat=false,hoverBike=false;} s_cfg;
struct XINPUT_GAMEPAD_EX {unsigned wButtons=0;unsigned char bRightTrigger=0,bLeftTrigger=0;short sThumbLX=0,sThumbLY=0;} padFixture;
constexpr unsigned kXboxMask_BUTTON_A=0x1000,kXboxMask_LB=0x100,kXboxMask_RB=0x200;
namespace RideControls {
 using namespace Drivables::RideControls;
 Ride CurrentRide(){return Ride::Motorbike;}
 bool KeyboardHeld(Action action){
  switch(action){
  case Action::MoveForward:return KeyHeld(s_cfg.keyForward);
  case Action::MoveBack:return KeyHeld(s_cfg.keyBack);
  case Action::MoveLeft:return KeyHeld(s_cfg.keyLeft);
  case Action::MoveRight:return KeyHeld(s_cfg.keyRight);
  case Action::Handbrake:return KeyHeld(s_cfg.keyHandbrake);
  case Action::Boost:return KeyHeld(s_cfg.keyBoost);
  default:assert(false);return false;
  }
 }
 bool PadHeldAction(Action action){
  auto code=ResolvePad(DefaultLayout(CurrentRide(),Mode::Riding).pad[(unsigned)action],nullptr);
  unsigned mask=code==kPadLB?kXboxMask_LB:code==kPadRB?kXboxMask_RB:code==kPadA?kXboxMask_BUTTON_A:0;
  return mask&&(padFixture.wButtons&mask);
 }
}
bool s_driving=true,s_aiDriving=false,s_airborne=false,s_rollover=false,s_impactBailoutPending=false,s_balanceBailoutPending=false;
unsigned s_mountPhase=0;float s_speed=0;
struct {bool active=false;} s_hkRollover;
struct Session {struct {bool gestureArmed=false,raised=false,stoppie=false;} motorcyclePitch;bool passiveMotion=false,flightAuthority=false;struct {float speed=0;} planarMotion;} session;
Session* s_cur=&session;
struct OSInputGlobals {unsigned char currKeyStates[256];static OSInputGlobals* GetSingleton(){return nullptr;}};
bool ConsoleIsOpen(){return false;}void Log(const char*,...){}
"""
code=stub+actions+sampler+'\nDriveActions s_actions;\nbool Eligible(bool abs=false){DrivingDynamics::Parameters p;p.motorcycle=true;DrivingDynamics::FrameInput input;\n'+allowed+'\nreturn abs ? input.motorcycleAbs : input.motorcycleDonutAllowed;}\n'
code+=r"""
int main(){
 keys[17]=keys[56]=keys[30]=true;
 auto keyboard=SampleDriveActions();assert(keyboard.source==kInputKeyboard);
 keys[17]=keys[56]=keys[30]=false;
 padFixture.bRightTrigger=255;padFixture.wButtons=kXboxMask_LB;padFixture.sThumbLX=-32768;
 auto pad=SampleDriveActions();assert(pad.source==kInputController&&pad.analogueSteer);
 assert(pad.throttle==keyboard.throttle&&pad.handbrake==keyboard.handbrake&&pad.steer==keyboard.steer);
 assert(pad.throttle==1&&pad.handbrake==1&&pad.steer==-1);
 padFixture.sThumbLX=32767;assert(SampleDriveActions().steer==1);
 padFixture.sThumbLX=18000;auto half=SampleDriveActions();assert(half.steer>0&&half.steer<1);
 padFixture.bRightTrigger=200;auto partial=SampleDriveActions();assert(partial.throttle>.6f&&partial.throttle<1);
 padFixture.wButtons=0;assert(SampleDriveActions().handbrake==0);
 padFixture.bLeftTrigger=255;assert(SampleDriveActions().brake==1);
 padFixture={};assert(SampleDriveActions().throttle==0&&SampleDriveActions().handbrake==0);
 //a remapped keyboard handbrake reaches the same action
 s_cfg.keyHandbrake=20;keys[17]=keys[20]=true;assert(SampleDriveActions().handbrake==1);
 assert(Eligible());
 s_actions.reverse=1;assert(Eligible(true));s_actions.reverse=0;
 auto& pitch=session.motorcyclePitch;
 for(bool* gate:{&pitch.gestureArmed,&pitch.raised,&pitch.stoppie,&s_aiDriving,&session.passiveMotion,&s_cfg.hoverBike}){
  *gate=true;assert(!Eligible(true));*gate=false;
 }
 bool* gates[]={&s_aiDriving,&s_airborne,&s_rollover,&s_hkRollover.active,&s_impactBailoutPending,
  &s_balanceBailoutPending,&session.passiveMotion,&session.flightAuthority,&s_cfg.hoverBike};
 for(auto gate:gates){*gate=true;assert(!Eligible());*gate=false;}
 s_driving=false;assert(!Eligible());s_driving=true;
 s_mountPhase=2;assert(!Eligible());s_mountPhase=0;
 s_actions.reverse=1;assert(!Eligible());s_actions.reverse=0;assert(Eligible());
}
"""
work=root/'build/motorcycle_donuts'
work.mkdir(parents=True,exist_ok=True)
cpp=work/'input.cpp';cpp.write_text(code)
for name,flags in [('input',['-O2']),('input_san',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
    exe=work/name
    subprocess.run(['g++','-std=c++17','-I'+str(root),*flags,str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS: production keyboard/pad actions, partial stick/trigger, release, remapping and runtime eligibility gates')
