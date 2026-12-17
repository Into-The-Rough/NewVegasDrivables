#!/usr/bin/env python3
"""Run the lasso's pull, aim and throw paths with default and remapped controller input."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
lasso = (ROOT / "drivables/CowboyLasso.cpp").read_text()
controls = (ROOT / "drivables/RideControls.cpp").read_text()
suppress = (ROOT / "drivables/HorsePetting.cpp").read_text()
sdk = (ROOT / "nvse/GameOSDepend.h").read_text()


def section(text, start, end):
    first = text.index(start)
    return text[first:text.index(end, first)]


inject = section(lasso, "void InjectInput(", "void UpdateMounted(")
for raw in ("wButtons", "bLeftTrigger", "bRightTrigger", "XInputGetState"):
    assert raw not in inject
assert "memcpy(s_now.padBinds, input->controllerBinds" in controls
pull = section(inject, "bool caught =", "if (menuBlocked || HorseCareDriving()")
throw = inject[inject.index("bool aim = RideControls::ControlRawDown"):]
mapped = section(suppress, "void SuppressMappedControlDevices(", "void InjectHorsePettingInput(")
mapped = mapped.replace("((unsigned(__stdcall*)(unsigned))0xA24080)(button)", "RideControls::PadMask(button)")

fixture = r"""
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstring>
#include "drivables/RideControlsPolicy.h"
using UInt8 = std::uint8_t;
using UInt16 = std::uint16_t;
using UInt32 = std::uint32_t;
namespace RideControls = Drivables::RideControls;
""" + section(sdk, "#define MAX_CONTROL_BIND", "enum XboxButtonBit") + r"""
struct OSInputGlobals {
    UInt8 keyBinds[MAX_CONTROL_BIND], mouseBinds[MAX_CONTROL_BIND], controllerBinds[MAX_CONTROL_BIND];
    UInt8 currKeyStates[256], lastKeyStates[256], currButtonStates[8], lastButtonStates[8];
    int ltrtButtonState, currMouseWheelScroll, lastMouseWheelScroll;
} device{};
struct XINPUT_GAMEPAD_EX {
    UInt16 wButtons;
    UInt8 bLeftTrigger, bRightTrigger;
    short sThumbLX, sThumbLY;
} current{}, previous{};
auto kHorseCommandGameXInput=&current;
auto kHorsePetPreviousXInput=&previous;
namespace Drivables::RideControls {
    bool InputOpen() { return true; }
    UInt8* s_deviceKeys=nullptr;
""" + section(controls, "struct Snapshot {", "//xnvse DIHookControl") + section(controls, "static bool DeviceDown(", "static Ride s_ride") + section(controls, "static bool PadSideHeld(", "static bool InputOpen(") + section(controls, "bool ControlRawDown(", "bool GrabRawDown(") + r"""
}
""" + mapped + section(lasso, "static std::atomic<UInt32> s_footAim", "static bool s_footPrevActivate") + r"""
void Inject(OSInputGlobals* input)
{
    bool menuBlocked=false;
""" + pull + throw + r"""
void Poll(UInt16 buttons,UInt8 left=0,UInt8 right=0)
{
    using namespace RideControls;
    current=previous={buttons,left,right};
    std::memcpy(s_now.padBinds,device.controllerBinds,sizeof(s_now.padBinds));
    s_now.pad={buttons,left,right};
    s_now.live=true;
    Inject(&device);
}
int main()
{
    using namespace RideControls;
    std::memset(device.keyBinds,0xff,sizeof(device.keyBinds));
    std::memset(device.mouseBinds,0xff,sizeof(device.mouseBinds));
    auto pad=device.controllerBinds;
    s_caughtActive=1;
    pad[eCtrlID_Crouch]=kXboxCtrl_RS_BUTTON;
    pad[eCtrlID_AimBlock]=kXboxCtrl_LB;
    pad[eCtrlID_Attack]=kXboxCtrl_RB;
    Poll(PadMask(kPadL3),128,255);
    assert(!s_footAim && !s_footFire && !s_pullHeld && !s_pullEdge && !s_footFireEdge);
    assert(current.wButtons==PadMask(kPadL3) && current.bLeftTrigger==128 && current.bRightTrigger==255);
    auto buttons=PadMask(kPadR3)|PadMask(kPadRB)|PadMask(kPadLB);
    Poll(buttons);
    assert(s_footAim && s_footFire && s_pullHeld);
    assert(s_pullEdge.exchange(0) && s_footFireEdge.exchange(0));
    assert(!current.wButtons && !previous.wButtons);
    Poll(buttons);
    assert(!s_pullEdge && !s_footFireEdge);
    s_caughtActive=0;
    Poll(PadMask(kPadR3));
    assert(!current.wButtons && !previous.wButtons && !s_pullHeld);
    Poll(0);
    Poll(PadMask(kPadR3));
    assert(current.wButtons && !s_pullHeld);
    pad[eCtrlID_Crouch]=kXboxCtrl_LS_BUTTON;
    pad[eCtrlID_AimBlock]=kXboxCtrl_LT;
    pad[eCtrlID_Attack]=kXboxCtrl_RT;
    s_caughtActive=1;
    Poll(PadMask(kPadL3),128,255);
    assert(s_footAim && s_footFire && s_pullHeld && s_footFireEdge && s_pullEdge);
    assert(!current.wButtons && !current.bLeftTrigger && !current.bRightTrigger);
    assert(!previous.wButtons && !previous.bLeftTrigger && !previous.bRightTrigger);
}
"""

with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / "lasso-input"
    subprocess.run(["g++", "-std=c++17", "-O2", "-I", str(ROOT), "-x", "c++", "-", "-o", str(binary)],
                   input=fixture, text=True, check=True)
    subprocess.run([str(binary)], check=True)
print("PASS lasso controller remapping, suppression, press edges and release")
