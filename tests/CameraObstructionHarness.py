"""Exercise camera obstruction policies independently of the game runtime."""
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# CameraObstructionPolicy.h and DrivingCameraClearancePolicy.h are compiled by the fixture.
with tempfile.TemporaryDirectory(prefix="camera-obstruction-") as directory:
    exe = Path(directory) / "camera"
    subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                    str(ROOT / "tests/CameraObstructionHarness.cpp"),
                    "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
