import os
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def main():
    source = (ROOT / "drivables/RiderAnim.cpp").read_text()
    walk_start = source.index("\t//pre-order with the first match per name")
    walk_end = source.index("\tstatic void RefreshBicycleRiderNodes(BicycleRider& r, NiNode* root);", walk_start)
    walk = source[walk_start:walk_end].replace("(UInt8*)node + 0xA0", "(UInt8*)node + kKidsOffset")
    walk = walk.replace("(UInt8*)node + 0xA6", "(UInt8*)node + kKidsEndOffset")
    start = source.index("\tstatic void FindBicycleHandGripNodes(")
    end = source.index("\tstatic void RestoreMotorcycleGrip(", start)
    build = ROOT / "build/bicycle-hands"
    build.mkdir(parents=True, exist_ok=True)
    (build / "BicycleHandGripFunctions.inc").write_text(walk + source[start:end])
    executable = build / "hand-grip-harness"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-Wno-invalid-offsetof", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
                    "-I", str(ROOT), "-I", str(build),
                    str(ROOT / "tests/BicycleHandGripHarness.cpp"), "-o", str(executable)], check=True)
    #the interned string table lives for the process, as the engine's does
    subprocess.run([str(executable)], check=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))


if __name__ == "__main__":
    main()
