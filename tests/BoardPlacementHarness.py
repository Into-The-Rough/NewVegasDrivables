from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "placement"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-I", str(root),
                    str(root / "tests/BoardPlacementHarness.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("Passed skateboard support, clearance, heading and deferred boarding.")
