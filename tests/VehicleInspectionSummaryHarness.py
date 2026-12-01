"""Exercise inspection guidance against production service quotes and formatting."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="inspection-summary-") as temporary:
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined",
                            "-fno-omit-frame-pointer", "-no-pie"]):
        executable = Path(temporary) / "summary"
        subprocess.run(["g++", "-std=c++17", *flags, "-Wall", "-Wextra", "-Werror",
                        "-I", str(ROOT), str(ROOT / "tests/VehicleInspectionSummaryHarness.cpp"),
                        str(ROOT / "drivables/VehicleInspectionSummary.cpp"), "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
