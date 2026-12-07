"""Replay an F10 pad capture and reload the resulting Pad section."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
controls = (root / "drivables/RideControls.cpp").read_text()
menu = (root / "drivables/ConfigMenu.cpp").read_text()
ui = (root / "drivables/NativeUI.cpp").read_text()
combat = (root / "drivables/VehicleCombat.cpp").read_text()
policy_test = (root / "tests/RideControlsPolicyHarness.cpp").read_text()


def function(source, signature):
    start = source.index(signature)
    brace = source.index("{", start)
    depth = 1
    for i in range(brace + 1, len(source)):
        depth += (source[i] == "{") - (source[i] == "}")
        if depth == 0:
            return source[start:i + 1]
    raise ValueError(signature)


program = r'''
#include "tests/msvc_compat.h"
#include "drivables/RideControls.h"
#include "drivables/BoardShortcut.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace Drivables;
using DWORD = unsigned;
constexpr unsigned MAX_PATH=260;
using UInt8=uint8_t;using UInt16=uint16_t;using UInt32=uint32_t;using SInt32=int32_t;
template<size_t N,class... A> void sprintf_s(char (&out)[N],const char* fmt,A... args){snprintf(out,N,fmt,args...);}
std::string disk;
bool writable=true;
void IniPath(const char* file,char (&path)[MAX_PATH]){snprintf(path,sizeof(path),"%s",file);}
bool WritePrivateProfileSectionA(const char*,const char* section,const char*){
    if(!writable) return false;
    disk.clear();
    for(;*section;section+=strlen(section)+1) disk.append(section,strlen(section)+1);
    return true;
}
DWORD GetPrivateProfileSectionA(const char*,char* out,unsigned capacity,const char* path){
    if(!strstr(path,"_settings")) return 0;
    assert(disk.size()+1<capacity);
    memcpy(out,disk.c_str(),disk.size()+1);
    return disk.size();
}
namespace Drivables::RideControls {
struct {bool live=true;UInt8 padBinds[28];} s_now;
Ride s_ride=Ride::Car; Mode s_mode=Mode::Riding; Layout s_layout{};
std::vector<PadOverride> s_userOverrides,s_baseOverrides;
void Log(const char*,...){}
unsigned MenuChord(){return 0;}
void CancelCameraInput(){}
''' + controls[controls.index('static void Combined('):controls.index('static void IniPath(')] + controls[
    controls.index('static void ReadPadSection('):controls.index('void TipPadCodes(')] + controls[
    controls.index('static void SetPadButton('):controls.index('void SetContext(')] + r'''
}
using namespace RideControls;
''' + function(policy_test, 'static void DefaultPadBinds(') + r'''
struct OSInputGlobals {UInt8 controllerBinds[28];} game;
enum {kKeyState_Held,kKeyState_Pressed,kKeyState_Depressed};
constexpr unsigned eCtrlID_ReadyItem=kReadyItem;
PadState current{},prior{};
namespace Drivables::RideControls {
uint8_t PadCode(Action a){return ActionPadCode(s_layout,a,game.controllerBinds);}
bool Held(Action a){return PadHeld(current,PadCode(a));}
bool Pressed(Action a){return Held(a)&&!PadHeld(prior,PadCode(a));}
bool Released(Action a){return !Held(a)&&PadHeld(prior,PadCode(a));}
}
namespace MountInput {
bool ControlState(unsigned id,unsigned state){
    UInt8 code=game.controllerBinds[id];bool now=PadHeld(current,code),before=PadHeld(prior,code);
    return state==kKeyState_Held?now:state==kKeyState_Pressed?now&&!before:before&&!now;
}
}
''' + function(combat, 'static bool ReadyItemInput(') + r'''
struct XINPUT_GAMEPAD_EX {UInt16 wButtons=0;UInt8 bLeftTrigger=0,bRightTrigger=0;};
XINPUT_GAMEPAD_EX s_pad,s_prevPad;
constexpr unsigned kPadRowCapacity=kActionCount,kKeyEscape=1,kKeyBackspace=14;
constexpr DWORD kPadCaptureTimeoutMs=8000;
bool s_blockEscapeRelease=false,s_blockPadRelease=false;
UInt32 s_padRide=(unsigned)Ride::Car,s_padRow=0;
SInt32 s_padCapture=-1;
DWORD s_padCaptureStart=0;
BoardShortcut::Capture s_boardCapture;
UInt8 s_keys[256]{}, s_prevKeys[256]{};
UInt32 s_toggleKey=0x44;
char s_status[96]={};
DWORD GetTickCount(){return 100;}
bool KeyPressed(unsigned){return false;}
unsigned CurrentPadRows(PadRow* rows){return PadRows((Ride)s_padRide,rows,kPadRowCapacity);}
''' + menu[menu.index('void BeginPadCapture('):menu.index('GlobalSettingDef RaceSetting(')] + r'''
int main(){
    DefaultPadBinds(s_now.padBinds);
    DefaultPadBinds(game.controllerBinds);
    auto binding=[](Action a,Mode mode){
        return ResolvePad(BuildLayout(Ride::Car,mode).pad[(unsigned)a],s_now.padBinds);
    };
    auto press=[](UInt8 code){
        s_prevPad=s_pad;s_pad={};s_pad.wButtons=PadMask(code);
        if(code==kPadRT)s_pad.bRightTrigger=255;
        if(code==kPadLT)s_pad.bLeftTrigger=255;
        UpdatePadCapture();
    };
    auto capture=[&](UInt8 code){
        PadRow rows[kPadRowCapacity];
        auto count=CurrentPadRows(rows);
        unsigned horn=0;
        while(horn<count&&rows[horn].action!=Action::Horn) ++horn;
        assert(horn<count);
        s_pad.wButtons=PadMask(kPadA);
        BeginPadCapture(horn);
        press(kPadA); assert(s_padCapture==(int)horn);
        press(kPadNone); press(code);
    };
    unsigned failures=0;
    for(auto button:kCapturablePad){
        disk.clear();LoadPadOverrides();capture(button);
        unsigned expected=AxisOwned(Ride::Car,button)?kPadL3:button;
        LoadPadOverrides();
        for(auto mode:{Mode::Riding,Mode::WeaponDrawn}){
            bool ok=binding(Action::Horn,mode)==expected;
            if(expected==kPadX)ok &= binding(mode==Mode::Riding?Action::WeaponToggle:Action::Reload,mode)==kPadL3;
            if(expected==kPadR3)ok &= binding(Action::LookBack,mode)==kPadL3;
            if(!ok){fprintf(stderr,"Horn -> %s, mode %d: %s\n",PadCodeName(button),(int)mode,s_status);++failures;}
        }
    }
    disk.clear();LoadPadOverrides();capture(kPadX);LoadPadOverrides();
    s_layout=BuildLayout(Ride::Car,Mode::WeaponDrawn);
    current.buttons=PadMask(kPadX);
    assert(Held(Action::Horn)&&!ReadyItemInput(&game,kKeyState_Held));
    current.buttons=PadMask(kPadL3);
    assert(!Held(Action::Horn)&&ReadyItemInput(&game,kKeyState_Pressed));
    prior=current;current={};
    assert(ReadyItemInput(&game,kKeyState_Depressed));
    s_layout=DefaultLayout(Ride::Skateboard,Mode::Riding);
    current.buttons=PadMask(kPadX);
    assert(ReadyItemInput(&game,kKeyState_Held));
    capture(kPadR3);LoadPadOverrides();
    assert(binding(Action::LookBack,Mode::Riding)==kPadX && binding(Action::Horn,Mode::Riding)==kPadR3);
    auto saved=disk;writable=false;capture(kPadX);
    if(binding(Action::Horn,Mode::Riding)!=kPadR3||disk!=saved||!strstr(s_status,"SAVE"))++failures;
    writable=true;disk.clear();LoadPadOverrides();
    assert(!BoardShortcut::Get().key && !BoardShortcut::Get().first);
    s_boardCapture={true,true,false};s_padCapture=1;
    s_keys[35]=s_prevKeys[35]=128;UpdatePadCapture();assert(s_padCapture==1);
    s_keys[35]=s_prevKeys[35]=0;s_keys[35]=128;UpdatePadCapture();
    assert(s_padCapture==-1 && BoardShortcut::Get().key==35);
    s_keys[35]=0;
    assert(!BoardShortcut::SetKey(35,35,s_status,sizeof(s_status)));
    assert(!BoardShortcut::SetKey(0x44,s_toggleKey,s_status,sizeof(s_status)));
    assert(!BoardShortcut::SetChord(kPadR3,kPadL3,0,s_status,sizeof(s_status)));
    s_boardCapture={true,false,false};
    s_padCapture=1;
    s_pad.wButtons=PadMask(kPadA);UpdatePadCapture();
    assert(!BoardShortcut::Get().first && s_padCapture==1);
    s_pad={};UpdatePadCapture();s_pad.wButtons=PadMask(kPadLB);UpdatePadCapture();
    assert(!BoardShortcut::Get().first && s_padCapture==1);
    s_pad.bRightTrigger=128;UpdatePadCapture();
    LoadPadOverrides();
    assert(s_padCapture==-1 && BoardShortcut::Get().first==kPadLB && BoardShortcut::Get().second==kPadRT && BoardShortcut::Get().key==35);
    PadState hardware{};
    auto poll=[&](bool gameplay=true,unsigned menu=0){return BoardShortcut::Poll(gameplay,s_keys,hardware,s_toggleKey,menu);};
    poll();s_keys[35]=128;assert(poll().key==35 && BoardShortcut::Take() && !BoardShortcut::Take());
    assert(poll().key==35 && !BoardShortcut::Take());poll(false);poll();assert(!BoardShortcut::Take());
    s_keys[35]=0;poll();hardware.buttons=PadMask(kPadLB);
    assert(poll().buttons==0 && !BoardShortcut::Take());
    hardware.rightTrigger=50;poll();assert(!BoardShortcut::Take());
    hardware.rightTrigger=128;auto suppressed=poll();
    assert(suppressed.rightTrigger && suppressed.buttons==PadMask(kPadLB) && BoardShortcut::Take());
    hardware.rightTrigger=0;poll();hardware.rightTrigger=128;poll();assert(!BoardShortcut::Take());
    hardware={};poll();hardware.buttons=PadMask(kPadLB);hardware.rightTrigger=128;poll();
    poll(false);assert(!BoardShortcut::Take());poll();assert(!BoardShortcut::Take());
    assert(BoardShortcut::SetKey(0,s_toggleKey,s_status,sizeof(s_status)));
    assert(BoardShortcut::SetChord(0,0,0,s_status,sizeof(s_status)));LoadPadOverrides();
    assert(!BoardShortcut::Get().key && !BoardShortcut::Get().first);
    return failures?1:0;
}
'''

pointer = r'''
#include <cassert>
#include <initializer_list>
using UInt8=unsigned char;
#include "drivables/MenuDraw.h"
#include "drivables/GameTextures.h"
using namespace Drivables;
using MenuDraw::Rect;
bool s_padGlyphs=false,s_live=true;
ImVec2 s_pointer(20,20);
constexpr char kCursor[]="cursor";
constexpr float kCursorTip=3;
int draws=0,lookups=0;
bool texture=true;
GameTextures::Texture GameTextures::Get(const char*){++lookups;return {texture?1u:0u,16,16};}
ImU32 Hud(float){return 0;}
struct Draw {
    void AddImage(ImTextureID,ImVec2,ImVec2,ImVec2,ImVec2,ImU32){++draws;}
    void AddTriangleFilled(ImVec2,ImVec2,ImVec2,ImU32){++draws;}
};
''' + function(ui, "bool Hovered(") + function(ui, "void Cursor(").replace("ImDrawList*", "Draw*") + r'''
int main(){
    Draw draw;
    for(bool pad:{false,true,false}){
        s_padGlyphs=pad;
        assert(Hovered({0,0,40,40})==!pad);
        draws=lookups=0;
        for(bool loaded:{true,false}){texture=loaded;Cursor(&draw,20,20,1);}
        assert(draws==(pad?0:2)&&lookups==draws);
    }
}
'''

with tempfile.TemporaryDirectory() as directory:
    for name, source in (("pad", program), ("cursor", pointer)):
        cpp = Path(directory) / (name + ".cpp")
        cpp.write_text(source)
        exe = cpp.with_suffix("")
        subprocess.run(["g++", "-std=c++17", "-I", str(root), str(cpp), *([str(root/"drivables/BoardShortcut.cpp")] if name == "pad" else []), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
print("PASS F10 Horn capture, exchanges across weapon modes, save/reload, write failure and pad cursor gating")
