#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile
import re

ROOT = Path(__file__).resolve().parents[1]
# Production dependencies: BicycleGroundFit.h, BicycleGroundFit.cpp, WheelClearance.cpp.
with tempfile.TemporaryDirectory(prefix="bicycle-ground-fit-") as temporary:
    production = (ROOT / "drivables/BicycleGroundFit.cpp").read_text()
    production = re.sub(r"^#include.*$", "", production, flags=re.MULTILINE)
    adapter = Path(temporary) / "adapter.cpp"
    adapter.write_text((ROOT / "tests/BicycleGroundFitAdapter.inl").read_text().replace("//PRODUCTION", production))
    for name, flags in [("optimized", ["-O2"]), ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"])]:
        for fixture in [ROOT / "tests/BicycleGroundFitHarness.cpp", adapter]:
            output = Path(temporary) / (name + fixture.stem)
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags,
                        "-I", str(ROOT), str(fixture),
                        "-o", str(output)], check=True)
            subprocess.run([str(output)], check=True)
