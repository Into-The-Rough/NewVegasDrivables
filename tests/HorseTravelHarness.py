#!/usr/bin/env python3
"""Compile the production travel stream and obstacle policy without starting the game."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--tsan", action="store_true")
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="horse-travel-") as directory:
    executable = Path(directory) / "horse-travel"
    command = [
        os.environ.get("CXX", "g++"), "-std=c++17", "-O2", "-pthread",
        "-Wall", "-Wextra", "-Werror", "-I", str(root),
        str(root / "tests/HorseTravelHarness.cpp"),
        str(root / "drivables/HorseObstacle.cpp"), "-o", str(executable),
    ]
    if args.tsan:
        command[2:3] = ["-O1", "-g", "-fsanitize=thread"]
    subprocess.run(command, check=True)
    subprocess.run([str(executable)], check=True)
