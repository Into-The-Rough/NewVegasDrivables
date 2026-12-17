"""Replay an F10 pad capture and reload the resulting Pad section."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
controls = (root / "drivables/RideControls.cpp").read_text()
menu = (root / "drivables/ConfigMenu.cpp").read_text()
ui = (root / "drivables/NativeUI.cpp").read_text()
keys_page = (root / "drivables/ControlsKeysPage.h").read_text()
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
#include "drivables/MenuNavPolicy.h"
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
Ride s_ride=Ride::Car; Mode s_mode=Mode::Riding; Layout s_layout{}, s_kitLayout{};
uint64_t s_absent=0;
namespace MountAbility{bool Kick(const Config&){return true;}bool Horn(const Config&){return true;}bool Jump(const Config&){return true;}bool Footwork(const Config&){return true;}}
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
struct XINPUT_GAMEPAD_EX {UInt16 wButtons=0;UInt8 bLeftTrigger=0,bRightTrigger=0;int16_t sThumbLX=0,sThumbLY=0;};
XINPUT_GAMEPAD_EX s_pad,s_prevPad;
constexpr unsigned kPadRowCapacity=kActionCount,kKeyEscape=1,kKeyBackspace=14;
constexpr DWORD kPadCaptureTimeoutMs=8000;
bool s_blockEscapeRelease=false,s_blockPadRelease=false,s_padCaptureRelease=false;
UInt32 s_padRide=(unsigned)Ride::Car,s_padRow=0;
SInt32 s_padCapture=-1;
DWORD s_padCaptureStart=0;
BoardShortcut::Capture s_boardCapture;
UInt8 s_keys[256]{}, s_prevKeys[256]{};
UInt32 s_toggleKey=0x44;
float s_stickDeadzone=MenuNav::kDefaultStickDeadzone;
MenuNav::Frame s_nav{};
MenuNav::Repeat s_navRepeat{};
char s_status[96]={};
DWORD GetTickCount(){return 100;}
bool KeyPressed(unsigned){return false;}
unsigned CurrentPadRows(PadRow* rows){return PadRows((Ride)s_padRide,rows,kPadRowCapacity);}
''' + function(menu, 'bool PadCaptureHeld(') + '\n' + menu[menu.index('void BeginPadCapture('):menu.index('GlobalSettingDef RaceSetting(')] + '\n' + function(menu, 'MenuNav::Pad NavPad(') + '\n' + function(menu, 'void ReadNav(') + '\n' + function(keys_page, 'inline const char* MovePadLabel(') + r'''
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
    //the second pass moves the game's ready-weapon control onto RB, where the rides keep Boost and Fire
    for(bool shared:{false,true}){
    if(shared){
        for(UInt8* binds:{s_now.padBinds,game.controllerBinds}){binds[kReadyItem]=kPadRB;binds[kVATS]=kPadX;}
        Layout car=DefaultLayout(Ride::Car,Mode::Riding);
        if(FindPadCollision(Ride::Car,car,s_now.padBinds).second==Action::Count)++failures;
    }
    unsigned accepted=0,refused=0;
    for(unsigned r=0;r<kRideCount;++r){
        Ride ride=(Ride)r;
        PadRow rows[kPadRowCapacity];
        unsigned count=PadRows(ride,rows,kPadRowCapacity);
        for(unsigned i=0;i<count;++i){
            Action act=rows[i].action;
            if(act==Action::UseSkateboard) continue;
            for(UInt8 btn:kCapturablePad){
                disk.clear();LoadPadOverrides();
                Layout before[2]={BuildLayout(ride,Mode::Riding),BuildLayout(ride,Mode::WeaponDrawn)};
                auto code=[&](const Layout& l,unsigned a){return l.present[a]?ResolvePad(l.pad[a],s_now.padBinds):(UInt8)kPadNone;};
                auto sat=[&](unsigned a){return code(before[0],a)==btn||code(before[1],a)==btn;};
                char reason[96]={};
                bool ok=SetUserPadOverride(ride,act,btn,reason,sizeof(reason));
                if(AxisOwned(ride,btn)){if(ok)++failures; continue;}
                if(!ok){
                    //a refusal names an action that sat on the button and changes nothing
                    bool named=false;
                    for(unsigned j=0;j<kActionCount;++j) named|=j!=(unsigned)act&&sat(j)&&strstr(reason,ActionLabel(ride,(Action)j));
                    LoadPadOverrides();
                    for(unsigned m=0;m<2;++m) for(unsigned j=0;j<kActionCount;++j) named&=code(BuildLayout(ride,(Mode)m),j)==code(before[m],j);
                    if(!strstr(reason," WOULD LEAVE ")||!named||!disk.empty()){fprintf(stderr,"%s.%s -> %s failed: %s\n",kRideNames[r],kActionNames[(unsigned)act],PadCodeName(btn),reason);++failures;}
                    ++refused;continue;
                }
                ++accepted;
                LoadPadOverrides();
                for(Mode mode:{Mode::Riding,Mode::WeaponDrawn}){
                    Layout layout=BuildLayout(ride,mode),defaults=DefaultLayout(ride,mode);
                    Collision clash=FindPadCollision(ride,layout,s_now.padBinds,shared?&defaults:nullptr);
                    if(clash.second!=Action::Count){fprintf(stderr,"%s.%s -> %s clash in mode %d\n",kRideNames[r],kActionNames[(unsigned)act],PadCodeName(btn),(int)mode);++failures;}
                    if(OverrideTargets(ride,act,mode) && ResolvePad(layout.pad[(unsigned)act],s_now.padBinds)!=btn){
                        fprintf(stderr,"%s.%s -> %s lost on reload in mode %d\n",kRideNames[r],kActionNames[(unsigned)act],PadCodeName(btn),(int)mode);++failures;
                    }
                    //only an action that sat on the button moves, to the vacated button or its default, and none is left unbound
                    unsigned m=(unsigned)mode;
                    for(unsigned j=0;j<kActionCount;++j){
                        if(j==(unsigned)act) continue;
                        UInt8 was=code(before[m],j),now=code(layout,j);
                        bool vacated=now==code(before[0],(unsigned)act)||now==code(before[1],(unsigned)act);
                        bool moved=now!=was&&!(sat(j)&&(vacated||now==code(defaults,j)));
                        if((was&&!now)||moved){
                            fprintf(stderr,"%s.%s -> %s left %s on %s in mode %d\n",kRideNames[r],kActionNames[(unsigned)act],PadCodeName(btn),kActionNames[j],PadCodeName(now),(int)mode);++failures;
                        }
                    }
                }
            }
        }
    }
    if(!accepted||!refused)++failures;
    fprintf(stderr,"%s binds: %u rebinds accepted, %u refused to keep a button\n",shared?"shared":"default",accepted,refused);
    }
    DefaultPadBinds(s_now.padBinds);DefaultPadBinds(game.controllerBinds);
    //Car Boost -> A would leave Get off on RB under Fire with the gun out, or on A under Boost, so it is refused
    disk.clear();LoadPadOverrides();
    assert(!SetUserPadOverride(Ride::Car,Action::Boost,kPadA,s_status,sizeof(s_status)));
    assert(strstr(s_status,"WOULD LEAVE Get off UNBOUND") && disk.empty());
    LoadPadOverrides();
    assert(binding(Action::Exit,Mode::Riding)==kPadA && binding(Action::Exit,Mode::WeaponDrawn)==kPadA && binding(Action::Boost,Mode::Riding)==kPadRB);
    //Exit -> RB swaps with Boost and Fire, each in its own mode
    assert(SetUserPadOverride(Ride::Car,Action::Exit,kPadRB,s_status,sizeof(s_status)));
    LoadPadOverrides();
    assert(binding(Action::Boost,Mode::Riding)==kPadA && binding(Action::Fire,Mode::WeaponDrawn)==kPadA);
    assert(binding(Action::Exit,Mode::Riding)==kPadRB && binding(Action::Exit,Mode::WeaponDrawn)==kPadRB);
    //Horse Footwork -> RB would strand Gait up / sprint, LB is Aim with the gun out and RB is its own default
    disk.clear();LoadPadOverrides();
    assert(!SetUserPadOverride(Ride::Horse,Action::Footwork,kPadRB,s_status,sizeof(s_status)));
    assert(strstr(s_status,"WOULD LEAVE Gait up / sprint UNBOUND") && disk.empty());
    LoadPadOverrides();
    {
        Layout riding=BuildLayout(Ride::Horse,Mode::Riding),drawn=BuildLayout(Ride::Horse,Mode::WeaponDrawn);
        assert(ResolvePad(riding.pad[(unsigned)Action::Boost],s_now.padBinds)==kPadRB && ResolvePad(drawn.pad[(unsigned)Action::Boost],s_now.padBinds)==kPadL3);
        assert(ResolvePad(riding.pad[(unsigned)Action::Footwork],s_now.padBinds)==kPadLB);
    }
    //a displaced action falls back to its default when the vacated button clashes in the other mode
    disk.clear();LoadPadOverrides();
    assert(SetUserPadOverride(Ride::Car,Action::Horn,kPadY,s_status,sizeof(s_status)));
    assert(SetUserPadOverride(Ride::Car,Action::Handbrake,kPadY,s_status,sizeof(s_status)));
    LoadPadOverrides();
    assert(binding(Action::Handbrake,Mode::Riding)==kPadY && binding(Action::Horn,Mode::Riding)==kPadL3 && binding(Action::Horn,Mode::WeaponDrawn)==kPadL3);
    assert(!strstr(disk.c_str(),"Horn"));
    //re-selecting the button an action already has displaces nothing, even beside a default-shared partner
    for(UInt8* binds:{s_now.padBinds,game.controllerBinds}){binds[kReadyItem]=kPadRB;binds[kVATS]=kPadX;}
    disk.clear();LoadPadOverrides();
    assert(SetUserPadOverride(Ride::Car,Action::Boost,kPadRB,s_status,sizeof(s_status)));
    assert(!strstr(disk.c_str(),"WeaponToggle"));
    LoadPadOverrides();
    assert(binding(Action::Boost,Mode::Riding)==kPadRB && binding(Action::WeaponToggle,Mode::Riding)==kPadRB);
    DefaultPadBinds(s_now.padBinds);DefaultPadBinds(game.controllerBinds);
    //a stale clash, Horn moved to Y before the game's Ready Weapon followed it, costs Horn its override only
    disk.clear();LoadPadOverrides();
    assert(SetUserPadOverride(Ride::Car,Action::Horn,kPadY,s_status,sizeof(s_status)));
    assert(SetUserPadOverride(Ride::Car,Action::Lights,kPadDown,s_status,sizeof(s_status)));
    for(UInt8* binds:{s_now.padBinds,game.controllerBinds}){binds[kReadyItem]=kPadY;binds[kJump]=kPadX;}
    LoadPadOverrides();
    assert(binding(Action::Horn,Mode::Riding)==kPadL3 && binding(Action::Horn,Mode::WeaponDrawn)==kPadL3);
    assert(binding(Action::WeaponToggle,Mode::Riding)==kPadY && binding(Action::Lights,Mode::Riding)==kPadDown && binding(Action::Ignition,Mode::Riding)==kPadUp);
    //and does not block a rebind it has no part in
    s_status[0]=0;
    if(!SetUserPadOverride(Ride::Car,Action::RadioPower,kPadRight,s_status,sizeof(s_status))){fprintf(stderr,"stale clash blocks RadioPower -> DRight: %s\n",s_status);++failures;}
    LoadPadOverrides();
    assert(binding(Action::RadioPower,Mode::Riding)==kPadRight && binding(Action::RadioNext,Mode::Riding)==kPadLeft);
    assert(binding(Action::Lights,Mode::WeaponDrawn)==kPadDown && binding(Action::Horn,Mode::Riding)==kPadL3 && strstr(disk.c_str(),"Car.Horn=Y"));
    DefaultPadBinds(s_now.padBinds);DefaultPadBinds(game.controllerBinds);
    //Camera + Recover move together when Exit takes Back
    disk.clear();LoadPadOverrides();
    assert(SetUserPadOverride(Ride::Car,Action::Exit,kPadBack,s_status,sizeof(s_status)));
    LoadPadOverrides();
    assert(binding(Action::Exit,Mode::Riding)==kPadBack && binding(Action::Camera,Mode::Riding)==kPadA && binding(Action::Recover,Mode::Riding)==kPadA);
    disk.clear();LoadPadOverrides();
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
    //gradual LT/RT trigger pull during pad capture must not bleed into MenuNav PrevPage/NextPage when climbing past 128
    for(bool right:{false,true}){
        s_padRide=(unsigned)Ride::Vertibird;
        disk.clear();LoadPadOverrides();
        PadRow rows[kPadRowCapacity];unsigned count=CurrentPadRows(rows),horn=0;
        while(horn<count&&rows[horn].action!=Action::Horn) ++horn;
        assert(horn<count);
        s_pad={};s_prevPad={};s_padCaptureRelease=false;s_navRepeat={};
        BeginPadCapture(horn);
        auto step=[&](UInt8 trig){
            s_prevPad=s_pad;s_pad={};
            if(right) s_pad.bRightTrigger=trig; else s_pad.bLeftTrigger=trig;
            ReadNav();
            if(s_padCapture>=0) UpdatePadCapture();
        };
        step(80);
        assert(s_padCapture==-1 && s_padCaptureRelease && s_nav.Page()==0);
        assert(ResolvePad(BuildLayout(Ride::Vertibird,Mode::Riding).pad[(unsigned)Action::Horn],s_now.padBinds)==(right?kPadRT:kPadLT));
        assert(PadCaptureHeld(s_pad));
        step(160); assert(s_padCaptureRelease && s_nav.Page()==0);
        step(255); assert(s_padCaptureRelease && s_nav.Page()==0);
        step(0);   assert(!s_padCaptureRelease && s_nav.Page()==0);
        step(180); assert(s_nav.Page()==(right?1:-1));
        step(0);
    }
    //Start cancels pad capture and waits for release before menu nav resumes
    s_padRide=(unsigned)Ride::Car;s_pad={};s_prevPad={};s_padCaptureRelease=false;s_blockPadRelease=false;
    BeginPadCapture(0);
    s_prevPad=s_pad;s_pad.wButtons=PadMask(kPadStart);
    ReadNav();UpdatePadCapture();
    assert(s_padCapture==-1 && s_padCaptureRelease && s_blockPadRelease && strstr(s_status,"CANCELLED"));
    s_prevPad=s_pad;s_pad={};ReadNav();assert(!s_padCaptureRelease);
    //movement rows show the ride's actual drive axes instead of a generic label
    assert(!strcmp(MovePadLabel(Ride::Horse,Action::MoveForward),"RT / DRIVE"));
    assert(!strcmp(MovePadLabel(Ride::Horse,Action::MoveBack),"LT / DRIVE"));
    assert(!strcmp(MovePadLabel(Ride::Horse,Action::MoveLeft),"LEFT STICK LEFT / DRIVE"));
    assert(!strcmp(MovePadLabel(Ride::Horse,Action::MoveRight),"LEFT STICK RIGHT / DRIVE"));
    assert(!strcmp(MovePadLabel(Ride::Tank,Action::MoveForward),"LEFT STICK UP / DRIVE"));
    assert(!strcmp(MovePadLabel(Ride::Tank,Action::MoveBack),"LEFT STICK DOWN / DRIVE"));
    assert(!strcmp(MovePadLabel(Ride::Vertibird,Action::MoveForward),"LEFT STICK UP / DRIVE"));
    assert(!strcmp(MovePadLabel(Ride::Vertibird,Action::MoveBack),"LEFT STICK DOWN / DRIVE"));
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
# mounted ADS in VehicleCombat must follow RideControls::Action::Aim, not raw eCtrlID_AimBlock
aim_start = combat.index("bool aimHeld =")
aim_site = combat[aim_start:combat.index("bool engineAiming =", aim_start)]
assert "RideControls::Held(RideControls::Action::Aim)" in aim_site and "eCtrlID_AimBlock" not in aim_site
print("PASS F10 Horn capture, exchanges across weapon modes, save/reload, write failure, trigger bleed and mounted aim routing")
