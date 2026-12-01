"""The chase camera's shoulder height takes the seat lift of the frame's own rider placement: the production SeatPlaced
on a stub setting, and its wiring."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
camera = (root / "camera/DrivingCameraMotion.cpp").read_text()
flat = lambda text: re.sub(r"\s+", "", text)


def block(source, signature):
    start = source.index(signature)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


update = flat(block(camera, "\tfloat Update(const Config& config, const Frame& frame)"))
write = "+state.clipLift-state.dive+flightCameraLift+CamTrim::Height();"
# every step starts unwritten, and the write records the lift it used
assert update.index("state.shoulderWritten=false;") < update.index(write)
assert "floatshoulder=framedBicycle?0:config.camOffsetZ-frame.presentation.seatLift;" in update
assert write + "state.seatLift=frame.presentation.seatLift;state.shoulderWritten=!framedBicycle;" in update
assert update.count("kSetting_OverShoulderPosZ+4)=") == 1
core = flat((root / "Drivables.cpp").read_text())
# the rider is placed after the camera step, and the placement's lift goes straight to the camera
assert core.index("floatrelAccel=UpdateDrivingCamera(frame);") < core.index("if(!PresentDrivingRider(frame,relAccel))return;")
assert ("DrivingSeat::Placementplacement=DrivingSeat::Place(s_cur->riderSeat,pc,veh,s_cfg,"
        "{s_heading,DrivingCameraMotion::Read().lookBack,s_hkProxyID,HkActive,s_playerCabSeat});"
        "DrivingCameraMotion::SeatPlaced(s_cur->riderSeat.lift);") in core
assert "{s_cur->riderSeat.lift,s_airPresentation.cameraLag," in core

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
struct State { float seatLift = 0; bool shoulderWritten = false; };
static State s_state;
static float setting[2];
static const uintptr_t kSetting_OverShoulderPosZ = (uintptr_t)setting;
PLACED
int main()
{
	//the camera step wrote 100 less last frame's lift of 20
	setting[1] = 80; s_state.seatLift = 20; s_state.shoulderWritten = true;
	//this frame's placement lifts 26: the shoulder comes down the further 6
	SeatPlaced(26);
	assert(std::fabs(setting[1] - 74) < 1e-4f && s_state.seatLift == 26);
	//placing again with the same lift changes nothing
	SeatPlaced(26);
	assert(std::fabs(setting[1] - 74) < 1e-4f);
	//a lower lift raises it back
	SeatPlaced(11);
	assert(std::fabs(setting[1] - 89) < 1e-4f && s_state.seatLift == 11);
	//a step that wrote no shoulder height leaves the setting alone
	s_state.shoulderWritten = false; setting[1] = 50;
	SeatPlaced(40);
	assert(setting[1] == 50 && s_state.seatLift == 11);
	puts("seat lift: same frame lift applied, repeat placement idempotent, unwritten step untouched");
	return 0;
}
'''.replace("PLACED", block(camera, "\tvoid SeatPlaced(float seatLift)"))
with TemporaryDirectory() as temp:
    source = Path(temp) / "seat.cpp"
    source.write_text(fixture)
    for name, flags in [("release", ["-O2"]), ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])]:
        binary = Path(temp) / name
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags, str(source), "-o", str(binary)], check=True)
        out = subprocess.run([str(binary)], check=True, capture_output=True, text=True).stdout.strip()
print(out)
print("PASS seat lift camera")
