#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
# Production dependencies: dynamics/BarPostureCore.h, dynamics/RiderIK.h.
with tempfile.TemporaryDirectory(prefix="bar-posture-") as temporary:
    for name, flags in [("optimized", ["-O2"]), ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"])]:
        output = Path(temporary) / name
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags, "-I", str(ROOT),
                        str(ROOT / "tests/BarPostureHarness.cpp"), "-o", str(output)], check=True)
        subprocess.run([str(output)], check=True)

core = (ROOT / "dynamics/BarPostureCore.h").read_text()
glue = (ROOT / "drivables/BarPosture.cpp").read_text()
rider = (ROOT / "drivables/RiderAnim.cpp").read_text()
assert "nvse" not in core and "NiMatrix33" not in core
assert glue.count("ClaimRiderBone(rider, node);") == 1 and glue.count("CommitRiderBone(rider, node);") == 1
grip = rider[rider.index("bool ApplyBicycleGripPose(BicycleRider& r, Actor* actor)"):rider.index("bool ApplyBicycleGripPose(PlayerCharacter* pc)")]
assert grip.index("BarPosture::SquareChest") < grip.index("BarPosture::ShareCollar(r, true") < grip.index("BarPosture::SeatArm(r, true")
assert grip.count("bool posture = s_cfg.bicycleBarPosture != 0;") == 1
for call in ("BarPosture::SquareChest", "BarPosture::ShareCollar(r, true", "BarPosture::ShareCollar(r, false", "BarPosture::SeatArm(r, true", "BarPosture::SeatArm(r, false"):
    line = next(l for l in grip.splitlines() if call in l)
    assert "posture" in line or "posture" in grip.splitlines()[grip.splitlines().index(line) - 1], call
ini = (ROOT / "config/NewVegasDrivables.ini").read_text(errors="replace")
sections = [s for s in ini.split("\n[") if "bBicycleBarPosture=1" in s]
assert len(sections) == 1 and sections[0].startswith("Vehicle63]")
print("PASS bar posture")
