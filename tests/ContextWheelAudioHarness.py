"""Replay production wheel input: one cue per focus/press and no held-button repeats."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'drivables/HorseCommandMenu.cpp').read_text()
def block(marker):
 start=source.index(marker);end=source.index('{',start)+1;depth=1
 while depth:
  depth+=(source[end]=='{')-(source[end]=='}');end+=1
 return source[start:end]
methods=['void HorseCommandWheel::Select(', 'void HorseCommandWheel::StepSelection(',
         'void HorseCommandWheel::CloseWith(', 'void HorseCommandWheel::DoClick(',
         'void HorseCommandWheel::DoIdle(', 'bool HorseCommandWheel::DoGamepad(']
fixture=r'''
#include <cassert>
#include <cstdio>
#include <type_traits>
using UInt32=unsigned;using SInt32=int;
namespace NativeUI{enum class Sound{Ok,Cancel,Focus};unsigned ok=0,cancel=0,focus=0;void Play(Sound s){if(s==Sound::Ok)++ok;else if(s==Sound::Cancel)++cancel;else ++focus;}}
struct Tile{};
enum Action{kActionNone,kActionVehicleClose,kActionDrive};
struct InterfaceManager{static InterfaceManager* GetSingleton(){static InterfaceManager m;return &m;}};
template<class R,class...A>R ThisCall(unsigned,A...){if constexpr(!std::is_void_v<R>)return {};}
constexpr unsigned kMenuID=1073,kScanCodeEscape=1;
constexpr unsigned kXboxMask_BUTTON_A=1,kXboxMask_BUTTON_B=2;
enum{kXboxCtrl_BUTTON_A,kXboxCtrl_BUTTON_B,kXboxCtrl_DPAD_LEFT,kXboxCtrl_DPAD_RIGHT};
struct XINPUT_GAMEPAD_EX{unsigned wButtons=0;}pad,previous;
auto* kGameControllerCurrent=&pad;auto* kGameControllerPrevious=&previous;
struct OSInputGlobals{unsigned char currKeyStates[256]{},currButtonStates[8]{};static OSInputGlobals* GetSingleton();}input;
OSInputGlobals* OSInputGlobals::GetSingleton(){return &input;}
class HorseCommandWheel{
public:
 struct {bool vehicle=true;unsigned refID=42;}view;
 int selected=3;bool closing=false,mouseArmed=true,controllerArmed=true;
 bool used[8]={true,true,true,true,true,true,true,true},enabled[8]={true,true,true,true,true,true,true,true};
 void Select(UInt32);void StepSelection(int);void CloseWith(Action);void DoClick(SInt32,Tile*);void DoIdle();bool DoGamepad(int,float);
 bool SlotUsed(unsigned i){return used[i];}bool SlotEnabled(unsigned i){return enabled[i];}Action SlotAction(unsigned){return kActionDrive;}
 void RefreshSelection(){}void SelectFromController(){}
};
HorseCommandWheel wheel;HorseCommandWheel* s_menu=&wheel;
Action s_pendingAction=kActionNone;unsigned s_pendingRefID=0;
void Fresh(){wheel={};s_menu=&wheel;s_pendingAction=kActionNone;s_pendingRefID=0;pad={};previous={};input={};NativeUI::ok=NativeUI::cancel=NativeUI::focus=0;}
'''
checks=r'''
int main(){
 Fresh();wheel.Select(4);wheel.Select(4);assert(NativeUI::focus==1);wheel.used[5]=false;wheel.StepSelection(1);assert(wheel.selected==6&&NativeUI::focus==2);
 Fresh();wheel.DoClick(3,nullptr);assert(NativeUI::ok==1&&s_pendingAction==kActionDrive);wheel.DoClick(3,nullptr);assert(NativeUI::ok==1);
 Fresh();wheel.enabled[3]=false;wheel.DoClick(3,nullptr);assert(NativeUI::cancel==1&&s_pendingAction==kActionNone&&!wheel.closing);
 Fresh();wheel.DoClick(11,nullptr);assert(NativeUI::cancel==1&&s_pendingAction==kActionVehicleClose&&!s_menu);
 Fresh();wheel.enabled[3]=false;pad.wButtons=kXboxMask_BUTTON_A;wheel.DoIdle();wheel.DoGamepad(kXboxCtrl_BUTTON_A,1);wheel.DoIdle();assert(NativeUI::cancel==1&&!NativeUI::ok);
 pad.wButtons=0;wheel.DoIdle();pad.wButtons=kXboxMask_BUTTON_A;wheel.DoGamepad(kXboxCtrl_BUTTON_A,1);wheel.DoIdle();assert(NativeUI::cancel==2);
 Fresh();pad.wButtons=kXboxMask_BUTTON_A;wheel.DoGamepad(kXboxCtrl_BUTTON_A,1);wheel.DoIdle();assert(NativeUI::ok==1);
 Fresh();input.currKeyStates[kScanCodeEscape]=128;wheel.DoIdle();wheel.DoIdle();assert(NativeUI::cancel==1);
 puts("wheel audio: focus changes, mouse/controller confirms, disabled actions, hold/release and close idempotence passed");
}
'''
with TemporaryDirectory() as temp:
 cpp=Path(temp)/'wheel.cpp';exe=Path(temp)/'wheel';cpp.write_text(fixture+'\n'.join(block(m) for m in methods)+checks)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
