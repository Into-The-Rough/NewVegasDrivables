from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
roads = [root / "config/drivables/patrols/falloutnv_esm-0DA726/primm-outpost.txt"]
with TemporaryDirectory() as temporary:
    binary = Path(temporary) / "road-lane"
    for flags in [
        ["-O2"],
        ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"],
    ]:
        subprocess.run([
            "g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags,
            "-I", str(root), str(root / "tests/RoadLaneGeometryHarness.cpp"),
            "-o", str(binary),
        ], check=True)
        subprocess.run([str(binary), *map(str, roads)], check=True)
