"""Run the hint catalogue against each ride layout and the saved guide state."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
with TemporaryDirectory(prefix="hints-policy-") as tmp:
    exe = Path(tmp) / "test"
    subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-I", str(root),
                    "-include", str(root / "tests/msvc_compat.h"),
                    str(root / "tests/HintsPolicyHarness.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
