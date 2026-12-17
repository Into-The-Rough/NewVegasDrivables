"""Run boarding input against remapped game input buffers."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/RideEntry.cpp').read_text()
entry = source[source.index('void InjectApproachInput('):source.index('static bool CarProfile(')]
entry = entry.replace('*(UInt8*)0x11F35C8', 'padMode')
entry = entry.replace('(XINPUT_GAMEPAD_EX*)0x11F35A8', '&now').replace('(XINPUT_GAMEPAD_EX*)0x11F35B8', '&prev')
fixture = r'''
#include <cassert>
#include <initializer_list>
#include <cstring>
using UInt8 = unsigned char;
enum ControlCode { eCtrlID_Forward, eCtrlID_Backward, eCtrlID_Left, eCtrlID_Right, eCtrlID_Run };
struct OSInputGlobals {
    UInt8 currKeyStates[256],lastKeyStates[256],currButtonStates[8],lastButtonStates[8];
    UInt8 keyBinds[5],mouseBinds[5],ltrtButtonState;
};
struct Pad { short sThumbLX, sThumbLY; } now, prev;
bool approachWalk=true, approachHorseInput=false, padMode=false, console=false, menu=false;
struct InterfaceManager {
    int currentMode=1;
    bool pipBoyMode=false;
    static InterfaceManager* GetSingleton() { static InterfaceManager ui; return &ui; }
};
struct PlayerCharacter {
    bool alwaysRun=true;
    static PlayerCharacter* GetSingleton() { static PlayerCharacter pc; return &pc; }
};
bool ConsoleIsOpen() { return console; }
namespace ConfigMenu { bool IsOpen() { return menu; } }
void SuppressMappedControl(OSInputGlobals* input, ControlCode control) {
    unsigned key=input->keyBinds[control], mouse=input->mouseBinds[control];
    if(key!=255) input->currKeyStates[key]=input->lastKeyStates[key]=0;
    if(mouse<2 && input->ltrtButtonState) mouse=1-mouse;
    if(mouse<8) input->currButtonStates[mouse]=input->lastButtonStates[mouse]=0;
}
''' + entry + r'''
int main() {
    OSInputGlobals in;
    memset(&in, 255, sizeof(in));
    in.keyBinds[eCtrlID_Backward]=22;
    in.keyBinds[eCtrlID_Run]=33;
    in.mouseBinds[eCtrlID_Forward]=0;
    auto* ui=InterfaceManager::GetSingleton();
    for(auto* flag : {&console, &menu, &ui->pipBoyMode}) {
        *flag=true;
        InjectApproachInput(&in);
        assert(in.currKeyStates[22]==255 && in.lastKeyStates[22]==255);
        *flag=false;
    }
    InjectApproachInput(&in);
    assert(!in.currKeyStates[22] && !in.lastKeyStates[22]);
    assert(in.currKeyStates[255]==255 && in.lastKeyStates[255]==255);
    assert(in.currKeyStates[33]==128 && in.lastKeyStates[33]==128);
    assert(in.currButtonStates[1]==128 && in.lastButtonStates[1]==128);
    assert(in.currButtonStates[0]==255 && in.lastButtonStates[0]==255);
    padMode=true;
    now=prev={111,222};
    InjectApproachInput(&in);
    assert(!now.sThumbLX && !prev.sThumbLX && now.sThumbLY==16384 && prev.sThumbLY==16384);
    approachWalk=false;
    approachHorseInput=true;
    InjectApproachInput(&in);
    assert(!now.sThumbLY && !prev.sThumbLY);
}
'''
with TemporaryDirectory() as folder:
    exe = Path(folder) / 'approach'
    subprocess.run(['g++', '-std=c++17', '-fsanitize=address,undefined', '-no-pie', '-x', 'c++', '-', '-o', exe],
                   input=fixture, text=True, check=True)
    subprocess.run([exe], check=True)
print('PASS boarding input, unbound and swapped controls, menus, both controller frames')
