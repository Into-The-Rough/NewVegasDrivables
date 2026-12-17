"""Exercise production poll capture/masking against the IDA-proven input contract."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "Drivables.cpp").read_text() + (root / "drivables/HorsePetting.cpp").read_text() + (root / "drivables/ParachuteRuntime.cpp").read_text()


def extract(signature):
    start = source.index(signature)
    brace = source.index("{", start)
    depth = 1
    for end in range(brace + 1, len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if not depth:
            return source[start:end + 1]
    raise AssertionError(signature)


production = "\n".join(extract(signature) for signature in (
    "void SuppressMappedControlDevices(",
    "void SuppressMappedControl(",
    "struct ChuteControls\n",
    "static ChuteControls ReadChuteControls(",
    "namespace ChuteInput\n",
    "static ChuteControls SampleChuteControls(",
    "static float ChuteHeightAboveGround(",
    "static float ChuteFlareDemand(",
))
production = production.replace("}\nstatic ChuteControls Read", "};\nstatic ChuteControls Read")
production = production.replace(
    "((unsigned(__stdcall*)(unsigned))0xA24080)(button)", "NativeButtonMask(button)")
production = production.replace("(XINPUT_GAMEPAD_EX*)kHorseCommandGameXInput", "&pad")
production = production.replace("(XINPUT_GAMEPAD_EX*)kHorsePetPreviousXInput", "&previousPad")
production = production.replace("(const volatile XINPUT_GAMEPAD_EX*)0x11F35A8", "&::pad")
start = source.index("\t\t\ts_chuteOpenTime += dt;")
flight = source[start:source.index("\n\t\t\tfloat sh =", start)]
production += "\nstatic void StepFlight(ChuteControls controls, float dt) {\n" \
    "float previousFlare=s_chuteFlare; auto pc=&player; auto vel=velocity;\n" + flight + "\n}\n"

start = source.index("bool settled = bcc->surfaceInfo.supportedState")
settle = source[start:source.index("if (s_chuteSettleFrames >= 2)", start)]
production += """
static bool Settled(unsigned state, Velocity vel) {
    struct { struct { unsigned supportedState; } surfaceInfo; } controller{{state}};
    auto* bcc = &controller;
    auto* pc = &player;
""" + settle + """
    return s_chuteSettleFrames >= 2;
}
"""

fixture = r'''
#include <cassert>
#include <initializer_list>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include "drivables/ParachutePolicy.h"
#include "drivables/ExitClearancePolicy.h"
using Drivables::ExitClearancePolicy::kCapsuleRadius;
namespace ExitClearancePolicy = Drivables::ExitClearancePolicy;
using UInt32 = uint32_t;
using UInt16 = uint16_t;
enum ControlCode { eCtrlID_Forward, eCtrlID_Backward, eCtrlID_Left, eCtrlID_Right,
    eCtrlID_Attack, eCtrlID_Activate, eCtrlID_AimBlock, eCtrlID_ReadyItem,
    eCtrlID_Crouch, eCtrlID_Run };
enum { kKeyState_Held, kKeyState_Pressed };
enum { kXboxCtrl_LT=16, kXboxCtrl_RT=17, kXboxCtrl_LS_UP=19,
    kXboxCtrl_LS_DOWN=20, kXboxCtrl_LS_RIGHT=22, kXboxCtrl_LS_LEFT=23 };
struct XINPUT_GAMEPAD_EX {
    unsigned eventCount=0; UInt16 wButtons=0;
    unsigned char bLeftTrigger=0, bRightTrigger=0;
    short sThumbLX=0, sThumbLY=0, sThumbRX=0, sThumbRY=0;
} pad, previousPad;
unsigned NativeButtonMask(unsigned code) {
    switch (code) { case 8: return 0x40; case 10: return 0x1000; default: return 0; }
}
bool controller=false, console=false, config=false, havePlayer=true, haveUI=true;
bool ConsoleIsOpen() { return console; }
namespace ConfigMenu { bool IsOpen() { return config; } }
struct InterfaceManager { unsigned currentMode=1; static InterfaceManager* GetSingleton(); } ui;
InterfaceManager* InterfaceManager::GetSingleton() { return haveUI ? &ui : nullptr; }
struct PlayerCharacter {
    struct NiVector3 { float x=0,y=0,z=0; } position;
    struct { float z=0; } rotation;
    bool dead=false;
    bool GetDead() { return dead; }
    static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return havePlayer ? &player : nullptr; }
using NiVector3 = PlayerCharacter::NiVector3;
struct GroundProbePolicy { float above=120, below=350; bool ignoreWater=false; };
constexpr unsigned LAYER_CAMERAPICK=37;
constexpr float kChuteOpenClipSeconds=1.63f;
float s_chuteOpenTime=2, s_chuteFlare=0;
struct Velocity { float x=0,y=0,z=0; } velocity;
void SetWalkerVelocity(PlayerCharacter* pc,float x,float y,float z) {
    assert(pc==&player);velocity={x,y,z};
}
unsigned probes=0;
float groundHeight=0, groundNormal=1;
bool groundHit=true, water=false;
float contactX=0, contactY=0;
unsigned VehicleFilterInfo(PlayerCharacter* pc,unsigned layer) {
    assert(pc==&player && layer==LAYER_CAMERAPICK);return 37;
}
bool ProbeGroundSelected(float x,float y,float z,unsigned filter,float* ground,
    void*,void*,PlayerCharacter* ignore,void*,void*,void*,NiVector3* normal,void*,const GroundProbePolicy* policy) {
    assert(z==player.position.z && filter==37 && ignore==&player && policy->above==0);
    ++probes;
    if (policy->below==8) {
        assert(policy->ignoreWater);
        if (water || x!=player.position.x+contactX || y!=player.position.y+contactY) return false;
    } else {
        assert(x==player.position.x && y==player.position.y && !policy->ignoreWater);
        assert(policy->below==350 || policy->below==200000);
    }
    *ground=groundHeight;if(normal) *normal={0,0,groundNormal};return groundHit;
}
struct { bool driving=false; } s_playerSession;
unsigned s_mountPhase=0;
bool ChutePlayerDriving(){return s_playerSession.driving;}
bool ChutePlayerMounting(){return s_mountPhase!=0;}
enum { kChuteNone, kChuteStocked, kChuteOpen };
unsigned s_chuteState=kChuteOpen, s_chuteSettleFrames=0;
bool s_chuteKeyLatch=false;
void DeployParachute(PlayerCharacter*) { s_chuteState=kChuteOpen; }
struct { bool armed=false; } s_chuteFall;
struct OSInputGlobals {
    unsigned char keyBinds[28], mouseBinds[28], controllerBinds[28];
    unsigned char currKeyStates[256]{}, lastKeyStates[256]{};
    unsigned char currButtonStates[8]{}, lastButtonStates[8]{};
    int currMouseWheelScroll=0, lastMouseWheelScroll=0;
    unsigned ltrtButtonState=0;
    bool GetControlState(ControlCode control, unsigned state) {
        assert(state == kKeyState_Held);
        if (controller) {
            unsigned code=controllerBinds[control];
            if (code==16) return pad.bLeftTrigger!=0;
            if (code==17) return pad.bRightTrigger!=0;
            if (code==19) return pad.sThumbLY>7849;
            if (code==20) return pad.sThumbLY< -7849;
            if (code==22) return pad.sThumbLX>7849;
            if (code==23) return pad.sThumbLX< -7849;
            return (pad.wButtons & NativeButtonMask(code))!=0;
        }
        unsigned key=keyBinds[control], mouse=mouseBinds[control];
        bool down=key!=255 && (currKeyStates[key]&0x80);
        if (mouse<2 && ltrtButtonState) mouse=1-mouse;
        if (mouse<8) down |= (currButtonStates[mouse]&0x80)!=0;
        if (mouse==8) down |= currMouseWheelScroll>0;
        if (mouse==9) down |= currMouseWheelScroll<0;
        return down;
    }
} input;
bool KeyHeld(unsigned code) { return code!=255 && input.currKeyStates[code]; }
namespace Hints { inline void Used(const char*) {} }
namespace RideControls {
bool ControlKeyHeld(unsigned control) {
    assert(control<=eCtrlID_Right);
    unsigned mouse=input.mouseBinds[control];
    return KeyHeld(input.keyBinds[control]) || (mouse<8 && input.currButtonStates[mouse]);
}
}
float ShapePadAxis(float value) { return std::fabs(value)<.24f ? 0 : value; }
''' + production + r'''
void reset() {
    input={}; pad={}; previousPad={}; player={}; ui={};
    memset(input.keyBinds,255,28); memset(input.mouseBinds,255,28);
    memset(input.controllerBinds,255,28);
    input.keyBinds[eCtrlID_Crouch]=29;
    input.keyBinds[eCtrlID_Forward]=17;
    input.keyBinds[eCtrlID_Backward]=31;
    input.keyBinds[eCtrlID_Left]=30;
    input.keyBinds[eCtrlID_Right]=32;
    controller=console=config=false; havePlayer=haveUI=true;
    s_playerSession.driving=false; s_mountPhase=0;
    s_chuteState=kChuteOpen; s_chuteFall.armed=false;
    ChuteInput::Reset();
}
ChuteControls poll(bool held) {
    input.currKeyStates[29]=held ? 128 : 0;
    input.lastKeyStates[29]=128;
    ChuteInput::Capture(&input);
    return SampleChuteControls(&input,0);
}
int main() {
    player.position.z=200;
    for (float vz : {5.0f, 0.0f, -0.9f, -2.0f})
        for (unsigned i=0; i<120; ++i) assert(!Settled(0, {0, 0, vz}));
    assert(!Settled(2, {}));
    assert(!Settled(0, {}));
    assert(!Settled(2, {}));
    assert(Settled(2, {}));
    player.position.z=4;
    groundHit=false;
    assert(!Settled(0, {}));
    groundHit=true;
    assert(!Settled(0, {0, 0, -5}));
    assert(!Settled(0, {}));
    assert(Settled(0, {}));
    s_chuteSettleFrames=0;
    player.position={31,-57,4};
    for (float offset : {kCapsuleRadius,-kCapsuleRadius}) {
        for (bool side : {true,false}) {
            contactX=side?offset:0;
            contactY=side?0:offset;
            assert(!Settled(0, {}));
            assert(Settled(0, {}));
            s_chuteSettleFrames=0;
        }
    }
    contactX=contactY=0;
    water=true;
    unsigned beforeWater=probes;
    assert(!Settled(0, {}) && !Settled(0, {}));
    assert(probes==beforeWater+10);
    assert(ChuteHeightAboveGround(&player)==4.0f/70.0f && probes==beforeWater+11);
    water=false;
    assert(!Settled(0, {0,0,-2}) && probes==beforeWater+11);
    assert(!Settled(0, {}) && probes==beforeWater+12);
    s_chuteSettleFrames=0;
    player.position={0,0,4};
    for (bool padMode : {false, true}) {
        reset();
        controller=padMode;
        input.keyBinds[eCtrlID_Activate]=18;
        input.controllerBinds[eCtrlID_Activate]=10;
        auto activate=[&](bool held) {
            input.currKeyStates[18]=held ? 128 : 0;
            pad.wButtons=held ? NativeButtonMask(10) : 0;
            return ChuteInput::ActivatePressed(poll(false).activate);
        };
        s_chuteState=kChuteStocked;
        s_chuteFall.armed=true;
        assert(!activate(false));
        assert(activate(true));
        DeployParachute(&player);
        assert(!ChuteInput::ActivatePressed(SampleChuteControls(&input,0).activate));
        for(int i=0;i<90;++i) assert(!activate(true));
        console=true;
        assert(!activate(false));
        console=false;
        assert(!activate(true));
        assert(!activate(false));
        assert(activate(true));
        assert(!activate(true));
        s_chuteState=kChuteStocked;
        s_chuteFall.armed=false;
        assert(!activate(false));
        assert(activate(true));
        assert(!activate(true));
        s_chuteKeyLatch=false;
    }
    reset();
    for (int cycle=0; cycle<20; ++cycle) {
        for (int tick=0; tick<60; ++tick) {
            auto c=poll(true);
            assert(c.fastDescend && ChuteInput::captured);
            assert(!input.currKeyStates[29] && !input.lastKeyStates[29]);
            assert(!input.GetControlState(eCtrlID_Crouch,kKeyState_Held));
            assert(SampleChuteControls(&input,0).fastDescend);
        }
        assert(!poll(false).fastDescend);
    }
    for (unsigned key : {17u,31u,30u,32u}) {
        input.currKeyStates[key]=128;
        auto c=poll(true);
        assert(c.fastDescend && std::hypot(c.worldX,c.worldY)>.99f);
        assert(input.currKeyStates[key]==128);
        input.currKeyStates[key]=0;
    }
    poll(true); s_chuteState=kChuteNone;
    for (int tick=0; tick<5; ++tick) {
        poll(true); assert(ChuteInput::captured && !input.currKeyStates[29]);
    }
    poll(false); poll(true);
    assert(!ChuteInput::captured && input.currKeyStates[29]);
    reset(); s_chuteState=kChuteStocked;
    poll(true); assert(!ChuteInput::captured && input.currKeyStates[29]);
    s_chuteFall.armed=true;
    assert(poll(true).fastDescend && ChuteInput::captured);
    s_chuteFall.armed=false;
    poll(false); poll(true); assert(!ChuteInput::captured);
    reset(); input.keyBinds[eCtrlID_Crouch]=45;
    input.currKeyStates[45]=input.lastKeyStates[45]=128;
    ChuteInput::Capture(&input);
    assert(ChuteInput::controls.fastDescend && !input.currKeyStates[45] && !input.lastKeyStates[45]);
    for (unsigned button=0; button<8; ++button) {
        reset(); input.mouseBinds[eCtrlID_Crouch]=button; input.ltrtButtonState=1;
        unsigned physical=button<2 ? 1-button : button;
        input.currButtonStates[physical]=input.lastButtonStates[physical]=128;
        ChuteInput::Capture(&input);
        assert(ChuteInput::controls.fastDescend);
        assert(!input.currButtonStates[physical] && !input.lastButtonStates[physical]);
    }
    reset(); input.mouseBinds[eCtrlID_Crouch]=8;
    input.currMouseWheelScroll=input.lastMouseWheelScroll=120;
    ChuteInput::Capture(&input);
    assert(ChuteInput::controls.fastDescend && !input.currMouseWheelScroll && !input.lastMouseWheelScroll);
    for (unsigned code : {8u,10u,16u,17u,19u,20u,22u,23u}) {
        reset(); controller=true; input.controllerBinds[eCtrlID_Crouch]=code;
        pad.wButtons=previousPad.wButtons=NativeButtonMask(code)|1;
        if (code==16) pad.bLeftTrigger=previousPad.bLeftTrigger=255;
        if (code==17) pad.bRightTrigger=previousPad.bRightTrigger=255;
        if (code==19) pad.sThumbLY=previousPad.sThumbLY=20000;
        if (code==20) pad.sThumbLY=previousPad.sThumbLY=-20000;
        if (code==22) pad.sThumbLX=previousPad.sThumbLX=20000;
        if (code==23) pad.sThumbLX=previousPad.sThumbLX=-20000;
        ChuteInput::Capture(&input);
        auto c=SampleChuteControls(&input,0);
        assert(c.fastDescend && !input.GetControlState(eCtrlID_Crouch,kKeyState_Held));
        assert(pad.wButtons==1 && previousPad.wButtons==1);
        assert(!pad.bLeftTrigger && !previousPad.bLeftTrigger);
        assert(!pad.bRightTrigger && !previousPad.bRightTrigger);
        assert(!pad.sThumbLX && !previousPad.sThumbLX && !pad.sThumbLY && !previousPad.sThumbLY);
        if (code>=19) assert(std::hypot(c.worldX,c.worldY)>.5f);
        ChuteInput::Capture(&input);
        assert(!SampleChuteControls(&input,0).fastDescend);
    }
    for (int reason=0; reason<8; ++reason) {
        reset(); poll(true);
        if (reason==0) console=true;
        if (reason==1) config=true;
        if (reason==2) ui.currentMode=2;
        if (reason==3) s_playerSession.driving=true;
        if (reason==4) s_mountPhase=1;
        if (reason==5) player.dead=true;
        if (reason==6) havePlayer=false;
        if (reason==7) haveUI=false;
        poll(true);
        assert(!ChuteInput::captured && !ChuteInput::draining && input.currKeyStates[29]);
    }
    reset(); poll(true); ChuteInput::Capture(nullptr);
    assert(!ChuteInput::captured && !ChuteInput::draining);
    reset(); poll(true); console=true;
    assert(!SampleChuteControls(&input,0).fastDescend);
    console=false; config=true;
    assert(!SampleChuteControls(&input,0).fastDescend);
    reset(); poll(true); ChuteInput::Reset(); s_chuteState=kChuteNone; poll(true);
    assert(!ChuteInput::captured && input.currKeyStates[29]);
    reset(); input.currKeyStates[31]=128;
    auto backward=poll(false);assert(backward.flarePull==1);
    player.position.z=210;assert(ChuteFlareDemand(&player,backward)==1);
    unsigned old=probes;backward.fastDescend=true;
    assert(ChuteFlareDemand(&player,backward)==0 && probes==old);
    backward.fastDescend=false;s_chuteOpenTime=1;
    assert(ChuteFlareDemand(&player,backward)==0 && probes==old);s_chuteOpenTime=2;
    backward.flarePull=0;assert(ChuteFlareDemand(&player,backward)==0 && probes==old);
    backward.flarePull=1;groundHit=false;assert(ChuteFlareDemand(&player,backward)==0);groundHit=true;
    groundHeight=211;assert(ChuteFlareDemand(&player,backward)==0);
    groundHeight=-141;assert(ChuteFlareDemand(&player,backward)==0);groundHeight=0;
    groundNormal=.3f;assert(ChuteFlareDemand(&player,backward)==0);groundNormal=1;
    reset();controller=true;pad.sThumbLY=-16384;
    ChuteInput::Capture(&input);
    auto analog=SampleChuteControls(&input,0);
    assert(analog.flarePull==.5f);
    constexpr float units=70*.0699219f;
    for (int rate : {30,60,120}) {
        reset();player.position.z=210;s_chuteFlare=0;s_chuteOpenTime=2;
        velocity={0,13*units,-3.5f*units};
        ChuteControls brake;brake.flarePull=1;brake.worldY=-1;
        for (int frame=0;frame<rate;++frame) {
            velocity.z-=9.8f*units/rate;
            StepFlight(brake,1.0f/rate);
            assert(velocity.y>=0 && velocity.z<=-1.5f*units && velocity.z< -1);
        }
        assert(velocity.y==0 && std::fabs(velocity.z/units+1.5f)<.001f);
        brake.fastDescend=true;StepFlight(brake,1);
        assert(s_chuteFlare==0 && std::fabs(velocity.z/units+8)<.001f);
        brake.fastDescend=false;brake.flarePull=0;StepFlight(brake,1);
        assert(s_chuteFlare==0 && std::fabs(velocity.z/units+3.5f)<.001f);
        brake.flarePull=1;groundHit=false;velocity.z=-3.5f*units;
        StepFlight(brake,.1f);assert(s_chuteFlare==0 && velocity.z==-3.5f*units);
        groundHit=true;
    }
    unsigned beforeInvalid=probes;player.position.z=std::numeric_limits<float>::quiet_NaN();
    backward.flarePull=1;assert(ChuteFlareDemand(&player,backward)==0 && probes==beforeInvalid);
    puts("PASS production landing-brake velocity: 30/60/120 fps, gravity, no reversing/hovering, immediate crouch priority and normal-flight recovery");
    puts("PASS landing-brake mapped pull, proportional stick, ground query bounds, slope rejection, fast-descent priority and opening gate");
    puts("PASS production parachute input: held/release cycles, native masking, remaps, steering, touchdown drain, menus, death, riding, reset");
}
'''
cam = (root / "drivables/CamTrim.cpp").read_text()
hook = cam[cam.index("static void __fastcall PollDevicesHook"):cam.index("void InstallHook()")]
assert hook.index("s_pollDetour.GetOverwrittenAddr()") < hook.index("InjectMountApproachInput(base)")
assert "ChuteInput::Capture((OSInputGlobals*)base);" in extract("void InjectMountApproachInput(")
assert "ChuteInput::Reset();" in extract("void ResetParachute()")

with tempfile.TemporaryDirectory(prefix="parachute-input-") as directory:
    cpp = Path(directory) / "input.cpp"
    exe = Path(directory) / "input"
    cpp.write_text(fixture)
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++17", "-O1", "-g",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
