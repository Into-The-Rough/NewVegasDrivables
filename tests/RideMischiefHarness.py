import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

CPP_TEST = r"""
#include "dynamics/RideMischiefPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace RideMischiefPolicy;

int main()
{
	//eligibility: wheelchair, bicycle, skateboard, unicycle allowed; heavy/powered/mounts excluded
	VehicleTraits wheelchair{};
	wheelchair.exposedRider = true;
	wheelchair.humanPowered = true;
	assert(CanTipOccupied(wheelchair));
	assert(CanToppleParked(wheelchair));

	VehicleTraits bicycle{};
	bicycle.exposedRider = true;
	bicycle.humanPowered = true;
	bicycle.bicycle = true;
	assert(CanTipOccupied(bicycle));
	assert(CanToppleParked(bicycle));

	VehicleTraits skateboard{};
	skateboard.exposedRider = true;
	skateboard.deckPropulsion = true;
	assert(CanTipOccupied(skateboard));
	assert(CanToppleParked(skateboard));

	VehicleTraits motorbike{};
	motorbike.exposedRider = true;
	motorbike.bicycle = true;
	motorbike.motorcycle = true;
	assert(!CanTipOccupied(motorbike));
	assert(!CanToppleParked(motorbike));

	VehicleTraits hoverbike{};
	hoverbike.exposedRider = true;
	hoverbike.hoverBike = true;
	hoverbike.bicycle = true;
	assert(!CanTipOccupied(hoverbike));
	assert(!CanToppleParked(hoverbike));

	VehicleTraits horse{};
	horse.exposedRider = true;
	horse.livingMount = true;
	assert(!CanTipOccupied(horse));
	assert(!CanToppleParked(horse));

	VehicleTraits car{};
	assert(!CanTipOccupied(car));
	assert(!CanToppleParked(car));

	VehicleTraits unexposedWheelchair = wheelchair;
	unexposedWheelchair.exposedRider = false;
	assert(!CanTipOccupied(unexposedWheelchair));
	assert(CanToppleParked(unexposedWheelchair));

	//horse distance classification
	assert(ClassifyHorseDistance(0.0f) == TargetKind::HorseClose);
	assert(ClassifyHorseDistance(kCloseReach) == TargetKind::HorseClose);
	assert(ClassifyHorseDistance(kCloseReach + 1.0f) == TargetKind::HorseShout);
	assert(ClassifyHorseDistance(kShoutMaxReach) == TargetKind::HorseShout);
	assert(ClassifyHorseDistance(kShoutMaxReach + 1.0f) == TargetKind::None);
	assert(ClassifyHorseDistance(-1.0f) == TargetKind::None);
	assert(ClassifyHorseDistance(std::numeric_limits<float>::quiet_NaN()) == TargetKind::None);

	//behind-horse detection (FNV forward = (sin(yaw), cos(yaw)))
	//facing +Y (yaw = 0): behind is -Y
	assert(IsBehindHorse(0.0f, 0.0f, 0.0f, 0.0f, -120.0f));
	assert(!IsBehindHorse(0.0f, 0.0f, 0.0f, 0.0f, 120.0f));
	assert(!IsBehindHorse(0.0f, 0.0f, 0.0f, 120.0f, 0.0f));
	assert(!IsBehindHorse(0.0f, 0.0f, 0.0f, 0.0f, -(kKickReach + 20.0f)));
	//facing +X (yaw = pi/2): behind is -X
	const float halfPi = 1.57079632f;
	assert(IsBehindHorse(100.0f, 200.0f, halfPi, 10.0f, 200.0f));
	assert(!IsBehindHorse(100.0f, 200.0f, halfPi, 190.0f, 200.0f));

	//mule kick distribution: exactly 40% when behind, 0% when not behind
	unsigned kicks = 0;
	for (uint32_t i = 0; i < 100; ++i) {
		assert(!ShouldMuleKick(i, false));
		if (ShouldMuleKick(i, true)) ++kicks;
	}
	assert(kicks == kKickPercent);

	//ai buck probability: zero below threshold, scales with strength and calmer horse traits
	for (uint32_t i = 0; i < 100; ++i)
		assert(!ShouldBuckAiRider(i * 655u, kShoutStrength, 0.0f, 0.0f));
	unsigned rawBucks = 0, calmBucks = 0;
	for (uint32_t i = 0; i < 1000; ++i) {
		uint32_t sample = (i * 65535u) / 1000u;
		if (ShouldBuckAiRider(sample, kRumpSlapStrength, 0.0f, 0.0f)) ++rawBucks;
		if (ShouldBuckAiRider(sample, kRumpSlapStrength, 1.0f, 1.0f)) ++calmBucks;
	}
	assert(rawBucks > calmBucks);
	assert(calmBucks >= 140 && rawBucks <= 860);

	//horn & gunfire falloff
	assert(HornSpookStrength(0.0f, 1100.0f) > 0.85f);
	assert(HornSpookStrength(100.0f, 1100.0f) > HornSpookStrength(700.0f, 1100.0f));
	assert(HornSpookStrength(1100.0f, 1100.0f) == 0.0f);
	assert(HornSpookStrength(-5.0f, 1100.0f) == 0.0f);
	assert(GunshotSpookStrength(0.0f, 1800.0f) > 0.5f);
	assert(GunshotSpookStrength(1800.0f, 1800.0f) == 0.0f);

	//tip impulse right-hand-rule & Havok velocity unit check (1 m/s = 70 / 6.999125481 ~= 10.0 Havok u/s)
	//facing +Y (0,1), right is (+1,0); pushing toward +X produces positive angular.y and > 25 Havok u/s
	float lin[3]{}, ang[3]{};
	ComputeTipImpulse(1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 2.0f, 6.999125481f, false, lin, ang);
	assert(lin[0] > 25.0f && lin[1] > 19.0f && lin[2] > 7.5f);
	assert(ang[1] > 4.0f && std::fabs(ang[0]) < 1e-4f && ang[2] > 0.0f);
	//pushing toward -X reverses roll and keeps parked topple speed well above kRideEndStill (0.5 m/s = 5 Havok u/s)
	ComputeTipImpulse(-1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 6.999125481f, true, lin, ang);
	assert(lin[0] < -17.0f && ang[1] < -4.0f && ang[2] < 0.0f);
	//degenerate inputs stay finite
	ComputeTipImpulse(0.0f, 0.0f, 0.0f, 0.0f,
		std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, true, lin, ang);
	for (int i = 0; i < 3; ++i) assert(std::isfinite(lin[i]) && std::isfinite(ang[i]));

	//GrabLatch state machine: rising-edge latch, hold suppression, clean release, no sweep misfire
	GrabLatch latch;
	//press with no target: do not suppress or fire
	assert(!latch.Step(true, false));
	assert(!latch.TakePending());
	//sweeping onto a target while key already held must NOT fire or suppress
	assert(!latch.Step(true, true));
	assert(!latch.TakePending());
	//release
	assert(!latch.Step(false, true));
	//fresh press with target ready: suppress & fire once
	assert(latch.Step(true, true));
	assert(latch.TakePending());
	assert(!latch.TakePending());
	//still held even after target disappears: keep suppressing until release
	assert(latch.Step(true, false));
	assert(!latch.TakePending());
	//release ends suppression cleanly
	assert(!latch.Step(false, false));
	assert(!latch.Step(true, false));

	std::puts("RideMischiefPolicy: all checks passed");
	return 0;
}
"""


def check_wiring():
    cam = (ROOT / "drivables/CamTrim.cpp").read_text(encoding="utf-8")
    assert "RideMischief::FilterInput" in cam, "CamTrim.cpp missing RideMischief::FilterInput"

    rc = (ROOT / "drivables/RideControls.cpp").read_text(encoding="utf-8")
    assert "GrabRawDown(" in rc and "SuppressGrabRaw(" in rc, "RideControls.cpp missing Grab raw helpers"
    assert "s_deviceKeys[key * 7] = 0" in rc, "RideControls.cpp must clear DIHookControl rawState"

    drv = (ROOT / "Drivables.cpp").read_text(encoding="utf-8")
    assert "RideMischief::OnHornBlast(" in drv, "Drivables.cpp missing OnHornBlast"
    assert "RideMischief::Update(dt)" in drv, "Drivables.cpp missing RideMischief::Update"
    assert "RideMischief::OnWorldReset()" in drv, "Drivables.cpp missing RideMischief::OnWorldReset"
    assert "RideMischief::OnGunshot(" in drv, "Drivables.cpp missing RideMischief::OnGunshot"
    assert drv.index("AiRiderThrow::Flush();") < drv.index("RideMischief::Update(dt);"), \
        "RideMischief::Update must run after AiRiderThrow::Flush"

    rm = (ROOT / "drivables/RideMischief.cpp").read_text(encoding="utf-8")
    assert "RobbedRider::Answer(" in rm, "RideMischief.cpp must call RobbedRider::Answer"
    assert rm.index("RobbedRider::Answer(") < rm.index("AiRiderThrow::Queue("), \
        "RobbedRider::Answer must precede AiRiderThrow::Queue"
    assert "HorseMount::kSoloAttackBackLegs" in rm, "RideMischief.cpp missing back-leg mule kick clip"
    assert "OneBody::SettleAfterRide(" in rm, "RideMischief.cpp missing SettleAfterRide"
    assert "OneBody::WakeHull(" in rm, "RideMischief.cpp missing WakeHull"
    assert "HorseTethers::Contains(" in rm, "RideMischief.cpp must respect tethered horses"

    vcx = (ROOT / "DrivablesNVSE.vcxproj").read_text(encoding="utf-8")
    for item in ("drivables\\RideMischief.cpp", "drivables\\RideMischief.h", "dynamics\\RideMischiefPolicy.h"):
        assert item in vcx, f"DrivablesNVSE.vcxproj missing {item}"


def main():
    check_wiring()
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "test.cpp"
        exe = Path(tmp) / "test"
        src.write_text(CPP_TEST, encoding="utf-8")
        subprocess.run(
            ["g++", "-std=c++20", "-O1", "-g", "-fsanitize=address,undefined",
             "-Wall", "-Wextra", "-Werror", f"-I{ROOT}", str(src), "-o", str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)
    print("RideMischiefHarness: ALL PASSED")


if __name__ == "__main__":
    main()
