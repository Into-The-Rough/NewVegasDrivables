"""Run the production easy-road lift, righting and rider thresholds."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
with TemporaryDirectory(prefix="easy-roads-") as tmp:
    exe = Path(tmp) / "test"
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-no-pie"]):
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", *flags,
                        str(root / "tests/EasyRoadsHarness.cpp"), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
